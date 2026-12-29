/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/world/pathing/route.h
 * Reverse engineering by idkFoxes 2026
 */

#ifndef THANDOR_WORLD_PATHING_ROUTE_H
#define THANDOR_WORLD_PATHING_ROUTE_H

#include <thandor/core/types.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/world/pathing/types.h>
#include <thandor/world/terrain/types.h>
#include <thandor/core/contracts.h>

extern EntityPathingPriorityPair *g_EntityPathingPriorityPairs;

PathingDestination
EntityPathing_ResolveDestinationAndRebuildRoutes
          (UQ12 targetWorldYQ12,UQ12 targetWorldXQ12,GameEntityRuntime *routeEntityRuntime,
          WorldRuntimeContext *worldRuntime);

/* open-thandor, AI factions from level 5 on: the scratch grid without the mover's own faction's vehicles. A full base
   closed itself in: every parked unit stamps its ring on the grid, and with sixty units in it no route led out any
   more, so the units got the nearest cell of their pocket instead of the target and stayed (Jan's level-7 run of
   29.12.2026: 64 units, 900 targets "nicht erreichbar" in twenty minutes). A plan that finds no way is made again
   without them; the units in the way step aside when the mover comes (gameplay/army/evade.h). The mover's own
   influence must be lifted already. The destructor puts the distance bands back as they were. */
class PathingWithoutOwnUnits {
public:
  PathingWithoutOwnUnits() = default;
  PathingWithoutOwnUnits(const PathingWithoutOwnUnits &) = delete;
  PathingWithoutOwnUnits &operator=(const PathingWithoutOwnUnits &) = delete;
  ~PathingWithoutOwnUnits() { Restore(); }
  /* false: does not apply to this faction, nothing changed */
  bool Lift(const GameEntityRuntime *mover,int factionIndex,WorldRuntimeContext *worldRuntime);
  void Restore();
private:
  bool lifted = false;
};

WorldPositionXY
EntityPathing_RebuildOverlappingGroupRoutes
          (UQ12 targetWorldY,UQ12 targetWorldX,GameEntityRuntime *routeEntityRuntime,
          WorldRuntimeContext *worldRuntime);

void GridFootprint_ClearTraversalFlagsAroundWorldPoint
          (FieldGridRadiusUnits radiusWorldUnits,Q12 worldYQ12,Q12 worldXQ12);

WorldPositionXY EntityPathing_UpdateRouteSegment
          (UQ12 targetWorldYQ12,UQ12 targetWorldXQ12,GameEntityRuntime *sourceRouteEntityRuntime,
          EntityPathingRouteEntityRuntimeView *routeEntityRuntime);

int GridFootprint_ClearTraversalFlagsDiagonalNegative
          (FieldGridCellCoordinate centerWorldYQ12,FieldGridCellCoordinate centerWorldXQ12,
          FieldGridCellCoordinate cellWorldYQ12,FieldGridCellCoordinate cellWorldXQ12,uint32_t *scratchRecord);

int GridFootprint_ClearTraversalFlagsDiagonalPositive
          (FieldGridCellCoordinate centerWorldYQ12,FieldGridCellCoordinate centerWorldXQ12,
          FieldGridCellCoordinate cellWorldYQ12,FieldGridCellCoordinate cellWorldXQ12,uint32_t *scratchRecord);

void PriorityPairHeap_SiftUp(PriorityPairHeapCount heapSize,EntityPathingPriorityPair *heapBase);

void PriorityPairHeap_SiftDown(PriorityPairHeapCount heapSize,EntityPathingPriorityPair *heapBase);

#endif /* THANDOR_WORLD_PATHING_ROUTE_H */
