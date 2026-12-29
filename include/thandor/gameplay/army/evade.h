/*
 * Open Thandor
 * File: include/thandor/gameplay/army/evade.h
 * Making way in narrow places (not part of the original game).
 */

#ifndef THANDOR_GAMEPLAY_ARMY_EVADE_H
#define THANDOR_GAMEPLAY_ARMY_EVADE_H

#include <stdint.h>
#include <thandor/gameplay/army/types.h>

/* In the original a unit that runs into another unit simply stops; the unit in its way never reacts. In a narrow
   pass a unit that has arrived, is waiting at a guard post or is itself blocked becomes a permanent obstacle, the
   units behind it pile up and a large army jams.

   This module lets the unit in the way step aside: every vehicle, of the unit's own faction and of an allied one
   (relation 4 and up). An allied unit is only moved while it has no order of its own, so an order of the ally is
   never overridden. Enemy units and buildings are obstacles as before.

   The request is recorded by the movement code (drive_ground.cpp, drive_banking.cpp, walker.cpp) and carried out
   once per simulation step in ArmyEvade_OnSimulationStep, so no route is planned while a unit is being moved.

   This changes the course of the simulation, so it only runs in a single player session and only with
   ki.ini "ausweichen = an" (AiImproved_EvasionActive). A networked session keeps the original behaviour, otherwise
   the clients would drift apart. */

/* Step length: the two clearance radii plus this margin, and twice that on the second attempt. */
inline constexpr int ARMY_EVADE_STEP_MARGIN_Q12 = 0x200;

/* A unit that has stepped aside is left alone for this many game ticks (20 per second), so a jam does not make
   the same unit drive to and fro. */
inline constexpr uint32_t ARMY_EVADE_COOLDOWN_TICKS = 60;

/* Asked again from within this distance (Manhattan) of the spot it last stepped aside from, a unit counts as not
   having got anywhere, and its pause doubles, up to ARMY_EVADE_MAX_BACKOFF_STEPS doublings (3 s ... 48 s). */
inline constexpr int ARMY_EVADE_SAME_SPOT_Q12 = 0x800;
inline constexpr uint32_t ARMY_EVADE_MAX_BACKOFF_STEPS = 5;

/* A unit that is on its way itself is asked only once it has been standing on the same spot for this long while
   others keep running into it (two seconds): that is a real jam, not a moment of passing each other. Its order
   is kept in that case; only its next route point moves to the side, and it carries on afterwards. */
inline constexpr uint32_t ARMY_EVADE_STUCK_TICKS = 40;
/* v17h: with the improved pathing of 1.0.8 an own unit stuck on its way is pushed only after this long (6 s): P2
   waits for it and re-plans first */
inline constexpr uint32_t ARMY_EVADE_STUCK_IMPROVED_TICKS = 120;

/* Longer than this between two bumps and the unit is counted as freshly seen instead of long stuck. */
inline constexpr uint32_t ARMY_EVADE_STUCK_GAP_TICKS = 20;

/* Requests of one simulation step. */
inline constexpr int ARMY_EVADE_REQUEST_CAPACITY = 64;

/* Rings of spots around a group's move target: 6 + 12 + ... + 36 spots around the point itself, enough for a
   whole selection (32 units) even when many spots are blocked. */
inline constexpr int ARMY_FORMATION_RING_COUNT = 6;

/* The movement code ran into blockingModelRuntime on its way to the route point (waypointWorldXQ12,
   waypointWorldYQ12). Notes the request; nothing is moved here. Does nothing when the evasion is switched off,
   when the blocker is not a vehicle that may be asked, or when it already stepped aside recently. */
void ArmyEvade_RequestStepAside
          (ModelRuntimeSlot *blockedModelRuntime,Q12 waypointWorldXQ12,Q12 waypointWorldYQ12,
          ModelRuntimeSlot *blockingModelRuntime,WorldRuntimeContext *worldRuntime);

/* The same for the walkers, whose feet run into things one at a time (walker.cpp): the direction comes from the
   walker's own movement target instead of a route point of the step. */
void ArmyEvade_RequestStepAsideForMovementTarget
          (ModelRuntimeSlot *blockedModelRuntime,ModelRuntimeSlot *blockingModelRuntime,
          WorldRuntimeContext *worldRuntime);

/* Once per simulation step (InGameTick_RunSimulationStep, next to AiImproved_OnSimulationStep): advances the
   module's clock and carries out the noted requests in the order they came in. */
void ArmyEvade_OnSimulationStep(uint32_t stepTicks,WorldRuntimeContext *worldRuntime);

/* A new level or a loaded savegame: forgets the clock and the pending requests. */
void ArmyEvade_OnSessionStart();

/* v17s, with ki.ini "ausweichen = an": called every step by a unit factory that waits for its new unit to leave
   (ARMY_FACTORY_STATE_WAITING_EXIT). True when the unit has been standing in the door for three seconds and is to be
   sent out again, to the point returned (in turns the door point and a point farther out). */
/* how often a unit standing on one spot in its factory's door has been sent out again (0: it stands in no door) */
uint32_t ArmyEvade_FactoryExitRetries(const ArmyRuntimeSlot *armyRuntime);

bool ArmyEvade_FactoryExitRetry(ArmyRuntimeSlot *leavingArmy,ModelRuntimeSlot *factoryModelRuntime,Q12 doorWorldXQ12,
                                Q12 doorWorldYQ12,Q12 *outTargetWorldXQ12,Q12 *outTargetWorldYQ12);

/* ---- Fabriktor (from Open Thandor Rust, 13.12.2026) ---- */

/* Jan, 13.12.2026: "will nicht raus aus der Fabrik, und das Fahrzeug faehrt nicht zur Seite, wenn das naechste
   kommt". With ki.ini "ausweichen = an" (single player, never with "Original Thandor"):
   - a vehicle that leaves its factory has the right of way over every own or allied vehicle in front of the door,
     also over one that has a way or an order of its own but does not get on, and over one that waits before a
     narrow section (ArmyEvade_RequestStepAside, ArmyEvade_FactoryExitRetry);
   - the vehicle in front of the door drives to the side, not along its own axis (that is the door lane), to a
     spot outside every door lane, and does not come back to its place (ArmyEvade_StepAside);
   - nobody backs up into a door lane or returns to a place in one (lines.cpp, "zuruecksetzen");
   - "hintereinander" and "abstand" do not hold a vehicle while it leaves its factory (drive_ground.cpp).
   The door lane of a unit factory: from the spawn point inside the hall (model lookup key 0/5) through the exit
   point (key 1/5) to half that length beyond the exit. */

/* The point lies in the door lane of a unit factory of the faction or of a party friendly with it (both ways): no
   farther from the lane's middle line than radiusQ12 (the asking unit's footprint radius) plus half a field. Always
   false without "ausweichen". */
bool ArmyEvade_InFactoryDoor(int factionIndex,Q12 worldXQ12,Q12 worldYQ12,int radiusQ12);

/* The unit is still leaving the factory that built it (it takes no orders yet and is linked to the factory). */
bool ArmyEvade_LeavingFactory(const ArmyRuntimeSlot *armyRuntime);

/* ---- v17j: the gap to the unit ahead in narrow places ---- */

/* The user's idea of 19.11.2026: in the narrow places units drive into each other's back and wedge; keeping a gap
   to the one ahead lets the front units manoeuvre. With ki.ini "abstand = an" (AiImproved_SpacingActive) a ground
   unit inside a narrow place of the map file (AiMapSites_InNarrowPlace) does not drive on while an own or allied
   unit that is itself on its way stands ahead of it (within 40 degrees of its way, heading the same way within
   70 degrees) closer than the two footprints plus ARMY_SPACING_GAP_Q12. It holds at most
   ARMY_SPACING_MAX_HOLD_TICKS at a time and then drives ARMY_SPACING_FREE_TICKS without holding, so a unit ahead
   that is stuck itself never stops the queue for good. Standing units ahead are left to the evasion as before.
   Off by default: on Sumpfland (level 7, 100 minutes, 19.11.2026) it did not lower the share of stuck units
   (minute 30-60: 16 % with it, 11-12 % without). */
inline constexpr int ARMY_SPACING_GAP_Q12 = 3 * 0x1000 / 4;
inline constexpr uint32_t ARMY_SPACING_MAX_HOLD_TICKS = 60;
inline constexpr uint32_t ARMY_SPACING_FREE_TICKS = 40;

/* Called by the ground movement (drive_ground.cpp) before the unit moves to nextWorldX/Y: true = hold this tick. */
bool ArmyEvade_HoldForUnitAhead(ModelRuntimeSlot *moverModelRuntime,Q12 nextWorldXQ12,Q12 nextWorldYQ12);

/* ---- spreading a group's move target ---- */

/* A selection that stands too widely apart keeps no formation in the original: every unit is sent to the very
   same world point, they arrive one after the other, the first ones take the spot and the rest pile up behind
   them, often still inside the pass they came through.

   With ki.ini "aufstellung = an" every unit of such a selection gets a free spot of its own around the point
   instead: the point itself, then rings of 6, 12, 18 ... spots around it, each at the unit's own width. Spots
   on rock, in lava, in the water or inside a building are skipped, so the group lands on ground it can really
   stand on. Only for a single player session, as with the evasion. */
bool ArmyFormation_Active();

/* The spotNumber-th free spot around (targetWorldXQ12, targetWorldYQ12) for a unit of this definition, counting
   the spots that a unit of its size can stand on. False when even the outermost ring has none; the caller then
   keeps the plain target. */
bool ArmyFormation_GroupSpot
          (int spotNumber,ModelDefinition *modelDefinition,Q12 targetWorldXQ12,Q12 targetWorldYQ12,
          Q12 *outWorldXQ12,Q12 *outWorldYQ12);

/* Sends every self-driving unit of a widely spread selection to a free spot of its own around the target, as
   ArmyFormation_GroupSpot, but light units in front: the units are taken fastest first (lighter first among
   equally fast ones), and each takes the free spot lying furthest along the way from the selection's centre to
   the target. The fast, light units thus stand at the front edge and the heavy ones behind them, and the light
   ones, which arrive first anyway, are no longer in the way of the heavy ones on the last stretch. Returns a
   bit mask of the selection entries it sent (bit i = entries[i]); the caller handles the others as before. */
uint32_t ArmyFormation_SendSelectionLightFirst
          (struct SelectionPointerArray32 *selection,Q12 targetWorldXQ12,Q12 targetWorldYQ12);

/* v17h: the formation slots of the improved pathing (PathingFormation_AssignPointSlots) handed out light units
   first (faster first, then less armour): the units of the selection in that order take the slots that lie
   farthest along the way to the point. Only with "aufstellung = an" (ArmyFormation_Active). */
struct SelectionPointerArray32;
void ArmyFormation_ReorderSlotsLightFirst(SelectionPointerArray32 *selection,Q12 targetWorldXQ12,Q12 targetWorldYQ12,
                                          Q12 slotWorldX[32],Q12 slotWorldY[32]);

#endif /* THANDOR_GAMEPLAY_ARMY_EVADE_H */
