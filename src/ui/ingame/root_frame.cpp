/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/ui/ingame/root_frame.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <thandor/ui/ingame/root_frame.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/assets/text/richtext.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/platform/debug/hooks.h>
#include <thandor/ui/ingame/damage_flap.h>
#include <thandor/ui/ingame/hud.h>
#include <thandor/ui/ingame/treaty_icon_core.h>
#include <thandor/ui/core/key_bindings.h>
#include <thandor/ui/core/key_bindings_panel.h>

/* Module data. */

THANDOR_ALIGN(16) UiRootCallbacks g_InGameUiRootCallbacks = {
    .frameUpdate = UI_SLOT(InGameUiRoot_UpdateFrame),
    .keyboardFallback = UI_SLOT(InGameHotkeys_DispatchCommandByFlags)};

SoundVoice *g_InGameActiveEffectVoice = nullptr;

uint32_t g_InGameEffectsEnabled = 0;

SoundVoice *g_InGameActiveMusicVoice = nullptr;

uint32_t g_InGameMusicNextTrackCountdown = 0;

/* 8 code units in the original ("9999:59" plus the terminator); open-thandor keeps 16 more in front for the grace
   period's colour command and its "F" (InGameUiRoot_WriteCountdownSeconds) */
uint16_t g_InGameCountdownTextUtf16[24] = {};

/* The largest countdown the minutes:seconds part holds: "9999:59" plus the terminator. */
#define INGAME_COUNTDOWN_MAX_SECONDS (9999u * 60u + 59u)

/* Placement overlay: grey the field and mark where the pending army asset fits; refreshed every 8th simulation
   tick, removed once the placement ends. */
static void InGameUiRoot_UpdatePlacementOverlay(InGameRuntimeRootFrameView *inGameRoot)

{
  if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PLACEMENT_OVERLAY_SHOWN)) {
    if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PLACEMENT_PENDING)) {
      g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags | UI_COMMAND_RUNTIME_FLAG_PLACEMENT_OVERLAY_SHOWN;
      FieldGrid_SetAllCellOverlayColors(INGAME_PLACEMENT_OVERLAY_ARGB,(inGameRoot->worldRuntime).fieldGrid);
      WorldRuntime_EmitModelDefinitionOverlayForMatchingEntries
                (THANDOR_PTR(g_InGamePendingPlacementArmyAsset),&inGameRoot->worldRuntime);
    }
  }
  else if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PLACEMENT_PENDING)) {
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags & ~UI_COMMAND_RUNTIME_FLAG_PLACEMENT_OVERLAY_SHOWN;
    FieldGrid_SetAllCellOverlayColors(ARGB8888_OPAQUE_WHITE,(inGameRoot->worldRuntime).fieldGrid);
  }
  else if ((g_GameFactionRuntimeImage.tail.simulationTick & 7) == 0) {
    FieldGrid_SetAllCellOverlayColors(INGAME_PLACEMENT_OVERLAY_ARGB,(inGameRoot->worldRuntime).fieldGrid);
    WorldRuntime_EmitModelDefinitionOverlayForMatchingEntries
              (THANDOR_PTR(g_InGamePendingPlacementArmyAsset),&inGameRoot->worldRuntime);
  }
}

/* Keeps the camera target within 16 cells of the field: clamps the grid position, converts it back to world
   coordinates and moves target and camera by the difference. */
static void InGameUiRoot_KeepCameraTargetNearField(InGameRuntimeRootFrameView *inGameRoot)

{
  WorldRuntimeContext *worldRuntime;
  WorldMotionState *cameraMotion;
  FieldGridAsset *cameraFieldGrid;
  FieldGridCoordinates targetGridPosition;
  int64_t projectedProduct;
  int targetColumnQ12;
  int targetRowQ12;
  int gridColumn;
  int gridRow;
  int outOfBoundsAxisCount;
  int deltaX;
  int deltaY;

  worldRuntime = &inGameRoot->worldRuntime;
  cameraMotion = &worldRuntime->motion;
  cameraFieldGrid = worldRuntime->fieldGrid;
  outOfBoundsAxisCount = 0;
  targetGridPosition = FieldGrid_WorldToGridQ12(cameraMotion->targetPositionYQ12,cameraMotion->targetPositionXQ12);
  targetRowQ12 = targetGridPosition.rowQ12;
  targetColumnQ12 = targetGridPosition.columnQ12;
  gridColumn = (targetColumnQ12 >> Q12_SHIFT) - 8;
  gridRow = (targetRowQ12 >> Q12_SHIFT) - 8;
  if (gridColumn < -16) {
    targetColumnQ12 = -8 * Q12_ONE;
    outOfBoundsAxisCount = 1;
  }
  else if ((int)cameraFieldGrid->gridWidth < gridColumn) {
    outOfBoundsAxisCount = 1;
    targetColumnQ12 = (cameraFieldGrid->gridWidth + 8) * Q12_ONE;
  }
  if (gridRow < -16) {
    targetRowQ12 = -8 * Q12_ONE;
    outOfBoundsAxisCount++;
  }
  else if ((int)cameraFieldGrid->gridHeight < gridRow) {
    outOfBoundsAxisCount++;
    targetRowQ12 = (cameraFieldGrid->gridHeight + 8) * Q12_ONE;
  }
  if (outOfBoundsAxisCount != 0) {
    projectedProduct = (int64_t)(targetRowQ12 + targetColumnQ12 * 2) * FIELD_GRID_WORLD_COLUMN_STEP_X;
    deltaX = FIXED_PRODUCT_SHR(projectedProduct,13) - cameraMotion->targetPositionXQ12;
    deltaY = FIXED_PRODUCT_SHR(((int64_t)targetRowQ12 * -1999),Q12_SHIFT) - cameraMotion->targetPositionYQ12;
    cameraMotion->targetPositionXQ12 = cameraMotion->targetPositionXQ12 + deltaX;
    cameraMotion->targetPositionYQ12 = cameraMotion->targetPositionYQ12 + deltaY;
    cameraMotion->positionXQ12 = cameraMotion->positionXQ12 + deltaX;
    cameraMotion->positionYQ12 = cameraMotion->positionYQ12 + deltaY;
    WorldRuntime_ClearFieldGridDirtyFlag(worldRuntime);
  }
}

/* Ambient effect sounds (only called with the effects sound option on). Every 8th frame the spatial sound gains of
   all world objects are recomputed. g_InGameEffectsEnabled counts frames until the next ambient effect sound: at 0
   it waits for the current one to end and starts a new delay of 1..64 frames; when it counts down to 0 one of the
   four level effects plays. */
static void InGameUiRoot_UpdateEffectSounds
          (InGameRuntimeRootFrameView *inGameRoot,InGamePresentationTick currentPresentationTick)

{
  WorldRuntimeContext *worldRuntime;
  WorldOwnerListNode *ownerNode;
  uint32_t randomValue;
  uint32_t effectsGain;
  SoundVoice *playedVoice;

  worldRuntime = &inGameRoot->worldRuntime;
  if ((currentPresentationTick & 7) == 0) {
    SpatialSoundPool_ClearDesiredGains();
    for (ownerNode = worldRuntime->ownerListHead; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
      /* the callback of the node's owner class (model, shot or effect) */
      (*(&g_RuntimeMaintenanceCallbackPhases.audioRefresh.army)[ownerNode->ownerClassId])(worldRuntime,ownerNode);
    }
    SpatialSoundPool_ApplyDesiredGains();
    InGameSelectionDetailPanel_Rebuild();
  }
  if (g_InGameEffectsEnabled == 0) {
    if (g_SoundIsVoiceFinished(g_InGameActiveEffectVoice)) {
      g_InGameActiveEffectVoice = nullptr;
      randomValue = Random_NextPrimary();
      g_InGameEffectsEnabled = (randomValue & INGAME_AMBIENT_SOUND_DELAY_MASK) + 1;
    }
  }
  else {
    g_InGameEffectsEnabled--;
    if (g_InGameEffectsEnabled == 0) {
      effectsGain = PersistentSettings_Read(PERSISTENT_DEFAULT_GAIN_Q15,PERSISTENT_SETTING_EFFECTS_GAIN);
      randomValue = Random_NextPrimary();
      if (g_SoundPlayOneShot
                    (effectsGain,effectsGain,
                     g_InGameLevelEffectVoiceSets[randomValue & 3],&playedVoice)) {
        g_InGameActiveEffectVoice = playedVoice;
      }
    }
  }
}

/* Music (with the music sound option on): same delay scheme as the ambient effect sounds, then the best-suited of
   the four level tracks plays; nothing plays when no track scores above 0. */
static void InGameUiRoot_UpdateMusic(WorldRuntimeContext *worldRuntime)

{
  PersistentSoundOptionFlags soundOptionFlags;
  InGameLevelConditionStorage *levelConditionStorage;
  uint32_t randomValue;
  uint32_t trackIndex;
  uint32_t trackScore;
  uint32_t bestTrackIndex;
  uint32_t bestTrackScore;
  uint32_t musicGain;
  LevelMusicSampleNumber selectedMusicTrackId;
  SoundVoice *playedVoice;

  soundOptionFlags = PersistentSettings_ReadSoundOptions();
  levelConditionStorage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  if (!Any(soundOptionFlags & PERSISTENT_SOUND_OPTION_MUSIC)) {
    return;
  }
  if (g_InGameMusicNextTrackCountdown == 0) {
    if (g_SoundIsVoiceFinished(g_InGameActiveMusicVoice)) {
      g_InGameActiveMusicVoice = nullptr;
      randomValue = Random_NextPrimary();
      g_InGameMusicNextTrackCountdown = (randomValue & INGAME_AMBIENT_SOUND_DELAY_MASK) + 1;
    }
    return;
  }
  g_InGameMusicNextTrackCountdown--;
  if (g_InGameMusicNextTrackCountdown != 0) {
    return;
  }
  bestTrackScore = 0;
  bestTrackIndex = 0;
  for (trackIndex = 0; trackIndex < 4; trackIndex++) {
    trackScore = InGameMusic_ComputeTrackSuitabilityScore
                      ((levelConditionStorage->levelImage).worldSettings.musicSampleNumbers[trackIndex],worldRuntime);
    if ((int)bestTrackScore < (int)trackScore) {
      bestTrackIndex = trackIndex;
      bestTrackScore = trackScore;
    }
  }
  if (bestTrackScore != 0) {
    selectedMusicTrackId = (levelConditionStorage->levelImage).worldSettings.musicSampleNumbers[bestTrackIndex];
    musicGain = PersistentSettings_Read(PERSISTENT_DEFAULT_GAIN_Q15,PERSISTENT_SETTING_MUSIC_GAIN);
    g_EndGameResultsCurrentMusicTrackId = selectedMusicTrackId;
    if (g_SoundPlayOneShot
                  (musicGain,musicGain,g_InGameLevelMusicVoiceSets[bestTrackIndex],
                   &playedVoice)) {
      g_InGameActiveMusicVoice = playedVoice;
    }
  }
}

/* Camera keys, polled while held (KeyBindings_HeldDown of the ten camera actions; the defaults: arrows scroll by the
   configured step, Page Up/Down tilt, Insert/Delete rotate, Home/End zoom, the numpad digits give the same keys)
   (0x400 = 1/64 turn, 0x800 = 0.5 in Q12). */
static void InGameUiRoot_ApplyCameraKeys(InGameRuntimeRootFrameView *inGameRoot)

{
  WorldRuntimeContext *worldRuntime;
  WorldMotionState *cameraMotion;
  uint32_t scrollStep;
  AngleTurn32 clampedPitchAngle;
  UQ12 clampedTargetDistance;

  worldRuntime = &inGameRoot->worldRuntime;
  cameraMotion = &worldRuntime->motion;
  if (KeyBindings_HeldDown(KeyAction::CameraLeft)) {
    scrollStep = PersistentSettings_Read(PERSISTENT_DEFAULT_CAMERA_SCROLL_STEP,PERSISTENT_SETTING_CAMERA_SCROLL_STEP);
    WorldRuntime_TranslateCameraByScreenDelta(0,-scrollStep,worldRuntime);
    WorldRuntime_RecomputeMotionEndpointAgainstFieldSurface(worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraRight)) {
    scrollStep = PersistentSettings_Read(PERSISTENT_DEFAULT_CAMERA_SCROLL_STEP,PERSISTENT_SETTING_CAMERA_SCROLL_STEP);
    WorldRuntime_TranslateCameraByScreenDelta(0,scrollStep,worldRuntime);
    WorldRuntime_RecomputeMotionEndpointAgainstFieldSurface(worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraUp)) {
    scrollStep = PersistentSettings_Read(PERSISTENT_DEFAULT_CAMERA_SCROLL_STEP,PERSISTENT_SETTING_CAMERA_SCROLL_STEP);
    WorldRuntime_TranslateCameraByScreenDelta(-scrollStep,0,worldRuntime);
    WorldRuntime_RecomputeMotionEndpointAgainstFieldSurface(worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraDown)) {
    scrollStep = PersistentSettings_Read(PERSISTENT_DEFAULT_CAMERA_SCROLL_STEP,PERSISTENT_SETTING_CAMERA_SCROLL_STEP);
    WorldRuntime_TranslateCameraByScreenDelta(scrollStep,0,worldRuntime);
    WorldRuntime_RecomputeMotionEndpointAgainstFieldSurface(worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraTiltMinus)) {
    clampedPitchAngle = cameraMotion->pitchAngle - INGAME_CAMERA_KEY_ANGLE_STEP;
    if ((int)clampedPitchAngle < (int)cameraMotion->minimumPitchAngle) {
      clampedPitchAngle = cameraMotion->minimumPitchAngle;
    }
    WorldRuntime_PointCameraAtTarget
              (clampedPitchAngle,cameraMotion->headingAngle,cameraMotion->targetDistanceQ12,
               cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,cameraMotion->targetPositionXQ12,
               worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraTiltPlus)) {
    clampedPitchAngle = cameraMotion->pitchAngle + INGAME_CAMERA_KEY_ANGLE_STEP;
    if ((int)cameraMotion->maximumPitchAngle < (int)clampedPitchAngle) {
      clampedPitchAngle = cameraMotion->maximumPitchAngle;
    }
    WorldRuntime_PointCameraAtTarget
              (clampedPitchAngle,cameraMotion->headingAngle,cameraMotion->targetDistanceQ12,
               cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,cameraMotion->targetPositionXQ12,
               worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraRotateMinus)) {
    WorldRuntime_PointCameraAtTarget
              (cameraMotion->pitchAngle,
               (cameraMotion->headingAngle - INGAME_CAMERA_KEY_ANGLE_STEP) & FIXED_ANGLE16_MASK,
               cameraMotion->targetDistanceQ12,cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,
               cameraMotion->targetPositionXQ12,worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraRotatePlus)) {
    WorldRuntime_PointCameraAtTarget
              (cameraMotion->pitchAngle,
               (cameraMotion->headingAngle + INGAME_CAMERA_KEY_ANGLE_STEP) & FIXED_ANGLE16_MASK,
               cameraMotion->targetDistanceQ12,cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,
               cameraMotion->targetPositionXQ12,worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraZoomIn)) {
    clampedTargetDistance = cameraMotion->targetDistanceQ12 - INGAME_CAMERA_KEY_DISTANCE_STEP_Q12;
    if ((int)clampedTargetDistance < (int)worldRuntime->minimumCameraDistanceQ12) {
      clampedTargetDistance = worldRuntime->minimumCameraDistanceQ12;
    }
    WorldRuntime_PointCameraAtTarget
              (cameraMotion->pitchAngle,cameraMotion->headingAngle,clampedTargetDistance,
               cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,cameraMotion->targetPositionXQ12,
               worldRuntime);
  }
  if (KeyBindings_HeldDown(KeyAction::CameraZoomOut)) {
    clampedTargetDistance = cameraMotion->targetDistanceQ12 + INGAME_CAMERA_KEY_DISTANCE_STEP_Q12;
    if ((int)worldRuntime->maximumCameraDistanceQ12 < (int)clampedTargetDistance) {
      clampedTargetDistance = worldRuntime->maximumCameraDistanceQ12;
    }
    WorldRuntime_PointCameraAtTarget
              (cameraMotion->pitchAngle,cameraMotion->headingAngle,clampedTargetDistance,
               cameraMotion->targetPositionZQ12,cameraMotion->targetPositionYQ12,cameraMotion->targetPositionXQ12,
               worldRuntime);
  }
}

/* Colour of the grace period's countdown (green: peace), ARGB. */
static constexpr uint32_t INGAME_GRACE_COUNTDOWN_ARGB = 0xFF60E060u;

/* Writes secondsLeft into the countdown text as minutes:seconds. graceperiod (the improved AI's grace period, the
   user's wish of 16.11.2026): in green and with an "F" (Friedenszeit) in front, so it is not taken for a mission
   countdown - a literal colour command (RICHTEXT_OP_LITERAL_COLOR: the colour's bytes lowest first, each byte as two
   hex digits, high digit first) and "F " before the time (the "F " left out again since v18d). */
/* v17i (the user's wish of 19.11.2026): with factionIndex 1..7 the counter takes that faction's colour, the colour
   command that opens its colour name text (TEXT_ID_FACTION_NAME_BASE + colorIndex, as the results table reads it);
   green when there is none. */
static void InGameUiRoot_WriteCountdownSeconds(uint32_t secondsLeft,bool gracePeriod = false,int factionIndex = 0)
{
  uint16_t *textStart = g_InGameCountdownTextUtf16;
  if (gracePeriod) {
    uint16_t *cursor = g_InGameCountdownTextUtf16;
    const uint16_t *factionText = nullptr;
    if (factionIndex >= 1 && factionIndex <= 7) {
      factionText = TextResource_Resolve(g_GameFactionRuntimeImage.records[factionIndex].colorIndex +
                                         TEXT_ID_FACTION_NAME_BASE);
      if (factionText != nullptr && factionText[0] != (uint16_t)(RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_LITERAL_COLOR)) {
        factionText = nullptr;
      }
    }
    if (factionText != nullptr) {
      for (int unit = 0; unit < 9; unit++) *cursor++ = factionText[unit];
    }
    else {
      *cursor++ = (uint16_t)(RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_LITERAL_COLOR);
      for (int colourByte = 0; colourByte < 4; colourByte++) {
        const uint32_t value = (INGAME_GRACE_COUNTDOWN_ARGB >> (colourByte * 8)) & 0xFF;
        *cursor++ = (uint16_t)(value >> 4);
        *cursor++ = (uint16_t)(value & 0xF);
      }
    }
    /* v18d (the user's wish of 28.11.2026: the counter has to fit its box again, as a clock) left the "F " out;
       v18e (his next word: "das F kannst du wieder reinnehmen, nur ohne Leerzeichen"): "F" right before the time,
       which has no leading space either ("F2:04", "F9:59") */
    *cursor++ = 'F';
    char clock[16];
    TreatyIcon::FormatClock(clock,sizeof clock,secondsLeft);
    for (const char *c = clock; *c != 0; c++) *cursor++ = (uint16_t)(uint8_t)*c;
    *cursor = 0;
    return;
  }
  uint8_t *countdownText = reinterpret_cast<uint8_t *>(textStart);
  /* The original formats any operand; from 600000 seconds on the minutes need five digits and the text
     runs past the 8 units. Clamped here to 9999:59 because the operand comes from level data. */
  if (INGAME_COUNTDOWN_MAX_SECONDS < secondsLeft) {
    static bool s_countdownClampLogged = false;
    if (!s_countdownClampLogged) {
      Thandor_Log("countdown: %u seconds clamped to %u for display",secondsLeft,INGAME_COUNTDOWN_MAX_SECONDS);
      s_countdownClampLogged = true;
    }
    secondsLeft = INGAME_COUNTDOWN_MAX_SECONDS;
  }
  /* v17n (the user's wish of 22.11.2026): "F 120:00" ran past the edge of the field. The grace period shows
     hours:minutes from 10 minutes up ("F 5:00" .. "F 0:10"), below that minutes:seconds ("F 9:59"). */
  uint32_t high = secondsLeft / 60;
  uint32_t low = secondsLeft % 60;
  if (gracePeriod && secondsLeft >= 600) {
    high = secondsLeft / 3600;
    low = secondsLeft / 60 % 60;
  }
  uint32_t minutesByteLength = g_WideNumberFormatUtf16
            (WIDE_FORMAT_PAD_WITH_SPACE,0,2,1,high,reinterpret_cast<uint16_t *>(countdownText));
  *reinterpret_cast<uint16_t *>(countdownText + minutesByteLength) = ':';
  g_WideNumberFormatUtf16
            (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_PAD_WITH_ZERO,0,2,1,low,
             reinterpret_cast<uint16_t *>(countdownText + minutesByteLength + 2));
}

/* Countdown text: the first of the 64 scheduled conditions that is a running countdown shows its remaining seconds
   as minutes:seconds; without one the timer node stays hidden. Improved AI (the user's wish of 10.11.2026): with
   no countdown of the mission's own, the display shows the grace period's remaining time instead, so the player
   reads it where the timed missions show theirs. A timed mission has no grace period at all
   (AiImproved_MissionCountdownRunning), so the two never collide. */
static void InGameUiRoot_UpdateCountdownText(InGameRuntimeRootFrameView *inGameRoot)

{
  InGameConditionSchedule *schedule;
  uint8_t *countdownText;
  uint32_t conditionIndex;
  uint32_t secondsLeft;

  schedule = &g_InGameLevelRuntimeGlobalBlock.conditionStorage->schedule;
  countdownText = reinterpret_cast<uint8_t *>(g_InGameCountdownTextUtf16);
  (void)countdownText;
  inGameRoot->countdownPanelNodeFlags = inGameRoot->countdownPanelNodeFlags & ~UI_NODE_SUPPRESSED;
  for (conditionIndex = 0; conditionIndex < INGAME_SCHEDULED_CONDITION_COUNT; conditionIndex++) {
    if ((schedule->conditions[conditionIndex].statusAndKind.kind & INGAME_SCHEDULED_CONDITION_KIND_MASK) ==
        INGAME_SCHEDULED_CONDITION_COUNTDOWN_ELAPSED) {
      secondsLeft = schedule->conditions[conditionIndex].payload.operands[1];
      if (secondsLeft != 0) {
        InGameUiRoot_WriteCountdownSeconds(secondsLeft);
        return;
      }
    }
  }
  /* improved AI: the grace period in the same place */
  secondsLeft = AiImproved_GraceSecondsLeft();
  if (secondsLeft != 0) {
    /* v17i: in turn the colour of each computer faction still in its grace period; v18d (the user's wish of
       28.11.2026): ten seconds each instead of two */
    const uint32_t mask = AiImproved_GraceFactionMask();
    int factions[7];
    int count = 0;
    for (int faction = 1; faction <= 7; faction++) {
      if (mask & (1u << faction)) factions[count++] = faction;
    }
    InGameUiRoot_WriteCountdownSeconds(secondsLeft,true,TreatyIcon::TurnFaction(factions,count,secondsLeft,10));
    return;
  }
  inGameRoot->countdownPanelNodeFlags = inGameRoot->countdownPanelNodeFlags | UI_NODE_SUPPRESSED;
}

/* Frame update of the in-game UI root for the whole session: network session upkeep, the
   placement overlay, cursor frame and edge scrolling, keeping the camera target near the field, and, unless the
   interaction subsystem is active, ambient effect sounds, music selection, the camera keys, the countdown text and
   the terrain texture refresh. Nothing but the network upkeep runs while waiting for players.
*/

void InGameUiRoot_UpdateFrame(InGameRuntimeRootFrameView *inGameRoot)

{
  WorldRuntimeContext *worldRuntime;
  UiNodeBase *hoveredNode;
  uint32_t cursorFrame;
  uint32_t edgeScrollCursorFrame;
  PersistentSoundOptionFlags soundOptionFlags;
  uint32_t activePageIndex;
  InGamePresentationTick currentPresentationTick;

  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_CLIENT) == SESSION_NETWORK_ROLE_LOCAL) {
    if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_HOST) != SESSION_NETWORK_ROLE_LOCAL) {
      FrontendHostSession_TickPeerTimeoutsAndDropPlayers();
    }
  }
  else {
    FrontendClientSession_TickHostTimeout();
  }
  if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS)) {
    InGameUiRoot_UpdatePlacementOverlay(inGameRoot);
    cursorFrame = 0;
    hoveredNode = (*((inGameRoot->rootUi).base.vtable)->hitTest)
                       (g_CursorOverrideY,g_CursorOverrideX,&(inGameRoot->rootUi).base);
    if (hoveredNode != UI_NODE_NONE) { /* hit test found a node */
      cursorFrame = hoveredNode->vtable->pointerMove(g_CursorOverrideY,g_CursorOverrideX,hoveredNode);
    }
    g_GameFactionRuntimeImage.tail.presentationTick++;
    RecentTextHistory_SortAndBuildPointerList(8,&inGameRoot->recentTextHistory);
    currentPresentationTick = g_GameFactionRuntimeImage.tail.presentationTick;
    worldRuntime = &inGameRoot->worldRuntime;
    InGameHud_UpdateStatusCountersAndSessionPrompts();
    ObjectiveOverlay_Update(); /* open-thandor: the objective overlay's lines (display only, plan O5) */
    /* open-thandor v18b (ki.ini "schadensklappe"): the damage flap of the side panel (display only); cursorFrame is
       what the hovered node made of the pointer in this frame */
    DamageFlap_UpdateFrame(cursorFrame);
    /* open-thandor v18d (ki.ini "friedensvertrag"): the peace treaties of the diplomacy panel */
    InGameDiplomacyPanel_UpdatePeaceTreaties(&inGameRoot->rootUi.base);
    activePageIndex = UiPageStack_ActivePageIndex(&inGameRoot->worldViewAreaPageStack);
    /* edge scrolling only on the plain world view (no drag selection or notification jump, first page, no
       interaction node flag 8) and while cursor button bit 2 is up; its scroll-arrow frame wins over the hovered
       node's frame */
    if ((!Any(worldRuntime->runtimeFlags & (WORLD_RUNTIME_FLAG_DRAG_SELECTING | WORLD_RUNTIME_FLAG_NOTIFICATION_GOTO))) &&
        (activePageIndex == 0) && !Any(worldRuntime->interaction.nodeFlags & UI_NODE_SUPPRESSED) &&
        !Any(g_CursorButtonState & RIGHT)) {
      edgeScrollCursorFrame = WorldRuntime_ApplyEdgeScrollAndGetCursorFrame(worldRuntime);
      if (edgeScrollCursorFrame != 0) {
        cursorFrame = edgeScrollCursorFrame;
      }
    }
    g_GraphicsCursorSetFrame(cursorFrame);
    InGameUiRoot_KeepCameraTargetNearField(inGameRoot);
    if (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE)) {
      TerrainDirectionTable_AdvanceAndRebuildVectors();
      soundOptionFlags =
           PersistentSettings_ReadSoundOptions();
      if (Any(soundOptionFlags & PERSISTENT_SOUND_OPTION_EFFECTS)) {
        InGameUiRoot_UpdateEffectSounds(inGameRoot,currentPresentationTick);
      }
      InGameUiRoot_UpdateMusic(worldRuntime);
      if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PAUSED)) {
        /* paused: no camera keys, countdown or terrain refresh */
        InGameRuntime_UpdateCursorGridAndViewScaleCache();
        return;
      }
      activePageIndex = UiPageStack_ActivePageIndex(&inGameRoot->gameWindowPageStack);
      if (activePageIndex == 2) {
        InGameTechnologyPanel_Rebuild(&inGameRoot->rootUi);
      }
      InterpolationStateTable_Advance256ByTicks(g_InGameSimulationStepTicks);
      /* project change: not while the key binding panel captures a key (its keys are polled, not dispatched) */
      if (!KeyBindingsPanel_Capturing()) {
        InGameUiRoot_ApplyCameraKeys(inGameRoot);
      }
      InGameUiRoot_UpdateCountdownText(inGameRoot);
      currentPresentationTick = g_GameFactionRuntimeImage.tail.presentationTick;
    }
    if ((currentPresentationTick & 31) == 0) {
      TerrainCompositeTexture_FillPlane1();
    }
    if ((currentPresentationTick & 3) == 0) {
      TerrainCompositeTexture_RebuildPlane0();
    }
  }
  InGameRuntime_UpdateCursorGridAndViewScaleCache();
}

/* Stores the field-grid cell under the target position of the in-game world motion (the cursor/view target)
   and, unless automatic rotation or zoom is switched off in the map settings,
        copies its heading and a zoom value derived from the committed distance
   (distance * 3/128) into the in-game root's view cache.
*/
void InGameRuntime_UpdateCursorGridAndViewScaleCache()

{
  UQ12 committedDistance;
  PersistentMapMouseOptionFlags viewSettings;
  FieldGridCoordinates cursorGridPosition;
  InGameRuntimeRoot *inGameRoot;
  
  inGameRoot = g_InGameRuntimeRoot;
  cursorGridPosition = FieldGrid_WorldToGridQ12
                    ((g_InGameRuntimeRoot->worldRuntime).motion.targetPositionYQ12,
                     (g_InGameRuntimeRoot->worldRuntime).motion.targetPositionXQ12);
  inGameRoot->minimapOriginGridPosition = cursorGridPosition;
  viewSettings = PersistentSettings_ReadMapMouseOptions();
  committedDistance = (inGameRoot->worldRuntime).motion.committedDistanceQ12;
  if (!Any(viewSettings & PERSISTENT_MAP_OPTION_AUTOMATIC_ROTATION_OFF)) {
    inGameRoot->minimapRotationAngle =
         (inGameRoot->worldRuntime).motion.headingAngle;
  }
  if (!Any(viewSettings & PERSISTENT_MAP_OPTION_AUTOMATIC_ZOOM_OFF)) {
    /* high dword of distance * 0x6000000 (FIXED_MUL_HIGH) */
    inGameRoot->minimapSampleScaleQ12 =
         FIXED_MUL_HIGH((int)committedDistance,INGAME_MINIMAP_DISTANCE_SCALE_Q32);
  }
}

/* Called before the session shutdown: remembers which info text the world view shows (text resource
   0x112..0x117, cycled by the player) in the in-game template and in the frontend template's status text, so the
   choice survives the next copy of the templates.
*/
void InGameRuntime_SaveWorldViewInfoTextChoice(UiRootNode *inGameRoot)

{
  /* the text slots hold a TextResourceId (labelFlags & 0x10 clear), stored as the slot's 32 bits */
  g_InGameRuntimeDefaultImageTemplate.worldViewCyclingInfoText.text = THANDOR_PTR32_BITS(
       (TextResourceId)(uintptr_t)InGameUi_Image(inGameRoot)->worldViewCyclingInfoText.text);
  g_FrontendRootInitializationTemplate.bottomBarStatusText.text = THANDOR_PTR32_BITS(
       g_InGameRuntimeDefaultImageTemplate.worldViewCyclingInfoText.text.value);
}
