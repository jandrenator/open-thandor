/*
 * Open Thandor - KI-Patch (eigene Ausgabe)
 * File: include/thandor/world/pathing/own_search.h
 *
 * v17v: the own search of a route plan (see own_search_core.h). Single player only, never with "Original Thandor";
 * ki.ini "astar" (A* instead of the flood) and "regionen" (targets in another area of ground are replaced at once by
 * the nearest reachable cell). Both off: route.cpp runs exactly the original code.
 */

#ifndef THANDOR_WORLD_PATHING_OWN_SEARCH_H
#define THANDOR_WORLD_PATHING_OWN_SEARCH_H

#include <thandor/core/types.h>
#include <thandor/world/pathing/types.h>

struct WorldRuntimeContext;

/* ki.ini "astar": the cost field with A* (same arguments as GridPathCost_PropagateWeightedHexNeighbors) */
bool OwnSearch_AStarActive();
void OwnSearch_Propagate(GridScratchCell *originCell,int targetRow,int targetColumn);
/* Sparse O(touched) reset before OwnSearch_Propagate when the scratch grid was last modified only by A*. */
void OwnSearch_ResetForAStar();
void OwnSearch_MarkGridClean();
void OwnSearch_InvalidateCleanGrid();

/* ki.ini "regionen": when the target cell lies in another area of ground than the mover (terrain only, for the
   terrain bits in blockingMask), *ioRow/*ioColumn become the nearest cell of the mover's area and true is returned. */
bool OwnSearch_RegionsActive();
bool OwnSearch_RetargetIfSeparated(uint32_t blockingMask,int moverRow,int moverColumn,int *ioTargetRow,
                                   int *ioTargetColumn);

/* ki.ini "mauern_umfahren": the cells where the mover would touch a wall that does not open for it. Prepare before the
   plan of one mover, release after it; between the two OwnSearch_Propagate makes those cells dear, and
   OwnSearch_ClosedWalls is the map of them (one byte per scratch cell, OwnSearchCore::WALL_CELL_...), NULL without any wall. With
   "mauern_durchfahrt" the cells at walls that open for the mover are marked too and cost next to nothing. */
void OwnSearch_PrepareClosedWalls(const WorldRuntimeContext *worldRuntime,int moverFactionIndex,
                                  Q12 moverFootprintRadius);
void OwnSearch_ReleaseClosedWalls();
const uint8_t *OwnSearch_ClosedWalls();

/* the terrain bits of the scratch grid were built again (scratch_grid.cpp): the areas are counted anew when next
   needed */
void OwnSearch_TerrainChanged();
uint32_t OwnSearch_TerrainGeneration();
void OwnSearch_OnSessionStart();

#endif
