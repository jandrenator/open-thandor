/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/gameplay/session/tick.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <thandor/gameplay/session/tick.h>
#include <thandor/core/thread_pool.h>
#include <thandor/world/runtime/spatial_grid.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/evade.h>
#include <thandor/gameplay/sandbox/sandbox.h>
#include <thandor/gameplay/session/enemy_side.h>
#include <thandor/gameplay/session/player_record.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/platform/debug/hooks.h>
#include <thandor/gameplay/replay/runtime.h>
#include <thandor/ui/ingame/settings.h>

#include <chrono>
#include <iterator>
#include <vector>

/* Periodic timer callback of the in-game session: counts the network tick countdown down to zero and advances the
   periodic clock while no resource registration is in progress.
   It runs on the timer thread, the counters are read and written by the main loop as well. The original accesses
   them plainly; here they are accessed through std::atomic_ref (layout unchanged) because the plain
   read-modify-write raced with the main loop's reload of the countdown (a reload between the read and the write
   was overwritten by the decremented old value). The countdown is decremented only while it is non-zero, by a
   compare-exchange that retries with the reloaded value; the arithmetic is the original's.
*/
void InGameRuntime_PeriodicCountdownAndClockTick()

{
  std::atomic_ref<uint32_t> countdown = InGameTick_NetworkTickCountdown();
  uint32_t remaining = countdown.load(std::memory_order_relaxed);

  while ((remaining != 0) && !countdown.compare_exchange_weak(remaining,remaining - 1,std::memory_order_relaxed)) {
  }
  if (InGameTick_ResourceRegistrationBusyCount().load(std::memory_order_relaxed) == 0) {
    InGameTick_PeriodicClockTick().fetch_add(1,std::memory_order_relaxed);
  }
}

/* Whether the current simulation step is a network interval boundary. The original divides by
   g_SessionNetworkTickInterval directly; an interval of 0 is treated as 1 here (every step a boundary) so a
   bad value cannot divide by zero. The join ack only accepts the original's even 2..14, so valid sessions
   compute exactly the original remainder. */
static bool InGameTick_IsNetworkIntervalBoundary()
{
  uint32_t tickInterval;

  tickInterval = g_SessionNetworkTickInterval;
  if (tickInterval == 0) {
    tickInterval = 1;
  }
  return g_SessionNetworkTickCounter % tickInterval == 0;
}

/* Network lockstep of a simulation step on the host or in single player. Returns false when the step has to wait:
   the periodic timer has not counted down yet, or (host, interval boundary) the collected command batch could not
   be broadcast because a peer has not submitted yet. */
static bool InGameTick_RunHostOrLocalLockstep()

{
  void *packet;
  void *packetEndpoint;

  if (InGameTick_NetworkTickCountdown().load(std::memory_order_relaxed) != 0) {
    return false;
  }
  InGameTick_NetworkTickCountdown().store(INGAME_TIMER_TICKS_PER_SIMULATION_STEP,std::memory_order_relaxed);
  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_HOST) == SESSION_NETWORK_ROLE_LOCAL) {
    return true;
  }
  if (InGameTick_IsNetworkIntervalBoundary()) {
    /* interval boundary: the batch must be out before it is executed, else wait for the peers */
    while (g_HostCommandBatchSyncSentThisInterval == 0) {
      if (!UiRuntimeRecordRing_TakeOldest(&packet,&packetEndpoint)) {
        if (FrontendTransfer_BroadcastPendingCommandBatchAndSyncState(1)) {
          return false;
        }
        break;
      }
      FrontendTransfer_HostHandleCommandSubmitOrWaitAck
                (static_cast<NetworkSessionContext *>(packetEndpoint),static_cast<FrontendTransferPacketUnion *>(packet));
    }
    FrontendTransfer_DispatchStagedCommandRecords();
    g_HostCommandBatchSyncSentThisInterval = 0;
  }
  else {
    /* within the interval: handle sync requests and broadcast the batch as soon as every peer is ready */
    while (UiRuntimeRecordRing_TakeOldest(&packet,&packetEndpoint)) {
      FrontendTransfer_HostHandleCommandSubmitOrWaitAck
                (static_cast<NetworkSessionContext *>(packetEndpoint),static_cast<FrontendTransferPacketUnion *>(packet));
    }
    if ((g_HostCommandBatchSyncSentThisInterval == 0) &&
        !FrontendTransfer_BroadcastPendingCommandBatchAndSyncState(0)) {
      g_HostCommandBatchSyncSentThisInterval = 1;
    }
  }
  return true;
}

/* Network lockstep of a simulation step on a client. Returns false when the step has to wait: at an interval
   boundary until the host's command batch has arrived and was executed, otherwise until the periodic timer has
   counted down. */
static bool InGameTick_RunClientLockstep()

{
  void *packet;
  void *packetEndpoint;

  if (InGameTick_IsNetworkIntervalBoundary()) {
    /* interval boundary: wait for the host's command batch, then execute it */
    if (!UiRuntimeRecordRing_ContainsId(g_FrontendSessionToken)) {
      return false;
    }
    while (UiRuntimeRecordRing_TakeOldest(&packet,&packetEndpoint)) {
      if (FrontendNetwork_HandleCommandBatchAndPlayerTimeout
                    (static_cast<NetworkSessionContext *>(packetEndpoint),static_cast<FrontendTransferPacketUnion *>(packet))) {
        break;
      }
    }
    if (FrontendTransfer_ConsumeProcessedFlag()) {
      return false;
    }
  }
  else if (InGameTick_NetworkTickCountdown().load(std::memory_order_relaxed) != 0) {
    return false;
  }
  InGameTick_NetworkTickCountdown().store(INGAME_TIMER_TICKS_PER_SIMULATION_STEP,std::memory_order_relaxed);
  return true;
}

/* Runs the terrainStateRefresh callback of every node of the world owner list, starting at firstNode.
   Each entity reads immutable fieldGrid occupancy masks and updates only its own model/army state ->
   safely parallelized across CPU cores with bit-identical results. */
static void InGameTick_RefreshEntityTerrainStates(WorldRuntimeContext *worldRuntime,ModelRuntimeNode *firstNode)

{
  static std::vector<ModelRuntimeNode *> s_refreshNodes;
  s_refreshNodes.clear();
  for (ModelRuntimeNode *modelNode = firstNode; modelNode != nullptr;
       modelNode = static_cast<ModelRuntimeNode *>((modelNode->common).nextNode)) {
    s_refreshNodes.push_back(modelNode);
  }
  const uint32_t count = static_cast<uint32_t>(s_refreshNodes.size());
  ModelRuntimeNode **const nodes = s_refreshNodes.data();
  thandor::ParallelFor(count, 24u, [worldRuntime, nodes](uint32_t begin, uint32_t end) {
    for (uint32_t i = begin; i < end; i++) {
      ModelRuntimeNode *modelNode = nodes[i];
      (*(&g_RuntimeMaintenanceCallbackPhases.terrainStateRefresh.army)[modelNode->ownerClassId])(worldRuntime,modelNode);
    }
  });
}

/* The world job of this step, chosen by tickPhase (simulationTick & 7), so each job runs every 8th step. */
static void InGameTick_RunWorldJob(InGameRuntimeRoot *inGameRoot,uint32_t tickPhase)

{
  WorldRuntimeContext *worldRuntime;
  WorldOwnerListNode *worldNode;
  ModelRuntimeNode *firstModelNode;

  worldRuntime = &inGameRoot->worldRuntime;
  switch(tickPhase) {
  case 0:
    InGameRuntime_UpdateFactionResourceExtractionAndEnergyAllocationState();
    InGameHud_UpdateCurrentFactionMetricCache();
    GameFactionRuntime_SynchronizeTechnologiesForRelationStates8To10();
    WorldLightingRuntime_UpdateInterpolatedTerrainLighting();
    break;
  case 1:
    TerrainGrid_RelaxNeighborHeightsForwardWithSignGate(worldRuntime->fieldGrid);
    break;
  case 2:
    AiFactionRuntime_RebuildPlanningCapacityState();
    break;
  case 3:
    /* field-grid clamp; with entities present: their terrain state, then the clamp once more */
    firstModelNode = static_cast<ModelRuntimeNode *>(worldRuntime->ownerListHead);
    FieldGrid_ApplyByteClampLookupToCells(worldRuntime->activeFactionRuntimeIndex,worldRuntime->fieldGrid);
    if (firstModelNode != nullptr) {
      InGameTick_RefreshEntityTerrainStates(worldRuntime,firstModelNode);
      FieldGrid_ApplyByteClampLookupToCells(worldRuntime->activeFactionRuntimeIndex,worldRuntime->fieldGrid);
    }
    break;
  case 4:
    GridInfluence_ClearDistanceBandsAndRefreshEntities(worldRuntime->ownerListHead);
    break;
  case 5:
    TerrainGrid_RelaxNeighborHeightsReverseWithSignGate(worldRuntime->fieldGrid);
    break;
  case 6:
    AiFactionRuntime_RebuildPlanningCapacityState();
    break;
  case 7:
    /* occupancy rebuild: clear the mask bits, let every entity mark its cells, then refresh their terrain state */
    worldNode = worldRuntime->ownerListHead;
    FieldGrid_ClearOccupancyMaskBits0To6AllCells(worldRuntime->fieldGrid);
    /* open-thandor: mod sandkasten "alles_sehen" reveals the whole map as for an ended local faction */
    if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_LOCAL_FACTION_ENDED) || Sandbox_SeesAll()) {
      FieldGrid_SetOccupancyMaskByteBit0AllCells(worldRuntime->activeFactionRuntimeIndex,worldRuntime->fieldGrid);
    }
    if (worldNode != nullptr) {
      static std::vector<WorldOwnerListNode *> s_occModels;
      s_occModels.clear();
      for (; worldNode != nullptr; worldNode = worldNode->nextNode) {
        if (worldNode->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
          s_occModels.push_back(worldNode);
        }
      }
      const uint32_t modelCount = static_cast<uint32_t>(s_occModels.size());
      WorldOwnerListNode **const models = s_occModels.data();
      /* All model LOS + occupancy walks use thread_local scan state and atomic_ref::fetch_or -> 100% bit-exact */
      thandor::ParallelFor(modelCount, 12u, [worldRuntime, models](uint32_t begin, uint32_t end) {
        for (uint32_t i = begin; i < end; i++) {
          (*(&g_RuntimeMaintenanceCallbackPhases.occupancyRebuild.army)[WORLD_OWNER_RUNTIME_MODEL])(worldRuntime,
                                                                                                   models[i]);
        }
      });
      InGameTick_RefreshEntityTerrainStates(worldRuntime,static_cast<ModelRuntimeNode *>(worldRuntime->ownerListHead));
      FieldGrid_ApplyByteClampLookupToCells(worldRuntime->activeFactionRuntimeIndex,worldRuntime->fieldGrid);
      GridScratch_PropagateFieldOccupancyMaskNeighborhood(worldRuntime->fieldGrid);
    }
    break;
  }
}

/* Full simulation step (steps 3-5 of InGameRuntime_UpdateSimulationAndNetworkTick): advances simulationTick, updates
   every entity, every 20 steps the scripted conditions, then the world job of this step. */
static void InGameTick_RunSimulationStep(InGameRuntimeRoot *inGameRoot)

{
  uint32_t tickPhase;
  WorldRuntimeContext *worldRuntime;
  WorldOwnerListNode *worldNode;

  DebugHook_SimulationStepBegin();
  g_GameFactionRuntimeImage.tail.simulationTick++;
  /* open-thandor: the AI game clock of the improved AI / repairs / grace period (game ticks, saved) */
  AiImproved_OnSimulationStep((uint32_t)g_InGameSimulationStepTicks);
  worldRuntime = &inGameRoot->worldRuntime;
  /* Build live O(1) spatial model index BEFORE evade and keep it active through WorldJob (AI placement):
     enables ArmyEvade_OccupiedByOtherMobile, placement probes, collision, combat targeting, and raycasts. */
  thandor::SpatialGrid_BeginStep(worldRuntime);
  /* open-thandor: the units that were asked to make way last step step aside now (gameplay/army/evade.h) */
  ArmyEvade_OnSimulationStep((uint32_t)g_InGameSimulationStepTicks,worldRuntime);
  /* open-thandor: the player's stock line of the action record every five minutes (gameplay/session/player_record.h) */
  PlayerRecord_OnSimulationStep();
  /* open-thandor: mod sandkasten - research, peace, the stock top-up and the faction switch (gameplay/sandbox) */
  Sandbox_OnSimulationStep();
  /* open-thandor v18 (ki.ini "gegenseite"): the start message and the camera on the own base */
  EnemySide_OnSimulationStep();
  tickPhase = g_GameFactionRuntimeImage.tail.simulationTick & 7;
  /* per-entity update of every model, shot and effect, dispatched by owner class */
  for (worldNode = worldRuntime->ownerListHead; worldNode != nullptr; worldNode = worldNode->nextNode) {
    (*(&g_RuntimeMaintenanceCallbackPhases.primaryUpdate.army)[worldNode->ownerClassId])(worldRuntime,worldNode);
    if (worldNode->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
      thandor::SpatialGrid_SyncNode(worldNode);
    }
  }
  if (g_GameFactionRuntimeImage.tail.simulationTick % 20 == 0) {
    InGameConditionRuntime_UpdateScheduledRecords();
  }
  InGameTick_RunWorldJob(inGameRoot,tickPhase);
  thandor::SpatialGrid_EndStep();
  DebugHook_SimulationStepEnd();
}

/* Reduced update while UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE (0x04) is set; it also runs while
   paused. Every second step it re-seats every model on the terrain, and every 16th step it refreshes either the
   influence distance bands or the terrain/runtime classification masks. */
static void InGameTick_RunReducedUpdate(InGameRuntimeRoot *inGameRoot)

{
  ModelRuntimeNode *modelNode;
  ModelDefinition *modelDefinition;

  modelNode = static_cast<ModelRuntimeNode *>((inGameRoot->worldRuntime).ownerListHead);
  g_GameFactionRuntimeImage.tail.simulationTick++;
  if ((g_GameFactionRuntimeImage.tail.simulationTick & 1) != 0) {
    return;
  }
  for (; modelNode != nullptr; modelNode = static_cast<ModelRuntimeNode *>((modelNode->common).nextNode)) {
    if (modelNode->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
      modelDefinition = (((modelNode->runtimePayload).modelRuntime)->definitionOrSavedId).runtimeDefinition;
      g_ArmyPlacementContactKindDispatchTable.callbacks[modelDefinition->placementContactKindIndex]
                (modelDefinition->placementHeightOffsetQ12,
                 (modelNode->worldTransform).translation.y,
                 (modelNode->worldTransform).translation.x,modelNode,
                 &inGameRoot->worldRuntime);
      ModelNodeRuntime_RebuildTransformsFromRoot(modelNode);
    }
  }
  if ((g_GameFactionRuntimeImage.tail.simulationTick & INGAME_REDUCED_GRID_REFRESH_TICK_MASK) == 0) {
    if ((g_GameFactionRuntimeImage.tail.simulationTick & 2) == 0) {
      GridInfluence_ClearDistanceBandsAndRefreshEntities((inGameRoot->worldRuntime).ownerListHead);
    }
    else {
      GridScratch_RebuildTerrainAndRuntimeClassificationMasks(&inGameRoot->worldRuntime);
    }
  }
}

/* Time lapse (gameplay/session/tick.h). */
static constexpr uint32_t TIME_LAPSE_FACTORS[] = {1,2,3,4,5,10,20};
static uint32_t s_timeLapseStage = 0;
/* Smooth sub-frame pacing accumulator for single-player time lapse (microseconds): distributes extra steps
   evenly across display frames instead of bursting 20 steps into one 30 ms freeze every 48 ms. */
static bool s_timeLapseClockValid = false;
static std::chrono::steady_clock::time_point s_timeLapseLastClock;
static int64_t s_timeLapseAccumUs = 0;

static void TimeLapse_ResetPacer()
{
  s_timeLapseClockValid = false;
  s_timeLapseAccumUs = 0;
}

uint32_t TimeLapse_Factor()
{
  return AiImproved_TimeLapseActive() ? TIME_LAPSE_FACTORS[s_timeLapseStage] : 1;
}

void TimeLapse_OnSessionStart()
{
  s_timeLapseStage = 0;
  TimeLapse_ResetPacer();
}

bool TimeLapse_Change(int direction)
{
  if (!AiImproved_TimeLapseActive()) {
    return false;
  }
  /* a longer step can only be left over from before the mod was switched on: back to the normal one */
  if (g_InGameSimulationStepTicks > 1) {
    InGameCommand_Issue<InGameSimulationSpeed_AdjustPlayerAndRecomputeMinimumTicks>(0,0,1 - (int)g_InGameSimulationStepTicks);
  }
  if (direction == 0) {
    s_timeLapseStage = 0;
  }
  else if (direction > 0 && s_timeLapseStage + 1 < std::size(TIME_LAPSE_FACTORS)) {
    s_timeLapseStage++;
  }
  else if (direction < 0 && s_timeLapseStage != 0) {
    s_timeLapseStage--;
  }
  TimeLapse_ResetPacer();
  AiImproved_ShowTimeLapse(TimeLapse_Factor());
  PlayerRecord_OnTimeLapse(TimeLapse_Factor());
  return true;
}

/* One due step: recorder, tick counter, the reduced or the full update. False when the recorder holds it back. */
static bool InGameTick_RunDueStep(InGameRuntimeRoot *inGameRoot)
{
  /* open-thandor: the game recorder records the step, or plays the recorded events up to it */
  if (g_GameRecorderActive && !GameRecorder_BeforeStep()) {
    return false;
  }
  g_SessionNetworkTickCounter++;
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE)) {
    InGameTick_RunReducedUpdate(inGameRoot);
  }
  else if (!Any(g_UiCommandRuntimeFlags &
           (UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS | UI_COMMAND_RUNTIME_FLAG_PAUSED))) {
    InGameTick_RunSimulationStep(inGameRoot);
  }
  if (g_GameRecorderActive) {
    GameRecorder_AfterStep();
  }
  return true;
}

/* The further steps of the time lapse after the due one. Any step can pause or end the game, so the flags are
   read again before each. */
static void InGameTick_RunTimeLapseSteps(InGameRuntimeRoot *inGameRoot)
{
  const uint32_t factor = TimeLapse_Factor();
  const auto start = std::chrono::steady_clock::now();
  for (uint32_t step = 1; step < factor; step++) {
    if (Any(g_UiCommandRuntimeFlags &
            (UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE | UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS |
             UI_COMMAND_RUNTIME_FLAG_PAUSED | UI_COMMAND_RUNTIME_FLAG_END_MOVIE_PENDING |
             UI_COMMAND_RUNTIME_FLAG_SESSION_CLOSED | UI_COMMAND_RUNTIME_FLAG_LOCAL_PLAYER_LEFT)) ||
        std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(TIME_LAPSE_BUDGET_MS) ||
        !InGameTick_RunDueStep(inGameRoot)) {
      return;
    }
  }
}

/* One simulation step of the running game: the heart of the game loop. It is not called from a fixed place in
   the frame; the UI runtime calls it as its synchronization hook (UiRuntime_SetSynchronizationHooks) every time
   it releases the in-game tick lock, and the loading loops and movie playback call it directly. Pacing therefore
   happens here: the call is ignored while the lock is held, while the simulation is more than two steps ahead of
   the renderer (g_InGamePendingSimulationTicks, two are consumed per drawn frame) and until the 80 Hz periodic
   timer has counted g_InGameNetworkTickCountdown down to zero (at most 20 steps per second).

   Order of one step:
   1. Network lockstep (every g_SessionNetworkTickInterval steps is an interval boundary):
      - host: takes in the peers' command submissions (FrontendTransfer_HostHandleCommandSubmitOrWaitAck),
        broadcasts the collected command batch once every peer has submitted (at the boundary it waits for
        the peers until then) and at the boundary executes the staged batch
        (FrontendTransfer_DispatchStagedCommandRecords: player commands take effect here);
      - client: at the boundary waits for the host's batch and executes it
        (FrontendNetwork_HandleCommandBatchAndPlayerTimeout);
      - single player: only the timer pacing. A step that has to wait returns before anything below.
   2. Nothing more while the session waits for players or is paused (UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS,
      UI_COMMAND_RUNTIME_FLAG_PAUSED); otherwise simulationTick is advanced.
   3. Per-entity update: every node of the world owner list (models = units and buildings, shots, effects)
      is dispatched through g_RuntimeMaintenanceCallbackPhases.primaryUpdate[ownerClassId]
      (ArmyRuntimeMaintenance_UpdateHierarchyAiAndTimers, ShotModelRuntimeMaintenance_UpdateProjectile...,
      EffectModelRuntimeMaintenance_UpdateLifecycle...): unit hierarchy, AI and timers, projectile motion and
      hits, effect lifetimes.
   4. Every 20 steps: the level's scripted conditions and end triggers
      (InGameConditionRuntime_UpdateScheduledRecords).
   5. One of eight world jobs by simulationTick & 7, so each runs every 8th step:
      0 faction economy (resources, energy), faction metric cache, technology sync, terrain lighting;
      1 and 5 terrain height relaxation (forward / reverse); 2 and 6 faction AI planning;
      3 field-grid clamp and per-entity terrain state (terrainStateRefresh callbacks);
      4 influence distance bands; 7 occupancy rebuild (occupancyRebuild and terrainStateRefresh callbacks).
   While g_UiCommandRuntimeFlags bit 2 (0x04, origin not identified) is set, steps 2-5 are replaced by a
   reduced update that ignores pause and only
   re-seats every model on the terrain every second step (g_ArmyPlacementContactKindDispatchTable) and refreshes
   the influence / classification grids every 16th step.
*/
void InGameRuntime_UpdateSimulationAndNetworkTick()

{
  bool lockAlreadyHeld;
  bool stepDue;
  InGameRuntimeRoot *inGameRoot;

  lockAlreadyHeld = g_SpinLockTryAcquire(&g_InGameStateTickSpinLock);
  inGameRoot = g_InGameRuntimeRoot;
  if (lockAlreadyHeld) {
    return;
  }
  if (g_GameRecorderLoading) {
    /* open-thandor: no steps while the game recorder loads its checkpoint (gameplay/replay/runtime.h) */
    g_SpinLockRelease(&g_InGameStateTickSpinLock);
    return;
  }
  if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS)) {
    /* do not run ahead of the renderer by more than a few steps */
    if (2 < (int)g_InGamePendingSimulationTicks) {
      g_SpinLockRelease(&g_InGameStateTickSpinLock);
      return;
    }
  }
  const bool isLocalSinglePlayer = (g_SessionNetworkRoleFlags == SESSION_NETWORK_ROLE_LOCAL);
  const uint32_t timeLapseFactor = TimeLapse_Factor();
  const bool pausedOrBusy = Any(g_UiCommandRuntimeFlags &
                                (UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE |
                                 UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS | UI_COMMAND_RUNTIME_FLAG_PAUSED |
                                 UI_COMMAND_RUNTIME_FLAG_END_MOVIE_PENDING | UI_COMMAND_RUNTIME_FLAG_SESSION_CLOSED |
                                 UI_COMMAND_RUNTIME_FLAG_LOCAL_PLAYER_LEFT));

  /* Smooth sub-frame time-lapse pacing for local single-player (x2..x20):
     runs evenly spaced simulation steps across display frames within a tight per-frame budget
     instead of stalling for 30 ms every 48 ms. */
  if (isLocalSinglePlayer && (timeLapseFactor > 1u) && !g_GameRecorderActive && !pausedOrBusy) {
    const auto now = std::chrono::steady_clock::now();
    /* Base step period is 4 * 12 ms = 48,000 us (matches 80 Hz truncated timer); divide by factor. */
    const int64_t stepPeriodUs = 48000 / static_cast<int64_t>(timeLapseFactor);
    if (!s_timeLapseClockValid) {
      s_timeLapseClockValid = true;
      s_timeLapseLastClock = now;
      s_timeLapseAccumUs = stepPeriodUs; /* run first step right away when switching speeds */
    }
    else {
      const int64_t deltaUs =
          std::chrono::duration_cast<std::chrono::microseconds>(now - s_timeLapseLastClock).count();
      s_timeLapseLastClock = now;
      if (deltaUs > 0) {
        s_timeLapseAccumUs += (deltaUs < 100000) ? deltaUs : 100000;
      }
    }
    if (s_timeLapseAccumUs < stepPeriodUs) {
      g_SpinLockRelease(&g_InGameStateTickSpinLock);
      return;
    }
    const int64_t frameBudgetUs = (timeLapseFactor >= 10u) ? 8500 : 6000;
    const auto batchStart = std::chrono::steady_clock::now();
    uint32_t stepsRan = 0;
    while (s_timeLapseAccumUs >= stepPeriodUs) {
      if ((stepsRan > 0u) &&
          (Any(g_UiCommandRuntimeFlags &
               (UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE | UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS |
                UI_COMMAND_RUNTIME_FLAG_PAUSED | UI_COMMAND_RUNTIME_FLAG_END_MOVIE_PENDING |
                UI_COMMAND_RUNTIME_FLAG_SESSION_CLOSED | UI_COMMAND_RUNTIME_FLAG_LOCAL_PLAYER_LEFT)) ||
           std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - batchStart)
                   .count() >= frameBudgetUs)) {
        break;
      }
      s_timeLapseAccumUs -= stepPeriodUs;
      if (!InGameTick_RunDueStep(inGameRoot)) {
        break;
      }
      stepsRan++;
    }
    /* Cap excess debt so heavy battles never spiral */
    const int64_t maxDebtUs = stepPeriodUs * 4;
    if (s_timeLapseAccumUs > maxDebtUs) {
      s_timeLapseAccumUs = maxDebtUs;
    }
    if (stepsRan > 0u) {
      InGameTick_NetworkTickCountdown().store(INGAME_TIMER_TICKS_PER_SIMULATION_STEP,std::memory_order_relaxed);
      /* Block redundant mid-render ticks for this frame; next frame subtracts 2 (3 -> 1 <= 2). */
      g_InGamePendingSimulationTicks = 3;
    }
    g_SpinLockRelease(&g_InGameStateTickSpinLock);
    return;
  }

  TimeLapse_ResetPacer();
  DebugHook_ProfileEnter(DEBUG_PROFILE_LOCKSTEP);
  if (g_GameRecorderActive && GameRecorder_StepsUnpaced()) {
    stepDue = true; /* open-thandor: a playback with OPEN_THANDOR_REPLAY_FAST=1 does not wait for the timer */
  }
  else if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_CLIENT) == SESSION_NETWORK_ROLE_LOCAL) {
    stepDue = InGameTick_RunHostOrLocalLockstep();
  }
  else {
    stepDue = InGameTick_RunClientLockstep();
  }
  DebugHook_ProfileLeave(DEBUG_PROFILE_LOCKSTEP);
  if (!stepDue) {
    g_SpinLockRelease(&g_InGameStateTickSpinLock);
    return;
  }
  if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS)) {
    if (isLocalSinglePlayer && !(g_GameRecorderActive && GameRecorder_StepsUnpaced())) {
      /* At most one due step per rendered frame in local single-player: prevents mid-render simulation tearing
         and double-burst stalls when a heavy step exceeds 48 ms. */
      g_InGamePendingSimulationTicks = 3;
    }
    else {
      g_InGamePendingSimulationTicks++;
    }
  }
  if (InGameTick_RunDueStep(inGameRoot)) {
    if (!isLocalSinglePlayer || g_GameRecorderActive) {
      InGameTick_RunTimeLapseSteps(inGameRoot);
    }
    else if (InGameTick_NetworkTickCountdown().load(std::memory_order_relaxed) == 0u) {
      /* Prevent immediate double-burst if a single heavy tick lasted longer than 48 ms */
      InGameTick_NetworkTickCountdown().store(INGAME_TIMER_TICKS_PER_SIMULATION_STEP,std::memory_order_relaxed);
    }
  }
  g_SpinLockRelease(&g_InGameStateTickSpinLock);
}
