/*
 * Open Thandor
 * File: include/thandor/gameplay/session/enemy_side.h
 * The opposing side of a campaign mission (own edition v18, not part of the original game).
 */

#ifndef THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_H
#define THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_H

#include <stdint.h>
#include <thandor/gameplay/session/types.h>

/* The user's wish (12.11.2026, taken up 28.11.2026 as the first part of v18): play the campaign missions as the
   opponent. "Die Siegbedingungen sind die, wenn man mit den Ares verliert." Switch ki.ini "gegenseite"
   (AiImproved_EnemySideSetting: aus / auto / 2..7), single player only, never with "Original Thandor".

   Start (InGameRuntime_InitializeNewSession, before the players' factions are copied into the session): in a
   campaign mission the local player's record gets a faction of the opposing side (EnemySideCore::Choose: taking
   part, with units or buildings at the start, without an end trigger of its own and not allied or friendly with a
   faction that has one). Everything after that is the original's own path for a player who chose that faction, as
   on a skirmish map: the session is built for it (view, fog, build menus, resources, start camera), every faction
   without a player - now also Ares - is played by the computer, and a savegame keeps the faction. The faction's
   start camera is taken from the mission faction's slot when its own slot is empty, and the first simulation step
   points it at the own headquarters. Start resources likewise: a slot with neither Xenite nor Tritium gets the
   mission faction's.

   End: nothing in the level script changes. The original already chooses the end movie from the local faction's
   view (InGameConditionRuntime_RequestEndMovie): the end of a faction the local one is not friendly with gives the
   other variant. So Ares' defeat trigger is the local player's victory and Ares' victory trigger its defeat. Added
   here: the local faction without any unit or building ends the mission as a defeat (a level script written for
   Ares has no trigger for it); when every faction the mission is written for has ended and the original lets the
   session run on (two opponents left that are not allied, InGameConditionRuntime_EndTriggerFaction), the mission
   ends as well - a victory unless one of their victory triggers fired; the end movie is the general one
   (flm\ende0000 / ende0001, as on a skirmish map) instead of the campaign's film for Ares; the campaign progress
   records nothing; and after the end movie the campaign is left for the mission choice instead of following Ares'
   successor level.

   A session counts as "opposing side" by its state alone (EnemySide_SessionActive), so a loaded savegame is one
   too: a local campaign session whose local faction has no end trigger of its own while another faction has. */

/* InGameRuntime_InitializeNewSession: gives the local player its faction of the opposing side when the switch is
   on and the level has one. Changes the frontend player record (and an empty start camera or start resources of
   its slot in the loaded level copy) only. */
void EnemySide_ApplyBeforeNewSession(LevelAssetRuntimePrefix *levelAsset);

/* The faction EnemySide_ApplyBeforeNewSession would give the local player for this level (loaded in the menu), 0 when
   the switch is off or the level has none: the mission briefing shows that side's text. */
int EnemySide_FactionForLevel(const LevelAssetRuntimePrefix *levelAsset);

/* The running session is played from the opposing side (see above). False without a session. */
bool EnemySide_SessionActive();

/* Once per simulation step (tick.cpp): the start message and the camera on the own headquarters. */
void EnemySide_OnSimulationStep();

/* level_script.cpp, after the end triggers of a step in which none ended a faction: the two ends of an
   opposing-side session the level script does not have (see above). True when it requested the end movie. */
bool EnemySide_CheckMissionEnd();

/* v18c: the user's wish of 28.11.2026 - where several factions take part (Trommelfeuer: five), the player on the
   opposing side wins only when all of them are defeated, not already when Ares is. level_script.cpp asks this before
   an end trigger of another faction requests its end movie: true (no movie, the session goes on) when the trigger
   is that faction's defeat and factions the player still has to defeat are left. */
bool EnemySide_DefersMissionEnd(uint32_t endedFactionIndex,uint32_t movieVariantSelector);

/* level_script.cpp, end condition "Tritium production of at least": in an opposing-side session Ares is led by the
   computer, whose pumps bring more from level 1 on (ki.ini "foerderung"). The goal of the mission counts the rate
   without that bonus: with it Tritium Rot and Der alte Feind were lost in the first second. */
int32_t EnemySide_GoalExtractionRate(uint32_t factionIndex,int32_t rateQ4PerTick);

/* v18c: the factions the player on the opposing side still has to defeat (bit i = faction i): active, with a unit or
   building, not its own, not rated friendly or allied by it. 0 outside such a session. */
uint32_t EnemySide_RemainingOpponents();

/* v18c: of those, the ones the level script has no end trigger for (the objective overlay adds them). */
uint32_t EnemySide_OpponentsBeyondMission();

/* startup.cpp, when a session ends with the end movie (before the world is released): remembers whether it was an
   opposing-side session. */
void EnemySide_NoteSessionEndedWithMovie();

/* The session that ended last with the end movie was an opposing-side session: no campaign film, no campaign
   progress (valid from EnemySide_NoteSessionEndedWithMovie until the next session start). */
bool EnemySide_EndedSessionWasEnemySide();

/* main_loop.cpp, after a session: true once after an opposing-side session ended with the end movie - the campaign
   is left for the mission choice. */
bool EnemySide_TakeLeaveCampaign();

#endif /* THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_H */
