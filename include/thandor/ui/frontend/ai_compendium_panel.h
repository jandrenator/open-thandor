/*
 * Open Thandor (ThJaNDoR)
 * In-game AI Compendium ("KI-Nachschlagewerk") overlay opened from the middle laser-barrier
 * door in the 3D main menu hall.
 */

#ifndef THANDOR_UI_FRONTEND_AI_COMPENDIUM_PANEL_H
#define THANDOR_UI_FRONTEND_AI_COMPENDIUM_PANEL_H

#include <thandor/ui/controls/types.h>

void FrontendCompendiumOverlay_Open(UiNodeBase *frontendRoot);
void FrontendCompendiumOverlay_Close();
bool FrontendCompendiumOverlay_IsOpen();
void FrontendCompendiumOverlay_Reset();

#endif /* THANDOR_UI_FRONTEND_AI_COMPENDIUM_PANEL_H */
