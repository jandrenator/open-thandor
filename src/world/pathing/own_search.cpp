/*
 * Open Thandor - KI-Patch (eigene Ausgabe)
 * File: src/world/pathing/own_search.cpp
 *
 * v17v: the own search of a route plan, see include/thandor/world/pathing/own_search.h and own_search_core.h.
 */

#include <thandor/world/pathing/own_search.h>
#include <thandor/world/pathing/own_search_core.h>
#include <thandor/world/pathing/path_cost.h>
#include <thandor/world/pathing/grid.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>

#include <vector>

namespace {

std::vector<uint64_t> s_heap;

struct RegionCache {
  uint32_t blockBits = 0;
  uint32_t generation = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t areas = 0;
  bool valid = false;
  std::vector<uint16_t> labels;
};

RegionCache s_regions[4];
std::vector<uint32_t> s_regionQueue;
uint32_t s_generation = 1;

struct SearchStats {
  uint32_t plans = 0;
  uint64_t taken = 0;
  uint32_t full = 0;
  uint32_t missed = 0;
  uint32_t retargets = 0;
  uint32_t labelings = 0;
};
SearchStats s_stats;
uint32_t s_reportTick = 0;

void Report()
{
  const uint32_t now = AiImproved_GameTicks();
  if (now < s_reportTick + 5u * 60u * 20u) {
    return;
  }
  s_reportTick = now;
  if (s_stats.plans == 0 && s_stats.retargets == 0) {
    return;
  }
  AiImproved_Log("Wegsuche: %u Plaene mit A* (im Mittel %u Zellen, %u ohne Ankunft, %u Liste voll); %u Ziele in "
                 "anderem Gelaende sofort ersetzt; Gelaende %u-mal neu gezaehlt",
                 s_stats.plans,s_stats.plans != 0 ? (uint32_t)(s_stats.taken / s_stats.plans) : 0u,s_stats.missed,
                 s_stats.full,s_stats.retargets,s_stats.labelings);
  s_stats = SearchStats();
}

RegionCache *RegionsFor(uint32_t blockBits)
{
  const uint32_t width = g_GridScratchWidth;
  const uint32_t height = g_GridScratchHeight;
  if (g_GridScratchPrimary == nullptr || width < 3 || height < 3) {
    return nullptr;
  }
  RegionCache *slot = nullptr;
  for (RegionCache &cache : s_regions) {
    if (cache.valid && cache.blockBits == blockBits) {
      slot = &cache;
      break;
    }
  }
  if (slot == nullptr) {
    slot = &s_regions[0];
    for (RegionCache &cache : s_regions) {
      if (!cache.valid) {
        slot = &cache;
        break;
      }
    }
    slot->valid = false;
  }
  if (!slot->valid || slot->generation != s_generation || slot->width != width || slot->height != height) {
    slot->areas = OwnSearchCore::LabelRegions(g_GridScratchPrimary,width,height,blockBits,slot->labels,s_regionQueue);
    slot->blockBits = blockBits;
    slot->generation = s_generation;
    slot->width = width;
    slot->height = height;
    slot->valid = true;
    s_stats.labelings++;
  }
  return slot;
}

} // namespace

bool OwnSearch_AStarActive()
{
  return AiImproved_AStarActive();
}

bool OwnSearch_RegionsActive()
{
  return AiImproved_RegionsActive();
}

void OwnSearch_Propagate(GridScratchCell *originCell,int targetRow,int targetColumn)
{
  const uint32_t width = g_GridScratchWidth;
  const uint32_t moverIndex = (uint32_t)(originCell - g_GridScratchPrimary);
  const uint32_t targetIndex = (uint32_t)targetRow * width + (uint32_t)targetColumn;
  size_t capacity = (size_t)GRID_PATH_PROPAGATION_PASSES * GRID_PATH_COST_QUEUE_PASS_ENTRIES;
  if (g_GridPathCostQueueBegin != nullptr && g_GridPathCostQueueEnd != nullptr &&
      (size_t)(g_GridPathCostQueueEnd - g_GridPathCostQueueBegin) > capacity) {
    capacity = (size_t)(g_GridPathCostQueueEnd - g_GridPathCostQueueBegin);
  }
  const OwnSearchCore::AStarResult result =
      OwnSearchCore::AStar(g_GridScratchPrimary,width,targetIndex,moverIndex,g_GridPathEntityClassMask,
                           g_GridPathBlockingMask,g_GridPathHighCostMask,(uint32_t)GRID_SCRATCH_TRAVERSAL_VISITED,
                           capacity,s_heap);
  s_stats.plans++;
  s_stats.taken += result.taken;
  if (!result.reachedMover) s_stats.missed++;
  if (result.full) s_stats.full++;
  Report();
}

bool OwnSearch_RetargetIfSeparated(uint32_t blockingMask,int moverRow,int moverColumn,int *ioTargetRow,
                                   int *ioTargetColumn)
{
  /* the terrain part of the blocking mask: the traversal class's terrain bit and the map edge */
  const uint32_t blockBits = (blockingMask & 0x7f000000u) | (uint32_t)GRID_SCRATCH_BLOCKED;
  RegionCache *regions = RegionsFor(blockBits);
  if (regions == nullptr) {
    return false;
  }
  if (!OwnSearchCore::Separated(regions->labels,regions->width,regions->height,moverRow,moverColumn,*ioTargetRow,
                                *ioTargetColumn)) {
    return false;
  }
  int row = 0;
  int column = 0;
  if (!OwnSearchCore::NearestInMoverArea(regions->labels,regions->width,regions->height,moverRow,moverColumn,
                                         *ioTargetRow,*ioTargetColumn,&row,&column)) {
    return false;
  }
  /* the cell must not be the row-0/column-0 ring the route planner clamps away from */
  if (row < 1) row = 1;
  if (column < 1) column = 1;
  if (row > (int)regions->height - 2) row = (int)regions->height - 2;
  if (column > (int)regions->width - 2) column = (int)regions->width - 2;
  *ioTargetRow = row;
  *ioTargetColumn = column;
  s_stats.retargets++;
  Report();
  return true;
}

void OwnSearch_TerrainChanged()
{
  s_generation++;
}

void OwnSearch_OnSessionStart()
{
  s_generation++;
  for (RegionCache &cache : s_regions) {
    cache.valid = false;
    cache.labels.clear();
    cache.labels.shrink_to_fit();
  }
  s_stats = SearchStats();
  s_reportTick = 0;
}
