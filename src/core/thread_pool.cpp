/*
 * Open Thandor Jdnr - Multi-Core Worker Pool
 * Persistent Win32 worker pool for deterministic, race-free parallel simulation & rendering passes.
 */

#include <thandor/core/thread_pool.h>
#include <thandor/platform/bootstrap/image.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <immintrin.h>

#include <algorithm>
#include <atomic>

namespace thandor {

namespace {

constexpr uint32_t kMaxBackgroundWorkers = 7; /* main + 7 = 8 cores: optimal for memory/L3-bound RTS workloads */
constexpr uint32_t kWorkerSpinIters = 1800;   /* ~15-20 us adaptive spin before kernel park */

using JobFn = void (*)(void *ctx, uint32_t begin, uint32_t end);

struct PoolState {
  HANDLE threads[kMaxBackgroundWorkers] = {};
  uint32_t workerCount = 0;
  bool initialized = false;
  std::atomic<bool> shuttingDown{false};

  SRWLOCK wakeLock = SRWLOCK_INIT;
  CONDITION_VARIABLE wakeCv = CONDITION_VARIABLE_INIT;

  alignas(64) std::atomic<uint32_t> jobGeneration{0};
  alignas(64) std::atomic<uint32_t> nextIndex{0};
  alignas(64) std::atomic<uint32_t> workersDone{0};
  alignas(64) std::atomic<uint32_t> sleepingWorkers{0};

  JobFn currentFn = nullptr;
  void *currentCtx = nullptr;
  uint32_t currentCount = 0;
  uint32_t currentGrain = 1;
};

PoolState s_pool;
thread_local bool t_inPoolWorker = false;
thread_local bool t_inParallelFor = false;

void ExecuteChunks(PoolState &pool) noexcept
{
  const uint32_t count = pool.currentCount;
  const uint32_t grain = pool.currentGrain;
  const JobFn fn = pool.currentFn;
  void *const ctx = pool.currentCtx;
  for (;;) {
    const uint32_t begin = pool.nextIndex.fetch_add(grain, std::memory_order_relaxed);
    if (begin >= count) {
      break;
    }
    const uint32_t end = (begin + grain < count) ? (begin + grain) : count;
    fn(ctx, begin, end);
  }
}

DWORD WINAPI WorkerThreadProc(LPVOID /*param*/)
{
  t_inPoolWorker = true;
  uint32_t seenGen = 0;
  for (;;) {
    uint32_t gen = s_pool.jobGeneration.load(std::memory_order_acquire);
    if (gen == seenGen) {
      /* Short user-space spin catches rapid consecutive parallel passes in <1 us without kernel wakeup */
      for (uint32_t spin = 0; spin < kWorkerSpinIters; spin++) {
        _mm_pause();
        gen = s_pool.jobGeneration.load(std::memory_order_acquire);
        if (gen != seenGen || s_pool.shuttingDown.load(std::memory_order_acquire)) {
          break;
        }
      }
      if (gen == seenGen && !s_pool.shuttingDown.load(std::memory_order_acquire)) {
        AcquireSRWLockExclusive(&s_pool.wakeLock);
        s_pool.sleepingWorkers.fetch_add(1u, std::memory_order_seq_cst);
        while ((gen = s_pool.jobGeneration.load(std::memory_order_seq_cst)) == seenGen &&
               !s_pool.shuttingDown.load(std::memory_order_seq_cst)) {
          SleepConditionVariableSRW(&s_pool.wakeCv, &s_pool.wakeLock, INFINITE, 0);
        }
        s_pool.sleepingWorkers.fetch_sub(1u, std::memory_order_relaxed);
        ReleaseSRWLockExclusive(&s_pool.wakeLock);
      }
    }
    if (s_pool.shuttingDown.load(std::memory_order_acquire)) {
      break;
    }
    seenGen = gen;
    ExecuteChunks(s_pool);
    s_pool.workersDone.fetch_add(1, std::memory_order_release);
  }
  return 0;
}

void EnsureInitialized() noexcept
{
  if (s_pool.initialized || s_pool.shuttingDown.load(std::memory_order_relaxed)) {
    return;
  }
  s_pool.initialized = true;
  SYSTEM_INFO sysInfo{};
  GetSystemInfo(&sysInfo);
  const uint32_t logicalCpus = std::max<uint32_t>(1u, static_cast<uint32_t>(sysInfo.dwNumberOfProcessors));
  uint32_t wanted = 0;
  if (logicalCpus >= 2) {
    /* Use up to half the logical threads (capped at 7 background + 1 main = 8) to avoid SMT cache thrashing */
    wanted = std::clamp<uint32_t>(logicalCpus / 2u, 1u, kMaxBackgroundWorkers);
    if (logicalCpus >= 8 && wanted < 7u) {
      wanted = std::min<uint32_t>(logicalCpus - 1u, kMaxBackgroundWorkers);
    }
  }
  for (uint32_t i = 0; i < wanted; i++) {
    /* 1 MiB reserved stack to keep low virtual address space clean */
    HANDLE h = CreateThread(nullptr, 1024u * 1024u, &WorkerThreadProc, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION,
                            nullptr);
    if (h == nullptr) {
      break;
    }
    s_pool.threads[s_pool.workerCount++] = h;
  }
  Thandor_Log("Jdnr Mehrkern-Pool: %u Worker-Threads aktiv (+ Hauptthread = %u Threads auf %u logischen CPUs)",
              s_pool.workerCount, s_pool.workerCount + 1u, logicalCpus);
}

} // namespace

uint32_t ThreadPool_Concurrency() noexcept
{
  EnsureInitialized();
  return s_pool.workerCount + 1u;
}

void ThreadPool_Shutdown() noexcept
{
  if (!s_pool.initialized) {
    return;
  }
  s_pool.shuttingDown.store(true, std::memory_order_release);
  AcquireSRWLockExclusive(&s_pool.wakeLock);
  WakeAllConditionVariable(&s_pool.wakeCv);
  ReleaseSRWLockExclusive(&s_pool.wakeLock);
  if (s_pool.workerCount > 0) {
    WaitForMultipleObjects(s_pool.workerCount, s_pool.threads, TRUE, 3000);
    for (uint32_t i = 0; i < s_pool.workerCount; i++) {
      if (s_pool.threads[i] != nullptr) {
        CloseHandle(s_pool.threads[i]);
        s_pool.threads[i] = nullptr;
      }
    }
    s_pool.workerCount = 0;
  }
  s_pool.initialized = false;
}

void ThreadPool_ParallelForRaw(uint32_t count, uint32_t grain,
                               void (*fn)(void *ctx, uint32_t begin, uint32_t end), void *ctx) noexcept
{
  if (count == 0 || fn == nullptr) {
    return;
  }
  if (grain == 0) {
    grain = 1;
  }
  /* Nested calls, worker calls, or single-chunk jobs run directly inline with zero overhead */
  if (t_inPoolWorker || t_inParallelFor || count <= grain || s_pool.shuttingDown.load(std::memory_order_relaxed)) {
    fn(ctx, 0u, count);
    return;
  }
  EnsureInitialized();
  if (s_pool.workerCount == 0) {
    fn(ctx, 0u, count);
    return;
  }

  t_inParallelFor = true;
  s_pool.currentFn = fn;
  s_pool.currentCtx = ctx;
  s_pool.currentCount = count;
  s_pool.currentGrain = grain;
  s_pool.nextIndex.store(0u, std::memory_order_relaxed);
  s_pool.workersDone.store(0u, std::memory_order_relaxed);

  /* Publish job to spinning workers; only acquire SRWLock/wake if any worker is actually parked */
  s_pool.jobGeneration.fetch_add(1u, std::memory_order_seq_cst);
  if (s_pool.sleepingWorkers.load(std::memory_order_seq_cst) > 0u) {
    AcquireSRWLockExclusive(&s_pool.wakeLock);
    WakeAllConditionVariable(&s_pool.wakeCv);
    ReleaseSRWLockExclusive(&s_pool.wakeLock);
  }

  /* Main thread participates directly */
  ExecuteChunks(s_pool);

  /* Wait for all background workers to complete their final claimed chunk */
  while (s_pool.workersDone.load(std::memory_order_acquire) < s_pool.workerCount) {
    _mm_pause();
  }
  t_inParallelFor = false;
}

} // namespace thandor
