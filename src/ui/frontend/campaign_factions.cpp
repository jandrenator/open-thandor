/*
 * Open Thandor
 * File: src/ui/frontend/campaign_factions.cpp
 * Faction and colours in the two-player campaigns played alone (Jdnr, Jan 28.12.2026; not part of the original game);
 * see include/thandor/ui/frontend/campaign_factions.h.
 */

#include <thandor/ui/frontend/campaign_factions.h>

#include <type_traits>

#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/session/scenario_load.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/frontend/common.h>
#include <thandor/ui/frontend/faction_setup.h>
#include <thandor/ui/frontend/main_loop.h>
#include <thandor/ui/frontend/task_assignment.h>

namespace {

constexpr uint32_t GREY = 8;
constexpr uint32_t PURPLE = 7;
constexpr int ROWS = 7;

/* the level title text indexes of the two campaigns */
struct Campaign {
  uint32_t firstTitle;
  uint32_t lastTitle;
  bool chosen;      /* the page was finished in this campaign since the game started */
  int faction;      /* the player's faction, 1.. */
  int colours[ROWS];
};
Campaign s_campaigns[] = {{14, 18, false, 1, {}}, {43, 46, false, 1, {}}};
constexpr int NIMM2 = 0;

const FrontendLoadedLevelAsset *s_preparedLevel = nullptr; /* the page was opened for this loaded level */
bool s_pageOpen = false;
bool s_coloursChosen = false;

bool LocalGame()
{
  return (g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) == SESSION_NETWORK_ROLE_LOCAL;
}

/* the campaign of the level loaded in the menu, nullptr for any other level */
Campaign *LoadedCampaign()
{
  if ((g_FrontendLoadedCampaignAsset == nullptr) || (g_FrontendLoadedLevelAsset == nullptr)) {
    return nullptr;
  }
  const uint32_t title = (uint32_t)g_FrontendLoadedLevelAsset->header.titleTextResourceIndex;
  for (Campaign &campaign : s_campaigns) {
    if ((title >= campaign.firstTitle) && (title <= campaign.lastTitle)) {
      return &campaign;
    }
  }
  return nullptr;
}

int SlotColour(int row)
{
  return (int)g_FrontendLoadedLevelAsset->playerSlots[row].aiClassOrMode + row + 1;
}

/* the colour of a row in the level's player slot and on its button */
void SetSlotColour(int row,int colour)
{
  auto &offset = g_FrontendLoadedLevelAsset->playerSlots[row].aiClassOrMode;
  offset = static_cast<std::remove_reference_t<decltype(offset)>>(colour - (row + 1));
  g_FrontendRootNode->NodeAt<UiFramedTextButtonControl>(
      g_FrontendTaskAssignmentControlOffsets.factionControls.offsets[row])->textResourceId =
      TEXT_ID_FACTION_NAME_BASE + colour;
}

int ActiveRows()
{
  const uint32_t count = g_FrontendLoadedLevelAsset->worldSettings.activeFactionCount;
  return count > (uint32_t)ROWS ? ROWS : (int)count;
}

} // namespace

bool CampaignFactions_OpensPageFirst()
{
  if (s_preparedLevel != nullptr && s_preparedLevel == g_FrontendLoadedLevelAsset) {
    s_preparedLevel = nullptr; /* the page was finished for it: now the briefing */
    return false;
  }
  s_preparedLevel = nullptr;
  s_pageOpen = false;
  s_coloursChosen = false;
  if (!LocalGame() || (g_FrontendPlayerRuntimeBlockCount != 1) || (LoadedCampaign() == nullptr) ||
      !AiImproved_CampaignColoursActive() || (AiImproved_EnemySideSetting() != 0)) {
    return false;
  }
  s_pageOpen = true;
  return true;
}

void CampaignFactions_ApplyRemembered()
{
  Campaign *campaign = LoadedCampaign();
  if (!s_pageOpen || (campaign == nullptr)) {
    return;
  }
  const int rows = ActiveRows();
  if (campaign->chosen) {
    for (int row = 0; row < rows; row++) {
      SetSlotColour(row,campaign->colours[row]);
    }
  }
  else if ((campaign == &s_campaigns[NIMM2]) && AiImproved_Nimm2PurpleActive()) {
    /* as level_new.cpp does it without this page: purple instead of grey */
    for (int row = 0; row < rows; row++) {
      if ((SlotColour(row) == (int)GREY) && !CampaignFactions_ColourTaken(row,(int)PURPLE)) {
        SetSlotColour(row,(int)PURPLE);
      }
    }
  }
  FrontendFactionSetup_ChooseFaction(g_LocalPlayerRuntimeId,0,0,campaign->faction - 1);
}

bool CampaignFactions_PageOpen()
{
  return s_pageOpen;
}

void CampaignFactions_Finish()
{
  Campaign *campaign = LoadedCampaign();
  s_pageOpen = false;
  if (campaign != nullptr) {
    campaign->chosen = true;
    campaign->faction = (int)g_FrontendPlayerRuntimeBlocks->factionAssignment.factionAssignmentIndex;
    for (int row = 0; row < ActiveRows(); row++) {
      campaign->colours[row] = SlotColour(row);
    }
    s_coloursChosen = true;
    Thandor_Log("Kampagne: Spieler fuehrt Partei %d, Farben %d %d %d",campaign->faction,campaign->colours[0],
                campaign->colours[1],campaign->colours[2]);
  }
  s_preparedLevel = g_FrontendLoadedLevelAsset;
  g_FrontendPendingPageAction = FRONTEND_PAGE_ACTION_MISSION_BRIEFING_PAGE;
}

void CampaignFactions_Leave()
{
  s_pageOpen = false;
  s_coloursChosen = false;
  s_preparedLevel = nullptr;
}

bool CampaignFactions_ColourTaken(int row,int colour)
{
  for (int other = 0; other < ActiveRows(); other++) {
    if ((other != row) && (SlotColour(other) == colour)) {
      return true;
    }
  }
  return false;
}

bool CampaignFactions_ColoursChosen()
{
  return s_coloursChosen && (LoadedCampaign() != nullptr);
}

uint32_t CampaignFactions_Nimm2EnemyColour()
{
  AiImproved_CampaignColoursActive(); /* reads the settings when they are not loaded */
  if (!AiImproved_Nimm2PurpleActive()) {
    return GREY;
  }
  if (g_InGameRuntimeRoot != nullptr) {
    const uint32_t colour = g_GameFactionRuntimeImage.records[3].colorIndex;
    return ((colour >= 1) && (colour <= GREY)) ? colour : GREY;
  }
  if (LoadedCampaign() != &s_campaigns[NIMM2]) {
    return PURPLE; /* the menus before a level is loaded */
  }
  const uint32_t colour = (uint32_t)SlotColour(2);
  if ((colour == GREY) && !s_coloursChosen && !s_pageOpen) {
    return PURPLE; /* level_new.cpp changes it at the start */
  }
  return ((colour >= 1) && (colour <= GREY)) ? colour : GREY;
}
