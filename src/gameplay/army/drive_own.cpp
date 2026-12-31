/*
 * Open Thandor
 * File: src/gameplay/army/drive_own.cpp
 * The own core of driving of the own edition (v17u, not part of the original game); see
 * include/thandor/gameplay/army/drive_own.h.
 */

#include <thandor/gameplay/army/drive_own.h>
#include <thandor/world/runtime/spatial_grid.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/lines.h>
#include <thandor/gameplay/army/move_orders.h>

namespace {

uint32_t s_ticks = 0;
uint32_t s_stepTicks = 1;
uint32_t s_reportTick = 0;

struct OwnUnit {
  const void *model = nullptr;          /* the unit this entry belongs to (a reused slot starts afresh) */
  const ArmyRuntimeSlot *blocker = nullptr;
  uint32_t blockedSince = 0;
  uint32_t lastBlocked = 0;
  uint32_t lastSideStep = 0;
  bool sideStepped = false;
  /* ankommen: plans near the final target without getting nearer */
  Q12 arriveTargetX = 0;
  Q12 arriveTargetY = 0;
  int arriveTries = 0;
  int64_t arriveBestDistance = 0;
};

std::vector<OwnUnit> s_units;

struct OwnStats {
  uint32_t curveTicks = 0;      /* ticks a unit drove on while turning by more than the original allowed */
  uint32_t holds = 0;           /* ticks waited without a plan */
  uint32_t waitsStarted = 0;
  uint32_t waitsUsedUp = 0;
  uint32_t sideSteps = 0;
  uint32_t columnWaits = 0;     /* kolonne: waits behind a vehicle of the same march order */
  uint32_t arrivedOccupied = 0;
  uint32_t arrivedTries = 0;
  uint32_t gliderKept = 0;
  uint32_t gliderRestart = 0;
};

OwnStats s_stats;

bool JustNow(uint32_t tick)
{
  return s_ticks - tick <= 2u * s_stepTicks + 1u;
}

int SlotOf(const ArmyRuntimeSlot *army)
{
  if (army == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  const ptrdiff_t index = army - g_ArmyRuntimeSlots;
  return (index >= 0 && index < ARMY_RUNTIME_SLOT_COUNT) ? (int)index : -1;
}

OwnUnit *UnitOf(const ArmyRuntimeSlot *army)
{
  const int slot = SlotOf(army);
  if (slot < 0) {
    return nullptr;
  }
  if (s_units.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_units.assign(ARMY_RUNTIME_SLOT_COUNT,OwnUnit());
  }
  OwnUnit *unit = &s_units[(size_t)slot];
  const void *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (unit->model != model) {
    *unit = OwnUnit();
    unit->model = model;
  }
  return unit;
}

ModelDefinition *DefinitionOf(const ArmyRuntimeSlot *army)
{
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  return (model != nullptr) ? model->definitionOrSavedId.runtimeDefinition : nullptr;
}

uint32_t HeadingError(uint32_t a,uint32_t b)
{
  uint32_t difference = (a - b) & FIXED_ANGLE16_MASK;
  if (difference > FIXED_ANGLE16_FULL_TURN / 2) {
    difference = FIXED_ANGLE16_FULL_TURN - difference;
  }
  return difference;
}

int64_t DistanceSquared(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  const int64_t dx = (int64_t)ax - bx;
  const int64_t dy = (int64_t)ay - by;
  return dx * dx + dy * dy;
}

bool SameOrAllied(int a,int b)
{
  if (a == b) {
    return a >= 1 && a <= 7;
  }
  if (a < 1 || a > 7 || b < 1 || b > 7) {
    return false;
  }
  const uint32_t state = g_GameFactionRuntimeImage.records[a].packedRelationStates >> ((uint32_t)b * 4 & 31u) & 0xfu;
  return state >= (uint32_t)FACTION_RELATION_STATE_FRIENDLY;
}

/* A mobile unit with a model, alive. */
bool IsMobile(const ArmyRuntimeSlot *army)
{
  if (army == nullptr || army->modelNodeRuntime == nullptr) {
    return false;
  }
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (model == nullptr || model->health == 0) {
    return false;
  }
  ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
  return definition != nullptr && definition->accelerationPerTick != 0;
}

Q12 PosX(const ArmyRuntimeSlot *army)
{
  return (army->modelNodeRuntime->worldTransform).translation.x;
}

Q12 PosY(const ArmyRuntimeSlot *army)
{
  return (army->modelNodeRuntime->worldTransform).translation.y;
}

ArmyMovementRuntime *MovementOf(const ArmyRuntimeSlot *army)
{
  /* the army slot as its movement view (as evade.cpp and lines.cpp use it) */
  return reinterpret_cast<ArmyMovementRuntime *>(const_cast<ArmyRuntimeSlot *>(army));
}

/* The heading of the way the unit drives now: to its route point, else its facing. */
uint32_t TravelHeading(const ArmyRuntimeSlot *army)
{
  const ArmyMovementRuntime *movement = MovementOf(army);
  const int dx = movement->movementWorldXQ12 - PosX(army);
  const int dy = movement->movementWorldYQ12 - PosY(army);
  if ((int64_t)dx * dx + (int64_t)dy * dy < (int64_t)0x400 * 0x400) {
    return (uint32_t)(army->modelNodeRuntime->modelPayload).worldRotationAngle2 & FIXED_ANGLE16_MASK;
  }
  return FixedMath_Vector2AngleAndLength(dy,dx).angle & FIXED_ANGLE16_MASK;
}

/* Of two units that meet head on, true when `self` goes on and `other` steps aside: the human's unit before the
   computer's, else the lower slot. */
bool HasPriority(const ArmyRuntimeSlot *self,const ArmyRuntimeSlot *other)
{
  const bool selfHuman = !AiImproved_ComputerPlaysFaction((int)self->factionIndex);
  const bool otherHuman = !AiImproved_ComputerPlaysFaction((int)other->factionIndex);
  if (selfHuman != otherHuman) {
    return selfHuman;
  }
  return SlotOf(self) < SlotOf(other);
}

/* Is the point free for the unit (terrain, map edge, buildings)? The unit's own rings are lifted for the test. */
bool CanStandAt(ArmyRuntimeSlot *army,Q12 x,Q12 y)
{
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  ModelDefinition *definition = DefinitionOf(army);
  if (model == nullptr || definition == nullptr || g_GridScratchPrimary == nullptr) {
    return false;
  }
  GameEntityRuntime *entity = ModelView_Cast<GameEntityRuntime>(model);
  const ModelRuntimeClassId classId = definition->runtimeClassId;
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId](entity);
  const bool free = !GridScratch_TestProjectedCellMaskBands(y,x,(uint8_t)definition->footprintRadiusClass,
                                                           (uint8_t)definition->terrainTraversalClass);
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId](entity);
  return free;
}

/* Head on: the other drives towards this one (its way at least 120 degrees against ours) and lies ahead. */
bool HeadOn(const ArmyRuntimeSlot *self,const ArmyRuntimeSlot *other)
{
  const uint32_t own = TravelHeading(self);
  const uint32_t theirs = TravelHeading(other);
  if (HeadingError(own,theirs) < FIXED_ANGLE16_FULL_TURN / 3) {
    return false;
  }
  const int dx = PosX(other) - PosX(self);
  const int dy = PosY(other) - PosY(self);
  const uint32_t toOther = FixedMath_Vector2AngleAndLength(dy,dx).angle & FIXED_ANGLE16_MASK;
  return HeadingError(own,toOther) < FIXED_ANGLE16_QUARTER_TURN;
}

/* A step to the side of its way (right, else left): the route point moves there, the order, the route end and the
   final target stay, so the unit goes on to them from there. */
bool SideStep(ArmyRuntimeSlot *army,const ArmyRuntimeSlot *other)
{
  ModelDefinition *definition = DefinitionOf(army);
  ModelDefinition *otherDefinition = DefinitionOf(other);
  if (definition == nullptr || otherDefinition == nullptr) {
    return false;
  }
  const uint32_t heading = TravelHeading(army);
  const int side = (int)definition->footprintRadius + (int)otherDefinition->footprintRadius + 0x600;
  for (int attempt = 0; attempt < 2; attempt++) {
    const uint32_t sideHeading = (heading + (attempt == 0 ? 3u : 1u) * FIXED_ANGLE16_QUARTER_TURN) & FIXED_ANGLE16_MASK;
    const FixedSinCos aside = FixedMath_SinCosScaled((AngleTurn32)sideHeading,side);
    const FixedSinCos ahead = FixedMath_SinCosScaled((AngleTurn32)heading,0x600);
    const Q12 x = PosX(army) + aside.cosValue + ahead.cosValue;
    const Q12 y = PosY(army) + aside.sinValue + ahead.sinValue;
    if (CanStandAt(army,x,y) && CanStandAt(army,(PosX(army) + x) / 2,(PosY(army) + y) / 2)) {
      ArmyMovementRuntime *movement = MovementOf(army);
      movement->movementWorldXQ12 = x;
      movement->movementWorldYQ12 = y;
      movement->movementStateFlags = movement->movementStateFlags & ~ARMY_MOVEMENT_ROUTE_POINT_REACHED;
      return true;
    }
  }
  return false;
}

void Report()
{
  if (s_ticks - s_reportTick < 5u * 60u * 20u) {
    return;
  }
  s_reportTick = s_ticks;
  if (!(AiImproved_CurvesActive() || AiImproved_WaitActive() || AiImproved_ArriveActive() ||
        AiImproved_GliderActive())) {
    return;
  }
  AiImproved_Log("Fahrt: %u Takte in der Kurve gefahren statt im Stand gedreht; gewartet %u-mal (%u Takte, %u ohne "
                 "Erfolg neu geplant, %u-mal hinter der eigenen Kolonne), %u-mal im Gegenverkehr ausgewichen; angekommen "
                 "am besetzten Ziel %u, nach Versuchen %u; Gleiter behielten das Tempo %u-mal (%u-mal neu angefahren)",
                 s_stats.curveTicks,s_stats.waitsStarted,s_stats.holds,s_stats.waitsUsedUp,s_stats.columnWaits,
                 s_stats.sideSteps,s_stats.arrivedOccupied,s_stats.arrivedTries,s_stats.gliderKept,s_stats.gliderRestart);
  s_stats = OwnStats();
}

} // namespace

void OwnDrive_OnSessionStart()
{
  s_ticks = 0;
  s_stepTicks = 1;
  s_reportTick = 0;
  s_units.clear();
  s_stats = OwnStats();
}

void OwnDrive_OnSimulationStep(uint32_t stepTicks)
{
  s_ticks += stepTicks;
  s_stepTicks = stepTicks != 0 ? stepTicks : 1;
  Report();
}

bool OwnDrive_CurveAllowsDriving(const ArmyRuntimeSlot *armyRuntime,uint32_t facingAngle,uint32_t desiredHeading,
                                 uint32_t targetDistance,Q12 routePointXQ12,Q12 routePointYQ12,uint32_t farLimit,
                                 uint32_t nearLimit,int interpolationDistanceQ12)
{
  const uint32_t error = HeadingError(facingAngle,desiredHeading);
  const ArmyMovementRuntime *movement = MovementOf(armyRuntime);
  /* the final target: the route point is the movement target, no waypoint is queued and no line goes on */
  const bool finalPoint =
      (abs(routePointXQ12 - movement->movementTargetWorldXQ12) <= ARMY_MOVEMENT_ROUTE_END_RADIUS_Q12) &&
      (abs(routePointYQ12 - movement->movementTargetWorldYQ12) <= ARMY_MOVEMENT_ROUTE_END_RADIUS_Q12) &&
      !Any(movement->movementStateFlags & ARMY_MOVEMENT_WAYPOINTS_QUEUED) && !Lines_HasRoute(armyRuntime);
  if (finalPoint && (int)targetDistance < interpolationDistanceQ12) {
    /* exact alignment at the final target, as in the original */
    const uint32_t limit = nearLimit + (uint32_t)(((int64_t)(int)(farLimit - nearLimit) * (int64_t)(int)targetDistance) /
                                                  (int64_t)interpolationDistanceQ12);
    return error <= limit;
  }
  if (error > OWN_DRIVE_TURN_ON_SPOT) {
    return false;
  }
  if (error > farLimit) {
    s_stats.curveTicks++;
  }
  return true;
}

int OwnDrive_CurveAdvance(int advancePerTickQ12,uint32_t facingAngle,uint32_t desiredHeading,uint32_t targetDistance,
                          int turnRateLimitAnglePerTick)
{
  const uint32_t error = HeadingError(facingAngle,desiredHeading);
  int advance = advancePerTickQ12;
  if (error > OWN_DRIVE_FULL_SPEED_ERROR) {
    /* from full speed at 45 degrees down to OWN_DRIVE_CURVE_MIN_SHARE_Q12 at the turn-on-the-spot limit */
    const int64_t span = (int64_t)(OWN_DRIVE_TURN_ON_SPOT - OWN_DRIVE_FULL_SPEED_ERROR);
    const int64_t over = (int64_t)(error - OWN_DRIVE_FULL_SPEED_ERROR);
    const int64_t shareQ12 = 0x1000 - (over * (0x1000 - OWN_DRIVE_CURVE_MIN_SHARE_Q12)) / span;
    advance = (int)((int64_t)advance * shareQ12 / 0x1000);
  }
  if (error > FIXED_ANGLE16_FULL_TURN / 72 && turnRateLimitAnglePerTick > 0) {
    /* no circling round the route point: the turn circle at this speed (speed / turn rate) must reach it,
       radius <= distance / (2 sin error): speed <= turn rate * distance * pi / 16 / sin(error) in angle16 units,
       pi / 16 = 201 / 1024 */
    const FixedSinCos sinCos = FixedMath_SinCosScaled((AngleTurn32)error,0x1000);
    if (sinCos.sinValue > 0) {
      const int64_t cap = (int64_t)turnRateLimitAnglePerTick * (int64_t)targetDistance * 201 / (1024 * (int64_t)sinCos.sinValue);
      if (cap < advance) {
        advance = (int)cap;
      }
    }
  }
  return advance < 0 ? 0 : advance;
}

bool OwnDrive_HoldForBlocker(ModelRuntimeSlot *modelRuntime,ModelRuntimeSlot *blockingModelRuntime)
{
  if (!AiImproved_WaitActive() || modelRuntime == nullptr || blockingModelRuntime == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *army = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  ArmyRuntimeSlot *blocker = blockingModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (army == nullptr || blocker == nullptr || army == blocker || !IsMobile(army) || !IsMobile(blocker) ||
      !SameOrAllied((int)army->factionIndex,(int)blocker->factionIndex)) {
    return false;
  }
  OwnUnit *unit = UnitOf(army);
  if (unit == nullptr) {
    return false;
  }
  if (unit->blocker != blocker || !JustNow(unit->lastBlocked)) {
    unit->blocker = blocker;
    unit->blockedSince = s_ticks;
    unit->sideStepped = false;
    s_stats.waitsStarted++;
  }
  unit->lastBlocked = s_ticks;
  const bool blockerDrives = Any(blocker->movementStateFlags & ARMY_MOVEMENT_ACTIVE) &&
                             !Any(blocker->movementStateFlags & ARMY_MOVEMENT_LOCKED);
  uint32_t budget = OWN_DRIVE_WAIT_STANDING_TICKS;
  if (blockerDrives && Lines_SameMarch(army,blocker)) {
    /* kolonne (from Open Thandor Rust): a vehicle of the same march order is the own column, never oncoming traffic
       even when the way points cross - no side step; this one waits longer before it plans round it (on Sumpfland
       half the army drove round the lake when every wait ended in a detour) */
    budget = OWN_DRIVE_WAIT_COLUMN_TICKS;
    s_stats.columnWaits += (s_ticks == unit->blockedSince) ? 1u : 0u;
  }
  else if (blockerDrives) {
    const uint32_t apart = HeadingError(TravelHeading(army),TravelHeading(blocker));
    if (apart <= FIXED_ANGLE16_FULL_TURN / 6) {
      /* it drives the same way: it gets out of the way by itself */
      budget = OWN_DRIVE_WAIT_MOVING_TICKS;
    }
    else if (!HeadOn(army,blocker)) {
      /* it crosses: it passes soon */
      budget = OWN_DRIVE_WAIT_CROSSING_TICKS;
    }
    else {
      /* head on: the one without priority steps aside, the other waits for that; without a step aside both plan anew
         at once (as in the original) */
      budget = 0;
      if (HasPriority(army,blocker)) {
        budget = OWN_DRIVE_WAIT_CROSSING_TICKS;
      }
      else if (!unit->sideStepped && s_ticks - unit->lastSideStep >= OWN_DRIVE_SIDE_STEP_PAUSE_TICKS &&
               !Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
        unit->sideStepped = true;
        if (SideStep(army,blocker)) {
          unit->lastSideStep = s_ticks;
          s_stats.sideSteps++;
          return true;
        }
      }
    }
  }
  if (s_ticks - unit->blockedSince < budget) {
    s_stats.holds++;
    return true;
  }
  /* the wait is used up: the original plans anew - at once, not after its retry countdown */
  s_stats.waitsUsedUp++;
  unit->blockedSince = s_ticks;
  MovementOf(army)->retryCountdown = 0;
  return false;
}

bool OwnDrive_TestArrived(ArmyMovementRuntime *movementRuntime,Q12 *outWorldXQ12,Q12 *outWorldYQ12)
{
  if (!AiImproved_ArriveActive() || movementRuntime == nullptr || movementRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  const ArmyMovementStateFlags flags = movementRuntime->movementStateFlags;
  if (Any(flags & (ARMY_MOVEMENT_LOCKED | ARMY_MOVEMENT_TARGET_FOLLOWING | ARMY_MOVEMENT_WAYPOINTS_QUEUED))) {
    return false;
  }
  ArmyRuntimeSlot *army = reinterpret_cast<ArmyRuntimeSlot *>(movementRuntime);
  if (!IsMobile(army) || Lines_HasRoute(army)) {
    return false;
  }
  const Q12 x = PosX(army);
  const Q12 y = PosY(army);
  const Q12 tx = movementRuntime->movementTargetWorldXQ12;
  const Q12 ty = movementRuntime->movementTargetWorldYQ12;
  const int64_t distance2 = DistanceSquared(x,y,tx,ty);
  if (distance2 > (int64_t)OWN_DRIVE_ARRIVE_NEAR_Q12 * OWN_DRIVE_ARRIVE_NEAR_Q12) {
    return false;
  }
  OwnUnit *unit = UnitOf(army);
  ModelDefinition *definition = DefinitionOf(army);
  if (unit == nullptr || definition == nullptr) {
    return false;
  }
  bool arrived = false;
  /* an own or allied standing unit occupies the target: use SpatialGrid O(1) box query when active! */
  WorldRuntimeContext *worldRuntime = g_InGameRuntimeRoot != nullptr ? &g_InGameRuntimeRoot->worldRuntime : nullptr;
  if (worldRuntime != nullptr && thandor::SpatialGrid_IsActiveFor(worldRuntime)) {
    static std::vector<thandor::SpatialModelCandidate> s_arriveCandidates;
    const Q12 maxReach = (Q12)definition->footprintRadius + thandor::SpatialGrid_MaxFootprintRadiusQ12() + 0x400;
    thandor::SpatialGrid_QueryBox(tx - maxReach, tx + maxReach, ty - maxReach, ty + maxReach,
                                  s_arriveCandidates, false);
    for (const thandor::SpatialModelCandidate &cand : s_arriveCandidates) {
      if (cand.node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
        continue;
      }
      ArmyRuntimeSlot *other = WorldOwnerNode_EntityRuntime(cand.node)->common.ownership.linkedArmyRuntime();
      if (other == nullptr || other == army || !IsMobile(other) ||
          Any(other->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
          !SameOrAllied((int)army->factionIndex,(int)other->factionIndex)) {
        continue;
      }
      ModelDefinition *otherDefinition = DefinitionOf(other);
      const int64_t reach = (int64_t)definition->footprintRadius + otherDefinition->footprintRadius + 0x400;
      if (DistanceSquared(PosX(other),PosY(other),tx,ty) <= reach * reach) {
        arrived = true;
        s_stats.arrivedOccupied++;
        break;
      }
    }
  }
  else {
    for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT && !arrived; slot++) {
      ArmyRuntimeSlot *other = &g_ArmyRuntimeSlots[slot];
      if (other == army || !IsMobile(other) || Any(other->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
          !SameOrAllied((int)army->factionIndex,(int)other->factionIndex)) {
        continue;
      }
      ModelDefinition *otherDefinition = DefinitionOf(other);
      const int64_t reach = (int64_t)definition->footprintRadius + otherDefinition->footprintRadius + 0x400;
      if (DistanceSquared(PosX(other),PosY(other),tx,ty) <= reach * reach) {
        arrived = true;
        s_stats.arrivedOccupied++;
      }
    }
  }
  if (!arrived) {
    /* planned near the target several times without getting nearer */
    if (unit->arriveTargetX != tx || unit->arriveTargetY != ty || unit->arriveTries == 0 ||
        distance2 < unit->arriveBestDistance - (int64_t)0x400 * 0x400) {
      unit->arriveTargetX = tx;
      unit->arriveTargetY = ty;
      unit->arriveTries = 1;
      unit->arriveBestDistance = distance2;
      return false;
    }
    if (++unit->arriveTries < OWN_DRIVE_ARRIVE_TRIES) {
      return false;
    }
    arrived = true;
    s_stats.arrivedTries++;
  }
  unit->arriveTries = 0;
  movementRuntime->movementStateFlags =
      movementRuntime->movementStateFlags &
      ~(ARMY_MOVEMENT_DIRECT | ARMY_MOVEMENT_ORDERED | ARMY_MOVEMENT_TARGET_FOLLOWING | ARMY_MOVEMENT_ROUTE_POINT_REACHED |
        ARMY_MOVEMENT_WAYPOINTS_QUEUED | ARMY_MOVEMENT_ACTIVE);
  movementRuntime->movementTargetWorldXQ12 = x;
  movementRuntime->movementTargetWorldYQ12 = y;
  movementRuntime->movementWorldXQ12 = x;
  movementRuntime->movementWorldYQ12 = y;
  (movementRuntime->fallbackPosition).worldXQ12 = x;
  (movementRuntime->fallbackPosition).worldYQ12 = y;
  *outWorldXQ12 = x;
  *outWorldYQ12 = y;
  return true;
}

int OwnDrive_GliderSpeedShareQ12(Q12 worldXQ12,Q12 worldYQ12,uint32_t facingAngle,Q12 oldPointXQ12,Q12 oldPointYQ12,
                                 Q12 newPointXQ12,Q12 newPointYQ12)
{
  if (!AiImproved_GliderActive()) {
    return -1;
  }
  const int oldX = oldPointXQ12 - worldXQ12;
  const int oldY = oldPointYQ12 - worldYQ12;
  const int newX = newPointXQ12 - worldXQ12;
  const int newY = newPointYQ12 - worldYQ12;
  if ((int64_t)newX * newX + (int64_t)newY * newY < (int64_t)0x200 * 0x200) {
    s_stats.gliderRestart++;
    return -1;
  }
  /* the way to the old point; once the glider is on it (reached), the way it faces (it steers towards its point) */
  const uint32_t oldHeading = ((int64_t)oldX * oldX + (int64_t)oldY * oldY < (int64_t)0x200 * 0x200)
                                ? (facingAngle & FIXED_ANGLE16_MASK)
                                : (FixedMath_Vector2AngleAndLength(oldY,oldX).angle & FIXED_ANGLE16_MASK);
  const uint32_t newHeading = FixedMath_Vector2AngleAndLength(newY,newX).angle & FIXED_ANGLE16_MASK;
  const uint32_t error = HeadingError(oldHeading,newHeading);
  if (error >= FIXED_ANGLE16_QUARTER_TURN) {
    s_stats.gliderRestart++;
    return -1;
  }
  s_stats.gliderKept++;
  if (error <= OWN_DRIVE_GLIDER_KEEP) {
    return 0x1000;
  }
  return FixedMath_SinCosScaled((AngleTurn32)error,0x1000).cosValue;
}

