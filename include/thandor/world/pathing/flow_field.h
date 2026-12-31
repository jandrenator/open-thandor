/*
 * Open Thandor (ThJaNDoR)
 * Shared Static Flow Field (Dijkstra Integration Field) on g_GridScratchPrimary
 * for large armies (>40 units) moving out of bases and across corridors without
 * mutual mobile-unit blocking or corridor-stamping overwrites.
 */

#ifndef THANDOR_WORLD_PATHING_FLOW_FIELD_H
#define THANDOR_WORLD_PATHING_FLOW_FIELD_H

#include <stdint.h>
#include <thandor/core/types.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/world/pathing/types.h>

struct WorldRuntimeContext;
struct GameEntityRuntime;

/* Reset all cached flow fields at session start / teardown. */
void FlowField_OnSessionStart();

/* Bump static-obstacle generation when buildings are placed/destroyed or terrain changes. */
void FlowField_StaticObstaclesChanged();

/* Attempts to plan a move for routeEntityRuntime using a shared static flow field when
   enough friendly/allied units (>= 6) share a nearby destination.
   Assumes g_GridPathBlockingMask, g_GridPathEntityClassMask and OwnSearch_ClosedWalls are set.
   Returns true with outPrimary / outFallback filled when the unit should steer via the flow field
   (skipping the 64-unit overlapping corridor stamper); returns false to fall back to normal A-star route. */
bool FlowField_TryPlanMove(GameEntityRuntime *routeEntityRuntime,
                           int startRow,
                           int startColumn,
                           int targetRow,
                           int targetColumn,
                           UQ12 targetWorldXQ12,
                           UQ12 targetWorldYQ12,
                           const WorldRuntimeContext *worldRuntime,
                           WorldPositionXY *outPrimary,
                           WorldPositionXY *outFallback);

/* Returns true and writes the unit's last known integration cost to its destination if recent. */
bool FlowField_QueryRemainingCost(const ArmyRuntimeSlot *army, uint32_t *outCost);

#endif /* THANDOR_WORLD_PATHING_FLOW_FIELD_H */
