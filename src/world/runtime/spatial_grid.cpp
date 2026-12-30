/*
 * Open Thandor Jdnr - Live O(1) Spatial Hash Grid for WORLD_OWNER_RUNTIME_MODEL Queries
 */

#include <thandor/world/runtime/spatial_grid.h>
#include <thandor/thandor.h>

#include <algorithm>
#include <cstring>

namespace thandor {

namespace {

constexpr int kCellShift = 14; /* 16384 Q12 = 4.0 world units per cell */
constexpr uint32_t kGridDim = 64u;
constexpr uint32_t kGridMask = kGridDim - 1u;
constexpr uint32_t kBucketCount = kGridDim * kGridDim; /* 4096 buckets */
constexpr uint32_t kMaxRecords = 16384u;               /* world->objectCount <= 0x4000 */
constexpr uint32_t kNone = 0xFFFFFFFFu;
constexpr Q12 kMidTickSafetyPadQ12 = 0x1000;           /* 1.0 world unit safety pad */

struct SlotEntry {
  WorldOwnerListNode *node;
  int64_t orderIndex;
  uint32_t bucket;
  uint32_t prevInBucket;
  uint32_t nextInBucket;
  bool active;
};

WorldRuntimeContext *s_world = nullptr;
WorldObjectRecord *s_objectBase = nullptr;
uint32_t s_objectCount = 0;
Q12 s_maxFootprintQ12 = 0;
Q12 s_maxBoundingQ12 = 0;
int64_t s_minOrderIndex = 0;

uint32_t s_bucketHead[kBucketCount];
SlotEntry s_entries[kMaxRecords];
uint32_t s_activeSlots[kMaxRecords];
uint32_t s_activeSlotCount = 0;
bool s_bucketsInitialized = false;

inline uint32_t BucketOf(Q12 xQ12, Q12 yQ12) noexcept
{
  const uint32_t cx = static_cast<uint32_t>(xQ12 >> kCellShift) & kGridMask;
  const uint32_t cy = static_cast<uint32_t>(yQ12 >> kCellShift) & kGridMask;
  return (cy << 6) | cx;
}

inline uint32_t RecordIndexOf(WorldOwnerListNode *node) noexcept
{
  if (s_objectBase == nullptr || node == nullptr) {
    return kNone;
  }
  const ptrdiff_t diff = WorldNode_View<WorldObjectRecord>(node) - s_objectBase;
  if (diff < 0 || static_cast<uint32_t>(diff) >= s_objectCount || static_cast<uint32_t>(diff) >= kMaxRecords) {
    return kNone;
  }
  return static_cast<uint32_t>(diff);
}

inline void LinkIntoBucket(uint32_t slotIdx, uint32_t bucket) noexcept
{
  SlotEntry &e = s_entries[slotIdx];
  const uint32_t oldHead = s_bucketHead[bucket];
  e.bucket = bucket;
  e.prevInBucket = kNone;
  e.nextInBucket = oldHead;
  if (oldHead != kNone) {
    s_entries[oldHead].prevInBucket = slotIdx;
  }
  s_bucketHead[bucket] = slotIdx;
}

inline void UnlinkFromBucket(uint32_t slotIdx) noexcept
{
  SlotEntry &e = s_entries[slotIdx];
  const uint32_t prev = e.prevInBucket;
  const uint32_t next = e.nextInBucket;
  if (prev != kNone) {
    s_entries[prev].nextInBucket = next;
  }
  else {
    s_bucketHead[e.bucket] = next;
  }
  if (next != kNone) {
    s_entries[next].prevInBucket = prev;
  }
  e.prevInBucket = kNone;
  e.nextInBucket = kNone;
}

inline void UpdateRadiiFromModel(ModelRuntimeNode *modelNode) noexcept
{
  ModelRuntimeSlot *modelSlot = (modelNode->runtimePayload).modelRuntime;
  if (modelSlot != nullptr) {
    ModelDefinition *def = modelSlot->definitionOrSavedId.runtimeDefinition;
    if (def != nullptr && (Q12)def->footprintRadius > s_maxFootprintQ12) {
      s_maxFootprintQ12 = (Q12)def->footprintRadius;
    }
  }
  if ((Q12)modelNode->subtreeBoundingRadiusQ12 > s_maxBoundingQ12) {
    s_maxBoundingQ12 = (Q12)modelNode->subtreeBoundingRadiusQ12;
  }
}

void InsertModel(WorldOwnerListNode *node, int64_t orderIndex) noexcept
{
  const uint32_t idx = RecordIndexOf(node);
  if (idx == kNone) {
    /* Fallback: if any node ever lived outside objectArray, disable spatial grid for this step */
    SpatialGrid_EndStep();
    return;
  }
  ModelRuntimeNode *modelNode = WorldNode_View<ModelRuntimeNode>(node);
  const Q12 x = (modelNode->worldTransform).translation.x;
  const Q12 y = (modelNode->worldTransform).translation.y;
  const uint32_t bucket = BucketOf(x, y);
  SlotEntry &e = s_entries[idx];
  if (e.active) {
    UnlinkFromBucket(idx);
  }
  else {
    e.active = true;
    s_activeSlots[s_activeSlotCount++] = idx;
  }
  e.node = node;
  e.orderIndex = orderIndex;
  LinkIntoBucket(idx, bucket);
  UpdateRadiiFromModel(modelNode);
}

} // namespace

void SpatialGrid_BeginStep(WorldRuntimeContext *worldRuntime) noexcept
{
  if (!s_bucketsInitialized) {
    std::memset(s_bucketHead, 0xFF, sizeof s_bucketHead);
    std::memset(s_entries, 0, sizeof s_entries);
    s_bucketsInitialized = true;
  }
  /* O(activeModels) fast clear — never sweeps all 16,384 slots */
  for (uint32_t i = 0; i < s_activeSlotCount; i++) {
    const uint32_t idx = s_activeSlots[i];
    if (s_entries[idx].active) {
      s_bucketHead[s_entries[idx].bucket] = kNone;
      s_entries[idx].active = false;
    }
  }
  s_activeSlotCount = 0;
  s_world = nullptr;
  s_objectBase = nullptr;
  s_objectCount = 0;
  s_maxFootprintQ12 = 0x2000; /* conservative 2.0-unit floor */
  s_maxBoundingQ12 = 0x4000;  /* conservative 4.0-unit floor */
  s_minOrderIndex = 0;

  if (worldRuntime == nullptr || worldRuntime->objectArray == nullptr || worldRuntime->objectCount == 0 ||
      worldRuntime->objectCount > kMaxRecords) {
    return;
  }
  s_world = worldRuntime;
  s_objectBase = worldRuntime->objectArray;
  s_objectCount = worldRuntime->objectCount;

  int64_t order = 0;
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
      InsertModel(node, order++);
      if (s_world == nullptr) {
        return;
      }
    }
  }
}

void SpatialGrid_EndStep() noexcept
{
  for (uint32_t i = 0; i < s_activeSlotCount; i++) {
    const uint32_t idx = s_activeSlots[i];
    if (s_entries[idx].active) {
      s_bucketHead[s_entries[idx].bucket] = kNone;
      s_entries[idx].active = false;
    }
  }
  s_activeSlotCount = 0;
  s_world = nullptr;
  s_objectBase = nullptr;
  s_objectCount = 0;
}

void SpatialGrid_OnLink(WorldOwnerListNode *node) noexcept
{
  if (s_world == nullptr || node == nullptr || node->ownerWorld != s_world ||
      node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
    return;
  }
  /* WorldRuntime_LinkOwnerListNode always prepends at ownerListHead -> strictly smaller orderIndex */
  InsertModel(node, --s_minOrderIndex);
}

void SpatialGrid_OnUnlink(WorldOwnerListNode *node) noexcept
{
  /* whatever the class says by now: a freed record must never stay in the grid */
  if (s_world == nullptr || node == nullptr || node->ownerWorld != s_world) {
    return;
  }
  const uint32_t idx = RecordIndexOf(node);
  if (idx != kNone && s_entries[idx].active) {
    UnlinkFromBucket(idx);
    s_entries[idx].active = false;
  }
}

void SpatialGrid_SyncNode(WorldOwnerListNode *node) noexcept
{
  if (s_world == nullptr || node == nullptr || node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
    return;
  }
  const uint32_t idx = RecordIndexOf(node);
  if (idx == kNone || !s_entries[idx].active) {
    return;
  }
  ModelRuntimeNode *modelNode = WorldNode_View<ModelRuntimeNode>(node);
  const uint32_t newBucket = BucketOf((modelNode->worldTransform).translation.x,
                                      (modelNode->worldTransform).translation.y);
  if (newBucket != s_entries[idx].bucket) {
    UnlinkFromBucket(idx);
    LinkIntoBucket(idx, newBucket);
  }
}

bool SpatialGrid_IsActiveFor(const WorldRuntimeContext *worldRuntime) noexcept
{
  return (s_world != nullptr) && (s_world == worldRuntime);
}

Q12 SpatialGrid_MaxFootprintRadiusQ12() noexcept
{
  return s_maxFootprintQ12;
}

Q12 SpatialGrid_MaxBoundingRadiusQ12() noexcept
{
  return s_maxBoundingQ12;
}

void SpatialGrid_QueryBox(Q12 minXQ12, Q12 maxXQ12, Q12 minYQ12, Q12 maxYQ12,
                          std::vector<SpatialModelCandidate> &outCandidates, bool sortByOrder) noexcept
{
  outCandidates.clear();
  if (s_world == nullptr) {
    return;
  }
  const int cxMin = (minXQ12 - kMidTickSafetyPadQ12) >> kCellShift;
  const int cxMax = (maxXQ12 + kMidTickSafetyPadQ12) >> kCellShift;
  const int cyMin = (minYQ12 - kMidTickSafetyPadQ12) >> kCellShift;
  const int cyMax = (maxYQ12 + kMidTickSafetyPadQ12) >> kCellShift;

  /* If query box spans the entire 64x64 hash table, iterate active slots directly without visiting duplicates */
  const int spanX = cxMax - cxMin + 1;
  const int spanY = cyMax - cyMin + 1;
  if (spanX >= (int)kGridDim || spanY >= (int)kGridDim) {
    for (uint32_t i = 0; i < s_activeSlotCount; i++) {
      const SlotEntry &e = s_entries[s_activeSlots[i]];
      if (e.active) {
        outCandidates.push_back(SpatialModelCandidate{e.node, e.orderIndex});
      }
    }
  }
  else {
    for (int cy = cyMin; cy <= cyMax; cy++) {
      const uint32_t rowShift = (static_cast<uint32_t>(cy) & kGridMask) << 6;
      for (int cx = cxMin; cx <= cxMax; cx++) {
        uint32_t slot = s_bucketHead[rowShift | (static_cast<uint32_t>(cx) & kGridMask)];
        while (slot != kNone) {
          const SlotEntry &e = s_entries[slot];
          outCandidates.push_back(SpatialModelCandidate{e.node, e.orderIndex});
          slot = e.nextInBucket;
        }
      }
    }
  }

  if (sortByOrder && outCandidates.size() > 1u) {
    std::sort(outCandidates.begin(), outCandidates.end(),
              [](const SpatialModelCandidate &a, const SpatialModelCandidate &b) {
                return a.orderIndex < b.orderIndex;
              });
  }
}

} // namespace thandor
