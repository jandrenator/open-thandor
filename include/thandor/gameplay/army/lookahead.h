/*
 * Open Thandor
 * File: include/thandor/gameplay/army/lookahead.h
 * Look-ahead of the own edition (v17w, not part of the original game): several route points from one plan.
 */

#ifndef THANDOR_GAMEPLAY_ARMY_LOOKAHEAD_H
#define THANDOR_GAMEPLAY_ARMY_LOOKAHEAD_H

#include <stdint.h>
#include <thandor/gameplay/army/types.h>

/* The user's wish of 27.11.2026: the next step of the own pathing after 17v, "Vorausschau mit mehreren Wegpunkten
   aus der neuen Suche" (P4 of docs/plans/pathfinding.md, own code). Switch ki.ini "vorausschau"
   (AiImproved_LookaheadActive), single player only, never with "Original Thandor", every ground or water unit of
   every faction at every level.

   The original keeps one straight segment per plan: the backtrack over the cost field stops at the first cell whose
   line of sight another unit's disc cuts, so in a group the route points lie one or two fields apart, and every one
   ends in "route point reached" and a fresh plan (cause 1 of the plan: stop - turn - drive).

   Record (EntityPathing_ResolveDestinationAndRebuildRoutes, route.cpp): when a plan ended in a backtrack short of
   the target, the same cost field (still on the primary scratch grid after the group planning) is backtracked
   again from the chosen cell, and again, up to LOOKAHEAD_MAX_POINTS times, with the same line test. A point is kept
   only LOOKAHEAD_MIN_LEG_Q12 or more after the one before and LOOKAHEAD_TARGET_GAP_Q12 or more before the plan's
   target: the last fields before a target are always planned anew (17u: longer pieces near a crowded point target
   let fewer units arrive). A cost field whose route point the group planning moved (snapped) gives no chain.

   Use (start of ArmyRuntime_UpdateMovementAndWaypoints, move_orders.cpp): within LOOKAHEAD_SWITCH_Q12 of its route
   point, or past it, or when it reached it, the unit takes the next point of the chain at once - no "route point
   reached", no plan - when the straight line from where it stands to that point is free now (the planner's line
   test on the current grid, with its own disc lifted). Otherwise, and whenever the move changed (another target,
   another plan, another unit's plan moved its point, it stopped at a collision far from the point) or the chain is
   older than LOOKAHEAD_MAX_AGE_TICKS, the chain is dropped and the original plans as before.

   The state lives in this module only (not saved): after loading a savegame the units plan as in the original
   until their next plan. */

inline constexpr int LOOKAHEAD_MAX_POINTS = 4;
inline constexpr int LOOKAHEAD_MIN_LEG_Q12 = 3 * 0x1000 / 2;        /* 1.5 fields */
inline constexpr int LOOKAHEAD_TARGET_GAP_Q12 = 4 * 0x1000;         /* 4 fields */
inline constexpr int LOOKAHEAD_SWITCH_Q12 = 5 * 0x1000 / 4;         /* 1.25 fields */
inline constexpr int LOOKAHEAD_PAST_Q12 = 2 * 0x1000 / 5;           /* 0.4 fields nearer to the next point than this one is */
inline constexpr int LOOKAHEAD_REACHED_Q12 = 3 * 0x1000 / 2;        /* "reached" this near counts, else it was a collision */
inline constexpr uint32_t LOOKAHEAD_MAX_AGE_TICKS = 12 * 20;        /* 12 s */
inline constexpr uint32_t LOOKAHEAD_RETEST_TICKS = 8;               /* a blocked line is tested again after 0.4 s */

/* A new level or a loaded savegame (ArmyEvade_OnSessionStart). */
void Lookahead_OnSessionStart();

/* Once per simulation step (ArmyEvade_OnSimulationStep): the clock and the report. */
void Lookahead_OnSimulationStep(uint32_t stepTicks);

/* route.cpp, start of every plan: the unit's chain ends (a new plan replaces it). */
void Lookahead_Forget(GameEntityRuntime *routeEntityRuntime);

/* route.cpp, after the group planning of a plan that ended short of the target in cell (firstRow, firstColumn):
   the further points from the same cost field. primary is the route point the plan gave, fallback its target. */
void Lookahead_RecordPlan(GameEntityRuntime *routeEntityRuntime,int firstRow,int firstColumn,Q12 primaryWorldXQ12,
                          Q12 primaryWorldYQ12,Q12 fallbackWorldXQ12,Q12 fallbackWorldYQ12);

/* move_orders.cpp, start of ArmyRuntime_UpdateMovementAndWaypoints (after Lines_UpdateLeg): takes the next point of
   the chain when the unit is at or near its route point and the way there is free. True when it did. */
bool Lookahead_Update(ArmyMovementRuntime *movementRuntime);

#endif /* THANDOR_GAMEPLAY_ARMY_LOOKAHEAD_H */
