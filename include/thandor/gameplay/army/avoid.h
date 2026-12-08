/*
 * Open Thandor
 * File: include/thandor/gameplay/army/avoid.h
 * Mutual avoidance of moving units of the own edition (v17w, not part of the original game).
 */

#ifndef THANDOR_GAMEPLAY_ARMY_AVOID_H
#define THANDOR_GAMEPLAY_ARMY_AVOID_H

#include <stdint.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/gameplay/army/avoid_core.h>

/* The user's wish of 27.11.2026: after the look-ahead "das Ausweichen zwischen fahrenden Einheiten nach dem Vorbild
   von RVO2". Switch ki.ini "ausweichen_fahrend" (AiImproved_AvoidMovingActive), single player only, never with
   "Original Thandor", every wheeled, tracked and water unit of every faction at every level.

   In the original two units notice each other only when one runs into the other: a collision is a full stop and a
   new plan (cause 3 of docs/plans/pathfinding.md). Here a driving unit looks AVOID_HORIZON_TICKS ahead, as in
   reciprocal velocity obstacles (van den Berg, Lin, Manocha 2008; the idea only, the code is new and samples a few
   headings instead of the linear programs of the RVO2 library):

   - Snapshot once per simulation step: every mobile unit on the ground or the water with a footprint, its velocity
     from how far it moved since the last step.
   - A unit that drives (ArmyGroundMovement_SteerAndDrive) and is more than AVOID_MIN_POINT_DISTANCE_Q12 from its
     route point (AVOID_FINAL_TARGET_Q12 when that is its final target: arriving is left to 17u "ankommen") tests its wish - full speed towards the route point - against every unit near it: the time until
     the two circles (both footprints plus AVOID_MARGIN_Q12) touch. Another driving unit that avoids as well counts
     reciprocally (it takes half: the test velocity is 2 v - v now); a standing unit, a walker or a glider counts as
     it moves.
   - Nothing within the horizon: the unit drives as before. Otherwise it picks among headings up to AVOID_MAX_STEPS
     steps of AVOID_STEP to either side, at full or half speed, or straight on at a crawl (AVOID_CRAWL_SHARE, no
     stop: a start from standstill plays the start sound again): the cost is the closeness of the next
     contact (AVOID_WEIGHT * horizon / time) plus the distance to the wish. Right of the way costs a little less than
     left (AVOID_SIDE_BIAS: two units head on both go right and pass), a change of the choice of the last tick costs
     AVOID_KEEP_BIAS (no zigzag). A heading the unit cannot take without stopping to turn
     (AVOID_TURN_LIMIT = OWN_DRIVE_TURN_ON_SPOT from its facing) is left out, and so is one whose point a field ahead lies on blocked
     ground, a building or a standing unit (the scratch grid, its own disc lifted).
   - The choice only turns the heading the unit steers for and caps its speed this tick; the route, the plan and the
     collision rules of the original and of 17t/17u stay as they are.

   The state lives in this module only (not saved). */

/* the numbers and the choice itself: avoid_core.h */

/* A new level or a loaded savegame (ArmyEvade_OnSessionStart). */
void Avoid_OnSessionStart();

/* Once per simulation step (ArmyEvade_OnSimulationStep): the snapshot of the units and the report. */
void Avoid_OnSimulationStep(uint32_t stepTicks);

/* drive_ground.cpp, ArmyGroundMovement_SteerAndDrive, before the turn: may turn the heading the unit steers for
   (*ioDesiredHeading) and gives the most it may advance this tick (*outAdvanceCapQ12, -1: no cap). currentAdvance is
   its advance per tick now, targetDistance the way to its route point routePoint. True when it changed something. */
bool Avoid_Steer(ModelRuntimeSlot *modelRuntime,int currentAdvanceQ12,uint32_t targetDistance,Q12 routePointXQ12,
                 Q12 routePointYQ12,uint32_t *ioDesiredHeading,int *outAdvanceCapQ12);

#endif /* THANDOR_GAMEPLAY_ARMY_AVOID_H */
