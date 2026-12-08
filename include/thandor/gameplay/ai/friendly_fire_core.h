/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/friendly_fire_core.h
 */

#ifndef THANDOR_GAMEPLAY_AI_FRIENDLY_FIRE_CORE_H
#define THANDOR_GAMEPLAY_AI_FRIENDLY_FIRE_CORE_H

/* open-thandor v18g (ki.ini "eigenbeschuss"): whether a damaging shot flies through a model of another army. Free of
   game headers, so tools/test/friendly_fire_test.cpp checks it natively. */

#include <stdint.h>

namespace FriendlyFireCore {

/* mode: 0 an (original, never through), 1 aus (through the own faction), 2 verbuendete (also through factions the
   shooter rates friendly or allied, relation state >= friendlyState). The command target is always hit; armies
   without a faction (0) or out of range are always hit. */
inline bool Passes(int mode, int shooterFaction, int candidateFaction, bool candidateIsCommandTarget,
                   uint32_t shooterRelationTowardCandidate, uint32_t friendlyState)
{
  if (mode == 0 || candidateIsCommandTarget) return false;
  if (shooterFaction < 1 || shooterFaction > 7 || candidateFaction < 1 || candidateFaction > 7) return false;
  if (shooterFaction == candidateFaction) return true;
  return mode == 2 && shooterRelationTowardCandidate >= friendlyState;
}

} // namespace FriendlyFireCore

#endif /* THANDOR_GAMEPLAY_AI_FRIENDLY_FIRE_CORE_H */
