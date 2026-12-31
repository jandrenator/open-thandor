/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/ui/frontend/mission_briefing.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <thandor/ui/controls/text.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/assets/text/enemy_side_texts.h>
#include <thandor/gameplay/session/enemy_side.h>
#include <thandor/ui/frontend/mission_briefing.h>
#include <thandor/thandor.h>
#include <thandor/platform/bootstrap/image.h>

#include <cstring>

/* Module data. */

/* the four level digits at index 7 are overwritten with the level number */
static uint16_t g_FrontendMissionBriefingMoviePathUtf16[16] = {'f', 'l', 'm', '\\', 'l', 'e', 'v', '0', '0', '0', '0', '.', 'f', 'l', 'm', 0}; /* L"flm\\lev0000.flm" */

/* True when one of the players' records has factionSlot as its faction assignment (the player list is assumed
   to hold at least one record). */
static bool FrontendMissionBriefing_IsFactionTakenByPlayer(int factionSlot)
{
  FrontendPlayerRuntimeRecord *playerRecord;
  FrontendPlayerRuntimeBlockCount playersRemaining;

  playerRecord = g_FrontendPlayerRuntimeBlocks;
  playersRemaining = g_FrontendPlayerRuntimeBlockCount;
  /* The original is a do-while (a count of 0 runs it 2^32 times); bounded here because the player count drops to 0 on a lobby reset or when players leave. */
  while (playersRemaining != 0) {
    if (factionSlot == playerRecord->factionAssignment.factionAssignmentIndex) {
      return true;
    }
    playerRecord++;
    playersRemaining--;
  }
  return false;
}

/* Opens the mission briefing page (FRONTEND_PAGE_ACTION_MISSION_BRIEFING_PAGE) for the loaded level: the
   briefing text of the local player's faction, the level title in template 0x219B, the level's briefing movie
   (level digits + .flm) as animated image, and the button set (Back/Begin from the menu; Exit instead of Back
   in a campaign or a re-initialised scenario). The opponent settings stay visible only while an active
   faction is left to the computer.
*/
/* ---- own edition: two smooth sliders on the mission briefing page ----
   In a single-player game without "Original Thandor", the briefing shows two smooth sliders with live numbers:
   1. KI-Aggressivitaet (50..200 %, default 100): reuses opponentSettingsGroup / gameSpeedSlider.
   2. Eigene Foerderung (50..250 %, default 100): injected second slider group right below it.
   The AI difficulty level (0..10 with Nordic names) is configured under Optionen -> Jdnr -> Computergegner.
   In network games or "Original Thandor", the original single 80..120 % slider is restored untouched. */

static constexpr UiActionHandlerPageIndex BRIEFING_SLIDER_ACTION_PAGE = 0x33;
static constexpr UiActionId BRIEFING_SLIDER_ACTION_PLAYER_EXTRACTION = (BRIEFING_SLIDER_ACTION_PAGE << 8) | 0;
static constexpr UiAnchorFractionQ31 BRIEFING_ANCHOR_HALF = 0x40000000;
static constexpr UiAnchorFractionQ31 BRIEFING_ANCHOR_FULL = 0x80000000;

static uint16_t s_AggressionTitleText[64];
static uint16_t s_AggressionMinText[16];
static uint16_t s_AggressionMaxText[16];
static uint16_t s_PlayerExtractionTitleText[64];
static uint16_t s_PlayerExtractionMinText[16];
static uint16_t s_PlayerExtractionMaxText[16];

static UiFocusProxyControl s_PlayerExtractionGroup;
static UiFocusProxyControl s_PlayerExtractionMinLabel;
static UiFocusProxyControl s_PlayerExtractionMaxLabel;
static UiRangeSliderControl s_PlayerExtractionSlider;
static UiActionHandlerPage s_BriefingSliderActionPage = {};
static bool s_BriefingSlidersDirty = false;

static void BriefingSlider_ToUtf16(const char *src, uint16_t *dst, size_t cap)
{
  size_t i = 0;
  while (src[i] != '\0' && i + 1 < cap) {
    dst[i] = static_cast<uint16_t>(static_cast<unsigned char>(src[i]));
    i++;
  }
  dst[i] = 0;
}

static void BriefingSlider_WriteAggressionText(int percent)
{
  char line[64];
  snprintf(line, sizeof line, "KI-Aggressivit\xe4t: %d %%", percent);
  BriefingSlider_ToUtf16(line, s_AggressionTitleText, sizeof s_AggressionTitleText / sizeof s_AggressionTitleText[0]);
}

static void BriefingSlider_WritePlayerExtractionText(int percent)
{
  char line[64];
  snprintf(line, sizeof line, "Eigene F\xf6rderung: %d %%", percent);
  BriefingSlider_ToUtf16(line, s_PlayerExtractionTitleText,
                         sizeof s_PlayerExtractionTitleText / sizeof s_PlayerExtractionTitleText[0]);
}

static void BriefingSlider_OnPlayerExtractionChanged(void *source)
{
  (void)source;
  if (!AiImproved_LevelSliderActive()) {
    return;
  }
  const int val = s_PlayerExtractionSlider.value;
  const bool dragging = (s_PlayerExtractionSlider.sliderFlags & UI_RANGE_SLIDER_DRAGGING) != 0;
  AiImproved_SetBriefingPlayerExtractionPercent(val, !dragging);
  if (dragging) {
    s_BriefingSlidersDirty = true;
  }
  BriefingSlider_WritePlayerExtractionText(val);
  UiNode_InvalidateRoot(&s_PlayerExtractionGroup.base);
}

static void BriefingSlider_DetachSecondGroup(UiNodeBase *pageBase)
{
  UiNodeBase *groupNode = &s_PlayerExtractionGroup.base;
  if (pageBase == nullptr || pageBase == UI_NODE_NONE) {
    return;
  }
  if (pageBase->firstChild == groupNode) {
    pageBase->firstChild = groupNode->nextSibling;
  }
  else {
    for (UiNodeBase *n = pageBase->firstChild; n != nullptr && n != UI_NODE_NONE; n = n->nextSibling) {
      if (n->nextSibling == groupNode) {
        n->nextSibling = groupNode->nextSibling;
        break;
      }
    }
  }
  if (g_UiKeyboardFocusNode == &s_PlayerExtractionSlider.base || g_UiKeyboardFocusNode == groupNode) {
    UiKeyboardFocus_Set(UI_NODE_NONE);
  }
  groupNode->parent = UI_NODE_NONE;
  groupNode->nextSibling = UI_NODE_NONE;
}

static void BriefingSlider_EnsureSecondGroup(FrontendUiImage *ui)
{
  UiNodeBase *pageBase = &ui->missionBriefingPage.base;
  UiNodeBase *groupNode = &s_PlayerExtractionGroup.base;

  s_BriefingSliderActionPage.handlers[BRIEFING_SLIDER_ACTION_PLAYER_EXTRACTION & 0xFF] =
      &BriefingSlider_OnPlayerExtractionChanged;
  UiActionHandlers_SetPage(BRIEFING_SLIDER_ACTION_PAGE, &s_BriefingSliderActionPage);

  BriefingSlider_ToUtf16("50%", s_PlayerExtractionMinText,
                         sizeof s_PlayerExtractionMinText / sizeof s_PlayerExtractionMinText[0]);
  BriefingSlider_ToUtf16("250%", s_PlayerExtractionMaxText,
                         sizeof s_PlayerExtractionMaxText / sizeof s_PlayerExtractionMaxText[0]);

  BriefingSlider_DetachSecondGroup(pageBase);

  std::memset(static_cast<void *>(&s_PlayerExtractionGroup), 0, sizeof s_PlayerExtractionGroup);
  s_PlayerExtractionGroup.base.vtable = &g_UiFocusProxyControlVtable;
  s_PlayerExtractionGroup.base.parent = pageBase;
  s_PlayerExtractionGroup.base.nextSibling = UI_NODE_NONE;
  s_PlayerExtractionGroup.base.firstChild = &s_PlayerExtractionMinLabel.base;
  s_PlayerExtractionGroup.base.leftOffset = 4;
  s_PlayerExtractionGroup.base.topOffset = 68;
  s_PlayerExtractionGroup.base.rightOffset = 288;
  s_PlayerExtractionGroup.base.bottomOffset = 112;
  s_PlayerExtractionGroup.base.leftAnchorQ31 = BRIEFING_ANCHOR_HALF;
  s_PlayerExtractionGroup.base.topAnchorQ31 = BRIEFING_ANCHOR_HALF;
  s_PlayerExtractionGroup.base.rightAnchorQ31 = BRIEFING_ANCHOR_HALF;
  s_PlayerExtractionGroup.base.bottomAnchorQ31 = BRIEFING_ANCHOR_HALF;
  s_PlayerExtractionGroup.labelFlags = 0x41u | UI_LABEL_TEXT_IS_STREAM;
  s_PlayerExtractionGroup.focusChild = &s_PlayerExtractionSlider.base;
  s_PlayerExtractionGroup.text = s_PlayerExtractionTitleText;

  std::memset(static_cast<void *>(&s_PlayerExtractionMinLabel), 0, sizeof s_PlayerExtractionMinLabel);
  s_PlayerExtractionMinLabel.base.vtable = &g_UiFocusProxyControlVtable;
  s_PlayerExtractionMinLabel.base.parent = groupNode;
  s_PlayerExtractionMinLabel.base.nextSibling = &s_PlayerExtractionMaxLabel.base;
  s_PlayerExtractionMinLabel.base.firstChild = UI_NODE_NONE;
  s_PlayerExtractionMinLabel.base.topOffset = 20;
  s_PlayerExtractionMinLabel.base.rightOffset = 42;
  s_PlayerExtractionMinLabel.base.bottomAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionMinLabel.labelFlags = 0x02u | UI_LABEL_TEXT_IS_STREAM;
  s_PlayerExtractionMinLabel.text = s_PlayerExtractionMinText;

  std::memset(static_cast<void *>(&s_PlayerExtractionMaxLabel), 0, sizeof s_PlayerExtractionMaxLabel);
  s_PlayerExtractionMaxLabel.base.vtable = &g_UiFocusProxyControlVtable;
  s_PlayerExtractionMaxLabel.base.parent = groupNode;
  s_PlayerExtractionMaxLabel.base.nextSibling = &s_PlayerExtractionSlider.base;
  s_PlayerExtractionMaxLabel.base.firstChild = UI_NODE_NONE;
  s_PlayerExtractionMaxLabel.base.leftOffset = -42;
  s_PlayerExtractionMaxLabel.base.topOffset = 20;
  s_PlayerExtractionMaxLabel.base.leftAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionMaxLabel.base.rightAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionMaxLabel.base.bottomAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionMaxLabel.labelFlags = UI_LABEL_TEXT_IS_STREAM;
  s_PlayerExtractionMaxLabel.text = s_PlayerExtractionMaxText;

  std::memset(static_cast<void *>(&s_PlayerExtractionSlider), 0, sizeof s_PlayerExtractionSlider);
  s_PlayerExtractionSlider.base.vtable = &g_UiRangeSliderControlVtable;
  s_PlayerExtractionSlider.base.parent = groupNode;
  s_PlayerExtractionSlider.base.nextSibling = UI_NODE_NONE;
  s_PlayerExtractionSlider.base.firstChild = UI_NODE_NONE;
  s_PlayerExtractionSlider.base.leftOffset = 46;
  s_PlayerExtractionSlider.base.topOffset = 20;
  s_PlayerExtractionSlider.base.rightOffset = -46;
  s_PlayerExtractionSlider.base.rightAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionSlider.base.bottomAnchorQ31 = BRIEFING_ANCHOR_FULL;
  s_PlayerExtractionSlider.base.nodeFlags = FromBits<UiNodeFlags>(0x20);
  s_PlayerExtractionSlider.sliderFlags = UI_RANGE_SLIDER_CLICK_SOUND;
  s_PlayerExtractionSlider.minimumValue = 50;
  s_PlayerExtractionSlider.maximumValue = 250;
  s_PlayerExtractionSlider.stepValue = 5;
  s_PlayerExtractionSlider.value = static_cast<int32_t>(AiImproved_PlayerExtractionPercent());
  s_PlayerExtractionSlider.actionId = BRIEFING_SLIDER_ACTION_PLAYER_EXTRACTION;
  s_PlayerExtractionSlider.clickSound = ui->gameSpeedSlider.clickSound;

  BriefingSlider_WritePlayerExtractionText(s_PlayerExtractionSlider.value);

  if (pageBase->firstChild == UI_NODE_NONE || pageBase->firstChild == nullptr) {
    pageBase->firstChild = groupNode;
  }
  else {
    UiNodeBase *last = pageBase->firstChild;
    while (last->nextSibling != UI_NODE_NONE && last->nextSibling != nullptr) {
      last = last->nextSibling;
    }
    last->nextSibling = groupNode;
  }
}

void FrontendLevelSlider_Prepare(FrontendUiImage *ui)
{
  s_BriefingSlidersDirty = false;
  if (AiImproved_LevelSliderActive()) {
    /* Shrink scrollable briefing text slightly to fit 2 cleanly spaced sliders on the right panel. */
    ui->briefingTextScroller.base.bottomOffset = 10;

    /* Slider 1: KI-Aggressivitaet (50..200 %, smooth drag + live percentage) */
    ui->opponentSettingsGroup.base.topOffset = 18;
    ui->opponentSettingsGroup.base.bottomOffset = 62;
    BriefingSlider_ToUtf16("50%", s_AggressionMinText, sizeof s_AggressionMinText / sizeof s_AggressionMinText[0]);
    BriefingSlider_ToUtf16("200%", s_AggressionMaxText, sizeof s_AggressionMaxText / sizeof s_AggressionMaxText[0]);

    ui->opponentWeakLabel.base.topOffset = 20;
    ui->opponentWeakLabel.base.rightOffset = 42;
    ui->opponentWeakLabel.text = s_AggressionMinText;
    ui->opponentWeakLabel.labelFlags = 0x02u | UI_LABEL_TEXT_IS_STREAM;

    ui->opponentStrongLabel.base.leftOffset = -42;
    ui->opponentStrongLabel.base.topOffset = 20;
    ui->opponentStrongLabel.text = s_AggressionMaxText;
    ui->opponentStrongLabel.labelFlags = UI_LABEL_TEXT_IS_STREAM;

    const int agg = static_cast<int>(AiImproved_AggressionPercent());
    ui->gameSpeedSlider.base.leftOffset = 46;
    ui->gameSpeedSlider.base.topOffset = 20;
    ui->gameSpeedSlider.base.rightOffset = -46;
    ui->gameSpeedSlider.minimumValue = 50;
    ui->gameSpeedSlider.maximumValue = 200;
    ui->gameSpeedSlider.stepValue = 5;
    ui->gameSpeedSlider.value = agg;

    BriefingSlider_WriteAggressionText(agg);
    ui->opponentSettingsGroup.text = s_AggressionTitleText;
    ui->opponentSettingsGroup.labelFlags |= UI_LABEL_TEXT_IS_STREAM;

    /* Slider 2: Eigene Foerderung (50..250 %, smooth drag + live percentage) */
    BriefingSlider_EnsureSecondGroup(ui);
    return;
  }

  /* Restore exact original 1-slider briefing layout for network games and "Original Thandor". */
  BriefingSlider_DetachSecondGroup(&ui->missionBriefingPage.base);
  ui->briefingTextScroller.base.bottomOffset = 56;
  ui->opponentSettingsGroup.base.topOffset = 64;
  ui->opponentSettingsGroup.base.bottomOffset = 112;
  ui->opponentWeakLabel.base.topOffset = 24;
  ui->opponentWeakLabel.base.rightOffset = 64;
  ui->opponentWeakLabel.labelFlags = 0x02u;
  ui->opponentWeakLabel.text = THANDOR_PTR32_BITS(0x0000219F);
  ui->opponentStrongLabel.base.leftOffset = -64;
  ui->opponentStrongLabel.base.topOffset = 24;
  ui->opponentStrongLabel.labelFlags = 0u;
  ui->opponentStrongLabel.text = THANDOR_PTR32_BITS(0x000021A0);
  ui->gameSpeedSlider.base.leftOffset = 69;
  ui->gameSpeedSlider.base.topOffset = 24;
  ui->gameSpeedSlider.base.rightOffset = -69;
  ui->gameSpeedSlider.minimumValue = 80;
  ui->gameSpeedSlider.maximumValue = 120;
  ui->gameSpeedSlider.stepValue = 1;
  if (ui->gameSpeedSlider.value < 80 || ui->gameSpeedSlider.value > 120) {
    ui->gameSpeedSlider.value = 100;
  }
  ui->opponentSettingsGroup.labelFlags &= ~UI_LABEL_TEXT_IS_STREAM;
  ui->opponentSettingsGroup.text = THANDOR_PTR32_BITS(0x0000219E);
}

bool FrontendLevelSlider_Changed(FrontendUiImage *ui)
{
  if (!AiImproved_LevelSliderActive() || ui->gameSpeedSlider.maximumValue != 200) {
    return false;
  }
  const int agg = ui->gameSpeedSlider.value;
  const bool dragging = (ui->gameSpeedSlider.sliderFlags & UI_RANGE_SLIDER_DRAGGING) != 0;
  AiImproved_SetBriefingAggressionPercent(agg, !dragging);
  if (dragging) {
    s_BriefingSlidersDirty = true;
  }
  BriefingSlider_WriteAggressionText(agg);
  UiNode_InvalidateRoot(&ui->opponentSettingsGroup.base);
  return true;
}

void FrontendBriefingSliders_Commit()
{
  if (!AiImproved_LevelSliderActive()) {
    s_BriefingSlidersDirty = false;
    return;
  }
  if (s_BriefingSlidersDirty) {
    AiImproved_SetBriefingAggressionPercent(static_cast<int>(AiImproved_AggressionPercent()), true);
    AiImproved_SetBriefingPlayerExtractionPercent(static_cast<int>(AiImproved_PlayerExtractionPercent()), true);
    s_BriefingSlidersDirty = false;
  }
}

void FrontendMissionBriefingPage_Initialize(UiRootNode *frontendRoot)

{
  FrontendUiImage *ui = FrontendUi_Image(frontendRoot);
  FrontendModelPointerContextFlags *menuRoomContextFlags;
  UiScrollableControl *control;
  UiTextResourceId titleTextId;
  FrontendLoadedLevelAsset *loadedLevel;
  uint32_t savedGameSpeedPercent;
  int factionSlot;
  FrontendPlayerRuntimeBlockCount playersRemaining;
  FrontendPlayerRuntimeRecord *playerRecord;
  int unclaimedActiveFactions;
  RichTextExtent textExtent;
  uint16_t *briefingText;
  uint16_t *templateText;
  MovieRuntime *firstFrameMovie;
  uint32_t movieEndCode;

  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_CLIENT) == SESSION_NETWORK_ROLE_LOCAL) {
    savedGameSpeedPercent = PersistentSettings_Read(100,PERSISTENT_SETTING_GAME_SPEED_PERCENT);
    ui->gameSpeedSlider.value = savedGameSpeedPercent;
  }
  /* own edition v18h: in a single player game the slider sets the AI level 0..9 (ki.ini "stufe") */
  FrontendLevelSlider_Prepare(ui);
  UiPageStack_SetActiveIndex(FRONTEND_PAGE_MISSION_BRIEFING,
                             UiLayoutContainerControl_AsPageStack(&ui->frontendPageStack));
  if ((int)g_FramebufferWidth < FRONTEND_COMPACT_LAYOUT_MAX_WIDTH + 1) {
    menuRoomContextFlags = &ui->menuRoomModelView.contextFlags;
    *menuRoomContextFlags = *menuRoomContextFlags | FRONTEND_MENU_ROOM_RENDER_SUPPRESSED;
  }
  /* find the local player's record (Original quirk: one past the last record if none matches) */
  loadedLevel = g_FrontendLoadedLevelAsset;
  playersRemaining = g_FrontendPlayerRuntimeBlockCount;
  playerRecord = g_FrontendPlayerRuntimeBlocks;
  while (g_LocalPlayerRuntimeId != playerRecord->playerRuntimeId) {
    playerRecord++;
    playersRemaining--;
    if (playersRemaining == 0) break;
  }
  titleTextId = g_FrontendLoadedLevelAsset->header.titleTextResourceIndex;
  /* briefingText's text resource id (kept in its text pointer field): the faction's briefing entry of the
     level's text page */
  ui->briefingText.text =
       THANDOR_PTR32_BITS(playerRecord->factionAssignment.factionAssignmentIndex + TEXT_ID_LEVEL_BRIEFING_BASE +
       g_FrontendLoadedLevelAsset->header.titleTextResourceIndex * TEXT_ID_LEVEL_DESCRIPTION_STRIDE);
  briefingText = TextResource_Resolve(titleTextId + TEXT_ID_LEVEL_TITLE_BASE);
  /* Jdnr: on the opposing side its own description and title, where there are some (enemy_side_texts.h) */
  const uint32_t opposingFaction =
      (uint32_t)EnemySide_FactionForLevel(reinterpret_cast<const LevelAssetRuntimePrefix *>(g_FrontendLoadedLevelAsset));
  if (EnemySideTexts_Has((uint32_t)titleTextId,opposingFaction)) {
    ui->briefingText.text =
         THANDOR_PTR32_BITS(opposingFaction + TEXT_ID_LEVEL_BRIEFING_BASE +
         titleTextId * TEXT_ID_LEVEL_DESCRIPTION_STRIDE);
    briefingText = EnemySideTexts_Title((uint32_t)titleTextId);
  }
  *briefingText = FRONTEND_TEXT_STYLE_NORMAL;
  templateText = TextResource_Resolve(TEXT_ID_MISSION_BRIEFING_TEMPLATE);
  RichTextCommandStream_PatchPayloadBySelector(0,briefingText,templateText);
  g_WideNumberFormatUtf16
            (WIDE_FORMAT_PAD_WITH_ZERO,0,4,1,loadedLevel->header.titleTextResourceIndex,
             &g_FrontendMissionBriefingMoviePathUtf16[7]);
  WidePath_SetExtensionCode(WIDE_PATH_EXTENSION_FLM,g_FrontendMissionBriefingMoviePathUtf16);
  if (!Movie_Open(MovieOpenFlags::MOVIE_OPEN_PACKAGE_ONLY,g_FrontendMissionBriefingMoviePathUtf16,nullptr,nullptr)) {
    ui->briefingImage.textureSource = nullptr;
  }
  else {
    if (Movie_AdvanceFrame(&firstFrameMovie,&movieEndCode)) {
      /* the movie runtime is the image's texture source (it starts with the texture asset prefix) */
      ui->briefingImage.textureSource =
           reinterpret_cast<GraphicsTextureSourceAsset *>(firstFrameMovie);
    }
    else {
      /* The original did not check the result and used the end code as the texture source; bounded here
         because the image would draw through that code as a pointer: no frame shows no image (logged), like a
         movie that does not open. */
      Thandor_Log("FrontendMissionBriefingPage_Initialize: briefing movie gave no frame (end code %u)",
                  (uint32_t)movieEndCode);
      ui->briefingImage.textureSource = nullptr;
    }
    ui->briefingImage.subresource = 0;
  }
  /* Back only when started from the menu by a non-client; Exit (and the Save button) in a campaign or a
     re-initialised scenario; neither for a client of a fresh scenario */
  if ((((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_CLIENT) == SESSION_NETWORK_ROLE_LOCAL) &&
      (g_FrontendLoadedCampaignAsset == nullptr)) && (g_FrontendScenarioInitializationCount == 0)) {
    ui->briefingBackButton.selectable.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
    ui->briefingBackButton.selectable.stateFlags &= ~FRONTEND_CONTROL_INACTIVE;
  }
  else {
    ui->briefingBackButton.selectable.base.nodeFlags |= UI_NODE_SUPPRESSED;
    ui->briefingBackButton.selectable.stateFlags |= FRONTEND_CONTROL_INACTIVE;
  }
  /* (when Back was shown, both of these are zero) */
  if ((g_FrontendScenarioInitializationCount != 0) || (g_FrontendLoadedCampaignAsset != nullptr)) {
    ui->briefingExitButton.selectable.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
    ui->briefingExitButton.selectable.stateFlags &=
         ~FRONTEND_CONTROL_INACTIVE;
    /* the original shows the Save button and switches it off again right away */
    ui->briefingSaveButton.selectable.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
    ui->briefingSaveButton.selectable.stateFlags &=
         ~FRONTEND_CONTROL_INACTIVE;
    ui->briefingSaveButton.selectable.base.nodeFlags |= UI_NODE_SUPPRESSED;
    ui->briefingSaveButton.selectable.stateFlags |=
         FRONTEND_CONTROL_INACTIVE;
  }
  else {
    ui->briefingExitButton.selectable.base.nodeFlags |= UI_NODE_SUPPRESSED;
    ui->briefingExitButton.selectable.stateFlags |= FRONTEND_CONTROL_INACTIVE;
    ui->briefingSaveButton.selectable.base.nodeFlags |= UI_NODE_SUPPRESSED;
    ui->briefingSaveButton.selectable.stateFlags |= FRONTEND_CONTROL_INACTIVE;
  }
  /* in a network game with other players only the host starts the mission */
  ui->briefingBeginButton.selectable.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
  if (((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_HOST) != SESSION_NETWORK_ROLE_LOCAL) &&
     (1 < g_FrontendPlayerRuntimeBlockCount)) {
    ui->briefingBeginButton.selectable.base.nodeFlags |= UI_NODE_SUPPRESSED;
  }
  playersRemaining = g_FrontendPlayerRuntimeBlockCount;
  playerRecord = g_FrontendPlayerRuntimeBlocks;
  /* The original is a do-while (a count of 0 runs it 2^32 times); bounded here because the player count drops to 0 on a lobby reset or when players leave. */
  while (playersRemaining != 0) {
    playerRecord->factionAssignment.readyOrWaitState = 0;
    playersRemaining--;
    playerRecord++;
  }
  briefingText = TextResource_Resolve((TextResourceId)(uintptr_t)ui->briefingText.text);
  textExtent = RichTextCommandStream_MeasureWrappedBlock
                     (g_UiTextStyleNormal,briefingText,ui->briefingText.wrapWidth);
  /* size the text control to the wrapped text plus a 6-pixel margin, then refit the scroller */
  ui->briefingText.base.rightOffset = textExtent.widthPixels + 6;
  ui->briefingText.base.bottomOffset = textExtent.heightPixels + 6;
  control = &ui->briefingTextScroller;
  UiScrollableControl_RebuildViewportAndScrollbars(control);
  UiScrollableControl_ClampOffsetsToViewport(0,0,0,0,control);
  /* The "computer opponent" slider (weak..strong) is the game speed percent; clients cannot change it. */
  UiNodeList_UnsuppressActionId(FRONTEND_ACTION_GAME_SPEED,&frontendRoot->base);
  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_CLIENT) != SESSION_NETWORK_ROLE_LOCAL) {
    UiNodeList_SuppressActionId(FRONTEND_ACTION_GAME_SPEED,&frontendRoot->base);
  }
  /* count the active factions 1..7 that no player has taken (they are played by the computer) */
  unclaimedActiveFactions = 0;
  for (factionSlot = 1; factionSlot <= 7; factionSlot++) {
    if ((g_GameFactionRuntimeImage.tail.factionLifecycleStates[factionSlot] == FACTION_RUNTIME_LIFECYCLE_ACTIVE) &&
        !FrontendMissionBriefing_IsFactionTakenByPlayer(factionSlot)) {
      unclaimedActiveFactions++;
    }
  }
  /* opponent settings: only with computer factions, and in a campaign only on its first level
     (CampaignAsset.firstLevelId) */
  if ((g_FrontendLoadedCampaignAsset == nullptr || AiImproved_LevelSliderActive() ||
       g_FrontendLoadedCampaignAsset->currentLevelId ==
       g_FrontendLoadedCampaignAsset->firstLevelId) && unclaimedActiveFactions != 0) {
    ui->opponentSettingsGroup.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
    if (AiImproved_LevelSliderActive()) {
      s_PlayerExtractionGroup.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
      s_PlayerExtractionSlider.base.nodeFlags &= ~UI_NODE_SUPPRESSED;
    }
  }
  else {
    ui->opponentSettingsGroup.base.nodeFlags |= UI_NODE_SUPPRESSED;
    UiNodeList_SuppressActionId(FRONTEND_ACTION_GAME_SPEED,&frontendRoot->base);
    if (AiImproved_LevelSliderActive()) {
      s_PlayerExtractionGroup.base.nodeFlags |= UI_NODE_SUPPRESSED;
      s_PlayerExtractionSlider.base.nodeFlags |= UI_NODE_SUPPRESSED;
    }
  }
  /* Relayout the briefing page after adjusting scroller/slider bounds and attaching the second slider. */
  ui->missionBriefingPage.base.vtable->layout(&ui->missionBriefingPage.base);
  UiScrollableControl_RebuildViewportAndScrollbars(control);
  UiScrollableControl_ClampOffsetsToViewport(0,0,0,0,control);
}
