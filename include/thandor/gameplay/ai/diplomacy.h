/*
 * Open Thandor
 * File: include/thandor/gameplay/ai/diplomacy.h
 * Diplomacy of the improved AI (own edition, not part of the original game): the mod "diplomatie" (mods\diplomatie.ini).
 * Single player only, from AI level 1 on, never with "Original Thandor". Every part has its own switch:
 *   ki_diplomatie        the AI decides by strength, common enemies and what happened, and says why
 *   kapitulation         a faction close to destruction offers itself to the player, a devoted weak ally as well
 *   verrat               a hostile faction pays another one to break its peace or alliance; so can the player
 *   verbuendete_helfen   allies send units to an attacked partner and attack the target the player names
 *   rohstoffe_schenken   gifts, requests and a price for peace
 */

#ifndef THANDOR_GAMEPLAY_AI_DIPLOMACY_H
#define THANDOR_GAMEPLAY_AI_DIPLOMACY_H

#include <cstddef>
#include <cstdint>
#include <thandor/core/types.h>

struct WorldRuntimeContext;

enum class DiplomacyPart : uint8_t { Decisions, Capitulation, Betrayal, Help, Resources, Films };

/* The films of the mod (a talking picture in the message window): mods\diplomatie\movie1000.flm and on. */
inline constexpr uint32_t DIPLOMACY_FILM_FIRST = 1000;
inline constexpr const char *DIPLOMACY_FILM_PATH_FORMAT = "mods\\diplomatie\\movie%04u.flm";

/* What a click on the relation icon asks for (payload 1 of Diplomacy_PlayerAction; recorded, so the values stay). */
enum class DiplomacyAction : uint32_t {
  GiftXenite = 1,
  GiftTritium = 2,
  AskForResources = 3,
  JointAttack = 4,
  Bribe = 5,
  AcceptCapitulation = 6,
  RefuseCapitulation = 7
};

/* The switch of the part is on and the game is one where it counts. */
bool Diplomacy_PartActive(DiplomacyPart part);
bool Diplomacy_AnyActive();

void Diplomacy_OnSessionStart();

/* Once per planning pass of an AI faction. Returns false when the random drift of the original has to run. */
bool Diplomacy_UpdateFaction(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* A shot of one faction hit an object of another one. */
void Diplomacy_OnHit(FactionRuntimeIndex targetFaction,FactionRuntimeIndex shooterFaction,bool building);

/* The in-game command of the player's diplomacy (code INGAME_COMMAND_DIPLOMACY_ACTION); action is a
   DiplomacyAction. */
void Diplomacy_PlayerAction(uint32_t playerRuntimeId,uint32_t action,FactionRuntimeIndex otherFaction,
                            FactionRuntimeIndex localFaction);

/* The faction has offered to capitulate and waits for the player's click. */
bool Diplomacy_CapitulationPending(FactionRuntimeIndex factionIndex);

/* The note of the faction's row in the diplomacy panel (Latin-1), empty when there is none. */
void Diplomacy_RowStatus(FactionRuntimeIndex factionIndex,char *out,size_t capacity);

/* Where an ally of the faction is under attack and wants help. */
bool Diplomacy_HelpWanted(FactionRuntimeIndex factionIndex,FactionRuntimeIndex *outAlly,Q12 *outX,Q12 *outY);
/* How many units the faction may send. */
uint32_t Diplomacy_HelperLimit(FactionRuntimeIndex factionIndex);
void Diplomacy_NoteHelpSent(FactionRuntimeIndex factionIndex,FactionRuntimeIndex ally);

/* The faction the player's allies shall attack, 0 when this one is free in its choice. */
FactionRuntimeIndex Diplomacy_JointTarget(FactionRuntimeIndex factionIndex);

#ifdef THANDOR_DEV_TOOLS
/* Test aid, line "<ms> diplo ..." of OPEN_THANDOR_SCRIPT: relation <a> <b> <state 0, 4 or 8>, attitude <a> <b> <n>,
   xenite <faction> <amount>, ruin <faction> <percent of its objects>, take <a> <b> (a gets the armed units of b), soon (offers and bribes are due at once), log. */
void Diplomacy_TestCommand(const char *arguments);
#endif

#endif /* THANDOR_GAMEPLAY_AI_DIPLOMACY_H */
