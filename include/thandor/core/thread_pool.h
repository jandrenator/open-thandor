/*
 * Open Thandor Jdnr - Multi-Core Worker Pool
 * Zero-allocation, low-latency persistent worker pool using Win32 threads (1 MiB stack)
 * with adaptive short spin + SRWLOCK/CONDITION_VARIABLE parking.
 */

#ifndef THANDOR_CORE_THREAD_POOL_H
#define THANDOR_CORE_THREAD_POOL_H

#include <cstdint>
#include <type_traits>

namespace thandor {

/* Returns total parallel workers participating in ParallelFor (1 + background worker count). */
uint32_t ThreadPool_Concurrency() noexcept;

/* Cleanly stops all background worker threads (called during Runtime_Shutdown). */
void ThreadPool_Shutdown() noexcept;

/* Low-level zero-allocation parallel range dispatch. Safe against nested calls (falls back inline). */
void ThreadPool_ParallelForRaw(uint32_t count, uint32_t grain,
                               void (*fn)(void *ctx, uint32_t begin, uint32_t end), void *ctx) noexcept;

/* Typed helper: calls fn(begin, end) over [0, count) in chunks of size `grain` across CPU cores. */
template <typename Fn>
inline void ParallelFor(uint32_t count, uint32_t grain, Fn &&fn) noexcept
{
  if (count == 0) {
    return;
  }
  if (grain == 0) {
    grain = 1;
  }
  if (count <= grain) {
    fn(0u, count);
    return;
  }
  using FnType = std::remove_reference_t<Fn>;
  struct Trampoline {
    FnType *func;
    static void Run(void *ctx, uint32_t begin, uint32_t end) noexcept
    {
      (*static_cast<Trampoline *>(ctx)->func)(begin, end);
    }
  };
  Trampoline t{&fn};
  ThreadPool_ParallelForRaw(count, grain, &Trampoline::Run, &t);
}

} // namespace thandor

#endif /* THANDOR_CORE_THREAD_POOL_H */
