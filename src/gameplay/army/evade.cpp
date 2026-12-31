/*
 * Open Thandor
 * File: src/gameplay/army/evade.cpp
 * Making way in narrow places (not part of the original game); see include/thandor/gameplay/army/evade.h.
 */

#include <thandor/gameplay/army/evade.h>
#include <utility>
#include <stdio.h>
#include <thandor/gameplay/selection/types.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/map_sites.h>
#include <thandor/gameplay/army/lines.h>
#include <thandor/world/pathing/own_search.h>
#include <thandor/world/runtime/spatial_grid.h>
#include <thandor/gameplay/army/drive_own.h>
#include <vector>
#include <thandor/gameplay/army/lookahead.h>
#include <thandor/gameplay/army/avoid.h>
#include <thandor/gameplay/army/wall_gate.h>
#include <thandor/gameplay/army/jam_pass.h>
#include <thandor/thandor.h>
#include <thandor/world/pathing/mode.h>

/* Module data. */

/* One noted request: the unit that shall step aside and the heading of the unit it is blocking. */
struct ArmyEvadeRequest {
  ArmyRuntimeSlot *blockerArmy;
  ModelRuntimeSlot *blockerModelRuntime; /* the unit's model when the request was noted (see ArmyEvade_StepAside) */
  AngleTurn32 blockedHeading;  /* where the blocked unit wants to go */
  int stepLengthQ12;           /* the two clearance radii plus the margin */
  int blockedFactionIndex;     /* whose unit is waiting (protocol) */
  bool door;                   /* Fabriktor: the blocked unit is leaving its factory (see evade.h) */
};

static ArmyEvadeRequest s_ArmyEvadeRequests[ARMY_EVADE_REQUEST_CAPACITY] = {};
static int s_ArmyEvadeRequestCount = 0;

/* Game ticks since the start of the level, the same clock the improved AI uses. */
static uint32_t s_ArmyEvadeTicks = 0;
static uint32_t s_ArmyEvadeDetailLogs = 0;
static constexpr uint32_t ARMY_EVADE_DETAIL_LOG_CAP = 80;

/* What the module remembers about a unit others keep running into. Only units that are actually bumped into are
   written here, so this costs nothing while nothing is jammed. */
struct ArmyEvadeUnitState {
  uint32_t cooldownUntilTick;  /* left alone until then after a step aside */
  uint32_t stuckTicks;         /* how long it has been standing on the same spot while being bumped into */
  uint32_t lastSeenTick;
  Q12 lastWorldX;
  Q12 lastWorldY;
  Q12 evadedFromWorldX;        /* where it stood at its last step aside */
  Q12 evadedFromWorldY;
  uint32_t evadeRepeats;       /* steps aside in a row from (about) that same spot */
  uint32_t steppedTick;        /* Fabriktor: when it last stepped aside (a door request waits 3 s after it, whatever
                                  the doubled pause) */
  bool hasStepped;
  uint32_t exitStandTicks;     /* v17s: how long it has been standing in its factory's door (ArmyEvade_FactoryExitRetry) */
  uint32_t exitRetries;
  Q12 exitWorldX;              /* where it stood at the last look */
  Q12 exitWorldY;
};

static ArmyEvadeUnitState s_ArmyEvadeUnitState[ARMY_RUNTIME_SLOT_COUNT] = {};

/* Helpers. */

static int ArmyEvade_SlotIndex(const ArmyRuntimeSlot *armyRuntime)
{
  if (armyRuntime == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  ptrdiff_t index = armyRuntime - g_ArmyRuntimeSlots;
  if (index < 0 || index >= ARMY_RUNTIME_SLOT_COUNT) {
    return -1;
  }
  return (int)index;
}

static ArmyMovementRuntime *ArmyEvade_MovementView(ArmyRuntimeSlot *armyRuntime)
{
  return reinterpret_cast<ArmyMovementRuntime *>(armyRuntime); /* the army slot as its movement view, as in ai/units.cpp */
}

/* The two factions are the same or allied (relation state 4 and up, the "same bloc" of the original's
   diplomacy). Faction 0 is the neutral one and never counts. */
static bool ArmyEvade_SameOrAllied(int blockedFactionIndex,int blockerFactionIndex)
{
  if (blockedFactionIndex == blockerFactionIndex) {
    return blockedFactionIndex >= 1 && blockedFactionIndex <= 7;
  }
  if (blockedFactionIndex < 1 || blockedFactionIndex > 7 || blockerFactionIndex < 1 || blockerFactionIndex > 7) {
    return false;
  }
  uint32_t relationState =
       g_GameFactionRuntimeImage.records[blockedFactionIndex].packedRelationStates >>
       ((uint32_t)blockerFactionIndex * 4 & 31u) & 0xfu;
  return relationState >= (uint32_t)FACTION_RELATION_STATE_FRIENDLY;
}

/* The unit stands still: it is not on its way anywhere and no orders are being queued for it. */
static bool ArmyEvade_IsStanding(const ArmyRuntimeSlot *armyRuntime)
{
  return !Any(armyRuntime->movementStateFlags & (ARMY_MOVEMENT_ACTIVE | ARMY_MOVEMENT_LOCKED |
                                                 ARMY_MOVEMENT_WAYPOINTS_QUEUED));
}

/* The unit may be moved at all: not while orders are being queued for it (a unit rolling out of a factory) and
   not while it runs its own special behaviour (the pioneer vehicle looking for a building site). */
static bool ArmyEvade_MayBeMoved(const ArmyRuntimeSlot *armyRuntime)
{
  return !Any(armyRuntime->movementStateFlags & (ARMY_MOVEMENT_LOCKED | ARMY_MOVEMENT_WAYPOINTS_QUEUED |
                                                 ARMY_MOVEMENT_SPECIAL_BEHAVIOR));
}

/* Counts how long a unit others keep running into has been standing on the same spot. Returns its state. */
static ArmyEvadeUnitState *ArmyEvade_TrackStanding(int slotIndex,Q12 worldXQ12,Q12 worldYQ12)
{
  ArmyEvadeUnitState *state = &s_ArmyEvadeUnitState[slotIndex];

  if (state->lastWorldX != worldXQ12 || state->lastWorldY != worldYQ12 ||
      s_ArmyEvadeTicks - state->lastSeenTick > ARMY_EVADE_STUCK_GAP_TICKS) {
    /* it moved, or nobody ran into it for a while: start counting again */
    state->stuckTicks = 0;
    state->lastWorldX = worldXQ12;
    state->lastWorldY = worldYQ12;
  }
  else if (s_ArmyEvadeTicks > state->lastSeenTick) {
    state->stuckTicks += s_ArmyEvadeTicks - state->lastSeenTick;
  }
  state->lastSeenTick = s_ArmyEvadeTicks;
  return state;
}

/* The unit is in the way long enough to be asked: either it is simply standing there, or it is on its way
   itself but has not moved for ARMY_EVADE_STUCK_TICKS, which is a real jam. */
static bool ArmyEvade_IsInTheWay(const ArmyRuntimeSlot *armyRuntime,const ArmyEvadeUnitState *state)
{
  return ArmyEvade_IsStanding(armyRuntime) || state->stuckTicks >= ARMY_EVADE_STUCK_TICKS;
}

/* The unit has an order of its own (a target or a position command). An allied unit with one is left alone. */
static bool ArmyEvade_HasOwnOrder(const ArmyRuntimeSlot *armyRuntime)
{
  return Any(armyRuntime->commandModeFlags & (ARMY_COMMAND_MODE_TARGET_ARMY | ARMY_COMMAND_MODE_TARGET_POSITION));
}

/* The entity view the movement and pathing code works with: the unit's model runtime (ArmyMovementRuntime.entityRuntime
   is +0 of the army slot, the model; its +0 is the model definition, as GridInfluence_* and the route planning
   read it). Not ArmyRuntimeSlot.linkedEntityRuntime: that holds a value copied from the army asset record, 0 or a
   small number for the units, and is no pointer to the unit at all. */
static GameEntityRuntime *ArmyEvade_EntityOf(ArmyRuntimeSlot *armyRuntime)
{
  ModelRuntimeSlot *modelRuntime = (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime;
  return modelRuntime != nullptr ? ModelView_Cast<GameEntityRuntime>(modelRuntime) : nullptr;
}

/* A vehicle that can be asked to make way: it moves under its own power, takes up room and is still alive. */
static bool ArmyEvade_IsMovableVehicle(ArmyRuntimeSlot *armyRuntime,ModelRuntimeSlot *modelRuntime)
{
  ModelDefinition *modelDefinition;

  if (armyRuntime == nullptr || modelRuntime == nullptr) {
    return false;
  }
  if (armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  if (modelRuntime->health == 0) {
    return false;
  }
  modelDefinition = modelRuntime->definitionOrSavedId.runtimeDefinition;
  if (modelDefinition == nullptr) {
    return false;
  }
  /* no acceleration: a building, a wall or a turret; no clearance radius: nothing the pathing knows about */
  return modelDefinition->accelerationPerTick != 0 && modelDefinition->footprintRadius != 0;
}

/* Is the world point free for a unit of this definition? Asks the scratch grid, which carries the map edge, the
   terrain classes and the clearance rings of every model. The asking unit's own rings are lifted by the caller,
   so it does not block its own step. */
static bool ArmyEvade_OccupiedByOtherMobile(const ModelRuntimeSlot *selfModel,int selfRadiusQ12,
                                            Q12 worldXQ12,Q12 worldYQ12,const WorldRuntimeContext *worldRuntime)
{
  if (selfRadiusQ12 <= 0 || worldRuntime == nullptr || !thandor::SpatialGrid_IsActiveFor(worldRuntime)) {
    return false;
  }
  static std::vector<thandor::SpatialModelCandidate> s_evadeCandidates;
  const Q12 reach = (Q12)selfRadiusQ12 + thandor::SpatialGrid_MaxFootprintRadiusQ12();
  thandor::SpatialGrid_QueryBox(worldXQ12 - reach,worldXQ12 + reach,worldYQ12 - reach,worldYQ12 + reach,
                                s_evadeCandidates,false);
  for (const thandor::SpatialModelCandidate &cand : s_evadeCandidates) {
    ModelRuntimeNode *candNode = ModelView_Cast<ModelRuntimeNode>(cand.node);
    if (candNode == nullptr) continue;
    ModelRuntimeSlot *other = (candNode->runtimePayload).modelRuntime;
    if (other == nullptr || other == selfModel || other->health == 0) continue;
    const ModelDefinition *otherDef = other->definitionOrSavedId.runtimeDefinition;
    if (otherDef == nullptr || otherDef->accelerationPerTick == 0 || otherDef->footprintRadius == 0) continue;
    const int64_t dx = (int64_t)(candNode->worldTransform).translation.x - worldXQ12;
    const int64_t dy = (int64_t)(candNode->worldTransform).translation.y - worldYQ12;
    const int64_t touch = (int64_t)selfRadiusQ12 + (int64_t)otherDef->footprintRadius;
    if (dx * dx + dy * dy < touch * touch) {
      return true;
    }
  }
  return false;
}

static bool ArmyEvade_CanStandAt(ModelDefinition *modelDefinition,Q12 worldXQ12,Q12 worldYQ12)
{
  return !GridScratch_TestProjectedCellMaskBands
              (worldYQ12,worldXQ12,(uint8_t)modelDefinition->footprintRadiusClass,
               (uint8_t)modelDefinition->terrainTraversalClass);
}

/* ---- Fabriktor (from Open Thandor Rust, 13.12.2026; see evade.h) ---- */

#ifdef THANDOR_DEV_TOOLS
/* Test aid OPEN_THANDOR_DOORTEST_OLD (developer tools): the door rules off, to measure the behaviour before them
   with the same build (see ArmyEvade_DoorTest). */
static bool ArmyEvade_DoorRulesOff()
{
  static const bool s_off = getenv("OPEN_THANDOR_DOORTEST_OLD") != nullptr;
  return s_off;
}
#else
static bool ArmyEvade_DoorRulesOff()
{
  return false;
}
#endif

bool ArmyEvade_LeavingFactory(const ArmyRuntimeSlot *armyRuntime)
{
  if (ArmyEvade_DoorRulesOff()) {
    return false;
  }
  if (armyRuntime == nullptr || !Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
    return false;
  }
  const ModelRuntimeSlot *modelRuntime = (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime;
  return modelRuntime != nullptr && (modelRuntime->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime != nullptr;
}

/* The unit drives and gets on this tick (the advance the ground movement last gave it). */
static bool ArmyEvade_IsAdvancing(const ArmyRuntimeSlot *armyRuntime,ModelRuntimeSlot *modelRuntime)
{
  return Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) &&
         (ModelView_Cast<ModelRuntimeGroundMovementSteeringView>(modelRuntime)->movementControl)
                 .movementAdvancePerTickQ12 > 0;
}

/* A door request is not held back by the doubled pause of a unit asked again and again, only by the three seconds
   after its last step (it is still on that step). */
static bool ArmyEvade_DoorCooldown(const ArmyEvadeUnitState *state)
{
  return state->hasStepped && s_ArmyEvadeTicks - state->steppedTick < ARMY_EVADE_COOLDOWN_TICKS;
}

/* The door lanes of the unit factories on the map, collected at most once a second. */
struct ArmyEvadeDoorLane {
  Q12 startX; /* the spawn point inside the hall */
  Q12 startY;
  Q12 endX;   /* half the lane's length beyond the exit point */
  Q12 endY;
  int factionIndex;
};
static constexpr int ARMY_EVADE_DOOR_LANE_CAPACITY = 128;
static constexpr uint32_t ARMY_EVADE_DOOR_LANE_TICKS = 20;
static ArmyEvadeDoorLane s_ArmyEvadeDoorLanes[ARMY_EVADE_DOOR_LANE_CAPACITY] = {};
static int s_ArmyEvadeDoorLaneCount = 0;
static uint32_t s_ArmyEvadeDoorLaneTick = 0;
static bool s_ArmyEvadeDoorLanesKnown = false;

/* The lane of one factory, false when its model has no spawn or exit point. */
static bool ArmyEvade_DoorLaneOf(ModelRuntimeNode *factoryNode,ArmyEvadeDoorLane *outLane)
{
  ModelPackedPointRecord *packedPoint;
  if (factoryNode == nullptr ||
      !ModelLookupTable_FindPackedPoint(1,5,(factoryNode->modelPayload).modelResource,&packedPoint)) {
    return false;
  }
  const ModelWorldPoint exitPoint = ModelNodeRuntime_TransformLocalPoint(packedPoint,factoryNode);
  if (!ModelLookupTable_FindPackedPoint(0,5,(factoryNode->modelPayload).modelResource,&packedPoint)) {
    return false;
  }
  const ModelWorldPoint spawnPoint = ModelNodeRuntime_TransformLocalPoint(packedPoint,factoryNode);
  outLane->startX = (Q12)spawnPoint.xQ12;
  outLane->startY = (Q12)spawnPoint.yQ12;
  outLane->endX = (Q12)((int32_t)exitPoint.xQ12 + ((int32_t)exitPoint.xQ12 - (int32_t)spawnPoint.xQ12) / 2);
  outLane->endY = (Q12)((int32_t)exitPoint.yQ12 + ((int32_t)exitPoint.yQ12 - (int32_t)spawnPoint.yQ12) / 2);
  return true;
}

static void ArmyEvade_CollectDoorLanes()
{
  if (s_ArmyEvadeDoorLanesKnown && s_ArmyEvadeTicks - s_ArmyEvadeDoorLaneTick < ARMY_EVADE_DOOR_LANE_TICKS) {
    return;
  }
  s_ArmyEvadeDoorLanesKnown = true;
  s_ArmyEvadeDoorLaneTick = s_ArmyEvadeTicks;
  s_ArmyEvadeDoorLaneCount = 0;
  if (g_ArmyRuntimeSlots == nullptr) {
    return;
  }
  for (int slotIndex = 0; slotIndex < ARMY_RUNTIME_SLOT_COUNT; slotIndex++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slotIndex];
    if (army->modelNodeRuntime == nullptr || army->factionIndex < 1 || army->factionIndex > 7) continue;
    ModelRuntimeSlot *modelRuntime = (army->modelRuntimeOrSavedOffset).modelRuntime;
    if (modelRuntime == nullptr || modelRuntime->health == 0) continue;
    ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
    if (definition == nullptr || definition->runtimeClassId != MODEL_RUNTIME_CLASS_13) continue; /* unit factory */
    if (s_ArmyEvadeDoorLaneCount >= ARMY_EVADE_DOOR_LANE_CAPACITY) break;
    ArmyEvadeDoorLane *lane = &s_ArmyEvadeDoorLanes[s_ArmyEvadeDoorLaneCount];
    if (!ArmyEvade_DoorLaneOf(modelRuntime->rootModelNodeOrSavedOffset.modelNode,lane)) continue;
    lane->factionIndex = (int)army->factionIndex;
    s_ArmyEvadeDoorLaneCount++;
  }
}

/* The point is no farther from the lane's middle line than reachQ12. */
static bool ArmyEvade_NearDoorLane(const ArmyEvadeDoorLane *lane,Q12 worldXQ12,Q12 worldYQ12,int64_t reachQ12)
{
  const int64_t alongX = (int64_t)lane->endX - lane->startX;
  const int64_t alongY = (int64_t)lane->endY - lane->startY;
  const int64_t offsetX = (int64_t)worldXQ12 - lane->startX;
  const int64_t offsetY = (int64_t)worldYQ12 - lane->startY;
  const int64_t lengthSquared = alongX * alongX + alongY * alongY;
  int64_t nearestX = lane->startX;
  int64_t nearestY = lane->startY;
  if (lengthSquared != 0) {
    int64_t share = offsetX * alongX + offsetY * alongY;
    if (share < 0) share = 0;
    if (share > lengthSquared) share = lengthSquared;
    nearestX += alongX * share / lengthSquared;
    nearestY += alongY * share / lengthSquared;
  }
  const int64_t dx = (int64_t)worldXQ12 - nearestX;
  const int64_t dy = (int64_t)worldYQ12 - nearestY;
  return dx * dx + dy * dy <= reachQ12 * reachQ12;
}

bool ArmyEvade_InFactoryDoor(int factionIndex,Q12 worldXQ12,Q12 worldYQ12,int radiusQ12)
{
  if (!AiImproved_EvasionActive() || ArmyEvade_DoorRulesOff()) {
    return false;
  }
  ArmyEvade_CollectDoorLanes();
  for (int laneIndex = 0; laneIndex < s_ArmyEvadeDoorLaneCount; laneIndex++) {
    const ArmyEvadeDoorLane *lane = &s_ArmyEvadeDoorLanes[laneIndex];
    if (!ArmyEvade_SameOrAllied(factionIndex,lane->factionIndex) ||
        !ArmyEvade_SameOrAllied(lane->factionIndex,factionIndex)) {
      continue;
    }
    if (ArmyEvade_NearDoorLane(lane,worldXQ12,worldYQ12,(int64_t)radiusQ12 + Q12_ONE / 2)) {
      return true;
    }
  }
  return false;
}

/* Carries out one noted request: picks a free spot next to the unit and sends it there.
   The directions, in this order, relative to where the blocked unit wants to go: to the right, to the left, on
   ahead (in a pass only this one is left, and it moves the queue along), then the two forward diagonals. Each is
   tried at one and at two step lengths.
   Fabriktor (request->door; from Open Thandor Rust, 13.12.2026): the unit stands in the way of one leaving its
   factory. It goes to the side first - its own axis is the door lane - to a spot outside every door lane, along its
   axis only when there is none, and it does not come back. For every other request the spots outside the door
   lanes come first too. */
static void ArmyEvade_StepAside(const ArmyEvadeRequest *request,WorldRuntimeContext *worldRuntime)
{
  static const int32_t s_HeadingOffsets[5] = {
      FIXED_ANGLE16_FULL_TURN / 4,      /* right */
      -FIXED_ANGLE16_FULL_TURN / 4,     /* left */
      0,                                /* on ahead */
      FIXED_ANGLE16_FULL_TURN / 8,      /* forward right */
      -FIXED_ANGLE16_FULL_TURN / 8,     /* forward left */
  };

  ArmyRuntimeSlot *blockerArmy;
  ModelRuntimeSlot *blockerModelRuntime;
  ModelDefinition *blockerDefinition;
  GameEntityRuntime *blockerEntity;
  ModelRuntimeClassId runtimeClassId;
  Q12 standingWorldX;
  Q12 standingWorldY;
  Q12 candidateWorldX;
  Q12 candidateWorldY;
  bool spotFound;
  int directionIndex;
  int slotIndex;

  blockerArmy = request->blockerArmy;
  slotIndex = ArmyEvade_SlotIndex(blockerArmy);
  if (slotIndex < 0) {
    return;
  }
  /* The request was noted during the last simulation step and the unit may have been destroyed since: its army
     slot is then free (model node NULL, ArmyRuntime_DestroyInstanceAndRefreshUi) and its model pointer leads into
     released memory, so nothing behind it may be read. A slot that was freed and taken again by a new army carries
     another model; that one was never asked. */
  if (blockerArmy->modelNodeRuntime == nullptr) {
    return;
  }
  blockerModelRuntime = (blockerArmy->modelRuntimeOrSavedOffset).modelRuntime;
  if (blockerModelRuntime == nullptr || blockerModelRuntime != request->blockerModelRuntime) {
    return;
  }
  blockerEntity = ArmyEvade_EntityOf(blockerArmy);
  if (!ArmyEvade_IsMovableVehicle(blockerArmy,blockerModelRuntime)) {
    return;
  }
  /* it may have been given an order, or started moving, since the request was noted */
  const bool door = request->door;
  if (!ArmyEvade_MayBeMoved(blockerArmy) ||
      (door ? ArmyEvade_IsAdvancing(blockerArmy,blockerModelRuntime)
            : !ArmyEvade_IsInTheWay(blockerArmy,&s_ArmyEvadeUnitState[slotIndex]))) {
    return;
  }
  blockerDefinition = blockerModelRuntime->definitionOrSavedId.runtimeDefinition;
  standingWorldX = (blockerArmy->modelNodeRuntime->worldTransform).translation.x;
  standingWorldY = (blockerArmy->modelNodeRuntime->worldTransform).translation.y;

  /* lift the unit's own clearance rings, as the pathing does, so it does not find itself in the way */
  runtimeClassId = blockerDefinition->runtimeClassId;
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[runtimeClassId](blockerEntity);

  spotFound = false;
  candidateWorldX = standingWorldX;
  candidateWorldY = standingWorldY;
  const int blockerFaction = (int)blockerArmy->factionIndex;
  const int blockerRadius = (int)blockerDefinition->footprintRadius;
  /* pass 0: only spots outside the door lanes; pass 1 (not for a door request): any free spot, as before */
  for (int pass = 0; !spotFound && pass < (door ? 1 : 2); pass++) {
    const bool outsideDoors = pass == 0;
    auto tryHeading = [&](AngleTurn32 heading) {
      for (int attempt = 1; attempt <= 2; attempt++) {
        const FixedSinCos offset = FixedMath_SinCosScaled(heading,request->stepLengthQ12 * attempt);
        const Q12 worldX = standingWorldX + offset.cosValue;
        const Q12 worldY = standingWorldY + offset.sinValue;
        if (ArmyEvade_CanStandAt(blockerDefinition,worldX,worldY) &&
            !ArmyEvade_OccupiedByOtherMobile(blockerModelRuntime,blockerRadius,worldX,worldY,worldRuntime) &&
            !(outsideDoors && ArmyEvade_InFactoryDoor(blockerFaction,worldX,worldY,blockerRadius))) {
          candidateWorldX = worldX;
          candidateWorldY = worldY;
          return true;
        }
      }
      return false;
    };
    /* v17t (ki.ini "zuruecksetzen"): first along its own axis, away from the unit it blocks - backwards, without
       turning round, when it faces that unit - instead of being sent somewhere to the side */
    auto tryAxis = [&]() {
      AngleTurn32 axisHeadings[2];
      bool axisBackwards[2];
      const int axisCount = Lines_StepBackHeadings(blockerArmy,request->blockedHeading,axisHeadings,axisBackwards);
      for (int axisIndex = 0; axisIndex < axisCount; axisIndex++) {
        if (tryHeading(axisHeadings[axisIndex])) {
          return true;
        }
      }
      return false;
    };
    if (!door) {
      spotFound = tryAxis();
    }
    for (directionIndex = 0; !spotFound && directionIndex < 5; directionIndex++) {
      spotFound = tryHeading(
          (AngleTurn32)((request->blockedHeading + s_HeadingOffsets[directionIndex]) & FIXED_ANGLE16_MASK));
    }
    if (door && !spotFound) {
      spotFound = tryAxis();
    }
  }

  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[runtimeClassId](blockerEntity);

  if (!spotFound) {
    /* boxed in on every side: try again after the cooldown */
    return;
  }
  /* A unit that is asked again and again from the same spot does not get out of it (wedged against rock or a
     building, or a route that keeps leading it back): the pause doubles each time, 3, 6, 12, 24 up to 48 s,
     instead of trying every three seconds for the rest of the game. Moving on starts at 3 s again. */
  ArmyEvadeUnitState *unitState = &s_ArmyEvadeUnitState[slotIndex];
  int64_t fromDistance = (int64_t)abs(standingWorldX - unitState->evadedFromWorldX) +
                         (int64_t)abs(standingWorldY - unitState->evadedFromWorldY);
  if (unitState->evadeRepeats != 0 && fromDistance < (int64_t)ARMY_EVADE_SAME_SPOT_Q12) {
    if (unitState->evadeRepeats < ARMY_EVADE_MAX_BACKOFF_STEPS) unitState->evadeRepeats++;
  }
  else {
    unitState->evadeRepeats = 1;
  }
  unitState->evadedFromWorldX = standingWorldX;
  unitState->evadedFromWorldY = standingWorldY;
  unitState->cooldownUntilTick = s_ArmyEvadeTicks + (ARMY_EVADE_COOLDOWN_TICKS << (unitState->evadeRepeats - 1));
  unitState->steppedTick = s_ArmyEvadeTicks;
  unitState->hasStepped = true;
  unitState->stuckTicks = 0;
  bool standing = ArmyEvade_IsStanding(blockerArmy);
  const bool ownOrder = ArmyEvade_HasOwnOrder(blockerArmy);
  if (standing && ownOrder) {
    /* v17s: a standing unit with an order of its own (an allied AI's unit with a target): only the step to the
       side, its order stays untouched */
    ArmyRuntime_SetPendingMoveTarget(candidateWorldY,candidateWorldX,ArmyEvade_MovementView(blockerArmy));
  }
  else if (standing) {
    /* it has nothing to do: a proper move order to the side */
    ArmyRuntime_StartRoutedMoveCommand(candidateWorldY,candidateWorldX,ArmyEvade_MovementView(blockerArmy));
  }
  else {
    /* it is jammed on its own way: only the next route point moves to the side, its order and its final target
       stay untouched, and it carries on from there (ArmyRuntime_UpdateMovementAndWaypoints) */
    ArmyRuntime_SetPendingMoveTarget(candidateWorldY,candidateWorldX,ArmyEvade_MovementView(blockerArmy));
  }
  /* v17t (ki.ini "zuruecksetzen"): backwards when the spot lies behind it; one without an order goes back to its
     place afterwards - not to a place in front of a factory's door (Fabriktor) */
  Lines_NoteStepMove(blockerArmy,candidateWorldX,candidateWorldY,standing && !ownOrder && !door,standingWorldX,
                     standingWorldY);
  if (door) {
    Lines_NoteDoorStep(blockerArmy);
  }
  if (s_ArmyEvadeDetailLogs < ARMY_EVADE_DETAIL_LOG_CAP) {
    s_ArmyEvadeDetailLogs++;
    char forAlly[40] = "";
    if (request->blockedFactionIndex != (int)blockerArmy->factionIndex) {
      snprintf(forAlly,sizeof(forAlly)," fuer Partei %d%s",request->blockedFactionIndex,
               ArmyEvade_HasOwnOrder(blockerArmy) ? " (trotz eigenem Befehl)" : "");
    }
    AiImproved_Log("Ausweichen: Partei %d macht Platz%s, Einheit %d (ARM %u, KI-Zustand %u) %s%s von %d/%d nach %d/%d",
                   (int)blockerArmy->factionIndex,forAlly,slotIndex,(unsigned)blockerArmy->armyAssetId,
                   (unsigned)blockerArmy->aiUnitState,standing ? "stand" : "steckte fest",
                   door ? " vor einem Fabriktor" : "",standingWorldX >> 12,standingWorldY >> 12,candidateWorldX >> 12,
                   candidateWorldY >> 12);
  }
  (void)worldRuntime;
}

/* Public interface. */

void ArmyEvade_RequestStepAside
          (ModelRuntimeSlot *blockedModelRuntime,Q12 waypointWorldXQ12,Q12 waypointWorldYQ12,
          ModelRuntimeSlot *blockingModelRuntime,WorldRuntimeContext *worldRuntime)

{
  ArmyRuntimeSlot *blockedArmy;
  ArmyRuntimeSlot *blockerArmy;
  ModelDefinition *blockedDefinition;
  ModelDefinition *blockerDefinition;
  ArmyEvadeUnitState *blockerState;
  FixedLengthAngle headingAndLength;
  Q12 blockedWorldX;
  Q12 blockedWorldY;
  int requestIndex;
  int slotIndex;

  if (!AiImproved_EvasionActive()) {
    return;
  }
  if (blockedModelRuntime == nullptr || blockingModelRuntime == nullptr) {
    return;
  }
  blockedArmy = blockedModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  blockerArmy = blockingModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (blockedArmy == nullptr || blockerArmy == nullptr || blockedArmy == blockerArmy) {
    return;
  }
  if (!ArmyEvade_IsMovableVehicle(blockerArmy,blockingModelRuntime)) {
    return; /* a building, a wall, a turret or a wreck stays where it is */
  }
  if (!ArmyEvade_SameOrAllied((int)blockedArmy->factionIndex,(int)blockerArmy->factionIndex)) {
    return; /* an enemy is an obstacle, as in the original */
  }
  if (!ArmyEvade_MayBeMoved(blockerArmy) || blockerArmy->modelNodeRuntime == nullptr) {
    return; /* a unit rolling out of a factory or a pioneer at work is left alone */
  }
  /* Fabriktor (from Open Thandor Rust, 13.12.2026): a unit leaving its factory has the right of way over every own
     or allied vehicle before the door - also an ally with an order of its own, one that has a way but does not get
     on, and one waiting before a narrow section */
  const bool door = ArmyEvade_LeavingFactory(blockedArmy);
  if (!door && blockedArmy->factionIndex != blockerArmy->factionIndex && ArmyEvade_HasOwnOrder(blockerArmy)) {
    /* an ally carrying out an order of its own is never pushed around. v17s (ki.ini "ausweichen_verbuendete"):
       except a unit the computer plays that stands still - the allied AI's units stood in the player's exit and at
       his walls with a target of their own and never moved (the user's reports of 20.11.2026). Its order stays
       (ArmyEvade_StepAside). */
    if (!AiImproved_AllyYieldActive() || !AiImproved_ComputerPlaysFaction((int)blockerArmy->factionIndex) ||
        !ArmyEvade_IsStanding(blockerArmy)) {
      return;
    }
  }
  slotIndex = ArmyEvade_SlotIndex(blockerArmy);
  if (slotIndex < 0) {
    return;
  }
  blockerState = ArmyEvade_TrackStanding(slotIndex,(blockerArmy->modelNodeRuntime->worldTransform).translation.x,
                                         (blockerArmy->modelNodeRuntime->worldTransform).translation.y);
  if (door ? ArmyEvade_DoorCooldown(blockerState) : s_ArmyEvadeTicks < blockerState->cooldownUntilTick) {
    return; /* it stepped aside a moment ago */
  }
  /* v17h: together with the improved pathing of 1.0.8 ("Verbesserte Wegfindung") instead of side by side. Its P2
     (PathingYield_HandleBlocked) steps a standing own unit aside without a re-plan and lets the units behind wait
     for a driving one; a second order from here to the same unit made it drive to and fro (test runs of
     17.11.2026, Massiver Angriff, level 7: the same units asked up to 60 times, 29 % stuck as without any help).
     Left to this one: allies (P2 knows only the own faction), and an own unit that has been stuck on its way
     itself for ARMY_EVADE_STUCK_IMPROVED_TICKS and is neither waiting nor stepping aside in P2 - the jam in a
     pass that P2 answers only with re-plans of the units behind. */
  if (Pathing_Improved() && blockedArmy->factionIndex == blockerArmy->factionIndex) {
    if (ArmyEvade_IsStanding(blockerArmy)) {
      return;
    }
    if ((g_PathingUnitState[slotIndex].flags & (PATHING_UNIT_SIDE_STEP | PATHING_UNIT_WAITING)) != 0) {
      return;
    }
    if (blockerState->stuckTicks < ARMY_EVADE_STUCK_IMPROVED_TICKS) {
      return;
    }
  }
  if (door ? ArmyEvade_IsAdvancing(blockerArmy,blockingModelRuntime)
           : !ArmyEvade_IsInTheWay(blockerArmy,blockerState)) {
    return; /* it is driving and getting along; it clears the spot by itself */
  }
  if (s_ArmyEvadeRequestCount >= ARMY_EVADE_REQUEST_CAPACITY) {
    return; /* this step's requests are full; the next one brings it up again */
  }
  for (requestIndex = 0; requestIndex < s_ArmyEvadeRequestCount; requestIndex++) {
    if (s_ArmyEvadeRequests[requestIndex].blockerArmy == blockerArmy) {
      return; /* several units are waiting behind it; one step aside is enough */
    }
  }
  blockedDefinition = blockedModelRuntime->definitionOrSavedId.runtimeDefinition;
  blockerDefinition = blockingModelRuntime->definitionOrSavedId.runtimeDefinition;
  if (blockedDefinition == nullptr || blockerDefinition == nullptr || blockedArmy->modelNodeRuntime == nullptr) {
    return;
  }
  /* where the blocked unit wants to go */
  blockedWorldX = (blockedArmy->modelNodeRuntime->worldTransform).translation.x;
  blockedWorldY = (blockedArmy->modelNodeRuntime->worldTransform).translation.y;
  if (waypointWorldXQ12 == blockedWorldX && waypointWorldYQ12 == blockedWorldY) {
    return; /* no direction to make way from */
  }
  headingAndLength = FixedMath_Vector2AngleAndLength(waypointWorldYQ12 - blockedWorldY,
                                                     waypointWorldXQ12 - blockedWorldX);
  /* v17t (ki.ini "hintereinander"): a unit that waits before a narrow section, or is backing off, is left to the
     own pathing: the ones queueing behind it wait, one coming out of the section towards it makes it back off
     (gameplay/army/lines.cpp) */
  if (!door && Lines_IsQueued(blockerArmy)) {
    return;
  }
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].door = door;
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockerArmy = blockerArmy;
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockerModelRuntime = blockingModelRuntime;
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockedHeading = headingAndLength.angle;
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockedFactionIndex = (int)blockedArmy->factionIndex;
  s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].stepLengthQ12 =
       (int)blockedDefinition->footprintRadius + (int)blockerDefinition->footprintRadius +
       ARMY_EVADE_STEP_MARGIN_Q12;
  s_ArmyEvadeRequestCount++;
  (void)worldRuntime;
}

void ArmyEvade_RequestStepAsideForMovementTarget
          (ModelRuntimeSlot *blockedModelRuntime,ModelRuntimeSlot *blockingModelRuntime,
          WorldRuntimeContext *worldRuntime)

{
  ArmyRuntimeSlot *blockedArmy;
  ArmyMovementRuntime *blockedMovement;

  if (!AiImproved_EvasionActive() || blockedModelRuntime == nullptr) {
    return;
  }
  blockedArmy = blockedModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (blockedArmy == nullptr || !Any(blockedArmy->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    return; /* the walker is not on its way anywhere; nobody has to make room */
  }
  blockedMovement = ArmyEvade_MovementView(blockedArmy);
  ArmyEvade_RequestStepAside(blockedModelRuntime,blockedMovement->movementWorldXQ12,
                             blockedMovement->movementWorldYQ12,blockingModelRuntime,worldRuntime);
}

#ifdef THANDOR_DEV_TOOLS
/* Test aid OPEN_THANDOR_DOORTEST=<n> (developer tools; Fabriktor): for the first n unit factories whose door opens,
   a second vehicle of the kind just built is put on the factory's exit point, facing out of the door (odd tests) or
   into it (even tests), with nothing to do. The log then tells how long the new unit needed to get out, and where
   the parked one stood 10 and 25 seconds later ("im Tor" = in a door lane), and the same time for the next units
   of that factory with the number of vehicles standing in its door lane when their door opened. With
   OPEN_THANDOR_DOORTEST_OLD the same runs without the door rules. */
struct ArmyEvadeDoorTest {
  ArmyRuntimeSlot *factory;
  ModelRuntimeSlot *factoryModel;
  ArmyRuntimeSlot *leaving;
  ModelRuntimeSlot *leavingModel;
  ArmyRuntimeSlot *parked;
  ModelRuntimeSlot *parkedModel;
  uint32_t startTick;
  bool out;
  bool noted10;
  bool noted25;
  /* the units the factory builds after the test's one */
  ArmyRuntimeSlot *next;
  ModelRuntimeSlot *nextModel;
  uint32_t nextStartTick;
  int nextCount;
};

static void ArmyEvade_DoorTest(WorldRuntimeContext *worldRuntime)
{
  static const int s_wanted = getenv("OPEN_THANDOR_DOORTEST") != nullptr ? atoi(getenv("OPEN_THANDOR_DOORTEST")) : 0;
  static ArmyEvadeDoorTest s_tests[32];
  static int s_testCount = 0;
  if (s_wanted <= 0 || g_ArmyRuntimeSlots == nullptr) {
    return;
  }
  if (s_ArmyEvadeTicks < 40) {
    s_testCount = 0; /* a new session */
  }
  for (int slotIndex = 0; slotIndex < ARMY_RUNTIME_SLOT_COUNT && s_testCount < s_wanted && s_testCount < 32;
       slotIndex++) {
    ArmyRuntimeSlot *factory = &g_ArmyRuntimeSlots[slotIndex];
    if (factory->modelNodeRuntime == nullptr) continue;
    ModelRuntimeSlot *factoryModel = (factory->modelRuntimeOrSavedOffset).modelRuntime;
    if (factoryModel == nullptr || factoryModel->health == 0) continue;
    ModelDefinition *factoryDefinition = factoryModel->definitionOrSavedId.runtimeDefinition;
    if (factoryDefinition == nullptr || factoryDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_13) continue;
    ModelRuntimeUpdateView *factoryView = ModelView_Cast<ModelRuntimeUpdateView>(factoryModel);
    if ((factoryView->classState).behaviorState != ARMY_FACTORY_STATE_OPENING) continue;
    bool known = false;
    for (int testIndex = 0; testIndex < s_testCount; testIndex++) {
      known = known || s_tests[testIndex].factoryModel == factoryModel;
    }
    if (known) continue;
    ArmyRuntimeSlot *leaving = (factoryView->classLinkState).armyLinkOrState.armyRuntime;
    ArmyEvadeDoorLane lane;
    if (leaving == nullptr || leaving->modelNodeRuntime == nullptr ||
        !ArmyEvade_DoorLaneOf(factoryModel->rootModelNodeOrSavedOffset.modelNode,&lane)) continue;
    ModelRuntimeSlot *leavingModel = (leaving->modelRuntimeOrSavedOffset).modelRuntime;
    if (!ArmyEvade_IsMovableVehicle(leaving,leavingModel)) continue;
    const Q12 exitX = (Q12)(factoryView->classLinkState).classState78;
    const Q12 exitY = (Q12)(factoryView->classLinkState).classState7C;
    if (!ArmyEvade_CanStandAt(leavingModel->definitionOrSavedId.runtimeDefinition,exitX,exitY)) continue;
    const bool facingOut = (s_testCount & 1) == 0;
    uint32_t heading = FixedMath_Atan2Angle16(lane.endY - lane.startY,lane.endX - lane.startX);
    if (!facingOut) {
      heading = (heading + FIXED_ANGLE16_HALF_TURN) & FIXED_ANGLE16_MASK;
    }
    ArmyRuntimeSlot *parked = ArmyRuntime_CreateInstanceFromAsset(4,heading,exitY,exitX,factory->factionIndex,
                                                                  leaving->armyAssetId,worldRuntime,nullptr);
    if (parked == nullptr) continue;
    ArmyEvadeDoorTest *test = &s_tests[s_testCount++];
    *test = ArmyEvadeDoorTest{factory,factoryModel,leaving,leavingModel,parked,
                              (parked->modelRuntimeOrSavedOffset).modelRuntime,s_ArmyEvadeTicks,false,false,false,
                              nullptr,nullptr,0,0};
    Thandor_Log("Tortest %d: Fabrik %d der Partei %d, neue Einheit %d (ARM %u); Einheit %d auf den Torpunkt %d/%d "
                "gestellt, Blick %s%s",
                s_testCount,slotIndex,(int)factory->factionIndex,ArmyEvade_SlotIndex(leaving),
                (unsigned)leaving->armyAssetId,ArmyEvade_SlotIndex(parked),exitX / Q12_ONE,exitY / Q12_ONE,
                facingOut ? "hinaus" : "zur Fabrik",ArmyEvade_DoorRulesOff() ? " (ohne Torregeln)" : "");
  }
  for (int testIndex = 0; testIndex < s_testCount; testIndex++) {
    ArmyEvadeDoorTest *test = &s_tests[testIndex];
    const uint32_t elapsed = s_ArmyEvadeTicks - test->startTick;
    const bool leavingThere = test->leaving->modelNodeRuntime != nullptr &&
                              (test->leaving->modelRuntimeOrSavedOffset).modelRuntime == test->leavingModel;
    if (!test->out && (!leavingThere || !Any(test->leaving->movementStateFlags & ARMY_MOVEMENT_LOCKED))) {
      test->out = true;
      Thandor_Log("Tortest %d: neue Einheit %s nach %.1f s",testIndex + 1,
                  leavingThere ? "ist draussen" : "ist weg (zerstoert)",elapsed / 20.0);
    }
    const bool parkedThere = test->parked->modelNodeRuntime != nullptr &&
                             (test->parked->modelRuntimeOrSavedOffset).modelRuntime == test->parkedModel;
    auto note = [&](int seconds) {
      if (!parkedThere) {
        Thandor_Log("Tortest %d: nach %d s: abgestellte Einheit ist weg",testIndex + 1,seconds);
        return;
      }
      ArmyEvadeDoorLane lane;
      const Q12 x = (test->parked->modelNodeRuntime->worldTransform).translation.x;
      const Q12 y = (test->parked->modelNodeRuntime->worldTransform).translation.y;
      const bool haveLane = test->factory->modelNodeRuntime != nullptr &&
                            (test->factory->modelRuntimeOrSavedOffset).modelRuntime == test->factoryModel &&
                            ArmyEvade_DoorLaneOf(test->factoryModel->rootModelNodeOrSavedOffset.modelNode,&lane);
      const int radius = (int)test->parkedModel->definitionOrSavedId.runtimeDefinition->footprintRadius;
      Thandor_Log("Tortest %d: nach %d s: abgestellte Einheit bei %d.%02d/%d.%02d, %s, neue Einheit %s",
                  testIndex + 1,seconds,x / Q12_ONE,(abs(x) & 0xfff) * 100 >> 12,y / Q12_ONE,
                  (abs(y) & 0xfff) * 100 >> 12,
                  !haveLane ? "Fabrik weg"
                            : (ArmyEvade_NearDoorLane(&lane,x,y,(int64_t)radius + Q12_ONE / 2) ? "im Tor"
                                                                                               : "neben dem Tor"),
                  test->out ? "draussen" : "noch in der Fabrik");
    };
    if (!test->noted10 && elapsed >= 10 * 20) {
      test->noted10 = true;
      note(10);
    }
    if (!test->noted25 && elapsed >= 25 * 20) {
      test->noted25 = true;
      note(25);
    }
    /* the next units of the factory */
    const bool factoryThere = test->factory->modelNodeRuntime != nullptr &&
                              (test->factory->modelRuntimeOrSavedOffset).modelRuntime == test->factoryModel &&
                              test->factoryModel->health != 0;
    if (!factoryThere || !test->out) {
      continue;
    }
    if (test->next != nullptr) {
      const bool nextThere = test->next->modelNodeRuntime != nullptr &&
                             (test->next->modelRuntimeOrSavedOffset).modelRuntime == test->nextModel;
      if (!nextThere || !Any(test->next->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
        Thandor_Log("Tortest %d: Folgeeinheit %d %s nach %.1f s",testIndex + 1,test->nextCount,
                    nextThere ? "ist draussen" : "ist weg (zerstoert)",
                    (s_ArmyEvadeTicks - test->nextStartTick) / 20.0);
        test->next = nullptr;
      }
      else if (s_ArmyEvadeTicks - test->nextStartTick == 60 * 20) {
        Thandor_Log("Tortest %d: Folgeeinheit %d steht nach 60 s noch in der Fabrik",testIndex + 1,test->nextCount);
      }
      continue;
    }
    ModelRuntimeUpdateView *factoryView = ModelView_Cast<ModelRuntimeUpdateView>(test->factoryModel);
    ArmyRuntimeSlot *made = (factoryView->classLinkState).armyLinkOrState.armyRuntime;
    if ((factoryView->classState).behaviorState == ARMY_FACTORY_STATE_OPENING && made != nullptr &&
        made != test->leaving && made->modelNodeRuntime != nullptr &&
        (made->modelRuntimeOrSavedOffset).modelRuntime != test->nextModel) {
      ArmyEvadeDoorLane lane;
      int standing = 0;
      if (ArmyEvade_DoorLaneOf(test->factoryModel->rootModelNodeOrSavedOffset.modelNode,&lane)) {
        for (int otherIndex = 0; otherIndex < ARMY_RUNTIME_SLOT_COUNT; otherIndex++) {
          ArmyRuntimeSlot *other = &g_ArmyRuntimeSlots[otherIndex];
          if (other == made || other->modelNodeRuntime == nullptr) continue;
          ModelRuntimeSlot *otherModel = (other->modelRuntimeOrSavedOffset).modelRuntime;
          if (!ArmyEvade_IsMovableVehicle(other,otherModel) || ArmyEvade_IsAdvancing(other,otherModel)) continue;
          if (ArmyEvade_NearDoorLane(&lane,(other->modelNodeRuntime->worldTransform).translation.x,
                                     (other->modelNodeRuntime->worldTransform).translation.y,
                                     (int64_t)otherModel->definitionOrSavedId.runtimeDefinition->footprintRadius +
                                         Q12_ONE / 2)) {
            standing++;
          }
        }
      }
      test->next = made;
      test->nextModel = (made->modelRuntimeOrSavedOffset).modelRuntime;
      test->nextStartTick = s_ArmyEvadeTicks;
      test->nextCount++;
      Thandor_Log("Tortest %d: Folgeeinheit %d (Einheit %d), %d Fahrzeuge stehen in der Torgasse",testIndex + 1,
                  test->nextCount,ArmyEvade_SlotIndex(made),standing);
    }
  }
}
#endif

void ArmyEvade_OnSimulationStep(uint32_t stepTicks,WorldRuntimeContext *worldRuntime)
{
  int requestIndex;
  int pendingCount;

  s_ArmyEvadeTicks += stepTicks;
#ifdef THANDOR_DEV_TOOLS
  ArmyEvade_DoorTest(worldRuntime);
#endif
  /* v17t: the own pathing (lines, single file, backing off) - before this step's requests are carried out */
  Lines_OnSimulationStep(stepTicks,worldRuntime);
  /* v17u: the own core of driving (curves, waiting, arriving, gliders) */
  OwnDrive_OnSimulationStep(stepTicks);
  /* v17w: look-ahead (the clock) and mutual avoidance (the snapshot of the units for this step) */
  Lookahead_OnSimulationStep(stepTicks);
  Avoid_OnSimulationStep(stepTicks);
  WallGate_OnSimulationStep(stepTicks);
  JamPass_OnSimulationStep(stepTicks);
  pendingCount = s_ArmyEvadeRequestCount;
  s_ArmyEvadeRequestCount = 0; /* the requests carried out below may note new ones for the next step */
  if (!AiImproved_EvasionActive()) {
    return;
  }
  for (requestIndex = 0; requestIndex < pendingCount; requestIndex++) {
    ArmyEvade_StepAside(&s_ArmyEvadeRequests[requestIndex],worldRuntime);
  }
}

/* Spreading a group's move target. */

/* Rings of free spots around a point: number 0 is the point itself, then ring r (r = 1, 2, ...) with 6 * r spots
   evenly around it at r times the spacing. False beyond the outermost ring. */
static bool ArmyFormation_RingSpot
          (int spotIndex,int spacingQ12,Q12 targetWorldXQ12,Q12 targetWorldYQ12,Q12 *outWorldXQ12,
          Q12 *outWorldYQ12)
{
  FixedSinCos ringOffset;
  AngleTurn32 ringAngle;
  int indexInRing;
  int ring;

  if (spotIndex == 0) {
    *outWorldXQ12 = targetWorldXQ12;
    *outWorldYQ12 = targetWorldYQ12;
    return true;
  }
  indexInRing = spotIndex - 1;
  ring = 1;
  while (indexInRing >= 6 * ring) {
    indexInRing -= 6 * ring;
    ring++;
    if (ring > ARMY_FORMATION_RING_COUNT) {
      return false;
    }
  }
  ringAngle = (AngleTurn32)((uint32_t)((int64_t)indexInRing * FIXED_ANGLE16_FULL_TURN / (6 * ring)) &
                            FIXED_ANGLE16_MASK);
  ringOffset = FixedMath_SinCosScaled(ringAngle,ring * spacingQ12);
  *outWorldXQ12 = targetWorldXQ12 + ringOffset.cosValue;
  *outWorldYQ12 = targetWorldYQ12 + ringOffset.sinValue;
  return true;
}

bool ArmyFormation_Active()
{
  return AiImproved_FormationActive();
}

bool ArmyFormation_GroupSpot
          (int spotNumber,ModelDefinition *modelDefinition,Q12 targetWorldXQ12,Q12 targetWorldYQ12,
          Q12 *outWorldXQ12,Q12 *outWorldYQ12)

{
  Q12 candidateWorldX;
  Q12 candidateWorldY;
  int spacingQ12;
  int freeSpotsPassed;
  int spotIndex;

  if (modelDefinition == nullptr || spotNumber < 0) {
    return false;
  }
  /* the unit's own width plus a little air, so neighbours do not stand in each other's clearance ring */
  spacingQ12 = (int)modelDefinition->footprintRadius * 2 + ARMY_EVADE_STEP_MARGIN_Q12;
  freeSpotsPassed = 0;
  for (spotIndex = 0; ; spotIndex++) {
    if (!ArmyFormation_RingSpot(spotIndex,spacingQ12,targetWorldXQ12,targetWorldYQ12,&candidateWorldX,
                                &candidateWorldY)) {
      return false;
    }
    if (!ArmyEvade_CanStandAt(modelDefinition,candidateWorldX,candidateWorldY)) {
      continue; /* rock, lava, water or a building */
    }
    if (freeSpotsPassed == spotNumber) {
      *outWorldXQ12 = candidateWorldX;
      *outWorldYQ12 = candidateWorldY;
      return true;
    }
    freeSpotsPassed++;
  }
}

/* Light first: faster first, among equally fast ones the one with less armour first. */
static bool ArmyFormation_LighterThan(const ModelDefinition *a,const ModelDefinition *b)
{
  if (a->movementSpeed != b->movementSpeed) {
    return a->movementSpeed > b->movementSpeed;
  }
  return a->maximumHealth < b->maximumHealth;
}

uint32_t ArmyFormation_SendSelectionLightFirst
          (SelectionPointerArray32 *selection,Q12 targetWorldXQ12,Q12 targetWorldYQ12)

{
  /* how many free spots past the ones still needed a unit may choose from: enough to reach the front of the next
     ring, few enough that the group stays together around the point */
  static constexpr int FORMATION_SPOT_CHOICE_EXTRA = 6;

  ArmyMovementRuntime *movement[SELECTION_ENTRY_CAPACITY];
  ModelDefinition *definition[SELECTION_ENTRY_CAPACITY];
  int order[SELECTION_ENTRY_CAPACITY];
  Q12 usedX[SELECTION_ENTRY_CAPACITY];
  Q12 usedY[SELECTION_ENTRY_CAPACITY];
  int usedRadius[SELECTION_ENTRY_CAPACITY];
  int usedCount = 0;
  int unitCount = 0;
  int64_t sumX = 0;
  int64_t sumY = 0;
  uint32_t sentMask = 0;

  if (selection == nullptr) {
    return 0;
  }
  for (int entryIndex = 0; entryIndex < SELECTION_ENTRY_CAPACITY; entryIndex++) {
    GameEntityRuntime *entry = selection->entries[entryIndex];
    if (entry == nullptr) {
      continue;
    }
    /* the selection holds army slots (their ArmyMovementRuntime view, as in SelectionPointerArray_ApplyMoveCommand);
       the definition is reached through the model, as the original does there */
    ModelDefinition *entryDefinition = THANDOR_PTR32_AT(ModelDefinition,(entry->common).ownership.definitionOrClassRecord);
    ArmyMovementRuntime *entryMovement = static_cast<ArmyMovementRuntime *>(selection->entries[entryIndex]);
    if (entryDefinition == nullptr || entryDefinition->accelerationPerTick == 0 ||
        entryMovement->modelNodeRuntime == nullptr) {
      continue;
    }
    movement[entryIndex] = entryMovement;
    definition[entryIndex] = entryDefinition;
    sumX += (entryMovement->modelNodeRuntime->worldTransform).translation.x;
    sumY += (entryMovement->modelNodeRuntime->worldTransform).translation.y;
    /* insertion by weight class: lighter units further ahead in the order */
    int position = unitCount;
    while (position > 0 && ArmyFormation_LighterThan(entryDefinition,definition[order[position - 1]])) {
      order[position] = order[position - 1];
      position--;
    }
    order[position] = entryIndex;
    unitCount++;
  }
  if (unitCount == 0) {
    return 0;
  }
  /* the way the group travels: from its centre to the target */
  int64_t wayX = (int64_t)targetWorldXQ12 - sumX / unitCount;
  int64_t wayY = (int64_t)targetWorldYQ12 - sumY / unitCount;
  bool haveWay = (wayX < 0 ? -wayX : wayX) + (wayY < 0 ? -wayY : wayY) >= Q12_ONE;

  for (int orderIndex = 0; orderIndex < unitCount; orderIndex++) {
    int entryIndex = order[orderIndex];
    ModelDefinition *unitDefinition = definition[entryIndex];
    int choices = unitCount - orderIndex + FORMATION_SPOT_CHOICE_EXTRA;
    bool found = false;
    int64_t bestScore = 0;
    Q12 bestX = targetWorldXQ12;
    Q12 bestY = targetWorldYQ12;

    for (int spotNumber = 0; choices > 0; spotNumber++) {
      Q12 spotX;
      Q12 spotY;
      if (!ArmyFormation_GroupSpot(spotNumber,unitDefinition,targetWorldXQ12,targetWorldYQ12,&spotX,&spotY)) {
        break; /* past the outermost ring */
      }
      /* a spot another unit of this order already took (the spots of differently sized units differ a little) */
      bool taken = false;
      for (int usedIndex = 0; usedIndex < usedCount && !taken; usedIndex++) {
        int64_t dx = (int64_t)spotX - usedX[usedIndex];
        int64_t dy = (int64_t)spotY - usedY[usedIndex];
        int64_t minimum = (int64_t)unitDefinition->footprintRadius + usedRadius[usedIndex];
        taken = dx * dx + dy * dy < minimum * minimum;
      }
      if (taken) {
        continue;
      }
      choices--;
      /* further along the way scores higher; without a way (the group stands on the target) the inner spots */
      int64_t score = haveWay ? (((int64_t)spotX - targetWorldXQ12) * wayX + ((int64_t)spotY - targetWorldYQ12) * wayY) >> 12
                              : -(int64_t)spotNumber;
      if (!found || score > bestScore) {
        found = true;
        bestScore = score;
        bestX = spotX;
        bestY = spotY;
      }
    }
    if (!found) {
      continue; /* no free spot: the caller sends it to the plain target */
    }
    usedX[usedCount] = bestX;
    usedY[usedCount] = bestY;
    usedRadius[usedCount] = (int)unitDefinition->footprintRadius;
    usedCount++;
    ArmyRuntime_StartRoutedMoveCommand(bestY,bestX,movement[entryIndex]);
    sentMask |= 1u << entryIndex;
  }
  return sentMask;
}

/* ---- v17j: the gap to the unit ahead in narrow places ---- */

/* per unit: since when it has been holding, and until when it may drive on without holding */
struct ArmySpacingState {
  uint32_t holdingSinceTick; /* 0: not holding */
  uint32_t freeUntilTick;
};
static ArmySpacingState s_ArmySpacingState[ARMY_RUNTIME_SLOT_COUNT] = {};
static uint32_t s_ArmySpacingHolds = 0; /* protocol: ticks held since the last report */
static uint32_t s_ArmySpacingReportTick = 0;

bool ArmyEvade_HoldForUnitAhead(ModelRuntimeSlot *moverModelRuntime,Q12 nextWorldXQ12,Q12 nextWorldYQ12)
{
  if (!AiImproved_SpacingActive() || moverModelRuntime == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *mover = moverModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  const int moverSlot = ArmyEvade_SlotIndex(mover);
  if (moverSlot < 0 || mover->modelNodeRuntime == nullptr || mover->factionIndex < 1 || mover->factionIndex > 7) {
    return false;
  }
  if (ArmyEvade_LeavingFactory(mover)) {
    return false; /* Fabriktor: a unit leaving its factory is not held, it owns the door lane */
  }
  ArmySpacingState *state = &s_ArmySpacingState[moverSlot];
  if ((int32_t)(state->freeUntilTick - s_ArmyEvadeTicks) > 0) {
    return false;
  }
  const Q12 moverX = (mover->modelNodeRuntime->worldTransform).translation.x;
  const Q12 moverY = (mover->modelNodeRuntime->worldTransform).translation.y;
  const int64_t moveX = (int64_t)nextWorldXQ12 - moverX;
  const int64_t moveY = (int64_t)nextWorldYQ12 - moverY;
  if ((moveX == 0 && moveY == 0) || !AiMapSites_InNarrowPlace(moverX,moverY)) {
    state->holdingSinceTick = 0;
    return false;
  }
  ModelDefinition *moverDefinition = moverModelRuntime->definitionOrSavedId.runtimeDefinition;
  if (moverDefinition == nullptr || moverDefinition->accelerationPerTick == 0) {
    return false;
  }
  const double moveLength = sqrt((double)moveX * moveX + (double)moveY * moveY);
  const double dirX = moveX / moveLength;
  const double dirY = moveY / moveLength;
  const uint32_t moverHeading = (mover->modelNodeRuntime->modelPayload).worldRotationAngle2 & FIXED_ANGLE16_MASK;
  bool hold = false;
  for (int i = 0; i < ARMY_RUNTIME_SLOT_COUNT && !hold; i++) {
    ArmyRuntimeSlot *other = &g_ArmyRuntimeSlots[i];
    if (other == mover || other->modelNodeRuntime == nullptr) continue;
    if (!Any(other->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) continue; /* a standing unit: the evasion's case */
    if (!ArmyEvade_SameOrAllied(mover->factionIndex,other->factionIndex)) continue;
    ModelRuntimeSlot *otherModel = (other->modelRuntimeOrSavedOffset).modelRuntime;
    if (!ArmyEvade_IsMovableVehicle(other,otherModel)) continue;
    ModelDefinition *otherDefinition = otherModel->definitionOrSavedId.runtimeDefinition;
    const Q12 otherX = (other->modelNodeRuntime->worldTransform).translation.x;
    const Q12 otherY = (other->modelNodeRuntime->worldTransform).translation.y;
    const double dx = (double)otherX - moverX;
    const double dy = (double)otherY - moverY;
    const double gap = (double)moverDefinition->footprintRadius + otherDefinition->footprintRadius +
                       (double)ARMY_SPACING_GAP_Q12;
    if (dx * dx + dy * dy > gap * gap) continue;
    /* ahead: within 40 degrees of the own way */
    const double along = dx * dirX + dy * dirY;
    if (along <= 0.0 || along * along < 0.585 * (dx * dx + dy * dy)) continue;
    /* driving the same way (heading within 70 degrees), not coming towards it */
    const uint32_t otherHeading = (other->modelNodeRuntime->modelPayload).worldRotationAngle2 & FIXED_ANGLE16_MASK;
    uint32_t difference = (otherHeading - moverHeading) & FIXED_ANGLE16_MASK;
    if (difference > FIXED_ANGLE16_FULL_TURN / 2) difference = FIXED_ANGLE16_FULL_TURN - difference;
    if (difference > (uint32_t)(FIXED_ANGLE16_FULL_TURN * 70 / 360)) continue;
    hold = true;
  }
  if (!hold) {
    state->holdingSinceTick = 0;
    return false;
  }
  if (state->holdingSinceTick == 0) {
    state->holdingSinceTick = s_ArmyEvadeTicks == 0 ? 1 : s_ArmyEvadeTicks;
  }
  else if (s_ArmyEvadeTicks - state->holdingSinceTick >= ARMY_SPACING_MAX_HOLD_TICKS) {
    /* held long enough: drive on for a while, the unit ahead may itself be stuck */
    state->holdingSinceTick = 0;
    state->freeUntilTick = s_ArmyEvadeTicks + ARMY_SPACING_FREE_TICKS;
    return false;
  }
  s_ArmySpacingHolds++;
  if (s_ArmyEvadeTicks - s_ArmySpacingReportTick >= 60u * 20u) {
    AiImproved_Log("Abstand: %u Mal in der letzten Minute an einer Engstelle gewartet",s_ArmySpacingHolds);
    s_ArmySpacingHolds = 0;
    s_ArmySpacingReportTick = s_ArmyEvadeTicks;
  }
  return true;
}

/* v17s: a new unit leaves its factory with a plain move to the door point and takes no orders (ARMY_MOVEMENT_LOCKED)
   until it is out of the factory's footprint; the factory waits for that (ARMY_FACTORY_STATE_WAITING_EXIT). When
   the move ends early - another unit stood on the door point - nothing moves the new unit again: it stands in the
   door for good, and the factory makes nothing more. Faction 5 of Massiver Angriff lost its only factory that way
   from minute 14 to minute 90 (test run of 24.11.2026); the state shows in runs back to 17g.
   With ki.ini "ausweichen = an" (single-player, not with "Original Thandor"): a unit standing in the door for three
   seconds is sent out again, in turns to the door point and to a point one and a half fields farther out. Whoever
   stands in its way is asked to step aside as for any other blocked unit. */
static constexpr uint32_t ARMY_EVADE_EXIT_STAND_TICKS = 3 * 20;
static constexpr int ARMY_EVADE_EXIT_BEYOND_Q12 = 3 * Q12_ONE / 2;

bool ArmyEvade_FactoryExitRetry(ArmyRuntimeSlot *leavingArmy,ModelRuntimeSlot *factoryModelRuntime,Q12 doorWorldXQ12,
                                Q12 doorWorldYQ12,Q12 *outTargetWorldXQ12,Q12 *outTargetWorldYQ12)
{
  ArmyEvadeUnitState *state;
  ModelRuntimeNode *factoryNode;
  int slotIndex;

  if (!AiImproved_EvasionActive() || leavingArmy == nullptr || leavingArmy->modelNodeRuntime == nullptr ||
      factoryModelRuntime == nullptr) {
    return false;
  }
  slotIndex = ArmyEvade_SlotIndex(leavingArmy);
  if (slotIndex < 0) {
    return false;
  }
  state = &s_ArmyEvadeUnitState[slotIndex];
  {
    /* standing: on the same spot (with or without a move that is still counted as running) */
    const Q12 unitWorldX = (leavingArmy->modelNodeRuntime->worldTransform).translation.x;
    const Q12 unitWorldY = (leavingArmy->modelNodeRuntime->worldTransform).translation.y;
    if (unitWorldX != state->exitWorldX || unitWorldY != state->exitWorldY) {
      if (abs(unitWorldX - state->exitWorldX) + abs(unitWorldY - state->exitWorldY) > Q12_ONE / 4) {
        state->exitRetries = 0; /* it got on, or it is another unit in this slot */
      }
      state->exitWorldX = unitWorldX;
      state->exitWorldY = unitWorldY;
      state->exitStandTicks = 0;
      return false;
    }
  }
  state->exitStandTicks += (uint32_t)g_InGameSimulationStepTicks;
  if (state->exitStandTicks < ARMY_EVADE_EXIT_STAND_TICKS) {
    return false;
  }
  state->exitStandTicks = 0;
  state->exitRetries++;
  *outTargetWorldXQ12 = doorWorldXQ12;
  *outTargetWorldYQ12 = doorWorldYQ12;
  factoryNode = factoryModelRuntime->rootModelNodeOrSavedOffset.modelNode;
  /* Whoever stands on the door point makes room first. The route planner finds no way out of the factory while a
     unit stands there (the start is cut off, EntityPathing_UpdateRouteSegment), so the new unit never drives into
     it and never asks by itself.
     Fabriktor (from Open Thandor Rust, 13.12.2026): every own or allied vehicle on the door point or in the door
     lane that does not get on - also one with an order or a way of its own (until then only units without work
     and units the computer plays, and only those on the door point). */
  ArmyEvadeDoorLane doorLane;
  const bool doorRules = !ArmyEvade_DoorRulesOff();
  const bool haveLane = doorRules && ArmyEvade_DoorLaneOf(factoryNode,&doorLane);
  if (factoryNode != nullptr && leavingArmy->modelRuntimeOrSavedOffset.modelRuntime != nullptr) {
    const int leavingRadius =
        (int)leavingArmy->modelRuntimeOrSavedOffset.modelRuntime->definitionOrSavedId.runtimeDefinition->footprintRadius;
    const FixedLengthAngle outHeading =
        FixedMath_Vector2AngleAndLength(doorWorldYQ12 - (factoryNode->worldTransform).translation.y,
                                        doorWorldXQ12 - (factoryNode->worldTransform).translation.x);
    for (int otherIndex = 0; otherIndex < ARMY_RUNTIME_SLOT_COUNT; otherIndex++) {
      ArmyRuntimeSlot *otherArmy = &g_ArmyRuntimeSlots[otherIndex];
      if (otherArmy == leavingArmy || otherArmy->modelNodeRuntime == nullptr) continue;
      ModelRuntimeSlot *otherModel = (otherArmy->modelRuntimeOrSavedOffset).modelRuntime;
      if (!ArmyEvade_IsMovableVehicle(otherArmy,otherModel) ||
          !ArmyEvade_SameOrAllied((int)leavingArmy->factionIndex,(int)otherArmy->factionIndex) ||
          !ArmyEvade_MayBeMoved(otherArmy)) continue;
      if (doorRules) {
        if (ArmyEvade_IsAdvancing(otherArmy,otherModel)) continue;
      }
      else {
        /* the rule of v17s: units without work, and standing units the computer plays */
        if (!ArmyEvade_IsStanding(otherArmy)) continue;
        if (ArmyEvade_HasOwnOrder(otherArmy) && !AiImproved_ComputerPlaysFaction((int)otherArmy->factionIndex)) continue;
      }
      const int otherRadius = (int)otherModel->definitionOrSavedId.runtimeDefinition->footprintRadius;
      const Q12 otherWorldX = (otherArmy->modelNodeRuntime->worldTransform).translation.x;
      const Q12 otherWorldY = (otherArmy->modelNodeRuntime->worldTransform).translation.y;
      const int reach = leavingRadius + otherRadius + Q12_ONE;
      const int64_t dx = (int64_t)otherWorldX - doorWorldXQ12;
      const int64_t dy = (int64_t)otherWorldY - doorWorldYQ12;
      if (dx * dx + dy * dy > (int64_t)reach * reach &&
          !(haveLane && ArmyEvade_NearDoorLane(&doorLane,otherWorldX,otherWorldY,
                                               (int64_t)leavingRadius + otherRadius))) continue;
      if ((doorRules ? ArmyEvade_DoorCooldown(&s_ArmyEvadeUnitState[otherIndex])
                     : s_ArmyEvadeTicks < s_ArmyEvadeUnitState[otherIndex].cooldownUntilTick) ||
          s_ArmyEvadeRequestCount >= ARMY_EVADE_REQUEST_CAPACITY) continue;
      bool asked = false;
      for (int requestIndex = 0; requestIndex < s_ArmyEvadeRequestCount && !asked; requestIndex++) {
        asked = s_ArmyEvadeRequests[requestIndex].blockerArmy == otherArmy;
      }
      if (asked) continue;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].door = doorRules;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockerArmy = otherArmy;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockerModelRuntime = otherModel;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockedHeading = outHeading.angle;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].blockedFactionIndex = (int)leavingArmy->factionIndex;
      s_ArmyEvadeRequests[s_ArmyEvadeRequestCount].stepLengthQ12 =
          leavingRadius + (int)otherModel->definitionOrSavedId.runtimeDefinition->footprintRadius +
          ARMY_EVADE_STEP_MARGIN_Q12;
      s_ArmyEvadeRequestCount++;
      if (state->exitRetries <= 4 || (state->exitRetries % 20) == 0) {
        AiImproved_Log("Fabrikausfahrt: Einheit %d (ARM %u) der Partei %d steht vor dem Tor bei %d/%d und macht Platz",
                       otherIndex,(unsigned)otherArmy->armyAssetId,(int)otherArmy->factionIndex,
                       (otherArmy->modelNodeRuntime->worldTransform).translation.x / Q12_ONE,
                       (otherArmy->modelNodeRuntime->worldTransform).translation.y / Q12_ONE);
      }
    }
  }
  if ((state->exitRetries & 1) == 0 && factoryNode != nullptr) {
    /* every second time: farther out, straight away from the factory */
    const int deltaX = doorWorldXQ12 - (factoryNode->worldTransform).translation.x;
    const int deltaY = doorWorldYQ12 - (factoryNode->worldTransform).translation.y;
    const int64_t outwardLength = (int64_t)FixedMath_Length2(deltaX,deltaY);
    if (outwardLength > 0) {
      *outTargetWorldXQ12 = doorWorldXQ12 + (int)((int64_t)deltaX * ARMY_EVADE_EXIT_BEYOND_Q12 / outwardLength);
      *outTargetWorldYQ12 = doorWorldYQ12 + (int)((int64_t)deltaY * ARMY_EVADE_EXIT_BEYOND_Q12 / outwardLength);
    }
  }
  if (state->exitRetries <= 4 || (state->exitRetries % 20) == 0) {
    const Q12 unitWorldX = (leavingArmy->modelNodeRuntime->worldTransform).translation.x;
    const Q12 unitWorldY = (leavingArmy->modelNodeRuntime->worldTransform).translation.y;
    AiImproved_Log("Fabrikausfahrt: Einheit %d (ARM %u) der Partei %d steht im Tor bei %d.%02d/%d.%02d und faehrt "
                   "erneut hinaus (Versuch %u, Ziel %d.%02d/%d.%02d, Tor %d.%02d/%d.%02d)",slotIndex,
                   (unsigned)leavingArmy->armyAssetId,(int)leavingArmy->factionIndex,
                   unitWorldX / Q12_ONE,(abs(unitWorldX) & 0xfff) * 100 >> 12,unitWorldY / Q12_ONE,
                   (abs(unitWorldY) & 0xfff) * 100 >> 12,(unsigned)state->exitRetries,
                   *outTargetWorldXQ12 / Q12_ONE,(abs(*outTargetWorldXQ12) & 0xfff) * 100 >> 12,
                   *outTargetWorldYQ12 / Q12_ONE,(abs(*outTargetWorldYQ12) & 0xfff) * 100 >> 12,
                   doorWorldXQ12 / Q12_ONE,(abs(doorWorldXQ12) & 0xfff) * 100 >> 12,
                   doorWorldYQ12 / Q12_ONE,(abs(doorWorldYQ12) & 0xfff) * 100 >> 12);
  }
  return true;
}

uint32_t ArmyEvade_FactoryExitRetries(const ArmyRuntimeSlot *armyRuntime)
{
  const int slotIndex = ArmyEvade_SlotIndex(armyRuntime);
  if (slotIndex < 0 || !ArmyEvade_LeavingFactory(armyRuntime)) {
    return 0;
  }
  return s_ArmyEvadeUnitState[slotIndex].exitRetries;
}

void ArmyEvade_OnSessionStart()
{
  Lines_OnSessionStart();
  OwnDrive_OnSessionStart();
  Lookahead_OnSessionStart();
  Avoid_OnSessionStart();
  WallGate_OnSessionStart();
  JamPass_OnSessionStart();
  OwnSearch_OnSessionStart();
  s_ArmyEvadeTicks = 0;
  s_ArmyEvadeRequestCount = 0;
  memset(s_ArmyEvadeUnitState,0,sizeof s_ArmyEvadeUnitState);
  memset(s_ArmySpacingState,0,sizeof s_ArmySpacingState);
  s_ArmySpacingHolds = 0;
  s_ArmySpacingReportTick = 0;
  s_ArmyEvadeDoorLaneCount = 0;
  s_ArmyEvadeDoorLanesKnown = false;
}

void ArmyFormation_ReorderSlotsLightFirst(SelectionPointerArray32 *selection,Q12 targetWorldXQ12,Q12 targetWorldYQ12,
                                          Q12 slotWorldX[32],Q12 slotWorldY[32])
{
  int unitIndex[SELECTION_ENTRY_CAPACITY];
  ModelDefinition *unitDefinition[SELECTION_ENTRY_CAPACITY];
  Q12 freeX[SELECTION_ENTRY_CAPACITY];
  Q12 freeY[SELECTION_ENTRY_CAPACITY];
  int64_t freeAlong[SELECTION_ENTRY_CAPACITY];
  int count = 0;
  int64_t sumX = 0;
  int64_t sumY = 0;

  if (!ArmyFormation_Active() || selection == nullptr) {
    return;
  }
  for (int entry = 0; entry < SELECTION_ENTRY_CAPACITY; entry++) {
    ArmyRuntimeSlot *army = ModelView_Cast<ArmyRuntimeSlot>(selection->entries[entry]);
    if (army == nullptr || army->modelNodeRuntime == nullptr) continue;
    ModelDefinition *definition = THANDOR_PTR32_AT(ModelDefinition,
                                                   (selection->entries[entry]->common).ownership.definitionOrClassRecord);
    /* only the units that got a slot of their own (not the target point itself, which every other entry keeps) */
    if (definition == nullptr || definition->accelerationPerTick == 0) continue;
    if (slotWorldX[entry] == targetWorldXQ12 && slotWorldY[entry] == targetWorldYQ12 && count > 0) {
      bool centreTaken = false;
      for (int k = 0; k < count; k++) {
        if (freeX[k] == targetWorldXQ12 && freeY[k] == targetWorldYQ12) centreTaken = true;
      }
      if (centreTaken) continue;
    }
    unitIndex[count] = entry;
    unitDefinition[count] = definition;
    freeX[count] = slotWorldX[entry];
    freeY[count] = slotWorldY[entry];
    sumX += (army->modelNodeRuntime->worldTransform).translation.x;
    sumY += (army->modelNodeRuntime->worldTransform).translation.y;
    count++;
  }
  if (count < 2) {
    return;
  }
  /* how far each slot lies along the way: its offset from the point projected on the approach (centre of the
     selection -> point) */
  const int64_t approachX = (int64_t)targetWorldXQ12 - sumX / count;
  const int64_t approachY = (int64_t)targetWorldYQ12 - sumY / count;
  for (int k = 0; k < count; k++) {
    freeAlong[k] = ((int64_t)freeX[k] - targetWorldXQ12) * approachX + ((int64_t)freeY[k] - targetWorldYQ12) * approachY;
  }
  /* units light first (stable), slots farthest along first (stable) */
  for (int a = 1; a < count; a++) {
    for (int b = a; b > 0 && ArmyFormation_LighterThan(unitDefinition[b],unitDefinition[b - 1]); b--) {
      std::swap(unitDefinition[b],unitDefinition[b - 1]);
      std::swap(unitIndex[b],unitIndex[b - 1]);
    }
  }
  for (int a = 1; a < count; a++) {
    for (int b = a; b > 0 && freeAlong[b] > freeAlong[b - 1]; b--) {
      std::swap(freeAlong[b],freeAlong[b - 1]);
      std::swap(freeX[b],freeX[b - 1]);
      std::swap(freeY[b],freeY[b - 1]);
    }
  }
  for (int k = 0; k < count; k++) {
    slotWorldX[unitIndex[k]] = freeX[k];
    slotWorldY[unitIndex[k]] = freeY[k];
  }
}
