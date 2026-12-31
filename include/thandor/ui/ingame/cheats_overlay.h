/*
 * Open Thandor (ThJaNDoR)
 * In-game ESC-menu "Cheats" button and modal single-player cheat menu.
 * Saving and campaign progress stay enabled (unlike mod sandkasten).
 */

#ifndef THANDOR_UI_INGAME_CHEATS_OVERLAY_H
#define THANDOR_UI_INGAME_CHEATS_OVERLAY_H

#include <stdint.h>
#include <thandor/ui/core/types.h>

void InGameCheatsOverlay_EnsureMenuButton(UiNodeBase *gameMenuWindow,
                                          UiFramedTextButtonControl *styleSource,
                                          bool wanted);

void InGameCheatsOverlay_Open(UiNodeBase *sourceNode);

void InGameCheatsOverlay_Close();

bool InGameCheatsOverlay_IsOpen();

void InGameCheats_ResetSession();

bool InGameCheats_InfiniteResources(int factionIndex);

bool InGameCheats_InfiniteEnergy(int factionIndex);

/* Applies storage caps while preserving any cheat-granted Xenite/Tritium overflow until spent,
   and topping up stocks when "Rohstoffe unendlich" is active for the local player. */
void InGameCheats_CapFactionStocks(int factionIndex,
                                   uint32_t *xeniteCurrentQ4,
                                   uint32_t xeniteStorageLimitQ4,
                                   uint32_t *tritiumCurrentQ4,
                                   uint32_t tritiumStorageLimitQ4);

#endif /* THANDOR_UI_INGAME_CHEATS_OVERLAY_H */
