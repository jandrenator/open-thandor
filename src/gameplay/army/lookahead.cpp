/*
 * Open Thandor
 * File: src/gameplay/army/lookahead.cpp
 * Look-ahead of the own edition (v17w, not part of the original game); see include/thandor/gameplay/army/lookahead.h.
 */

#include <thandor/gameplay/army/lookahead.h>
#include <math.h>
#include <stdlib.h>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/lines.h>
#include <thandor/gameplay/army/move_orders.h>
#include <thandor/world/pathing/path_cost.h>
#include <thandor/world/pathing/reachability.h>
#include <thandor/world/pathing/grid.h>

namespace {

uint32_t s_ticks = 0;
uint32_t s_reportTick = 0;

struct Chain {
  const void *model = nullptr;      /* the unit the chain belongs to (a reused slot starts afresh) */
  int count = 0;                    /* points in the chain; 0: none */
  int next = 0;                     /* the point taken next */
  Q12 pointX[LOOKAHEAD_MAX_POINTS] = {};
  Q12 pointY[LOOKAHEAD_MAX_POINTS] = {};
  Q12 currentX = 0;                 /* the route point the unit drives to now (the plan's, then the last one taken) */
  Q12 currentY = 0;
  Q12 fallbackX = 0;                /* the plan's target (the route end): another one ends the chain */
  Q12 fallbackY = 0;
  uint32_t plannedTick = 0;
  uint32_t testedTick = 0;
  bool tested = false;
};

std::vector<Chain> s_chains;

struct Stats {
  uint32_t plans = 0;               /* plans that gave a chain */
  uint32_t points = 0;              /* points in those chains */
  uint32_t taken = 0;               /* points taken without a plan */
  uint32_t takenEarly = 0;          /* ... of them before the unit reached the point before */
  uint32_t lineBlocked = 0;         /* the way to the next point was not free */
  uint32_t changed = 0;             /* the move or the route point changed */
  uint32_t collided = 0;            /* stopped far from the point (a collision) */
  uint32_t aged = 0;                /* older than LOOKAHEAD_MAX_AGE_TICKS */
};

Stats s_stats;

int SlotOf(const ArmyRuntimeSlot *army)
{
  if (army == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  const ptrdiff_t index = army - g_ArmyRuntimeSlots;
  return (index >= 0 && index < ARMY_RUNTIME_SLOT_COUNT) ? (int)index : -1;
}

Chain *ChainOf(const ArmyRuntimeSlot *army,bool create)
{
  const int slot = SlotOf(army);
  if (slot < 0) {
    return nullptr;
  }
  if (s_chains.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    if (!create) {
      return nullptr;
    }
    s_chains.assign(ARMY_RUNTIME_SLOT_COUNT,Chain());
  }
  Chain *chain = &s_chains[(size_t)slot];
  const void *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (chain->model != model) {
    if (!create) {
      return nullptr;
    }
    *chain = Chain();
    chain->model = model;
  }
  return chain;
}

int64_t DistanceSquared(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  const int64_t dx = (int64_t)ax - bx;
  const int64_t dy = (int64_t)ay - by;
  return dx * dx + dy * dy;
}

int64_t Square(int value)
{
  return (int64_t)value * value;
}

/* Scratch cell of a world point, clamped to 1..size-2 (as EntityPathing_ResolveDestinationAndRebuildRoutes). */
void WorldToCell(Q12 worldX,Q12 worldY,int *outRow,int *outColumn)
{
  int64_t wideProductX = (int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20;
  int64_t wideProductY = (int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20;
  uint32_t scaledRowTerm = (int)((uint64_t)wideProductY >> 32) << 11 | (uint32_t)wideProductY >> 21;
  int column = (int)((((int)((uint64_t)wideProductX >> 32) << 12 | (uint32_t)wideProductX >> 20) - scaledRowTerm) +
                     GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  int row = (int)(scaledRowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  if (column < 1) column = 1;
  if (row < 1) row = 1;
  uint32_t columnLimit = column + 2U;
  if ((int)g_GridScratchWidth < (int)(column + 2U)) columnLimit = g_GridScratchWidth;
  uint32_t rowLimit = row + 2U;
  if ((int)g_GridScratchHeight < (int)(row + 2U)) rowLimit = g_GridScratchHeight;
  *outColumn = (int)columnLimit - 2;
  *outRow = (int)rowLimit - 2;
}

/* World position of the centre of scratch cell (row, column) (as GridScratch_CellCenterWorldPosition). */
void CellCenter(int row,int column,Q12 *outWorldX,Q12 *outWorldY)
{
  int rowCenterQ12 = row * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12;
  int64_t wideProductX = (int64_t)(rowCenterQ12 + (column * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12) * 2) *
                         FIELD_GRID_WORLD_COLUMN_STEP_X;
  int64_t wideProductY = (int64_t)rowCenterQ12 * FIELD_GRID_WORLD_ROW_STEP_Y;
  *outWorldX = (int)((uint64_t)wideProductX >> 32) << 19 | (uint32_t)wideProductX >> 13;
  *outWorldY = (int)((uint64_t)wideProductY >> 32) << 20 | (uint32_t)wideProductY >> 12;
}

/* The pathing masks of the planner for this unit (EntityPathing_ResolveDestinationAndRebuildRoutes). */
void SetMasks(const ArmyRuntimeSlot *army,const ModelDefinition *definition)
{
  g_GridPathEntityClassMask = 1u << ((uint8_t)army->factionIndex & 31);
  const uint8_t gridClassShift = (uint8_t)definition->footprintRadiusClass;
  g_GridPathHighCostMask = GRID_SCRATCH_HIGH_BAND0 << (gridClassShift & 31);
  g_GridPathBlockingMask = GRID_SCRATCH_LOW_BAND0 << (gridClassShift & 31) |
                           GRID_SCRATCH_TERRAIN_CLASS_BIT24 << ((uint8_t)definition->terrainTraversalClass & 31);
}

/* The line mask of the backtrack: other units' discs block the line, unless the unit is locked. */
uint32_t LineMask(const ArmyRuntimeSlot *army)
{
  return Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED) ? 0u : g_GridPathHighCostMask;
}

/* Is the straight line from the unit to (x, y) free now? The planner's test, with the unit's own disc lifted and
   the masks put back afterwards. */
bool LineFree(ArmyRuntimeSlot *army,Q12 x,Q12 y)
{
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (model == nullptr || g_GridScratchPrimary == nullptr || army->modelNodeRuntime == nullptr) {
    return false;
  }
  ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
  if (definition == nullptr || (uint32_t)definition->runtimeClassId >= 24 ||
      g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[definition->runtimeClassId] == nullptr ||
      g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[definition->runtimeClassId] == nullptr) {
    return false;
  }
  GameEntityRuntime *entity = ModelView_Cast<GameEntityRuntime>(model);
  const uint32_t savedEntityMask = g_GridPathEntityClassMask;
  const uint32_t savedBlockingMask = g_GridPathBlockingMask;
  const uint32_t savedHighCostMask = g_GridPathHighCostMask;
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[definition->runtimeClassId](entity);
  SetMasks(army,definition);
  int startRow;
  int startColumn;
  int endRow;
  int endColumn;
  WorldToCell((army->modelNodeRuntime->worldTransform).translation.x,(army->modelNodeRuntime->worldTransform).translation.y,
              &startRow,&startColumn);
  WorldToCell(x,y,&endRow,&endColumn);
  GridScratchCell *startCell = g_GridScratchPrimary + (int32_t)(startRow * g_GridScratchWidth) + startColumn;
  GridScratchCell *endCell = g_GridScratchPrimary + (int32_t)(endRow * g_GridScratchWidth) + endColumn;
  bool free = true;
  if ((int)startCell->stateMask < 0 || (startCell->stateMask & g_GridPathBlockingMask) != 0) {
    free = false; /* standing on a blocked cell: the planner relocates first, leave it to the plan */
  }
  else if (startCell != endCell) {
    free = !GridPathLine_TestHexSegmentBlocked(LineMask(army),startRow,startColumn,startCell,endCell);
  }
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[definition->runtimeClassId](entity);
  g_GridPathEntityClassMask = savedEntityMask;
  g_GridPathBlockingMask = savedBlockingMask;
  g_GridPathHighCostMask = savedHighCostMask;
  return free;
}

void Report()
{
  if (s_ticks - s_reportTick < 5u * 60u * 20u) {
    return;
  }
  s_reportTick = s_ticks;
  if (!AiImproved_LookaheadActive()) {
    return;
  }
  AiImproved_Log("Vorausschau: %u Planungen mit %u weiteren Wegpunkten; %u Punkte ohne Planung genommen (%u davon vor "
                 "dem Punkt davor); verworfen: %u Strecke zu, %u Fahrt geaendert, %u Zusammenstoss, %u zu alt",
                 s_stats.plans,s_stats.points,s_stats.taken,s_stats.takenEarly,s_stats.lineBlocked,s_stats.changed,
                 s_stats.collided,s_stats.aged);
  s_stats = Stats();
}

} // namespace

void Lookahead_OnSessionStart()
{
  s_ticks = 0;
  s_reportTick = 0;
  s_chains.clear();
  s_stats = Stats();
}

void Lookahead_OnSimulationStep(uint32_t stepTicks)
{
  s_ticks += stepTicks;
  Report();
}

void Lookahead_Forget(GameEntityRuntime *routeEntityRuntime)
{
  if (s_chains.empty() || routeEntityRuntime == nullptr) {
    return;
  }
  Chain *chain = ChainOf((routeEntityRuntime->common).ownership.linkedArmyRuntime(),false);
  if (chain != nullptr) {
    chain->count = 0;
  }
}

void Lookahead_RecordPlan(GameEntityRuntime *routeEntityRuntime,int firstRow,int firstColumn,Q12 primaryWorldXQ12,
                          Q12 primaryWorldYQ12,Q12 fallbackWorldXQ12,Q12 fallbackWorldYQ12)
{
  if (!AiImproved_LookaheadActive() || routeEntityRuntime == nullptr || g_GridScratchPrimary == nullptr) {
    return;
  }
  ArmyRuntimeSlot *army = (routeEntityRuntime->common).ownership.linkedArmyRuntime();
  ModelDefinition *definition = (routeEntityRuntime->common).ownership.modelDefinition();
  if (army == nullptr || definition == nullptr || army->modelNodeRuntime == nullptr) {
    return;
  }
  /* the group planning moved the route point (a snap to a cell centre): the chain would not start where the unit
     drives */
  Q12 firstX;
  Q12 firstY;
  CellCenter(firstRow,firstColumn,&firstX,&firstY);
  if (firstX != primaryWorldXQ12 || firstY != primaryWorldYQ12) {
    return;
  }
  if (DistanceSquared(firstX,firstY,fallbackWorldXQ12,fallbackWorldYQ12) < Square(LOOKAHEAD_TARGET_GAP_Q12)) {
    return;
  }
  Chain *chain = ChainOf(army,true);
  if (chain == nullptr) {
    return;
  }
  chain->count = 0;
  const uint32_t savedEntityMask = g_GridPathEntityClassMask;
  const uint32_t savedBlockingMask = g_GridPathBlockingMask;
  const uint32_t savedHighCostMask = g_GridPathHighCostMask;
  SetMasks(army,definition);
  const uint32_t lineMask = LineMask(army);
  int row = firstRow;
  int column = firstColumn;
  Q12 previousX = firstX;
  Q12 previousY = firstY;
  int count = 0;
  while (count < LOOKAHEAD_MAX_POINTS) {
    GridScratchCell *cell = g_GridScratchPrimary + (int32_t)(row * g_GridScratchWidth) + column;
    if (cell->pathCost == 0 || cell->pathCost > (uint32_t)GRID_PATH_COST_MAX_REACHED) {
      break; /* the target itself, or a cell the cost field does not cover */
    }
    FieldGridCellCoordinate nextRow;
    FieldGridCellCoordinate nextColumn;
    FieldGridRegionMask routeStateMask;
    if (GridPathCost_BacktrackBestHexRoute(lineMask,row,column,cell,&nextRow,&nextColumn,&routeStateMask)) {
      break; /* from here the target is in sight: the last leg is planned anew */
    }
    Q12 x;
    Q12 y;
    CellCenter((int)nextRow,(int)nextColumn,&x,&y);
    if (DistanceSquared(x,y,previousX,previousY) < Square(LOOKAHEAD_MIN_LEG_Q12) ||
        DistanceSquared(x,y,fallbackWorldXQ12,fallbackWorldYQ12) < Square(LOOKAHEAD_TARGET_GAP_Q12)) {
      break;
    }
    chain->pointX[count] = x;
    chain->pointY[count] = y;
    count++;
    previousX = x;
    previousY = y;
    row = (int)nextRow;
    column = (int)nextColumn;
  }
  g_GridPathEntityClassMask = savedEntityMask;
  g_GridPathBlockingMask = savedBlockingMask;
  g_GridPathHighCostMask = savedHighCostMask;
  if (count == 0) {
    return;
  }
  chain->count = count;
  chain->next = 0;
  chain->currentX = primaryWorldXQ12;
  chain->currentY = primaryWorldYQ12;
  chain->fallbackX = fallbackWorldXQ12;
  chain->fallbackY = fallbackWorldYQ12;
  chain->plannedTick = s_ticks;
  chain->tested = false;
  s_stats.plans++;
  s_stats.points += (uint32_t)count;
}

bool Lookahead_Update(ArmyMovementRuntime *movementRuntime)
{
  if (s_chains.empty() || movementRuntime == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *army = reinterpret_cast<ArmyRuntimeSlot *>(movementRuntime);
  Chain *chain = ChainOf(army,false);
  if (chain == nullptr || chain->count == 0) {
    return false;
  }
  const ArmyMovementStateFlags flags = movementRuntime->movementStateFlags;
  if (!AiImproved_LookaheadActive() || !Any(flags & ARMY_MOVEMENT_ACTIVE) || Any(flags & ARMY_MOVEMENT_LOCKED) ||
      movementRuntime->modelNodeRuntime == nullptr) {
    chain->count = 0;
    return false;
  }
  /* the move changed (every new plan starts with Lookahead_Forget, so this is a plan's own route end), or another
     unit's plan moved the route point (its group planning): the chain is stale */
  if ((movementRuntime->fallbackPosition).worldXQ12 != chain->fallbackX ||
      (movementRuntime->fallbackPosition).worldYQ12 != chain->fallbackY ||
      movementRuntime->movementWorldXQ12 != chain->currentX || movementRuntime->movementWorldYQ12 != chain->currentY) {
    chain->count = 0;
    s_stats.changed++;
    return false;
  }
  if (s_ticks - chain->plannedTick > LOOKAHEAD_MAX_AGE_TICKS) {
    chain->count = 0;
    s_stats.aged++;
    return false;
  }
  if (Lines_ReverseThisTick((army->modelRuntimeOrSavedOffset).modelRuntime) ||
      Lines_HoldThisTick((army->modelRuntimeOrSavedOffset).modelRuntime)) {
    return false; /* backing off or waiting before a narrow section: not now */
  }
  const Q12 x = (movementRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 y = (movementRuntime->modelNodeRuntime->worldTransform).translation.y;
  const Q12 nextX = chain->pointX[chain->next];
  const Q12 nextY = chain->pointY[chain->next];
  const int64_t toCurrent = DistanceSquared(x,y,chain->currentX,chain->currentY);
  const bool reached = Any(flags & ARMY_MOVEMENT_ROUTE_POINT_REACHED);
  if (reached && toCurrent > Square(LOOKAHEAD_REACHED_Q12)) {
    /* stopped far from the point: a collision - the original plans anew */
    chain->count = 0;
    s_stats.collided++;
    return false;
  }
  bool advance = reached || toCurrent < Square(LOOKAHEAD_SWITCH_Q12);
  if (!advance) {
    /* already past the point (it cut the corner, or was pushed on) */
    const double ahead = sqrt((double)DistanceSquared(x,y,nextX,nextY));
    const double legLength = sqrt((double)DistanceSquared(chain->currentX,chain->currentY,nextX,nextY));
    advance = ahead < legLength - (double)LOOKAHEAD_PAST_Q12;
  }
  if (!advance) {
    return false;
  }
  if (!reached && chain->tested && s_ticks - chain->testedTick < LOOKAHEAD_RETEST_TICKS) {
    return false;
  }
  chain->tested = true;
  chain->testedTick = s_ticks;
  if (!LineFree(army,nextX,nextY)) {
    s_stats.lineBlocked++;
    if (reached) {
      chain->count = 0; /* at the point and the way on is not free: the original plans anew */
    }
    return false;
  }
  /* on to the next point: no "route point reached", no plan; the route end (the plan's target) stays */
  movementRuntime->movementWorldXQ12 = nextX;
  movementRuntime->movementWorldYQ12 = nextY;
  movementRuntime->movementStateFlags = movementRuntime->movementStateFlags & ~ARMY_MOVEMENT_ROUTE_POINT_REACHED;
  movementRuntime->retryCountdown = ARMY_MOVEMENT_RETRY_TICKS;
  movementRuntime->lastCheckedWorldXQ12 = x;
  movementRuntime->lastCheckedWorldYQ12 = y;
  chain->currentX = nextX;
  chain->currentY = nextY;
  chain->next++;
  chain->tested = false;
  if (chain->next >= chain->count) {
    chain->count = 0; /* the last point: at it the original plans the rest */
  }
  s_stats.taken++;
  if (!reached) {
    s_stats.takenEarly++;
  }
  return true;
}
