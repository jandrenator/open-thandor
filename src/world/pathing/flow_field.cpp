/*
 * Open Thandor (ThJaNDoR)
 * Shared Static Flow Field (Dial's Bucketed Dijkstra Integration Field) on g_GridScratchPrimary.
 *
 * Why this solves >40-unit base congestion:
 * - One static integration field is computed once per destination cluster (40..256 units share it).
 * - Uses ONLY static obstacles (buildings LOW_BAND + terrain + closed enemy walls), ignoring
 *   mobile-unit HIGH_DISTANCE_BANDS so friendly crowds never seal their own base exits.
 * - Uses Thandor's already-stamped lowBand[radiusClass + 1] ring as a free soft wall-clearance cost
 *   so armies stream down corridor centers and automatically use all parallel base exits.
 * - Traces downhill with subtle per-unit lane spreading and static-only LOS shortcuts, bypassing
 *   EntityPathing_RebuildOverlappingGroupRoutes (no 32 MiB grid copy, no blocking corridor walls).
 */

#include <thandor/world/pathing/flow_field.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/lines.h>
#include <thandor/world/pathing/grid.h>
#include <thandor/world/pathing/own_search.h>
#include <thandor/world/pathing/own_search_core.h>
#include <thandor/world/pathing/path_cost.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace {

constexpr uint16_t FF_COST_UNREACHED = 0xFFFFu;
constexpr uint16_t FF_COST_MAX = 60000u;
constexpr uint32_t FF_CACHE_SLOTS = 32;
constexpr uint32_t FF_MAX_AGE_TICKS = 600;        /* 30 s refresh; static changes invalidate via building hash */
constexpr uint32_t FF_CLUSTER_MIN_UNITS = 6;      /* activate shared flow field for >= 6 co-moving units */
constexpr int64_t FF_CLUSTER_RADIUS_Q12 = 12 * (int64_t)Q12_ONE;
constexpr int64_t FF_MIN_START_DIST_Q12 = 4 * (int64_t)Q12_ONE; /* hand off to normal arrival near goal */
constexpr uint32_t FF_ARRIVAL_HANDOFF_COST = 36u; /* ~3 fields from target perimeter */
constexpr int FF_TRACE_MAX_STEPS = 28;            /* ~7 fields downhill per hop */
constexpr uint32_t FF_DIAL_BUCKETS = 256;         /* > max step cost (250 for closed wall) */

struct FlowFieldEntry {
  bool valid = false;
  int quantTargetRow = 0;
  int quantTargetCol = 0;
  int factionIndex = 0;
  uint8_t radiusClass = 0;
  uint8_t traversalClass = 0;
  uint32_t staticGen = 0;
  uint32_t builtTick = 0;
  uint32_t lastUse = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t costLimit = FF_COST_MAX;
  bool hadClosedWalls = false;
  std::vector<uint16_t> cost;
};

struct ActiveMoverSample {
  int faction;
  Q12 posX;
  Q12 posY;
  Q12 goalX;
  Q12 goalY;
};

struct ClusterCountCache {
  uint32_t tick = UINT32_MAX;
  int faction = 0;
  int qRow = 0;
  int qCol = 0;
  uint32_t count = 0;
  uint32_t maxDistCells = 0;
};

struct UnitCostMemo {
  const void *model = nullptr;
  uint32_t cost = FF_COST_UNREACHED;
  uint32_t tick = 0;
};

FlowFieldEntry s_cache[FF_CACHE_SLOTS];
uint32_t s_staticGen = 1;
uint32_t s_useCounter = 0;
uint32_t s_lastBuildTick = UINT32_MAX;
std::vector<ActiveMoverSample> s_tickMovers;
uint32_t s_tickMoversTick = UINT32_MAX;
ClusterCountCache s_clusterCache[64];
uint32_t s_clusterCursor = 0;
UnitCostMemo s_unitCost[ARMY_RUNTIME_SLOT_COUNT];

/* Dial's bucket workspace reused across builds (zero heap churn). */
std::vector<uint32_t> s_buckets[FF_DIAL_BUCKETS];

void RefreshTickMovers(uint32_t now)
{
  if (s_tickMoversTick == now) {
    return;
  }
  s_tickMoversTick = now;
  s_tickMovers.clear();
  if (g_ArmyRuntimeSlots == nullptr) {
    return;
  }
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    const ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    if (army->modelNodeRuntime == nullptr) {
      continue;
    }
    const bool activeMove = Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
    const bool groupedAttack = Any(army->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED);
    if (!activeMove && !groupedAttack) {
      continue;
    }
    const ModelRuntimeSlot *model = army->modelRuntimeOrSavedOffset.modelRuntime;
    if (model == nullptr || model->definitionOrSavedId.runtimeDefinition == nullptr ||
        model->definitionOrSavedId.runtimeDefinition->accelerationPerTick == 0) {
      continue;
    }
    const ArmyMovementRuntime *mov = reinterpret_cast<const ArmyMovementRuntime *>(army);
    Q12 gx = mov->movementTargetWorldXQ12;
    Q12 gy = mov->movementTargetWorldYQ12;
    if (!activeMove && groupedAttack && army->assignedTargetArmyRuntime != 0) {
      const ArmyRuntimeSlot *tgt = Thandor_U32ToPointer<ArmyRuntimeSlot>(army->assignedTargetArmyRuntime);
      if (tgt != nullptr && tgt->modelNodeRuntime != nullptr) {
        gx = tgt->modelNodeRuntime->worldTransform.translation.x;
        gy = tgt->modelNodeRuntime->worldTransform.translation.y;
      }
    }
    s_tickMovers.push_back({(int)army->factionIndex, army->modelNodeRuntime->worldTransform.translation.x,
                            army->modelNodeRuntime->worldTransform.translation.y, gx, gy});
  }
}

bool FactionsCooperate(int a, int b)
{
  if (a == b) {
    return true;
  }
  if (a < 1 || a > 7 || b < 1 || b > 7) {
    return false;
  }
  return GameFactionRuntime_GetPackedStateNibble((FactionRuntimeIndex)b, (FactionRuntimeIndex)a) >= 4 &&
         GameFactionRuntime_GetPackedStateNibble((FactionRuntimeIndex)a, (FactionRuntimeIndex)b) >= 4;
}

uint32_t CountClusterMovers(int factionIndex, int qRow, int qCol, Q12 targetX, Q12 targetY, uint32_t *outMaxDistCells)
{
  const uint32_t now = AiImproved_GameTicks();
  for (const ClusterCountCache &c : s_clusterCache) {
    if (c.tick == now && c.faction == factionIndex && c.qRow == qRow && c.qCol == qCol) {
      *outMaxDistCells = c.maxDistCells;
      return c.count;
    }
  }
  RefreshTickMovers(now);
  uint32_t count = 0;
  int64_t maxSpanQ12 = 0;
  for (const ActiveMoverSample &m : s_tickMovers) {
    if (!FactionsCooperate(factionIndex, m.faction)) {
      continue;
    }
    const int64_t dx = std::llabs((int64_t)m.goalX - (int64_t)targetX);
    const int64_t dy = std::llabs((int64_t)m.goalY - (int64_t)targetY);
    if (dx + dy <= FF_CLUSTER_RADIUS_Q12 * 2) {
      count++;
      const int64_t sx = std::llabs((int64_t)m.posX - (int64_t)targetX);
      const int64_t sy = std::llabs((int64_t)m.posY - (int64_t)targetY);
      const int64_t span = (sx > sy) ? sx : sy;
      if (span > maxSpanQ12) {
        maxSpanQ12 = span;
      }
    }
  }
  /* 4 scratch cells per world field (Q12_ONE) */
  const uint32_t maxDistCells = static_cast<uint32_t>((maxSpanQ12 * 4) / (int64_t)Q12_ONE) + 16u;
  ClusterCountCache &slot = s_clusterCache[s_clusterCursor++ & 63u];
  slot.tick = now;
  slot.faction = factionIndex;
  slot.qRow = qRow;
  slot.qCol = qCol;
  slot.count = count;
  slot.maxDistCells = maxDistCells;
  *outMaxDistCells = maxDistCells;
  return count;
}

/* Builds a bounded static-only integration field from (targetRow, targetCol) using Dial's buckets. */
bool BuildFlowField(FlowFieldEntry &entry, int targetRow, int targetCol, int factionIndex,
                    uint8_t radiusClass, uint8_t traversalClass, uint32_t entityClassMask,
                    const uint8_t *closedWalls, uint32_t costLimit)
{
  const uint32_t W = g_GridScratchWidth;
  const uint32_t H = g_GridScratchHeight;
  if (g_GridScratchPrimary == nullptr || W < 8 || H < 8) {
    return false;
  }
  const uint32_t totalCells = W * H;
  entry.width = W;
  entry.height = H;
  entry.cost.assign(totalCells, FF_COST_UNREACHED);

  const uint32_t lowBandMask = GRID_SCRATCH_LOW_BAND0 << (radiusClass & 31u);
  const uint32_t nearWallMask = (radiusClass < 7u) ? (GRID_SCRATCH_LOW_BAND0 << ((radiusClass + 1u) & 31u)) : 0u;
  const uint32_t terrainMask = GRID_SCRATCH_TERRAIN_CLASS_BIT24 << (traversalClass & 31u);
  const uint32_t staticBlockMask = GRID_SCRATCH_BLOCKED | lowBandMask | terrainMask;

  for (uint32_t b = 0; b < FF_DIAL_BUCKETS; b++) {
    s_buckets[b].clear();
  }

  const GridScratchCell *const grid = g_GridScratchPrimary;
  uint32_t seeded = 0;
  auto isStaticBlocked = [&](uint32_t mask) -> bool {
    if ((int32_t)mask < 0) {
      return true;
    }
    return ((mask & entityClassMask) != 0) && ((mask & staticBlockMask) != 0);
  };

  auto trySeed = [&](int r, int c, uint16_t seedCost) {
    if (r < 1 || c < 1 || r >= (int)H - 1 || c >= (int)W - 1) {
      return;
    }
    const uint32_t idx = (uint32_t)r * W + (uint32_t)c;
    if (isStaticBlocked(static_cast<uint32_t>(grid[idx].stateMask))) {
      return;
    }
    if (seedCost < entry.cost[idx]) {
      entry.cost[idx] = seedCost;
      s_buckets[seedCost & (FF_DIAL_BUCKETS - 1u)].push_back(idx);
      seeded++;
    }
  };

  /* Seed target cell if passable; otherwise seed the entire nearest open ring around it (e.g. when attacking a
     building, this lets 40+ units flow around all sides of the target building instead of jamming onto one corner!). */
  trySeed(targetRow, targetCol, 0);
  if (seeded == 0) {
    for (int rad = 1; rad <= 18 && seeded == 0; rad++) {
      for (int dr = -rad; dr <= rad; dr++) {
        for (int dc = -rad; dc <= rad; dc++) {
          if (std::abs(dr) != rad && std::abs(dc) != rad) {
            continue;
          }
          trySeed(targetRow + dr, targetCol + dc, 0);
        }
      }
    }
  }
  if (seeded == 0) {
    entry.valid = false;
    return false;
  }

  const uint32_t cappedCostMax = std::min<uint32_t>(costLimit, FF_COST_MAX);
  const int32_t offsets[6] = {-(int32_t)W, -(int32_t)W + 1, 1, -1, (int32_t)W - 1, (int32_t)W};
  uint32_t currentCost = 0;
  uint32_t remaining = seeded;

  while (remaining > 0 && currentCost <= cappedCostMax) {
    std::vector<uint32_t> &bucket = s_buckets[currentCost & (FF_DIAL_BUCKETS - 1u)];
    if (bucket.empty()) {
      currentCost++;
      continue;
    }
    /* Pop all entries at currentCost; new pushes go into higher buckets (step >= 3). */
    while (!bucket.empty()) {
      const uint32_t idx = bucket.back();
      bucket.pop_back();
      remaining--;
      if (entry.cost[idx] != currentCost) {
        continue; /* stale duplicate entry */
      }
      for (int dir = 0; dir < 6; dir++) {
        const uint32_t nIdx = (uint32_t)((int32_t)idx + offsets[dir]);
        if (nIdx >= totalCells) {
          continue;
        }
        const uint32_t mask = static_cast<uint32_t>(grid[nIdx].stateMask);
        if (isStaticBlocked(mask)) {
          continue;
        }
        const bool explored = (mask & entityClassMask) != 0;
        uint32_t step = explored ? OwnSearchCore::STEP_COST_OWN : OwnSearchCore::STEP_COST;
        const uint8_t wallState = (closedWalls != nullptr) ? closedWalls[nIdx] : 0u;
        if (wallState == OwnSearchCore::WALL_CELL_CLOSED) {
          step = OwnSearchCore::STEP_COST_CLOSED_WALL;
        }
        else if (explored && wallState != OwnSearchCore::WALL_CELL_OPEN &&
                 nearWallMask != 0 && (mask & nearWallMask) != 0) {
          /* Free wall-clearance penalty using Thandor's already-stamped next-larger static band:
             centers units in base roads & corridors and spreads crowds across parallel exits,
             without penalizing friendly open gates. */
          step += 2u;
        }
        const uint32_t nextCost = currentCost + step;
        if (nextCost <= cappedCostMax && nextCost < entry.cost[nIdx]) {
          entry.cost[nIdx] = static_cast<uint16_t>(nextCost);
          s_buckets[nextCost & (FF_DIAL_BUCKETS - 1u)].push_back(nIdx);
          remaining++;
        }
      }
    }
    currentCost++;
  }

  entry.valid = true;
  entry.quantTargetRow = targetRow & ~3;
  entry.quantTargetCol = targetCol & ~3;
  entry.factionIndex = factionIndex;
  entry.radiusClass = radiusClass;
  entry.traversalClass = traversalClass;
  entry.staticGen = s_staticGen;
  entry.builtTick = AiImproved_GameTicks();
  entry.costLimit = cappedCostMax;
  entry.hadClosedWalls = (closedWalls != nullptr);
  entry.lastUse = ++s_useCounter;
  return true;
}

FlowFieldEntry *AcquireFlowField(int targetRow, int targetCol, int factionIndex,
                                 uint8_t radiusClass, uint8_t traversalClass,
                                 uint32_t entityClassMask, const uint8_t *closedWalls,
                                 uint32_t neededCostLimit)
{
  const int qRow = targetRow & ~3;
  const int qCol = targetCol & ~3;
  const uint32_t now = AiImproved_GameTicks();
  const bool hasWalls = (closedWalls != nullptr);

  FlowFieldEntry *lru = &s_cache[0];
  FlowFieldEntry *staleMatch = nullptr;
  for (FlowFieldEntry &e : s_cache) {
    if (e.valid &&
        e.quantTargetRow == qRow && e.quantTargetCol == qCol &&
        e.factionIndex == factionIndex &&
        e.radiusClass == radiusClass && e.traversalClass == traversalClass &&
        e.width == g_GridScratchWidth && e.height == g_GridScratchHeight &&
        e.hadClosedWalls == hasWalls) {
      if (e.staticGen == s_staticGen && (uint32_t)(now - e.builtTick) <= FF_MAX_AGE_TICKS &&
          e.costLimit >= neededCostLimit) {
        e.lastUse = ++s_useCounter;
        return &e;
      }
      staleMatch = &e;
    }
    if (!e.valid || e.lastUse < lru->lastUse) {
      lru = &e;
    }
  }
  /* Hitch guard: build at most 1 flow field per simulation tick. If another field already built this tick,
     keep serving a slightly stale matching field for 1-2 ticks or let A* handle this single unit. */
  if (s_lastBuildTick == now) {
    if (staleMatch != nullptr) {
      staleMatch->lastUse = ++s_useCounter;
      return staleMatch;
    }
    return nullptr;
  }
  FlowFieldEntry *targetSlot = (staleMatch != nullptr) ? staleMatch : lru;
  s_lastBuildTick = now;
  if (!BuildFlowField(*targetSlot, targetRow, targetCol, factionIndex, radiusClass, traversalClass,
                      entityClassMask, closedWalls, neededCostLimit)) {
    return nullptr;
  }
  return targetSlot;
}

} // namespace

void FlowField_OnSessionStart()
{
  s_staticGen++;
  s_useCounter = 0;
  s_lastBuildTick = UINT32_MAX;
  s_tickMoversTick = UINT32_MAX;
  s_tickMovers.clear();
  for (FlowFieldEntry &e : s_cache) {
    e.valid = false;
    e.cost.clear();
    e.cost.shrink_to_fit();
  }
  for (ClusterCountCache &c : s_clusterCache) {
    c = ClusterCountCache();
  }
  for (UnitCostMemo &u : s_unitCost) {
    u = UnitCostMemo();
  }
}

void FlowField_StaticObstaclesChanged()
{
  s_staticGen++;
}

bool FlowField_TryPlanMove(GameEntityRuntime *routeEntityRuntime,
                           int startRow,
                           int startColumn,
                           int targetRow,
                           int targetColumn,
                           UQ12 targetWorldXQ12,
                           UQ12 targetWorldYQ12,
                           const WorldRuntimeContext *worldRuntime,
                           WorldPositionXY *outPrimary,
                           WorldPositionXY *outFallback)
{
  if (!AiImproved_FlowFieldActive() || g_GridScratchPrimary == nullptr || routeEntityRuntime == nullptr ||
      worldRuntime == nullptr) {
    return false;
  }
  ModelDefinition *def = (routeEntityRuntime->common).ownership.modelDefinition();
  ArmyRuntimeSlot *army = (routeEntityRuntime->common).ownership.linkedArmyRuntime();
  ModelRuntimeNode *node = (routeEntityRuntime->common).ownership.modelNode;
  if (def == nullptr || army == nullptr || node == nullptr || def->accelerationPerTick == 0 ||
      (int)def->footprintRadiusClass < 0 || (int)def->terrainTraversalClass < 0) {
    return false;
  }
  /* Only activate for multi-field trips; let close-range arrival handle the final ~4 fields. */
  const int64_t distX = std::llabs((int64_t)targetWorldXQ12 - (int64_t)node->worldTransform.translation.x);
  const int64_t distY = std::llabs((int64_t)targetWorldYQ12 - (int64_t)node->worldTransform.translation.y);
  if (distX + distY < FF_MIN_START_DIST_Q12) {
    return false;
  }

  const int faction = (int)army->factionIndex;
  const int qRow = targetRow & ~3;
  const int qCol = targetColumn & ~3;
  uint32_t maxClusterDistCells = 0;
  const uint32_t clusterCount =
      CountClusterMovers(faction, qRow, qCol, (Q12)targetWorldXQ12, (Q12)targetWorldYQ12, &maxClusterDistCells);
  if (clusterCount < FF_CLUSTER_MIN_UNITS) {
    return false;
  }

  const uint8_t radiusClass = static_cast<uint8_t>(def->footprintRadiusClass);
  const uint8_t traversalClass = static_cast<uint8_t>(def->terrainTraversalClass);
  const uint32_t entityClassMask = 1u << ((uint8_t)faction & 31u);

  OwnSearch_PrepareClosedWalls(worldRuntime, faction, (Q12)def->footprintRadius);
  const uint8_t *closedWalls = OwnSearch_ClosedWalls();

  const uint32_t unitDistCells = static_cast<uint32_t>(
      OwnSearchCore::HexDistance(startRow - targetRow, startColumn - targetColumn));
  const uint32_t neededCells = std::max(maxClusterDistCells, unitDistCells + 16u);
  const uint32_t neededCostLimit = std::min<uint32_t>(FF_COST_MAX, neededCells * 6u + 300u);

  FlowFieldEntry *field = AcquireFlowField(targetRow, targetColumn, faction, radiusClass, traversalClass,
                                           entityClassMask, closedWalls, neededCostLimit);
  if (field == nullptr) {
    return false;
  }

  const uint32_t W = field->width;
  const uint32_t H = field->height;
  const uint32_t startIdx = (uint32_t)startRow * W + (uint32_t)startColumn;
  if (startIdx >= W * H) {
    return false;
  }

  uint16_t curCost = field->cost[startIdx];
  int curRow = startRow;
  int curCol = startColumn;
  const int32_t offsets[6] = {-(int32_t)W, -(int32_t)W + 1, 1, -1, (int32_t)W - 1, (int32_t)W};
  const int dRow[6] = {-1, -1, 0, 0, 1, 1};
  const int dCol[6] = {0, 1, 1, -1, -1, 0};

  /* If start cell itself has UNREACHED (edge of a static building), check immediate 6 neighbors. */
  if (curCost == FF_COST_UNREACHED) {
    for (int d = 0; d < 6; d++) {
      const int nr = startRow + dRow[d];
      const int nc = startColumn + dCol[d];
      if (nr >= 1 && nc >= 1 && nr < (int)H - 1 && nc < (int)W - 1) {
        const uint16_t ncst = field->cost[(uint32_t)nr * W + (uint32_t)nc];
        if (ncst < curCost) {
          curCost = ncst;
          curRow = nr;
          curCol = nc;
        }
      }
    }
  }
  if (curCost == FF_COST_UNREACHED || curCost <= FF_ARRIVAL_HANDOFF_COST) {
    return false;
  }

  /* Record integration cost for zipper-merge priority queries. */
  const ptrdiff_t slotIndex = army - g_ArmyRuntimeSlots;
  if (slotIndex >= 0 && slotIndex < ARMY_RUNTIME_SLOT_COUNT) {
    s_unitCost[slotIndex].model = army->modelRuntimeOrSavedOffset.modelRuntime;
    s_unitCost[slotIndex].cost = curCost;
    s_unitCost[slotIndex].tick = AiImproved_GameTicks();
  }

  /* Trace downhill along the integration field with subtle per-unit lane tie-breaking. */
  const int laneBias = (slotIndex >= 0) ? ((int)(slotIndex % 6)) : 0;
  int traceRow[FF_TRACE_MAX_STEPS + 1];
  int traceCol[FF_TRACE_MAX_STEPS + 1];
  int traceLen = 0;
  traceRow[traceLen] = curRow;
  traceCol[traceLen] = curCol;
  traceLen++;

  uint16_t walkCost = curCost;
  for (int step = 0; step < FF_TRACE_MAX_STEPS; step++) {
    const uint32_t idx = (uint32_t)curRow * W + (uint32_t)curCol;
    uint16_t bestCost = walkCost;
    int bestDir = -1;
    for (int k = 0; k < 6; k++) {
      const int d = (k + laneBias) % 6;
      const uint32_t nIdx = (uint32_t)((int32_t)idx + offsets[d]);
      if (nIdx >= W * H) {
        continue;
      }
      const uint16_t nc = field->cost[nIdx];
      if (nc < bestCost) {
        bestCost = nc;
        bestDir = d;
      }
    }
    if (bestDir < 0) {
      break;
    }
    curRow += dRow[bestDir];
    curCol += dCol[bestDir];
    walkCost = bestCost;
    traceRow[traceLen] = curRow;
    traceCol[traceLen] = curCol;
    traceLen++;
    if (walkCost <= 6u) {
      break;
    }
  }
  if (traceLen <= 1) {
    return false;
  }

  /* Pick the farthest downhill cell with a clear static-only line of sight (callerBlockingMask = 0 ignores
     mobile HIGH_DISTANCE_BANDS so units glide smoothly out of packed bases without 1-cell stop-and-go).
     When closed enemy walls are active on the map, stop shortcuts before any closed-wall segment. */
  int maxShortcut = traceLen - 1;
  if (closedWalls != nullptr) {
    for (int k = 1; k < traceLen; k++) {
      if (closedWalls[(uint32_t)traceRow[k] * W + (uint32_t)traceCol[k]] == OwnSearchCore::WALL_CELL_CLOSED) {
        maxShortcut = k;
        break;
      }
    }
  }
  int chosen = 1;
  GridScratchCell *startCellPtr = g_GridScratchPrimary + (int32_t)(startRow * W) + startColumn;
  for (int k = maxShortcut; k >= 2; k--) {
    GridScratchCell *candCellPtr = g_GridScratchPrimary + (int32_t)(traceRow[k] * W) + traceCol[k];
    if (!GridPathLine_TestHexSegmentBlocked(0, startRow, startColumn, startCellPtr, candCellPtr)) {
      chosen = k;
      break;
    }
  }

  {
    const int rowCenterQ12 = traceRow[chosen] * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12;
    const int64_t wideProductX =
        (int64_t)(rowCenterQ12 + (traceCol[chosen] * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12) * 2) *
        FIELD_GRID_WORLD_COLUMN_STEP_X;
    const int64_t wideProductY = (int64_t)rowCenterQ12 * FIELD_GRID_WORLD_ROW_STEP_Y;
    outPrimary->worldXQ12 = (int)((uint64_t)wideProductX >> 32) << 19 | (uint32_t)wideProductX >> 13;
    outPrimary->worldYQ12 = (int)((uint64_t)wideProductY >> 32) << 20 | (uint32_t)wideProductY >> 12;
  }
  outFallback->worldXQ12 = targetWorldXQ12;
  outFallback->worldYQ12 = targetWorldYQ12;
  return true;
}

bool FlowField_QueryRemainingCost(const ArmyRuntimeSlot *army, uint32_t *outCost)
{
  if (army == nullptr || g_ArmyRuntimeSlots == nullptr || outCost == nullptr) {
    return false;
  }
  const ptrdiff_t slot = army - g_ArmyRuntimeSlots;
  if (slot < 0 || slot >= ARMY_RUNTIME_SLOT_COUNT) {
    return false;
  }
  const UnitCostMemo &memo = s_unitCost[slot];
  if (memo.model != army->modelRuntimeOrSavedOffset.modelRuntime || memo.cost == FF_COST_UNREACHED) {
    return false;
  }
  if ((uint32_t)(AiImproved_GameTicks() - memo.tick) > 200u) {
    return false;
  }
  *outCost = memo.cost;
  return true;
}
