/*
 * Open Thandor
 * File: include/thandor/gameplay/session/enemy_side_core.h
 * The choice of the faction for the opposing side (v18, gameplay/session/enemy_side.h), without the game: used by
 * enemy_side.cpp and by the native test tools/test/enemy_side_test.cpp.
 */

#ifndef THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_CORE_H
#define THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_CORE_H

#include <stdint.h>

namespace EnemySideCore {

/* What the choice needs of a level, read from its LEV image before the session starts. Bit f / index f is faction f
   (1..7). */
struct LevelFacts {
  uint32_t activeMask = 0;         /* the faction takes part (FACTION_RUNTIME_LIFECYCLE_ACTIVE) */
  uint32_t alliedGroups = 0;       /* LevelWorldSettings.relationState8FactionGroupMasks: four 8-bit groups, every
                                      pair inside one starts allied */
  uint32_t friendlyGroups = 0;     /* ... relationState4FactionGroupMasks: starts friendly */
  uint32_t triggerFactionMask = 0; /* the faction has an end trigger of its own in the level script: a faction the
                                      mission is written for (Ares, in the co-op campaigns also its partner) */
  uint32_t placements[8] = {};     /* start units and buildings of the faction */
};

/* The factions that start allied or friendly with faction (itself included), over the group masks as
   NewLevel_ApplyGroupRelations reads them: four groups, low byte first, and when the first group is empty the
   later ones are skipped too (original quirk). Followed until nothing is added (a friend of a friend counts). */
inline uint32_t SideOf(const LevelFacts &facts,int faction)
{
  uint32_t side = 1u << faction;
  bool grown = true;
  while (grown) {
    grown = false;
    for (int pass = 0; pass < 2; pass++) {
      uint32_t groups = pass == 0 ? facts.alliedGroups : facts.friendlyGroups;
      if ((groups & 0xff) == 0) {
        continue;
      }
      for (; groups != 0; groups >>= 8) {
        const uint32_t group = groups & 0xff;
        if ((group & side) != 0 && (group | side) != side) {
          side |= group;
          grown = true;
        }
      }
    }
  }
  return side & 0xfe;
}

/* The factions in one start group with faction, without friends of friends. */
inline uint32_t DirectPartners(const LevelFacts &facts,int faction)
{
  uint32_t partners = 0;
  for (int pass = 0; pass < 2; pass++) {
    uint32_t groups = pass == 0 ? facts.alliedGroups : facts.friendlyGroups;
    if ((groups & 0xff) == 0) {
      continue;
    }
    for (; groups != 0; groups >>= 8) {
      if ((groups & (1u << faction)) != 0) {
        partners |= groups & 0xff;
      }
    }
  }
  return partners & ~(1u << faction);
}

/* The mission's own side: every faction with an end trigger and whoever starts allied or friendly with one. */
inline uint32_t MissionSide(const LevelFacts &facts)
{
  uint32_t side = 0;
  for (int faction = 1; faction <= 7; faction++) {
    if ((facts.triggerFactionMask & (1u << faction)) != 0) {
      side |= SideOf(facts,faction);
    }
  }
  return side;
}

/* The factions the local player may take as the opposing side: taking part, with something on the map at the
   start, and not on the mission's own side. */
inline uint32_t Candidates(const LevelFacts &facts)
{
  const uint32_t missionSide = MissionSide(facts);
  uint32_t candidates = 0;
  if (facts.triggerFactionMask == 0) {
    return 0; /* a level without end triggers has no side to oppose */
  }
  for (int faction = 1; faction <= 7; faction++) {
    const uint32_t bit = 1u << faction;
    if ((facts.activeMask & bit) != 0 && (missionSide & bit) == 0 && facts.placements[faction] != 0) {
      candidates |= bit;
    }
  }
  if (candidates == 0) {
    /* Landunter: faction 3 (the dam) starts friendly with Ares and with Ares' opponent 2. When a friend of a friend
       leaves nobody to oppose, only the factions that are friendly with the mission's own ones themselves drop out. */
    for (int faction = 1; faction <= 7; faction++) {
      const uint32_t bit = 1u << faction;
      if ((facts.activeMask & bit) != 0 && (facts.triggerFactionMask & bit) == 0 && facts.placements[faction] != 0 &&
          (DirectPartners(facts,faction) & facts.triggerFactionMask) == 0) {
        candidates |= bit;
      }
    }
  }
  return candidates;
}

/* The faction for the local player: wanted (2..7) when it is a candidate, else the candidate with the most start
   units and buildings (the lowest number on a tie). 0: there is none. */
inline int Choose(const LevelFacts &facts,int wanted)
{
  const uint32_t candidates = Candidates(facts);
  if (wanted >= 2 && wanted <= 7 && (candidates & (1u << wanted)) != 0) {
    return wanted;
  }
  int best = 0;
  for (int faction = 1; faction <= 7; faction++) {
    if ((candidates & (1u << faction)) != 0 && (best == 0 || facts.placements[faction] > facts.placements[best])) {
      best = faction;
    }
  }
  return best;
}

/* v18c: the factions the player still has to defeat - active, with at least one unit or building, not the
   player's own and not one it rates friendly or allied (partnerMask). Bit i stands for faction i. */
inline uint32_t RemainingOpponents(uint32_t activeMask,uint32_t withModelsMask,uint32_t partnerMask,int local)
{
  uint32_t mask = activeMask & withModelsMask & ~partnerMask & 0xFEu;
  if (local >= 1 && local <= 7) {
    mask &= ~(1u << local);
  }
  return mask;
}

} // namespace EnemySideCore

#endif /* THANDOR_GAMEPLAY_SESSION_ENEMY_SIDE_CORE_H */
