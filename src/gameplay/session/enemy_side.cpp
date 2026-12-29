/*
 * Open Thandor
 * File: src/gameplay/session/enemy_side.cpp
 * The opposing side of a campaign mission (own edition v18, not part of the original game); see
 * include/thandor/gameplay/session/enemy_side.h.
 */

#include <thandor/gameplay/session/enemy_side.h>
#include <stdio.h>
#include <string.h>
#include <thandor/thandor.h>
#include <thandor/core/settings/original_mode.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/session/enemy_side_core.h>
#include <thandor/gameplay/session/level_script.h>
#include <thandor/gameplay/session/scenario_load.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/world/camera/camera.h>

namespace {

/* what the next first simulation step has to tell (set by EnemySide_ApplyBeforeNewSession) */
enum class StartNote : uint8_t { None, Applied, NoOpponent };

StartNote s_startNote = StartNote::None;
int s_appliedFaction = 0;      /* the faction the local player got */
int s_missionFaction = 0;      /* the faction the campaign had given it (Ares) */
bool s_resourcesFromMission = false; /* its empty start resources were filled from the mission faction's */
bool s_endedWasEnemySide = false;
bool s_leaveCampaign = false;
uint32_t s_announcedRemaining = 0; /* v18c: the opponents the last "noch uebrig" message named */

bool LocalGame()
{
  return (g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) == SESSION_NETWORK_ROLE_LOCAL;
}

/* The facts of a loaded LEV image (the copy the frontend holds for the session about to start). False when its
   sizes do not hold the level script and the placement table (the level loader rejects such an image right after). */
bool ReadFacts(const LevelAssetRuntimePrefix *level,EnemySideCore::LevelFacts *facts)
{
  const uint32_t prefixByteSize = (level->header).resourceTables.runtimePrefixByteSizeAndInitialArmyPlacementOffset;
  const uint32_t imageByteSize = (level->header).common.allocationSizeBytes;
  const uint32_t placementCount = (level->header).initialArmyPlacementRecordCount;

  if (prefixByteSize < sizeof(InGameLevelConditionStorage) || prefixByteSize > imageByteSize ||
      (uint64_t)prefixByteSize + (uint64_t)placementCount * sizeof(LevelInitialArmyPlacementRecord20) > imageByteSize) {
    return false;
  }
  *facts = EnemySideCore::LevelFacts();
  for (int faction = 1; faction <= 7; faction++) {
    if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[faction] == FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
      facts->activeMask |= 1u << faction;
    }
  }
  facts->alliedGroups = (uint32_t)(level->worldSettings).relationState8FactionGroupMasks;
  facts->friendlyGroups = (uint32_t)(level->worldSettings).relationState4FactionGroupMasks;
  /* the LEV prefix is the level script storage as it is copied (campaign_level_info.cpp: file offsets equal
     struct offsets) */
  const InGameLevelConditionStorage *storage = reinterpret_cast<const InGameLevelConditionStorage *>(level);
  for (const InGameEndConditionTriggerRecord8ReferenceView &trigger : (storage->schedule).triggers) {
    if (trigger.stateFlags != INGAME_END_CONDITION_TRIGGER_NONE && trigger.factionRuntimeIndex >= 1 &&
        trigger.factionRuntimeIndex <= 7) {
      facts->triggerFactionMask |= 1u << trigger.factionRuntimeIndex;
    }
  }
  const LevelInitialArmyPlacementRecord20 *placement =
      Asset_RecordAt<LevelInitialArmyPlacementRecord20>(const_cast<LevelAssetRuntimePrefix *>(level),prefixByteSize);
  for (uint32_t index = 0; index < placementCount; index++, placement++) {
    if (placement->factionIndex >= 1 && placement->factionIndex <= 7) {
      facts->placements[placement->factionIndex]++;
    }
  }
  return true;
}

/* The local faction of the running session, 0 when there is none. */
uint32_t LocalFaction()
{
  if (g_InGameRuntimeRoot == nullptr) {
    return 0;
  }
  const uint32_t faction = (uint32_t)(g_InGameRuntimeRoot->worldRuntime).activeFactionRuntimeIndex;
  return (faction >= 1 && faction <= 7) ? faction : 0;
}

/* The faction asked for: the switch's (2..7); with "auto" the one a mission is about where that is not the one with the
   most on the map (Tritium Rot: the red party, not the yellow one); 0 = the biggest. */
int WantedFaction(const LevelAssetRuntimePrefix *level,int setting)
{
  constexpr uint32_t TITLE_TRITIUM_ROT = 72;

  if (setting >= 2) {
    return setting;
  }
  return ((uint32_t)(level->header).titleTextResourceIndex == TITLE_TRITIUM_ROT) ? 3 : 0;
}

} // namespace

int EnemySide_FactionForLevel(const LevelAssetRuntimePrefix *levelAsset)
{
  EnemySideCore::LevelFacts facts;
  const int setting = AiImproved_EnemySideSetting();
  if (setting == 0 || levelAsset == nullptr || g_FrontendLoadedCampaignAsset == nullptr || !LocalGame() ||
      g_FrontendPlayerRuntimeBlocks == nullptr || g_FrontendPlayerRuntimeBlockCount != 1 ||
      !ReadFacts(levelAsset,&facts)) {
    return 0;
  }
  const int current = (int)(g_FrontendPlayerRuntimeBlocks->factionAssignment).factionAssignmentIndex;
  if (current < 1 || current > 7 || (facts.triggerFactionMask & (1u << current)) == 0) {
    return 0;
  }
  return EnemySideCore::Choose(facts,WantedFaction(levelAsset,setting));
}

void EnemySide_ApplyBeforeNewSession(LevelAssetRuntimePrefix *levelAsset)
{
  EnemySideCore::LevelFacts facts;

  s_startNote = StartNote::None;
  s_appliedFaction = 0;
  s_missionFaction = 0;
  s_resourcesFromMission = false;
  s_announcedRemaining = 0;
  const int setting = AiImproved_EnemySideSetting();
  if (setting == 0 || levelAsset == nullptr || g_FrontendLoadedCampaignAsset == nullptr || !LocalGame() ||
      g_FrontendPlayerRuntimeBlocks == nullptr || g_FrontendPlayerRuntimeBlockCount != 1) {
    return;
  }
  if (!ReadFacts(levelAsset,&facts)) {
    Thandor_Log("Gegenseite: Leveldaten nicht lesbar, du spielst wie sonst");
    return;
  }
  FrontendPlayerRuntimeRecord *player = g_FrontendPlayerRuntimeBlocks;
  const int current = (int)(player->factionAssignment).factionAssignmentIndex;
  /* only away from a faction the mission is written for (the campaign gives a single player faction 1) */
  if (current < 1 || current > 7 || (facts.triggerFactionMask & (1u << current)) == 0) {
    return;
  }
  const int chosen = EnemySideCore::Choose(facts,WantedFaction(levelAsset,setting));
  Thandor_Log("Gegenseite: Parteien aktiv %02x, mit Endbedingung %02x, Seite der Mission %02x, waehlbar %02x; "
              "Startobjekte 1..7: %u %u %u %u %u %u %u; Einstellung %d -> Partei %d",
              facts.activeMask,facts.triggerFactionMask,EnemySideCore::MissionSide(facts),
              EnemySideCore::Candidates(facts),facts.placements[1],facts.placements[2],facts.placements[3],
              facts.placements[4],facts.placements[5],facts.placements[6],facts.placements[7],setting,chosen);
  if (chosen == 0) {
    s_startNote = StartNote::NoOpponent;
    return;
  }
  /* the start camera: an opponent's slot is empty in most campaign levels (level_format.md: unused slots are all
     zero) - then the mission faction's angles and distance, and the first step points it at the own base */
  LevelPlayerSlotRecord *ownSlot = &levelAsset->playerSlots[chosen - 1];
  const LevelPlayerSlotRecord *missionSlot = &levelAsset->playerSlots[current - 1];
  if (ownSlot->startCameraMagnitudeQ12 == 0) {
    ownSlot->startCameraXQ12 = missionSlot->startCameraXQ12;
    ownSlot->startCameraYQ12 = missionSlot->startCameraYQ12;
    ownSlot->startCameraZQ12 = missionSlot->startCameraZQ12;
    ownSlot->startCameraMagnitudeQ12 = missionSlot->startCameraMagnitudeQ12;
    ownSlot->packedHeadingLow16PitchHigh16 = missionSlot->packedHeadingLow16PitchHigh16;
  }
  /* start resources: the mission faction's for a slot without any (a level may leave them empty for a faction
     only the computer was meant to lead; a player with nothing could not build) */
  if (ownSlot->startXeniteQ4 == 0 && ownSlot->startTritiumQ4 == 0) {
    ownSlot->startXeniteQ4 = missionSlot->startXeniteQ4;
    ownSlot->startTritiumQ4 = missionSlot->startTritiumQ4;
    s_resourcesFromMission = true;
    Thandor_Log("Gegenseite: Partei %d hat im Level keine Startrohstoffe, sie bekommt die von Partei %d "
                "(Xenit %u, Tritium %u)",chosen,current,(unsigned)(missionSlot->startXeniteQ4 >> 4),
                (unsigned)(missionSlot->startTritiumQ4 >> 4));
  }
  (player->factionAssignment).factionAssignmentIndex = (uint32_t)chosen;
  s_appliedFaction = chosen;
  s_missionFaction = current;
  s_startNote = StartNote::Applied;
}

bool EnemySide_SessionActive()
{
  if (g_InGameRuntimeRoot == nullptr || g_FrontendLoadedCampaignAsset == nullptr || !LocalGame() ||
      OriginalMode_IsOn()) {
    return false;
  }
  const InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  const uint32_t local = LocalFaction();
  if (storage == nullptr || local == 0) {
    return false;
  }
  bool otherHasTrigger = false;
  for (const InGameEndConditionTriggerRecord8ReferenceView &trigger : (storage->schedule).triggers) {
    if (trigger.stateFlags == INGAME_END_CONDITION_TRIGGER_NONE) {
      continue;
    }
    if (trigger.factionRuntimeIndex == local) {
      return false; /* a faction the mission is written for */
    }
    otherHasTrigger = true;
  }
  return otherHasTrigger;
}

void EnemySide_OnSimulationStep()
{
  if (s_startNote == StartNote::None) {
    return;
  }
  const StartNote note = s_startNote;
  s_startNote = StartNote::None;
  if (note == StartNote::NoOpponent) {
    AiImproved_ShowPlayerMessage("Gegenseite: in dieser Mission gibt es keine Gegnerpartei mit Einheiten. "
                                 "Du spielst wie sonst.");
    return;
  }
  if (!EnemySide_SessionActive()) {
    return;
  }
  InGameRuntimeRoot *root = g_InGameRuntimeRoot;
  WorldRuntimeContext *world = &root->worldRuntime;
  const uint32_t local = LocalFaction();
  /* the camera on the own headquarters (runtime class 11, as the key B), else on the first own unit or building */
  WorldOwnerListNode *target = nullptr;
  for (WorldOwnerListNode *node = world->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    if (model == nullptr || model->ownerArmyRuntimeOrSavedOffset.armyRuntime == nullptr ||
        (uint32_t)model->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex != local) {
      continue;
    }
    if (target == nullptr) {
      target = node;
    }
    if (model->definitionOrSavedId.runtimeDefinition != nullptr &&
        model->definitionOrSavedId.runtimeDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_11) {
      target = node;
      break;
    }
  }
  if (target != nullptr) {
    WorldRuntime_PointCameraAtTarget((world->motion).pitchAngle,(world->motion).headingAngle,
                                     (world->motion).committedDistanceQ12,target->worldZQ12,target->worldYQ12,
                                     target->worldXQ12,world);
  }
  char text[320];
  snprintf(text,sizeof text,
           "Gegenseite: du spielst Partei %u. Du gewinnst, wenn kein Gegner mehr steht. Schonfrist: Gebaeude sind "
           "geschuetzt.%s",(unsigned)local,s_resourcesFromMission ? " Startrohstoffe wie Ares." : "");
  AiImproved_ShowPlayerMessage(text);
  AiImproved_Log("Gegenseite: der Spieler fuehrt Partei %u statt Partei %d",(unsigned)local,s_missionFaction);
}

namespace {

/* Factions (bit i = faction i) that have at least one model in the world. */
uint32_t FactionsWithModels()
{
  uint32_t mask = 0;
  if (g_InGameRuntimeRoot == nullptr) {
    return 0;
  }
  for (WorldOwnerListNode *node = (g_InGameRuntimeRoot->worldRuntime).ownerListHead; node != nullptr;
       node = node->nextNode) {
    if (node->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
      const ArmyRuntimeSlot *army = WorldOwnerNode_ModelRuntime(node)->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      if (army != nullptr && army->factionIndex >= 1 && army->factionIndex <= 7) {
        mask |= 1u << army->factionIndex;
      }
    }
  }
  return mask;
}

/* Tells the player once per set which opponents are still left after the mission's factions are defeated. */
void AnnounceRemaining(uint32_t remaining)
{
  if (remaining == s_announcedRemaining) {
    return;
  }
  s_announcedRemaining = remaining;
  char list[40] = "";
  for (int faction = 1; faction <= 7; faction++) {
    if ((remaining & (1u << faction)) != 0) {
      char part[8];
      snprintf(part,sizeof part,list[0] != 0 ? ", %d" : "%d",faction);
      strncat(list,part,sizeof list - strlen(list) - 1);
    }
  }
  char text[160];
  snprintf(text,sizeof text,"Gegenseite: die Partei der Mission ist besiegt. Noch uebrig: Partei %s - "
           "besiege auch sie.",list);
  AiImproved_ShowPlayerMessage(text);
  Thandor_Log("Gegenseite: Parteien der Mission besiegt, noch uebrig: %s",list);
}

/* Requests the end movie of a skirmish game: the level's general victory movie (variant 1) or the defeat movie
   (variant 0), end selection 0 - as InGameConditionRuntime_RequestEndMovie sets them. */
void RequestEnd(bool victory)
{
  g_EndMovieVariantIndex = victory ? 1 : 0;
  g_EndMovieSelectionIndex = 0;
  g_EndMoviePath = victory ? g_SessionEndMoviePathUtf16 : g_FlmEnde0001FlmPathUtf16;
  g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags | UI_COMMAND_RUNTIME_FLAG_END_MOVIE_PENDING;
}

} // namespace

bool EnemySide_CheckMissionEnd()
{
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_END_MOVIE_PENDING) || !EnemySide_SessionActive()) {
    return false;
  }
  const uint32_t local = LocalFaction();
  if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[local] != FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
    return false;
  }
  /* 1. every faction the mission is written for has ended, and the original let the session run on because two
        of the remaining factions are not allied: the mission is decided. A fired victory trigger of theirs (movie
        variant 1) is the player's defeat, anything else its victory. */
  const InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  bool missionFactionRunning = false;
  bool missionFactionEnded = false;
  bool missionWon = false;
  for (const InGameEndConditionTriggerRecord8ReferenceView &trigger : (storage->schedule).triggers) {
    if (trigger.stateFlags == INGAME_END_CONDITION_TRIGGER_NONE || trigger.factionRuntimeIndex >= 8) {
      continue;
    }
    const auto state = g_GameFactionRuntimeImage.tail.factionLifecycleStates[trigger.factionRuntimeIndex];
    if (state == FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
      missionFactionRunning = true;
    }
    else if (state != FACTION_RUNTIME_LIFECYCLE_INACTIVE) {
      missionFactionEnded = true;
      if ((static_cast<uint8_t>(trigger.stateFlags) & static_cast<uint8_t>(INGAME_END_CONDITION_TRIGGER_PROCESSED)) != 0 &&
          trigger.movieVariantSelector == 1) {
        missionWon = true;
      }
    }
  }
  if (missionFactionEnded && !missionFactionRunning) {
    if (missionWon) {
      RequestEnd(false);
      Thandor_Log("Gegenseite: die Parteien der Mission haben ihr Ziel erreicht, Niederlage fuer Partei %u des "
                  "Spielers",(unsigned)local);
      return true;
    }
    /* v18c: victory only when no opponent is left (Trommelfeuer: the other factions as well) */
    const uint32_t remaining = EnemySide_RemainingOpponents();
    if (remaining != 0) {
      AnnounceRemaining(remaining);
    }
    else {
      RequestEnd(true);
      Thandor_Log("Gegenseite: alle Gegner besiegt, Sieg fuer Partei %u des Spielers",(unsigned)local);
      return true;
    }
  }
  /* 2. the local faction has nothing left: the mission is lost */
  for (WorldOwnerListNode *node = (g_InGameRuntimeRoot->worldRuntime).ownerListHead; node != nullptr;
       node = node->nextNode) {
    if (node->ownerClassId == WORLD_OWNER_RUNTIME_MODEL &&
        (uint32_t)WorldOwnerNode_ModelRuntime(node)->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex == local) {
      return false;
    }
  }
  RequestEnd(false);
  Thandor_Log("Gegenseite: Partei %u des Spielers hat nichts mehr, Mission verloren",(unsigned)local);
  return true;
}

int32_t EnemySide_GoalExtractionRate(uint32_t factionIndex,int32_t rateQ4PerTick)
{
  constexpr uint32_t UNSCALED = 1000;

  /* ki.ini "zuschauen": the computer leads the local faction with the same bonus (Tritium Rot and Der alte Feind
     were won in the first second, 29.12.2026) */
  const bool aiFaction = AiImproved_ComputerPlaysLocalFaction() ||
                         (EnemySide_SessionActive() && factionIndex != LocalFaction());
  if (rateQ4PerTick <= 0 || !aiFaction || !AiImproved_ExtractionScaled()) {
    return rateQ4PerTick;
  }
  const uint32_t scaled = AiImproved_ScaleAiExtraction(UNSCALED);
  return scaled <= UNSCALED ? rateQ4PerTick : (int32_t)((int64_t)rateQ4PerTick * UNSCALED / scaled);
}

uint32_t EnemySide_RemainingOpponents()
{
  if (!EnemySide_SessionActive()) {
    return 0;
  }
  const uint32_t local = LocalFaction();
  uint32_t active = 0;
  uint32_t partners = 0;
  for (uint32_t faction = 1; faction <= 7; faction++) {
    if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[faction] == FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
      active |= 1u << faction;
    }
    /* as the original's end movie: a faction the local one rates friendly or better is on its side */
    if ((g_GameFactionRuntimeImage.records[local].packedRelationStates >> (faction * 4 & 31) & 0xf) >=
        FACTION_RELATION_STATE_FRIENDLY) {
      partners |= 1u << faction;
    }
  }
  return EnemySideCore::RemainingOpponents(active,FactionsWithModels(),partners,(int)local);
}

uint32_t EnemySide_OpponentsBeyondMission()
{
  uint32_t remaining = EnemySide_RemainingOpponents();
  const InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  if (remaining == 0 || storage == nullptr) {
    return 0;
  }
  for (const InGameEndConditionTriggerRecord8ReferenceView &trigger : (storage->schedule).triggers) {
    if (trigger.stateFlags != INGAME_END_CONDITION_TRIGGER_NONE && trigger.factionRuntimeIndex < 8) {
      remaining &= ~(1u << trigger.factionRuntimeIndex);
    }
  }
  return remaining;
}

bool EnemySide_DefersMissionEnd(uint32_t endedFactionIndex,uint32_t movieVariantSelector)
{
  if (!EnemySide_SessionActive() || endedFactionIndex == LocalFaction() || movieVariantSelector == 1) {
    return false; /* not this mode, the player's own end, or the mission's faction reached its goal */
  }
  const uint32_t remaining = EnemySide_RemainingOpponents();
  if (remaining == 0) {
    return false;
  }
  AnnounceRemaining(remaining);
  return true;
}

void EnemySide_NoteSessionEndedWithMovie()
{
  s_endedWasEnemySide = EnemySide_SessionActive();
  s_leaveCampaign = s_endedWasEnemySide;
  if (s_endedWasEnemySide) {
    Thandor_Log("Gegenseite: Mission zu Ende (%s fuer den Spieler), kein Kampagnen-Fortschritt, zurueck zur "
                "Missionswahl",g_EndMovieVariantIndex != 0 ? "Sieg" : "Niederlage");
  }
}

bool EnemySide_EndedSessionWasEnemySide()
{
  return s_endedWasEnemySide;
}

bool EnemySide_TakeLeaveCampaign()
{
  const bool leave = s_leaveCampaign;
  s_leaveCampaign = false;
  return leave;
}
