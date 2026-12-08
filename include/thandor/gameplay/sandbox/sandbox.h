/*
 * Open Thandor
 * File: include/thandor/gameplay/sandbox/sandbox.h
 * The sandbox mode (not part of the original game).
 */

#ifndef THANDOR_GAMEPLAY_SANDBOX_SANDBOX_H
#define THANDOR_GAMEPLAY_SANDBOX_SANDBOX_H

#include <stdint.h>

/* Sandbox: a free building mode for a single player session. v18l: the mod "sandkasten" (mods\sandkasten.ini,
   gameplay/ai/mod_catalog.h; "aktiv = an" turns it on, ab Werk aus, with the main mod), read at every mission start;
   up to 18k a separate build with its own file sandkasten.ini. It is meant for building bases by hand, for example
   to show how the computer could lay out its bases:
     alles_erforscht       every technology of the map is unlocked for factions 1..7 at the first step
     rohstoffe_unendlich   Xenite and Tritium never run out (the stock is topped up every step, no storage cap)
     energie_unendlich     the energy supply always covers the demand (no Tritium is burnt for it)
     ki_baut_nicht         the computer factions plan nothing (no building, buying, research or attacks)
     frieden               all factions friendly (relation 4) and frozen there, so no unit fires at another
     alles_sehen           no fog: the whole map is revealed for the local faction (as for an ended one) and
                           all factions' units and buildings are visible
   and the key Ctrl+Alt+P switches the local player to the next active faction (its units, build menu, resources).
   A sandbox game cannot be saved (save button and autosave refuse) and a won mission gets no mark in the campaign
   progress. Instead Ctrl+Alt+K writes a map image: sandkasten_<map>_<n>.txt (every cell: height, Xenite/Tritium;
   every building and unit: faction, ARM id, name, position, field cell, heading) and sandkasten_<map>_<n>.bmp (a
   top view of the same) next to the game.

   Everything here changes the course of the simulation, so it only runs in a single player session and never with
   the "Original Thandor" switch; a networked session is untouched. The tritium bug of the economy
   (InGameFactionEconomy_AllocateFactionEnergy, step ticks > 1) is left as it is. */

/* Reads the mod "sandkasten" and the test switch OPEN_THANDOR_SANDBOX; called at the start of every session, beside
   AiImproved_LoadSettings. */
void Sandbox_LoadSettings();

/* True when the sandbox is on for this session (single player, not "Original Thandor"). */
bool Sandbox_Active();

/* The single switches (all false while the sandbox is off). */
bool Sandbox_InfiniteResources();
bool Sandbox_InfiniteEnergy();
bool Sandbox_SkipsAiPlanning();
bool Sandbox_SeesAll();

/* The energy supply (Q4) that replaces the faction's own with "energie_unendlich". */
uint32_t Sandbox_EnergySupplyQ4();

/* Once per simulation step (tick.cpp): the one-time setup (research, peace) and the resource top-up. */
void Sandbox_OnSimulationStep();

/* Ctrl+Alt+P: the local player takes over the next active faction. */
void Sandbox_SwitchToNextFaction();

/* Ctrl+Alt+K: writes the map image (text and picture) of the current state. */
void Sandbox_RequestMapImage();

/* Ctrl+Alt+L: from now on the computer factions play (no AI pause, peace and endless resources/energy end). */
void Sandbox_ReleaseAi();

/* True when the sandbox ran in the current (or the session just ended): no saving, no campaign progress. Stays
   set until the next session start. */
bool Sandbox_RanThisSession();

/* The save button was pressed in a sandbox game: says so in the message window. */
void Sandbox_NoteSaveRefused();

#endif /* THANDOR_GAMEPLAY_SANDBOX_SANDBOX_H */
