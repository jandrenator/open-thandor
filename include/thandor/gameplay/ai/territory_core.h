/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/territory_core.h
 */

#ifndef THANDOR_GAMEPLAY_AI_TERRITORY_CORE_H
#define THANDOR_GAMEPLAY_AI_TERRITORY_CORE_H

/* open-thandor v18e (ki.ini "huegelketten", the user's word of 28.11.2026: "nicht ueber den Berghang, die
   Huegelkette bauen - noch nicht ganz geklappt"): who owns one field of the land. Free of game headers, so
   tools/test/territory_test.cpp checks it natively.

   Until 18d the nearest seed won, whatever its kind: a pioneer base or a second headquarters only claims 20 steps
   around itself, but inside them it beat the main headquarters of the neighbour behind the hill chain. In the
   user's game of 27.11.2026 (Massiver Angriff, 17w) the pioneer base of faction 2 at 50/-20 so took the fields at
   49/-16 in front of the user's base, and faction 2 built its wall rows there.
   Since 18e the land of the main seeds comes first: a field that any faction's main seed reaches over the ground
   belongs to the nearest of them; a pioneer base or another headquarters only claims fields that no main seed
   reaches (beyond slopes and water from all of them). */

#include <stdint.h>

namespace TerritoryCore {

inline constexpr uint16_t FAR = 0xFFFF;

/* What the faction passes leave at one field: the nearest main seed and its faction (and whether that faction's own
   limited seeds are nearer still), the nearest limited seed and its faction, and the nearest two factions over both
   kinds (for the core land). */
struct Field {
  uint16_t mainSteps = FAR;
  uint8_t mainOwner = 0;
  bool mainOwnerViaLimited = false;
  uint16_t limitedSteps = FAR;
  uint8_t limitedOwner = 0;
  uint16_t best = FAR;
  uint8_t bestFaction = 0;
  uint16_t second = FAR;
};

/* One faction's steps at the field (FAR where its seeds of that kind do not reach); factions in rising order, so the
   lower faction keeps a tie as before. */
inline void Add(Field &field, int faction, uint16_t mainSteps, uint16_t limitedSteps)
{
  if (mainSteps < field.mainSteps) {
    field.mainSteps = mainSteps;
    field.mainOwner = (uint8_t)faction;
    field.mainOwnerViaLimited = limitedSteps < mainSteps;
  }
  if (limitedSteps < field.limitedSteps) {
    field.limitedSteps = limitedSteps;
    field.limitedOwner = (uint8_t)faction;
  }
  const uint16_t steps = mainSteps < limitedSteps ? mainSteps : limitedSteps;
  if (steps == FAR) {
    return;
  }
  if (steps < field.best) {
    field.second = field.best;
    field.best = steps;
    field.bestFaction = (uint8_t)faction;
  }
  else if (steps < field.second) {
    field.second = steps;
  }
}

struct Claim {
  uint8_t owner = 0;           /* 0: nobody's land */
  bool fromPioneer = false;    /* nearer to the owner's pioneer base or further headquarters than to its main seed */
  uint16_t ownMain = FAR;      /* steps from the owner's main seed */
  uint16_t otherNearest = FAR; /* steps from the nearest other faction (any kind of seed) */
  bool core = false;           /* 3 * ownMain <= 2 * otherNearest: 40 % of the way to the next faction */
};

inline Claim Decide(const Field &field)
{
  Claim claim;
  if (field.mainOwner != 0) {
    claim.owner = field.mainOwner;
    claim.fromPioneer = field.mainOwnerViaLimited;
    claim.ownMain = field.mainSteps;
  }
  else if (field.limitedOwner != 0) {
    claim.owner = field.limitedOwner;
    claim.fromPioneer = true;
  }
  if (claim.owner == 0) {
    return claim;
  }
  claim.otherNearest = claim.owner == field.bestFaction ? field.second : field.best;
  claim.core = claim.ownMain != FAR &&
               (claim.otherNearest == FAR || 3u * (uint32_t)claim.ownMain <= 2u * (uint32_t)claim.otherNearest);
  return claim;
}

} // namespace TerritoryCore

#endif /* THANDOR_GAMEPLAY_AI_TERRITORY_CORE_H */
