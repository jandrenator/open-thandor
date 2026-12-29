/*
 * Open Thandor
 * File: include/thandor/gameplay/army/lines.h
 * The own pathing of the own edition (v17t, not part of the original game): lines, single file, no pushing,
 * backing off.
 */

#ifndef THANDOR_GAMEPLAY_ARMY_LINES_H
#define THANDOR_GAMEPLAY_ARMY_LINES_H

#include <stdint.h>
#include <thandor/gameplay/army/types.h>

/* The user's wish of 25.11.2026: "die Wegfindung neu komplett, Eds Wegfindung nutzen, einmal verteilen auf
   verschiedene Linien, wo es nur wenige gibt, soll die Pflicht bestehen hintereinander zu fahren", plus the point
   left out in 17s (the plans of other units send standing units away) and units that back off ("ihren Schritt
   rueckwaerts machen"). Four parts, each with its own switch in ki.ini (AiImproved_LinesActive ...), single
   player only, never with "Original Thandor", for every ground vehicle of every faction at every level:

   linien             A move of a wheeled or tracked vehicle or a walker over at least LINES_MIN_TRIP_Q12 runs along
                      Ed's route network of the map file (ki-plaetze/<map>.txt: "weg", "wegalt", "quellweg"): the
                      network is searched from every node near the unit to every node near the target, the route is
                      turned into route points every LINES_POINT_SPACING_Q12, and the unit drives from point to
                      point with the original planner (one leg at a time, the final target stays its movement
                      target). Units that get an order in the same moment (a selection, an AI group, up to
                      LINES_BATCH_TICKS apart for the waves of the AI) to about the same target share a batch: up to
                      LINES_MAX_ROUTES routes that leave each other, and each unit is given one of them once
                      (the nearest, every unit already on it costing LINES_LOAD_PENALTY_Q12) and keeps it.

   hintereinander     Narrow sections: runs of network nodes where the terrain leaves less than
                      LINES_NARROW_WIDTH_Q12 across the line (measured once per level on the scratch grid). Inside a
                      section the own and allied units drive one direction at a time, and they enter one behind the
                      other (the next one only when the one before is LINES_ENTRY_GAP_Q12 inside). A unit that comes
                      while the other direction is inside, or too close behind the last one in, waits before the
                      section (at most LINES_MAX_WAIT_TICKS). Like a one-lane bridge: once a unit has waited
                      LINES_TURN_TICKS for the other direction, no more units of that direction are let in, so the
                      waiting side gets its turn as soon as the section is clear. Only a unit that gets on counts (just let in, or half
                      a field in the last 2 s); sections shorter than LINES_SECTION_MIN_LENGTH_Q12 are left out.

   nicht_wegschieben  The route planning of one unit no longer moves a standing unit (EntityPathing_UpdateRouteSegment):
                      it keeps its place. Driving units keep the lane re-planning of the original (keeping their
                      lines instead made more units collide in the test of 25.11.2026).

   zuruecksetzen      A standing unit that is in the way (ArmyEvade_StepAside) first moves along its own axis, away
                      from the unit it blocks, backwards without turning when it faces it; one without an order of
                      its own goes back to its place afterwards. A driving unit that has been blocked for
                      LINES_STUCK_TICKS by a unit that does not give way (coming towards it, stuck, an enemy, a
                      building) backs off LINES_REVERSE_Q12 by itself; of two that meet head on only the one without
                      priority does (in a section: the one against the direction inside, else the computer's unit
                      before the player's, else the higher slot).

   The state lives in this module only (not saved): after loading a savegame the units carry on with the
   original pathing until their next order. */

inline constexpr int LINES_MIN_TRIP_Q12 = 12 * 0x1000;
inline constexpr int LINES_POINT_SPACING_Q12 = 10 * 0x1000;
inline constexpr int LINES_MAX_ROUTES = 3;
inline constexpr int LINES_LOAD_PENALTY_Q12 = 3 * 0x1000;
inline constexpr uint32_t LINES_BATCH_TICKS = 15 * 20;
inline constexpr int LINES_NARROW_WIDTH_Q12 = 13 * 0x1000 / 4;
/* a section must be at least this long for the one-direction rule (shorter pinches are left to making way) */
inline constexpr int LINES_SECTION_MIN_LENGTH_Q12 = 3 * 0x1000;
inline constexpr int LINES_ENTRY_GAP_Q12 = 8 * 0x1000 / 5;
inline constexpr uint32_t LINES_MAX_WAIT_TICKS = 12 * 20;
/* units of the AI wait longer for oncoming traffic and for damaged ones coming home (ki.ini "reparatur_vorfahrt") */
inline constexpr uint32_t LINES_MAX_WAIT_COMPUTER_TICKS = 30 * 20;
inline constexpr int LINES_REPAIR_AT_ONCE = 3;
/* Lines_WayBeyondNarrow looks this far along the way out of the base */
inline constexpr double LINES_OUTSIDE_MAX_WAY = 50.0 * 0x1000;
inline constexpr uint32_t LINES_TURN_TICKS = 3 * 20;
inline constexpr uint32_t LINES_STUCK_TICKS = 4 * 20;
inline constexpr int LINES_REVERSE_Q12 = 5 * 0x1000 / 2;
/* rear first for 2 s at most, then 2 s forwards only (from Open Thandor Rust, 6.12.2026) */
inline constexpr uint32_t LINES_REVERSE_MAX_TICKS = 2 * 20;
inline constexpr uint32_t LINES_REVERSE_PAUSE_TICKS = 2 * 20;
/* kolonne (Lines_SameMarch): goals of one march order lie at most 12 fields apart (as in Open Thandor Rust) */
inline constexpr int LINES_COLUMN_GOALS_Q12 = 12 * 0x1000;
/* a unit joins its line LINES_JOIN_AHEAD + (its place in the batch % LINES_JOIN_STAGGER) steps of LINES_JOIN_STEP_Q12
   past its nearest point (from Open Thandor Rust, 6.12.2026) */
inline constexpr int LINES_JOIN_STEP_Q12 = 9 * 0x1000 / 2;
inline constexpr uint32_t LINES_JOIN_AHEAD = 2;
inline constexpr uint32_t LINES_JOIN_STAGGER = 3;

/* A new level or a loaded savegame (ArmyEvade_OnSessionStart): forgets everything, the network is read again. */
void Lines_OnSessionStart();

/* Once per simulation step (ArmyEvade_OnSimulationStep): reads the network, decides who may enter a narrow section,
   who backs off, who goes back to his place. */
void Lines_OnSimulationStep(uint32_t stepTicks,WorldRuntimeContext *worldRuntime);

/* A move order was started (ArmyRuntime_StartRoutedMoveCommand, ArmyRuntime_StartMoveCommandWithFallbackWaypoints):
   plans the route over the network and starts its first leg, or leaves the move as it is. */
void Lines_OnMoveStarted(ArmyMovementRuntime *movementRuntime,Q12 targetWorldXQ12,Q12 targetWorldYQ12);

/* The way from a base to a hostile one, from 5 to 18 fields beyond the last narrow section near the base (in the first
   60 %, at most LINES_OUTSIDE_MAX_WAY): fills up to capacity points and returns their number, 0 when no narrow section
   lies on it. */
int Lines_WayBeyondNarrow(Q12 homeX,Q12 homeY,Q12 foeX,Q12 foeY,Q12 *outX,Q12 *outY,int capacity);

/* Every movement step of a unit (start of ArmyRuntime_UpdateMovementAndWaypoints): drops a route whose move has
   ended or changed, and takes the next route point once the unit is near the current one. */
void Lines_UpdateLeg(ArmyMovementRuntime *movementRuntime);

/* The unit has reached its route end short of its final target (ArmyRuntime_UpdateMovementAndWaypoints, before the
   direct move to the final target): true when the next leg of its route was started instead. */
bool Lines_ContinueRoute(ArmyMovementRuntime *movementRuntime);

/* The unit drives along a route of the network. */
bool Lines_HasRoute(const ArmyRuntimeSlot *armyRuntime);

/* Taken over from Open Thandor Rust (ki.ini "kolonne", AiImproved_ColumnActive): both units are own or allied, both
   have a plain move (not following a target) whose goals - the final target of a trip along the lines, else the move
   target - lie within LINES_COLUMN_GOALS_Q12 of each other, and both drive the same way to them (the vectors from each
   unit to its goal point less than 90 degrees apart). Such units are one column: in a narrow section never oncoming
   traffic for each other, and the one blocked by the other waits (drive_own.cpp) instead of backing off or side-
   stepping. Always false with the switch off. */
bool Lines_SameMarch(const ArmyRuntimeSlot *unitArmy,const ArmyRuntimeSlot *otherArmy);

/* drive_ground.cpp: the unit stands this tick (it waits before a narrow section, or pauses after backing off). */
bool Lines_HoldThisTick(ModelRuntimeSlot *modelRuntime);

/* drive_ground.cpp: the unit drives backwards to its route point this tick. */
bool Lines_ReverseThisTick(ModelRuntimeSlot *modelRuntime);

/* drive_ground.cpp: the unit ran into blockingModelRuntime this tick. */
void Lines_NoteBlocked(ModelRuntimeSlot *blockedModelRuntime,ModelRuntimeSlot *blockingModelRuntime);

/* evade.cpp: the unit waits in the queue before a narrow section; a unit behind it that drives the same way must
   not push it in. */
bool Lines_IsQueued(const ArmyRuntimeSlot *armyRuntime);

/* route.cpp (nicht_wegschieben): the plan of another unit leaves this one where it is and on its line. */
bool Lines_KeepInPlace(const ArmyRuntimeSlot *armyRuntime);

/* route.cpp: counts a move the original would have given here. */
void Lines_NotePushPrevented(bool standing);

/* evade.cpp (zuruecksetzen): the unit is sent to (x, y) to make way; it drives there backwards when the point lies
   behind it, and with returnLater it goes back to (fromX, fromY) afterwards. */
void Lines_NoteStepMove(ArmyRuntimeSlot *armyRuntime,Q12 worldXQ12,Q12 worldYQ12,bool returnLater,Q12 fromWorldXQ12,
                        Q12 fromWorldYQ12);

/* evade.cpp (Fabriktor, from Open Thandor Rust 13.12.2026): the unit was sent out of a factory's door lane; for the
   next four seconds it is not held before a narrow section ("hintereinander") and does not queue there. */
void Lines_NoteDoorStep(ArmyRuntimeSlot *armyRuntime);

/* evade.cpp (zuruecksetzen): the order of the directions for a unit in the way (heading of the unit it blocks):
   first along its own axis away from that unit (backwards when it faces it). Fills up to 2 headings and whether each
   is backwards; returns the number. */
int Lines_StepBackHeadings(const ArmyRuntimeSlot *blockerArmy,AngleTurn32 blockedHeading,AngleTurn32 outHeadings[2],
                           bool outBackwards[2]);

#endif /* THANDOR_GAMEPLAY_ARMY_LINES_H */
