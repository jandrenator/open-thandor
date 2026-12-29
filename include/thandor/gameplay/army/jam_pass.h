/*
 * Open Thandor
 * File: include/thandor/gameplay/army/jam_pass.h
 * Units of an AI faction that have stood in a jam for a while drive through their own side's units (ki.ini
 * "stau_durchfahren", not part of the original game; single player, improved AI only). In the narrow places and full bases of levels 8 and up every third
 * unit stood head on before another one of its own faction and the rest queued behind (hansolo 4, 7 and 14, 29.12.2026).
 */
#ifndef THANDOR_GAMEPLAY_ARMY_JAM_PASS_H
#define THANDOR_GAMEPLAY_ARMY_JAM_PASS_H

#include <thandor/thandor.h>

void JamPass_OnSessionStart();
void JamPass_OnSimulationStep(uint32_t stepTicks);
/* whether this unit does not block the moving one now */
bool JamPass_LetsThrough(ModelRuntimeSlot *blockingModelRuntime,ModelRuntimeSlot *moverModelRuntime);
/* whether this unit is driving through: it is not held for the gap or a queue */
bool JamPass_Active(ModelRuntimeSlot *moverModelRuntime);

#endif
