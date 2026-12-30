/*
 * Open Thandor
 * File: include/thandor/ui/frontend/ai_settings_panel.h
 * The page "KI-Einstellungen" of the options menu (own edition v17u, not part of the original game).
 */

#ifndef THANDOR_UI_FRONTEND_AI_SETTINGS_PANEL_H
#define THANDOR_UI_FRONTEND_AI_SETTINGS_PANEL_H

#include <thandor/ui/controls/types.h>

/* The user's wish of 25.11.2026: the switches of ki.ini in the options, to change them there (as the checkbox
   "Verbesserte Wegfindung" of 1.0.8). In the own edition that checkbox (advancedPathingCheckbox on the page
   "Erweitert") becomes the button "KI-Einstellungen ..." (the improved pathing of 1.0.8 is off there anyway); it
   opens this page in the place of the key binding page (settingsSubPageStack page 1, its title changed).

   The page lists the settings of ki.ini by group (Computergegner, Wegfindung und Fahrt, Spielregeln, Module): a
   left click on a row takes the next value, a right click the one before; "Standard" sets every listed value back
   to the default of ki.ini, "Zurueck" (or Esc) returns to the options page. Every change is written into ki.ini at
   once (AiImproved_IniSetValue: the line is changed in place, the comments stay) and applies from the next game
   on. With "Original Thandor" the values stay editable; the status line says they apply once the switch is off. */

/* Handler of FRONTEND_ACTION_ADVANCED_PATHING in the own edition: shows the page and attaches the list. */
void FrontendAiSettingsAction_OpenPage(UiNodeBase *sourceNode);

/* The key binding page opens: the page's title belongs to it again and the list is detached. */
void FrontendAiSettingsPage_ReleaseHost(UiNodeBase *frontendRoot);

/* v18h: the button "Mods" of the options page (below "Tastatur"), added at run time; called whenever the options page
   opens. With mods\grafik.ini also the button "Grafik" above "Anzeige": every switch of the mod "grafik" on one page.
   styleSource: a button of the page whose state flags and sound it takes. */
void FrontendModsButton_Ensure(UiNodeBase *optionsPage,UiFramedTextButtonControl *styleSource);

#endif /* THANDOR_UI_FRONTEND_AI_SETTINGS_PANEL_H */
