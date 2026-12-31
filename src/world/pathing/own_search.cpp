/*
 * Open Thandor - KI-Patch (eigene Ausgabe)
 * File: src/world/pathing/own_search.cpp
 *
 * v17v: the own search of a route plan, see include/thandor/world/pathing/own_search.h and own_search_core.h.
 */

#include <thandor/world/pathing/own_search.h>
#include <thandor/world/pathing/flow_field.h>
#include <thandor/world/pathing/own_search_core.h>
#include <thandor/world/pathing/path_cost.h>
#include <thandor/world/pathing/grid.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>

#include <algorithm>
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

/* the walls of the map as one mover meets them, and the cells where a mover of that size touches them */
struct ClosedWall {
  Q12 x;
  Q12 y;
  Q12 reach; /* the wall's radius and the mover's: the distance of the collision test (collision.cpp) */
  uint8_t kind; /* OwnSearchCore::WALL_CELL_... */
  bool operator==(const ClosedWall &other) const
  {
    return x == other.x && y == other.y && reach == other.reach && kind == other.kind;
  }
};
/* the bits a wall stamps reach a little further than the collision (GRID_FOOTPRINT_RADIUS_MARGIN, class radius) */
constexpr Q12 OPEN_WALL_MARGIN_Q12 = 0x300;

struct ClosedWallMap {
  std::vector<ClosedWall> walls;
  std::vector<uint8_t> cells;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t used = 0;
};
/* movers of a few sizes and factions take turns: the maps of the last ones are kept */
ClosedWallMap s_closedWallMaps[16];
std::vector<ClosedWall> s_closedWalls;
uint32_t s_closedWallUse = 0;
const uint8_t *s_closedWallCells = nullptr;

/* inverse of the scratch cells' centres (route.cpp, GridScratch_CellCenterWorldPosition) */
void MarkClosedWall(ClosedWallMap &map,const ClosedWall &wall)
{
  const int64_t rowTerm = ((int64_t)wall.y * FIELD_GRID_WORLD_Y_TO_ROW_Q20) >> 21;
  const int column = (int)((((int64_t)wall.x * FIELD_GRID_WORLD_X_TO_COLUMN_Q20) >> 20) - rowTerm +
                           GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  const int row = (int)(rowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  const int span = wall.reach / 400 + 2; /* cells are about 500 (0.12) apart from row to row */
  const int64_t reachSquared = (int64_t)wall.reach * wall.reach;
  for (int r = std::max(0,row - span); r <= std::min((int)map.height - 1,row + span); r++) {
    const int rowCentre = r * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12;
    const int64_t dy = (((int64_t)rowCentre * FIELD_GRID_WORLD_ROW_STEP_Y) >> 12) - wall.y;
    for (int c = std::max(0,column - 2 * span); c <= std::min((int)map.width - 1,column + 2 * span); c++) {
      const int64_t dx = (((int64_t)(rowCentre + (c * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12) * 2) *
                           FIELD_GRID_WORLD_COLUMN_STEP_X) >> 13) - wall.x;
      if (dx * dx + dy * dy < reachSquared) {
        uint8_t &cell = map.cells[(size_t)r * map.width + (size_t)c];
        if (cell != OwnSearchCore::WALL_CELL_CLOSED) {
          cell = wall.kind;
        }
      }
    }
  }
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
                           capacity,s_heap,s_closedWallCells);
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

void OwnSearch_PrepareClosedWalls(const WorldRuntimeContext *worldRuntime,int moverFactionIndex,
                                  Q12 moverFootprintRadius)
{
  s_closedWallCells = nullptr;
  if (!AiImproved_RoundWallsActive() || worldRuntime == nullptr || moverFootprintRadius == 0 ||
      g_GridScratchPrimary == nullptr) {
    return;
  }
  s_closedWalls.clear();
  const bool passage = AiImproved_WallPassageActive();
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
    if (definition == nullptr || definition->runtimeClassId != MODEL_RUNTIME_CLASS_23) {
      continue;
    }
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    ModelRuntimeNode *modelNode = model->rootModelNodeOrSavedOffset.modelNode;
    if (army == nullptr || modelNode == nullptr || Any(model->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
      continue;
    }
    const bool closed = AiImproved_WallClosedFor((int)army->factionIndex,moverFactionIndex);
    if (!closed && !passage) {
      continue; /* opens, but only for one unit at a time: the high-cost bits it stamps are right */
    }
    s_closedWalls.push_back({(modelNode->worldTransform).translation.x,(modelNode->worldTransform).translation.y,
                             (Q12)definition->footprintRadius + moverFootprintRadius +
                                 (closed ? 0 : OPEN_WALL_MARGIN_Q12),
                             closed ? OwnSearchCore::WALL_CELL_CLOSED : OwnSearchCore::WALL_CELL_OPEN});
  }
  if (s_closedWalls.empty()) {
    return;
  }
  s_closedWallUse++;
  ClosedWallMap *slot = &s_closedWallMaps[0];
  for (ClosedWallMap &map : s_closedWallMaps) {
    if (map.width == g_GridScratchWidth && map.height == g_GridScratchHeight && map.walls == s_closedWalls) {
      map.used = s_closedWallUse;
      s_closedWallCells = map.cells.data();
      return;
    }
    if (map.used < slot->used) slot = &map;
  }
  slot->width = g_GridScratchWidth;
  slot->height = g_GridScratchHeight;
  slot->used = s_closedWallUse;
  slot->walls = s_closedWalls;
  slot->cells.assign((size_t)slot->width * slot->height,0);
  for (const ClosedWall &wall : slot->walls) {
    MarkClosedWall(*slot,wall);
  }
  s_closedWallCells = slot->cells.data();
}

void OwnSearch_ReleaseClosedWalls()
{
  s_closedWallCells = nullptr;
}

const uint8_t *OwnSearch_ClosedWalls()
{
  return s_closedWallCells;
}

void OwnSearch_TerrainChanged()
{
  s_generation++;
  FlowField_StaticObstaclesChanged();
}

void OwnSearch_OnSessionStart()
{
  s_generation++;
  FlowField_OnSessionStart();
  for (RegionCache &cache : s_regions) {
    cache.valid = false;
    cache.labels.clear();
    cache.labels.shrink_to_fit();
  }
  for (ClosedWallMap &map : s_closedWallMaps) {
    map = ClosedWallMap();
  }
  s_closedWallUse = 0;
  s_closedWallCells = nullptr;
  s_stats = SearchStats();
  s_reportTick = 0;
}
