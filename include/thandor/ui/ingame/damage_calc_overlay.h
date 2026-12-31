/*
 * Open Thandor (ThJaNDoR)
 * In-game ESC-menu "Kampfrechner" button and modal damage calculator overlay
 * (100% original Thandor vehicles, buildings, turrets & weapons, including dual-weapon support).
 */

#ifndef THANDOR_UI_INGAME_DAMAGE_CALC_OVERLAY_H
#define THANDOR_UI_INGAME_DAMAGE_CALC_OVERLAY_H

#include <thandor/ui/controls/types.h>

void InGameDamageCalcOverlay_EnsureMenuButton(UiNodeBase *gameMenuWindow,
                                              UiFramedTextButtonControl *styleSource,
                                              bool wanted,
                                              bool cheatsButtonShown);

void InGameDamageCalcOverlay_Open(UiNodeBase *sourceNode);

void InGameDamageCalcOverlay_Close();

bool InGameDamageCalcOverlay_IsOpen();

void InGameDamageCalc_ResetSession();

#endif /* THANDOR_UI_INGAME_DAMAGE_CALC_OVERLAY_H */
