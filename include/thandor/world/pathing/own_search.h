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

/* ki.ini "astar": the cost field with A* (same arguments as GridPathCost_PropagateWeightedHexNeighbors) */
bool OwnSearch_AStarActive();
void OwnSearch_Propagate(GridScratchCell *originCell,int targetRow,int targetColumn);

/* ki.ini "regionen": when the target cell lies in another area of ground than the mover (terrain only, for the
   terrain bits in blockingMask), *ioRow/*ioColumn become the nearest cell of the mover's area and true is returned. */
bool OwnSearch_RegionsActive();
bool OwnSearch_RetargetIfSeparated(uint32_t blockingMask,int moverRow,int moverColumn,int *ioTargetRow,
                                   int *ioTargetColumn);

/* the terrain bits of the scratch grid were built again (scratch_grid.cpp): the areas are counted anew when next
   needed */
void OwnSearch_TerrainChanged();
void OwnSearch_OnSessionStart();

#endif
