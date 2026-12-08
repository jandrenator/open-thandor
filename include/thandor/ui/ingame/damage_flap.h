/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/ui/ingame/damage_flap.h
 * Project code (not in the original game)
 */

#pragma once

/* open-thandor v18b (ki.ini "schadensklappe"): the damage flap of the side panel.

   Below the THANDOR plate the side panel's bottom piece (panel0.gfx subresource 5) goes on as a grey plate with a
   handle between two lattice rails - shown as far as the window is higher than 600 logical lines, and without a
   function in the original. While the pointer rests on a unit the selection can act on (the target cursor,
   WORLD_CURSOR_TARGET), that plate slides down and uncovers a dark field with text only: the unit's name and armour
   and what the selected units do to it - the damage of one volley, the damage per second and about how long that
   takes. For a repair vehicle on a damaged own unit the same with the repair. Without a target the plate goes up
   again.

   Display only: nothing of the game state is changed, the numbers are read from the same definitions the game
   fights with (ShotDefinition.targetClassImpactDamageQ12 for the class of the pointed unit, ModelDefinition.
   reloadTicks, the shots of a volley, ModelRuntimeSlot.health). Single player only, never with "Original Thandor",
   not in the map editor.

   Like the objective overlay (ui/ingame/objective_overlay.h) the flap is a node in module storage that is linked
   into each new in-game root after UiRootStack_Push and unlinked before the root is freed; here it follows the
   bottom piece in the side panel's page, so it is drawn right above it and disappears with the side panel. */

#include <thandor/ui/controls/types.h>
#include <thandor/ui/ingame/types.h>

/* Links the flap's node into a new in-game root (gameplay/session/startup.cpp, after ObjectiveOverlay_AttachToRoot)
   and resets its state. */
void DamageFlap_AttachToRoot(InGameRuntimeRoot *root);

/* Unlinks the node before the root is freed. */
void DamageFlap_DetachFromRoot(InGameRuntimeRoot *root);

/* Once per frame of the in-game UI root (InGameUiRoot_UpdateFrame), after the hovered node gave cursorFrame: decides
   whether the pointer rests on a target, renews the numbers and moves the flap. */
void DamageFlap_UpdateFrame(uint32_t cursorFrame);

void InGameDamageFlap_DrawClipped(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight, UiPixelCoordinate clipTop,
                                  UiPixelCoordinate clipLeft, UiNodeBase *node);
UiNodeBase *InGameDamageFlap_HitTest(UiPixelCoordinate pointerY, UiPixelCoordinate pointerX, UiNodeBase *node);

extern UiNodeVtable g_InGameDamageFlapVtable;
