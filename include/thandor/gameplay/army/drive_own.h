/*
 * Open Thandor
 * File: include/thandor/gameplay/army/drive_own.h
 * The own core of driving of the own edition (v17u, not part of the original game): curves, waiting, arriving,
 * gliders.
 */

#ifndef THANDOR_GAMEPLAY_ARMY_DRIVE_OWN_H
#define THANDOR_GAMEPLAY_ARMY_DRIVE_OWN_H

#include <stdint.h>
#include <thandor/gameplay/army/types.h>

/* The user's wish of 25.11.2026: "greife gleich im Kern ein des Spiels moeglichst tief", own code instead of the
   improved pathing of 1.0.8 (which stays off in the own edition). The causes are those measured in
   docs/plans/pathfinding.md (stop - turn - drive rhythm); the code here is new. Four parts, each with its own
   switch in ki.ini (AiImproved_CurvesActive ...), single player only, never with "Original Thandor", every unit of
   every faction at every level:

   kurven    ArmyGroundMovement_SteerAndDrive (drive_ground.cpp): the original stands and turns on the spot when the
             heading error is above 45 degrees, and within 6000 of ANY route point above 1.4 degrees - so nearly
             every new route point was a stop. Now the unit drives on while it turns, up to OWN_DRIVE_TURN_ON_SPOT,
             at full speed up to OWN_DRIVE_FULL_SPEED_ERROR and then slower (down to OWN_DRIVE_CURVE_MIN_SHARE_Q12),
             and never faster than the turn it can make reaches the route point (no circling round it). The narrow
             alignment of the original is kept only for the final target. Chosen in the pathing arena of 25.11.2026
             (tools/test/make_arena.py): wider curves (up to 100 degrees, slower) made the ways longer than the
             turning they saved; units with a quick turn (the jeep) lose a little time by curves even so.

   warten    The original treats every collision like "route point reached": a unit that moved re-plans at once,
             one that did not waits the whole retry countdown (3.2 s). Now a wheeled, tracked, water or glider unit
             that runs into an own or allied unit waits without a plan (it goes on as soon as the way is free):
             behind one driving the same way OWN_DRIVE_WAIT_MOVING_TICKS, one crossing OWN_DRIVE_WAIT_CROSSING_TICKS,
             a standing one OWN_DRIVE_WAIT_STANDING_TICKS (ArmyEvade asks that one to make way); then it plans anew at
             once. Head on, the unit without priority steps aside (computer before human, else the higher slot) and
             the other waits for it; without room for the step both plan anew at once, as in the original.

   ankommen  The original sends a unit next to its target on to the target again and again when friendlies stand
             there ("point order: 4 of 10 arrive"). Now a unit within OWN_DRIVE_ARRIVE_NEAR_Q12 of its final target
             has arrived when an own or allied standing unit occupies the target, or when it plans
             OWN_DRIVE_ARRIVE_TRIES times there without getting nearer.

   gleiter   A glider (class 17) restarts from standstill at every new route point in the original. Now it keeps its
             speed when the new direction differs by at most OWN_DRIVE_GLIDER_KEEP, and keeps the share cos(angle) up
             to a quarter turn.

   The state lives in this module only (not saved). */

inline constexpr uint32_t OWN_DRIVE_TURN_ON_SPOT = 0x10000 * 60 / 360;       /* 60 degrees */
inline constexpr uint32_t OWN_DRIVE_FULL_SPEED_ERROR = 0x10000 * 45 / 360;   /* 45 degrees, the original's far limit */
inline constexpr int OWN_DRIVE_CURVE_MIN_SHARE_Q12 = 0x1000 * 6 / 10;        /* 60 % of the speed at 60 degrees */
inline constexpr uint32_t OWN_DRIVE_WAIT_MOVING_TICKS = 30;                  /* 1.5 s */
inline constexpr uint32_t OWN_DRIVE_WAIT_COLUMN_TICKS = 60;                  /* 3 s behind the own column (kolonne) */
inline constexpr uint32_t OWN_DRIVE_WAIT_CROSSING_TICKS = 15;                /* 0.75 s */
inline constexpr uint32_t OWN_DRIVE_WAIT_STANDING_TICKS = 20;                /* 1 s */
inline constexpr uint32_t OWN_DRIVE_SIDE_STEP_PAUSE_TICKS = 40;              /* 2 s between two side steps */
inline constexpr int OWN_DRIVE_ARRIVE_NEAR_Q12 = 3 * 0x1000;
inline constexpr int OWN_DRIVE_ARRIVE_TRIES = 3;
inline constexpr uint32_t OWN_DRIVE_GLIDER_KEEP = 0x10000 * 20 / 360;       /* 20 degrees */

/* A new level or a loaded savegame (ArmyEvade_OnSessionStart). */
void OwnDrive_OnSessionStart();

/* Once per simulation step (ArmyEvade_OnSimulationStep): the clock and the report. */
void OwnDrive_OnSimulationStep(uint32_t stepTicks);

/* kurven, drive_ground.cpp: decides for this tick whether the unit may drive (true) or has to stand and turn on the
   spot (false). The far and near limits and the interpolation distance are the definition's, used as in the
   original but only for the final target. */
bool OwnDrive_CurveAllowsDriving(const ArmyRuntimeSlot *armyRuntime,uint32_t facingAngle,uint32_t desiredHeading,
                                 uint32_t targetDistance,Q12 routePointXQ12,Q12 routePointYQ12,uint32_t farLimit,
                                 uint32_t nearLimit,int interpolationDistanceQ12);

/* kurven, drive_ground.cpp: the advance per tick after the acceleration, capped for the curve. */
int OwnDrive_CurveAdvance(int advancePerTickQ12,uint32_t facingAngle,uint32_t desiredHeading,uint32_t targetDistance,
                          int turnRateLimitAnglePerTick);

/* warten, drive_ground.cpp and drive_banking.cpp: the unit ran into blockingModelRuntime. True: it waits this tick
   without "route point reached" (no new plan); false: the original goes on (a new plan, at once when the wait was
   used up). */
bool OwnDrive_HoldForBlocker(ModelRuntimeSlot *modelRuntime,ModelRuntimeSlot *blockingModelRuntime);

/* ankommen, move_orders.cpp: called where the original plans the move towards the final target anew. True when the
   unit has arrived instead; then the movement is finished and *outWorldX/Y hold its position. */
bool OwnDrive_TestArrived(ArmyMovementRuntime *movementRuntime,Q12 *outWorldXQ12,Q12 *outWorldYQ12);

/* gleiter, drive_banking.cpp: a new route point. The share of its speed (Q12, 0x1000 = all) the glider at
   (x, y) keeps on the way to the new point; -1 when the original restart from standstill applies (switch off, the
   new way a quarter turn or more off the old one, or the new point where it stands). */
int OwnDrive_GliderSpeedShareQ12(Q12 worldXQ12,Q12 worldYQ12,uint32_t facingAngle,Q12 oldPointXQ12,Q12 oldPointYQ12,
                                 Q12 newPointXQ12,Q12 newPointYQ12);

#endif /* THANDOR_GAMEPLAY_ARMY_DRIVE_OWN_H */
