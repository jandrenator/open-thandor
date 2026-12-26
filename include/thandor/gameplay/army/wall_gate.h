/*
 * Open Thandor
 * File: include/thandor/gameplay/army/wall_gate.h
 * Walls that let a whole group through (not part of the original game).
 *
 * In the original a wall or tank trap (class 23) lowers when a unit of its owner runs into it, and then lets exactly
 * that one unit through (classState.linkedArmyRuntimeOrSavedOffset). The next unit has to wait until the first is
 * gone and the wall has risen and lowered again, so a group jams in front of its own wall.
 *
 * ki.ini "mauern_durchfahrt" (single player only, never with "Original Thandor"): a wall is told to lower shortly
 * before a driving unit it opens for reaches it, stays down while such a unit is on it or about to be, and blocks none
 * of them once it is all the way down. For everybody else it stays the obstacle it was, up or down.
 */

#ifndef THANDOR_GAMEPLAY_ARMY_WALL_GATE_H
#define THANDOR_GAMEPLAY_ARMY_WALL_GATE_H

#include <thandor/core/types.h>

struct ModelRuntimeSlot;

/* A new level or a loaded savegame (ArmyEvade_OnSessionStart). */
void WallGate_OnSessionStart();

/* Once per simulation step (ArmyEvade_OnSimulationStep): the units and where they drive. */
void WallGate_OnSimulationStep(uint32_t stepTicks);

/* class_updates.cpp, update of a wall: it must be down, or stay down, for a unit it opens for. */
bool WallGate_Wanted(ModelRuntimeSlot *wallModel);

/* The collision scans of the movement code: the candidate is a lowered wall that opens for the mover. */
bool WallGate_LetsThrough(ModelRuntimeSlot *candidateModel,ModelRuntimeSlot *moverModel);

#endif
