/*
 * Open Thandor
 * File: include/thandor/ui/frontend/campaign_factions.h
 * Faction and colours in the two-player campaigns played alone (Jdnr, Jan 28.12.2026; not part of the original game).
 */

#ifndef THANDOR_UI_FRONTEND_CAMPAIGN_FACTIONS_H
#define THANDOR_UI_FRONTEND_CAMPAIGN_FACTIONS_H

#include <stdint.h>

/* Jan: "wenn man die normalen spielt auch die andern Farben aussuchen kann bei Nimm 2 und Luke". In a local game of
   the campaigns level\nimm2.cgn and level\luke.cgn, not on the opposing side, the page "Partei auswaehlen" (the one of
   the single missions and of the network campaign) opens before the mission description: which of the two allied
   factions the player leads, and the colour of every faction. Two factions never share a colour. The choice is kept
   for the next missions of that campaign until the game is closed; a savegame keeps its colours by itself.
   Switch spielhilfen.ini "kampagne_farbwahl"; never with "Original Thandor". */

/* main_loop.cpp, the page action of the mission briefing: true when the faction page has to open first for the loaded
   level (once per loaded level). */
bool CampaignFactions_OpensPageFirst();

/* After FrontendTaskAssignmentPage_Initialize: shows the remembered faction and colours. */
void CampaignFactions_ApplyRemembered();

/* The faction page is open for a campaign mission (Next, Back and the mode buttons act differently then). */
bool CampaignFactions_PageOpen();

/* The page's "Next": keeps the choice and opens the mission briefing. */
void CampaignFactions_Finish();

/* The page's "Back": the page is left. */
void CampaignFactions_Leave();

/* A colour (1..8) another active faction than row + 1 has on the page. */
bool CampaignFactions_ColourTaken(int row,int colour);

/* The colours of the level about to start were chosen on the page (level_new.cpp leaves them alone then). */
bool CampaignFactions_ColoursChosen();

/* The colour (1..8) of the enemy, faction 3, in the "Nimm 2" mission that runs or is loaded in the menu; 8 (grey, the
   Golrathen) when it is unchanged or no such mission is there. */
uint32_t CampaignFactions_Nimm2EnemyColour();

#endif /* THANDOR_UI_FRONTEND_CAMPAIGN_FACTIONS_H */
