/*
 * Open Thandor (ThJaNDoR)
 * In-game ESC-menu "Cheats" button and modal single-player cheat overlay.
 * Single-player only; keeps saving and campaign progress enabled.
 */

#include <thandor/ui/ingame/cheats_overlay.h>
#include <thandor/thandor.h>
#include <thandor/assets/text/resources.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/sandbox/sandbox.h>
#include <thandor/gameplay/technology/runtime.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/controls/text_buttons.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

static constexpr UiActionHandlerPageIndex INGAME_CHEATS_ACTION_PAGE = 0x32;
static constexpr UiActionId INGAME_CHEATS_ACTION_OPEN = (INGAME_CHEATS_ACTION_PAGE << 8) | 0;
static constexpr UiActionId INGAME_CHEATS_ACTION_BACK = (INGAME_CHEATS_ACTION_PAGE << 8) | 1;

static constexpr UiAnchorFractionQ31 CHEATS_ANCHOR_HALF = 0x40000000;
static constexpr UiAnchorFractionQ31 CHEATS_ANCHOR_FULL = 0x80000000;

static constexpr int32_t CHEATS_PANEL_WIDTH = 520;
static constexpr int32_t CHEATS_PANEL_HEIGHT = 360;
static constexpr int32_t CHEATS_PANEL_MARGIN = 8;
static constexpr int32_t CHEATS_PANEL_INSET = 14;
static constexpr int32_t CHEATS_TITLE_HEIGHT = 26;
static constexpr int32_t CHEATS_STATUS_HEIGHT = 22;
static constexpr int32_t CHEATS_BUTTON_HEIGHT = 24;
static constexpr int32_t CHEATS_BUTTON_WIDTH = 112;
static constexpr int32_t CHEATS_GAP = 8;
static constexpr int32_t CHEATS_CELL_WIDTH = 132;
static constexpr int32_t CHEATS_ROW_HEIGHT = 24;

static constexpr uint32_t CHEATS_INFINITE_STOCK_Q4 = 50000u << Q4_SHIFT;
static constexpr uint32_t CHEATS_ADD_RESOURCE_Q4 = 5000u << Q4_SHIFT;
static constexpr uint32_t CHEATS_ADD_ENERGY_Q4 = 500u << Q4_SHIFT;

enum class CheatRowId : int {
  AddXenite = 0,
  AddTritium,
  InfiniteResources,
  AddEnergy,
  InfiniteEnergy,
  FastBuild,
  UnlockAllTech,
  RevealMap,
  EndGrace,
  OriginalCheatKeys,
  Count
};

struct CheatRowSpec {
  CheatRowId id;
  const char *label;
  bool isToggle;
  const char *actionText;
};

static const CheatRowSpec s_CheatRows[] = {
    {CheatRowId::AddXenite, "+5.000 Xenit (bleibt auch \xfc""ber Lagerlimit)", false, "+5.000"},
    {CheatRowId::AddTritium, "+5.000 Tritium (bleibt auch \xfc""ber Lagerlimit)", false, "+5.000"},
    {CheatRowId::InfiniteResources, "Rohstoffe unendlich (eigene Partei)", true, nullptr},
    {CheatRowId::AddEnergy, "+500 Energie (Grundversorgung & Kapazit\xe4""t)", false, "+500"},
    {CheatRowId::InfiniteEnergy, "Energie unendlich (eigene Partei)", true, nullptr},
    {CheatRowId::FastBuild, "Schnellbau & schnelle Forschung (16x)", true, nullptr},
    {CheatRowId::UnlockAllTech, "Alles erforschen (eigene Partei)", false, "Freischalten"},
    {CheatRowId::RevealMap, "Karte komplett aufdecken", true, nullptr},
    {CheatRowId::EndGrace, "Schonfrist sofort beenden", false, "Beenden"},
    {CheatRowId::OriginalCheatKeys, "Standard-Cheat-Tasten (Strg+Alt+X/E/Z/V)", true, nullptr},
};

static_assert(sizeof(s_CheatRows) / sizeof(s_CheatRows[0]) == static_cast<size_t>(CheatRowId::Count));

/* Per-session cheat runtime state (local single-player only). */
static bool s_CheatInfiniteResources = false;
static bool s_CheatInfiniteEnergy = false;
static uint32_t s_CheatOverflowXeniteQ4 = 0;
static uint32_t s_CheatOverflowTritiumQ4 = 0;

/* Module UI nodes. */
extern UiNodeVtable g_InGameCheatsLayerVtable;
extern UiNodeVtable g_InGameCheatsPanelVtable;
extern UiNodeVtable g_InGameCheatsListVtable;

static UiFramedTextButtonControl s_CheatsMenuButton;
static UiPanelControl s_CheatsLayer;
static UiPanelControl s_CheatsPanel;
static UiNodeBase s_CheatsList;
static UiFramedTextButtonControl s_CheatsBackButton;
static UiActionHandlerPage s_CheatsActionPage;
static bool s_CheatsOverlayOpen = false;
static UiNodeBase *s_CheatsPreviousFocus = UI_NODE_NONE;
static uint16_t s_CheatsStatusUtf16[160] = {};

static bool InGameCheats_IsLocalSinglePlayer()
{
  return (g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) == SESSION_NETWORK_ROLE_LOCAL;
}

static int InGameCheats_LocalFactionIndex()
{
  if (g_InGameRuntimeRoot == nullptr || !InGameCheats_IsLocalSinglePlayer()) {
    return 0;
  }
  const int faction = static_cast<int>(g_InGameRuntimeRoot->worldRuntime.activeFactionRuntimeIndex);
  return (faction >= 1 && faction <= 7) ? faction : 0;
}

static void InGameCheats_ToUtf16(const char *src, uint16_t *dst, size_t cap)
{
  if (cap == 0) {
    return;
  }
  size_t i = 0;
  while (src[i] != '\0' && i + 1 < cap) {
    dst[i] = static_cast<uint16_t>(static_cast<uint8_t>(src[i]));
    i++;
  }
  dst[i] = 0;
}

static void InGameCheats_SetStatus(const char *text)
{
  InGameCheats_ToUtf16(text, s_CheatsStatusUtf16, sizeof(s_CheatsStatusUtf16) / sizeof(s_CheatsStatusUtf16[0]));
}

static void InGameCheats_InitNode(UiNodeBase *node, UiNodeVtable *vtable, UiNodeBase *parent,
                                  UiNodeBase *nextSibling, UiNodeBase *firstChild,
                                  UiAnchorFractionQ31 leftAnchor, int32_t leftOffset,
                                  UiAnchorFractionQ31 topAnchor, int32_t topOffset,
                                  UiAnchorFractionQ31 rightAnchor, int32_t rightOffset,
                                  UiAnchorFractionQ31 bottomAnchor, int32_t bottomOffset,
                                  UiNodeFlags flags)
{
  std::memset(static_cast<void *>(node), 0, sizeof(*node));
  node->vtable = vtable;
  node->parent = parent;
  node->nextSibling = nextSibling;
  node->firstChild = firstChild;
  node->leftAnchorQ31 = leftAnchor;
  node->leftOffset = leftOffset;
  node->topAnchorQ31 = topAnchor;
  node->topOffset = topOffset;
  node->rightAnchorQ31 = rightAnchor;
  node->rightOffset = rightOffset;
  node->bottomAnchorQ31 = bottomAnchor;
  node->bottomOffset = bottomOffset;
  node->nodeFlags = flags;
}

void InGameCheats_ResetSession()
{
  if (AiImproved_CheatsDisabled()) {
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags &
                              ~(UI_COMMAND_RUNTIME_FLAG_CHEATS_ENABLED | UI_COMMAND_RUNTIME_FLAG_CHEAT_FAST_BUILD);
  }
  s_CheatInfiniteResources = false;
  s_CheatInfiniteEnergy = false;
  s_CheatOverflowXeniteQ4 = 0;
  s_CheatOverflowTritiumQ4 = 0;
  s_CheatsOverlayOpen = false;
  s_CheatsPreviousFocus = UI_NODE_NONE;
  s_CheatsLayer.root.base.parent = UI_NODE_NONE;
  s_CheatsLayer.root.base.nextSibling = UI_NODE_NONE;
  s_CheatsLayer.root.base.firstChild = UI_NODE_NONE;
  s_CheatsMenuButton.selectable.base.parent = UI_NODE_NONE;
  s_CheatsMenuButton.selectable.base.nextSibling = UI_NODE_NONE;
  s_CheatsStatusUtf16[0] = 0;
}

bool InGameCheats_InfiniteResources(int factionIndex)
{
  return !AiImproved_CheatsDisabled() && s_CheatInfiniteResources && factionIndex != 0 &&
         factionIndex == InGameCheats_LocalFactionIndex();
}

bool InGameCheats_InfiniteEnergy(int factionIndex)
{
  return !AiImproved_CheatsDisabled() && s_CheatInfiniteEnergy && factionIndex != 0 &&
         factionIndex == InGameCheats_LocalFactionIndex();
}

void InGameCheats_CapFactionStocks(int factionIndex,
                                   uint32_t *xeniteCurrentQ4,
                                   uint32_t xeniteStorageLimitQ4,
                                   uint32_t *tritiumCurrentQ4,
                                   uint32_t tritiumStorageLimitQ4)
{
  if (InGameCheats_InfiniteResources(factionIndex)) {
    *xeniteCurrentQ4 = std::max(*xeniteCurrentQ4, CHEATS_INFINITE_STOCK_Q4);
    *tritiumCurrentQ4 = std::max(*tritiumCurrentQ4, CHEATS_INFINITE_STOCK_Q4);
    return;
  }
  uint32_t xeniteCap = xeniteStorageLimitQ4;
  uint32_t tritiumCap = tritiumStorageLimitQ4;
  if (factionIndex != 0 && factionIndex == InGameCheats_LocalFactionIndex()) {
    if (s_CheatOverflowXeniteQ4 > xeniteCap) {
      if (*xeniteCurrentQ4 < s_CheatOverflowXeniteQ4) {
        s_CheatOverflowXeniteQ4 = *xeniteCurrentQ4;
      }
      xeniteCap = std::max(xeniteStorageLimitQ4, s_CheatOverflowXeniteQ4);
    }
    if (s_CheatOverflowTritiumQ4 > tritiumCap) {
      if (*tritiumCurrentQ4 < s_CheatOverflowTritiumQ4) {
        s_CheatOverflowTritiumQ4 = *tritiumCurrentQ4;
      }
      tritiumCap = std::max(tritiumStorageLimitQ4, s_CheatOverflowTritiumQ4);
    }
  }
  if (xeniteCap < *xeniteCurrentQ4) {
    *xeniteCurrentQ4 = xeniteCap;
  }
  if (tritiumCap < *tritiumCurrentQ4) {
    *tritiumCurrentQ4 = tritiumCap;
  }
}

static bool InGameCheats_RowToggleState(CheatRowId id)
{
  switch (id) {
  case CheatRowId::InfiniteResources:
    return s_CheatInfiniteResources;
  case CheatRowId::InfiniteEnergy:
    return s_CheatInfiniteEnergy;
  case CheatRowId::FastBuild:
    return Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_CHEAT_FAST_BUILD);
  case CheatRowId::RevealMap:
    return Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_LOCAL_FACTION_ENDED);
  case CheatRowId::OriginalCheatKeys:
    return Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_CHEATS_ENABLED);
  default:
    return false;
  }
}

static uint32_t InGameCheats_UnlockAllTechForLocalFaction(int factionIndex)
{
  static const TechnologyRecord emptyRecord = {};
  if (g_TechnologyAsset == nullptr || factionIndex < 1 || factionIndex > 7) {
    return 0;
  }
  const bool wasWaiting = Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS);
  g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags | UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  uint32_t unlocked = 0;
  for (uint32_t techIndex = 0; techIndex < TECHNOLOGY_RECORD_COUNT; techIndex++) {
    if (std::memcmp(&g_TechnologyAsset->records[techIndex], &emptyRecord, sizeof(emptyRecord)) == 0) {
      continue;
    }
    if (!Technology_IsUnlockedForFaction(static_cast<PckTechnologyIdCatalog>(techIndex),
                                         static_cast<FactionRuntimeIndex>(factionIndex))) {
      continue;
    }
    Technology_UnlockForFaction(0, 0, techIndex, static_cast<FactionRuntimeIndex>(factionIndex));
    unlocked++;
  }
  if (!wasWaiting) {
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags & ~UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  }
  return unlocked;
}

static void InGameCheats_ExecuteRow(int rowIndex)
{
  if (rowIndex < 0 || rowIndex >= static_cast<int>(CheatRowId::Count)) {
    return;
  }
  const int faction = InGameCheats_LocalFactionIndex();
  if (faction == 0 || g_InGameRuntimeRoot == nullptr) {
    InGameCheats_SetStatus("Nur im Einzelspiel verf\xfc""gbar.");
    return;
  }
  GameFactionRuntimeRecord *rec = &g_GameFactionRuntimeImage.records[faction];
  WorldRuntimeContext *world = &g_InGameRuntimeRoot->worldRuntime;
  const CheatRowId id = s_CheatRows[rowIndex].id;

  switch (id) {
  case CheatRowId::AddXenite:
    rec->xeniteCurrentQ4 += CHEATS_ADD_RESOURCE_Q4;
    s_CheatOverflowXeniteQ4 = std::max(s_CheatOverflowXeniteQ4, rec->xeniteCurrentQ4);
    InGameCheats_SetStatus("+5.000 Xenit hinzugef\xfc""gt.");
    break;
  case CheatRowId::AddTritium:
    rec->tritiumCurrentQ4 += CHEATS_ADD_RESOURCE_Q4;
    s_CheatOverflowTritiumQ4 = std::max(s_CheatOverflowTritiumQ4, rec->tritiumCurrentQ4);
    InGameCheats_SetStatus("+5.000 Tritium hinzugef\xfc""gt.");
    break;
  case CheatRowId::InfiniteResources:
    s_CheatInfiniteResources = !s_CheatInfiniteResources;
    if (s_CheatInfiniteResources) {
      rec->xeniteCurrentQ4 = std::max(rec->xeniteCurrentQ4, CHEATS_INFINITE_STOCK_Q4);
      rec->tritiumCurrentQ4 = std::max(rec->tritiumCurrentQ4, CHEATS_INFINITE_STOCK_Q4);
      InGameCheats_SetStatus("Rohstoffe unendlich: AN (Speichern bleibt erlaubt).");
    }
    else {
      InGameCheats_SetStatus("Rohstoffe unendlich: AUS.");
    }
    break;
  case CheatRowId::AddEnergy:
    rec->baselineEnergySupplyQ4 += CHEATS_ADD_ENERGY_Q4;
    rec->energyGenerationCapacityQ4 += CHEATS_ADD_ENERGY_Q4;
    InGameCheats_SetStatus("+500 Energie hinzugef\xfc""gt.");
    break;
  case CheatRowId::InfiniteEnergy:
    s_CheatInfiniteEnergy = !s_CheatInfiniteEnergy;
    InGameCheats_SetStatus(s_CheatInfiniteEnergy ? "Energie unendlich: AN (kein Tritium-Verbrauch)."
                                                 : "Energie unendlich: AUS.");
    break;
  case CheatRowId::FastBuild:
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags ^ UI_COMMAND_RUNTIME_FLAG_CHEAT_FAST_BUILD;
    InGameCheats_SetStatus(Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_CHEAT_FAST_BUILD)
                               ? "Schnellbau & Forschung (16x): AN."
                               : "Schnellbau & Forschung (16x): AUS.");
    break;
  case CheatRowId::UnlockAllTech: {
    const uint32_t count = InGameCheats_UnlockAllTechForLocalFaction(faction);
    char msg[128];
    if (count > 0) {
      std::snprintf(msg, sizeof(msg), "%u Forschungen f\xfc""r deine Partei freigeschaltet.", count);
    }
    else {
      std::snprintf(msg, sizeof(msg), "Alle Forschungen dieser Karte sind bereits frei.");
    }
    InGameCheats_SetStatus(msg);
    break;
  }
  case CheatRowId::RevealMap:
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags ^ UI_COMMAND_RUNTIME_FLAG_LOCAL_FACTION_ENDED;
    if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_LOCAL_FACTION_ENDED)) {
      FieldGrid_SetOccupancyMaskByteBit0AllCells(world->activeFactionRuntimeIndex, world->fieldGrid);
      InGameCheats_SetStatus("Karte komplett aufgedeckt: AN.");
    }
    else {
      FieldGrid_ClearOccupancyMaskByteBit0AllCells(world->activeFactionRuntimeIndex, world->fieldGrid);
      InGameCheats_SetStatus("Karte komplett aufgedeckt: AUS.");
    }
    FieldGrid_ClassifyCellFlagsToRuntimeByte(world->activeFactionRuntimeIndex, world->fieldGrid);
    break;
  case CheatRowId::EndGrace:
    AiImproved_EndGraceForAll();
    InGameCheats_SetStatus("Schonfrist f\xfc""r alle Parteien beendet.");
    break;
  case CheatRowId::OriginalCheatKeys:
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags ^ UI_COMMAND_RUNTIME_FLAG_CHEATS_ENABLED;
    InGameCheats_SetStatus(Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_CHEATS_ENABLED)
                               ? "Original-Cheat-Tasten (Strg+Alt+X/E/Z/V): AN."
                               : "Original-Cheat-Tasten: AUS.");
    break;
  default:
    break;
  }
  if (g_UiButtonSoundVoiceSets7[3] != nullptr) {
    g_SoundPlayOneShot(g_SoundEffectsGainQ15, g_SoundEffectsGainQ15, g_UiButtonSoundVoiceSets7[3], nullptr);
  }
  if (s_CheatsOverlayOpen) {
    UiNode_InvalidateRoot(&s_CheatsLayer.root.base);
  }
}

/* ---- Layer & Panel vtable callbacks ---- */

static void InGameCheats_IgnorePress(UiPointerWheelDelta wheelDelta, UiPixelCoordinate pointerY,
                                     UiPixelCoordinate pointerX, UiNodeBase *node)
{
  (void)wheelDelta;
  (void)pointerY;
  (void)pointerX;
  (void)node;
}

static void InGameCheats_Relocate(UiSerializedRelocationDelta relocationDelta, UiNodeBase *node)
{
  (void)relocationDelta;
  (void)node;
}

static void InGameCheatsPanel_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                                   UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft,
                                   UiNodeBase *node)
{
  UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren(clipBottom, clipRight, clipTop, clipLeft, &s_CheatsPanel);
  if (g_GraphicsFramebufferBeginAccess()) {
    return;
  }
  uint32_t lineHeight = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &lineHeight);
  uint16_t title[96];
  InGameCheats_ToUtf16("Cheats (Einzelspiel - Speichern bleibt erlaubt)", title,
                       sizeof(title) / sizeof(title[0]));
  const int32_t titleTop = node->top + CHEATS_PANEL_INSET;
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, titleTop + CHEATS_TITLE_HEIGHT),
                                       std::min(clipRight, node->right - CHEATS_PANEL_INSET),
                                       std::max(clipTop, titleTop),
                                       std::max(clipLeft, node->left + CHEATS_PANEL_INSET),
                                       g_UiTextStyleSelected, title,
                                       titleTop + (CHEATS_TITLE_HEIGHT - static_cast<int32_t>(lineHeight)) / 2,
                                       node->left + CHEATS_PANEL_INSET);

  const int32_t statusTop = node->bottom - CHEATS_PANEL_INSET - CHEATS_BUTTON_HEIGHT - CHEATS_GAP - CHEATS_STATUS_HEIGHT;
  uint16_t fallbackHint[120];
  uint16_t *statusPtr = s_CheatsStatusUtf16;
  if (statusPtr[0] == 0) {
    InGameCheats_ToUtf16("Klick auf eine Zeile zum Ausf\xfc""hren oder Umschalten. Esc: Zur\xfc""ck.",
                         fallbackHint, sizeof(fallbackHint) / sizeof(fallbackHint[0]));
    statusPtr = fallbackHint;
  }
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, statusTop + CHEATS_STATUS_HEIGHT),
                                       std::min(clipRight, node->right - CHEATS_PANEL_INSET),
                                       std::max(clipTop, statusTop),
                                       std::max(clipLeft, node->left + CHEATS_PANEL_INSET),
                                       g_UiTextStyleNormal, statusPtr,
                                       statusTop + (CHEATS_STATUS_HEIGHT - static_cast<int32_t>(lineHeight)) / 2,
                                       node->left + CHEATS_PANEL_INSET);
  g_GraphicsFramebufferEndAccess();
}

static void InGameCheatsList_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                                  UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft,
                                  UiNodeBase *node)
{
  clipLeft = std::max(clipLeft, node->left);
  clipTop = std::max(clipTop, node->top);
  clipRight = std::min(clipRight, node->right);
  clipBottom = std::min(clipBottom, node->bottom);
  if (clipLeft >= clipRight || clipTop >= clipBottom) {
    return;
  }
  if (g_GraphicsFramebufferBeginAccess()) {
    return;
  }
  uint32_t lineHeight = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &lineHeight);
  const int32_t textOffsetY = (CHEATS_ROW_HEIGHT - static_cast<int32_t>(lineHeight)) / 2;
  const int32_t cellRight = node->right - 2;
  const int32_t cellLeft = cellRight - CHEATS_CELL_WIDTH;

  uint16_t buf[128];
  const int rowCount = static_cast<int>(CheatRowId::Count);
  for (int i = 0; i < rowCount; i++) {
    const int32_t rowTop = node->top + i * CHEATS_ROW_HEIGHT;
    if (rowTop + CHEATS_ROW_HEIGHT <= clipTop || rowTop >= clipBottom) {
      continue;
    }
    const CheatRowSpec &spec = s_CheatRows[i];
    InGameCheats_ToUtf16(spec.label, buf, sizeof(buf) / sizeof(buf[0]));
    RichTextCommandStream_DrawSingleLine(clipBottom, std::min(clipRight, cellLeft - 8), clipTop, clipLeft,
                                         g_UiListTextStyle, buf, rowTop + textOffsetY, node->left + 4);
    const UiPixelRect cell = {cellLeft, rowTop + 1, cellRight, rowTop + CHEATS_ROW_HEIGHT - 1};
    UiFramedFrame_Draw(cell, UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME,
                       UiPixelRect{clipLeft, clipTop, clipRight, clipBottom});
    const bool toggleOn = spec.isToggle && InGameCheats_RowToggleState(spec.id);
    const char *valText = spec.isToggle ? (toggleOn ? "an" : "aus") : spec.actionText;
    InGameCheats_ToUtf16(valText, buf, sizeof(buf) / sizeof(buf[0]));
    RichTextCommandStream_DrawSingleLine(std::min(clipBottom, cell.bottom - 2),
                                         std::min(clipRight, cell.right - 4),
                                         std::max(clipTop, cell.top + 2),
                                         std::max(clipLeft, cell.left + 4),
                                         toggleOn ? g_UiTextStyleSelected : g_UiTextStyleNormal,
                                         buf, rowTop + textOffsetY, cell.left + 10);
  }
  g_GraphicsFramebufferEndAccess();
}

static void InGameCheatsList_Press(UiPointerWheelDelta wheelDelta, UiPixelCoordinate pointerY,
                                   UiPixelCoordinate pointerX, UiNodeBase *node)
{
  (void)wheelDelta;
  (void)pointerX;
  if (pointerY < node->top) {
    return;
  }
  const int row = (pointerY - node->top) / CHEATS_ROW_HEIGHT;
  if (row >= 0 && row < static_cast<int>(CheatRowId::Count)) {
    InGameCheats_ExecuteRow(row);
  }
}

static void InGameCheatsList_Layout(UiNodeBase *node)
{
  node->layoutWidth = node->right - node->left;
  node->layoutHeight = node->bottom - node->top;
}

static UiNodeBase *InGameCheatsList_HitTest(UiPixelCoordinate pointerY, UiPixelCoordinate pointerX, UiNodeBase *node)
{
  (void)pointerY;
  (void)pointerX;
  return node;
}

/* ---- Action handlers ---- */

static void InGameCheatsAction_Open(void *source)
{
  InGameCheatsOverlay_Open(static_cast<UiNodeBase *>(source));
}

static void InGameCheatsAction_Back(void *source)
{
  (void)source;
  InGameCheatsOverlay_Close();
}

static void InGameCheats_RegisterActions()
{
  s_CheatsActionPage.handlers[INGAME_CHEATS_ACTION_OPEN & 0xFF] = &InGameCheatsAction_Open;
  s_CheatsActionPage.handlers[INGAME_CHEATS_ACTION_BACK & 0xFF] = &InGameCheatsAction_Back;
  UiActionHandlers_SetPage(INGAME_CHEATS_ACTION_PAGE, &s_CheatsActionPage);
}

/* ---- ESC Menu Button Injection ---- */

void InGameCheatsOverlay_EnsureMenuButton(UiNodeBase *gameMenuWindow,
                                          UiFramedTextButtonControl *styleSource,
                                          bool wanted)
{
  if (gameMenuWindow == nullptr || gameMenuWindow == UI_NODE_NONE || styleSource == nullptr) {
    return;
  }
  if (AiImproved_CheatsDisabled()) {
    wanted = false;
  }
  InGameCheats_RegisterActions();
  UiNodeBase *button = &s_CheatsMenuButton.selectable.base;
  bool present = false;
  for (UiNodeBase *child = gameMenuWindow->firstChild; child != UI_NODE_NONE && child != nullptr;
       child = child->nextSibling) {
    if (child == button) {
      present = true;
      break;
    }
  }
  if (!wanted) {
    if (present) {
      if (g_UiKeyboardFocusNode == button) {
        UiKeyboardFocus_Set(UI_NODE_NONE);
      }
      if (gameMenuWindow->firstChild == button) {
        gameMenuWindow->firstChild = button->nextSibling;
      }
      else {
        for (UiNodeBase *n = gameMenuWindow->firstChild; n != UI_NODE_NONE && n != nullptr; n = n->nextSibling) {
          if (n->nextSibling == button) {
            n->nextSibling = button->nextSibling;
            break;
          }
        }
      }
      button->parent = UI_NODE_NONE;
      button->nextSibling = UI_NODE_NONE;
      UiNode_InvalidateRoot(gameMenuWindow);
    }
    return;
  }
  if (!present) {
    std::memset(static_cast<void *>(&s_CheatsMenuButton), 0, sizeof(s_CheatsMenuButton));
    /* Left column of gameMenuWindow: right below Audio (16..40), above Close (128..152). */
    InGameCheats_InitNode(button, &g_UiFramedTextButtonControlVtable, gameMenuWindow, UI_NODE_NONE, UI_NODE_NONE,
                          CHEATS_ANCHOR_HALF, -208, CHEATS_ANCHOR_HALF, 48,
                          CHEATS_ANCHOR_HALF, -96, CHEATS_ANCHOR_HALF, 72,
                          FromBits<UiNodeFlags>(0x20));
    s_CheatsMenuButton.selectable.stateFlags = styleSource->selectable.stateFlags;
    s_CheatsMenuButton.selectable.actionId = INGAME_CHEATS_ACTION_OPEN;
    s_CheatsMenuButton.textResourceId = TEXT_ID_INGAME_CHEATS_BUTTON;
    s_CheatsMenuButton.activationSound = styleSource->activationSound;
    if (gameMenuWindow->firstChild == UI_NODE_NONE) {
      gameMenuWindow->firstChild = button;
    }
    else {
      UiNodeBase *last = gameMenuWindow->firstChild;
      while (last->nextSibling != UI_NODE_NONE) {
        last = last->nextSibling;
      }
      last->nextSibling = button;
    }
  }
  const int32_t width = gameMenuWindow->right - gameMenuWindow->left;
  const int32_t height = gameMenuWindow->bottom - gameMenuWindow->top;
  button->left = gameMenuWindow->left + width / 2 - 208;
  button->top = gameMenuWindow->top + height / 2 + 48;
  button->right = gameMenuWindow->left + width / 2 - 96;
  button->bottom = gameMenuWindow->top + height / 2 + 72;
  button->vtable->layout(button);
  UiNode_InvalidateRoot(gameMenuWindow);
}

/* ---- Open / Close Overlay ---- */

static bool InGameCheatsOverlay_Contains(UiNodeBase *node)
{
  for (; node != nullptr && node != UI_NODE_NONE; node = node->parent) {
    if (node == &s_CheatsLayer.root.base) {
      return true;
    }
  }
  return false;
}

void InGameCheatsOverlay_Open(UiNodeBase *sourceNode)
{
  if (!InGameCheats_IsLocalSinglePlayer() || AiImproved_CheatsDisabled() ||
      sourceNode == nullptr || sourceNode == UI_NODE_NONE) {
    return;
  }
  InGameCheats_RegisterActions();
  UiNodeBase *root = sourceNode;
  while (root->parent != UI_NODE_NONE) {
    root = root->parent;
  }
  InGameCheatsOverlay_Close();
  s_CheatsPreviousFocus = g_UiKeyboardFocusNode;
  s_CheatsStatusUtf16[0] = 0;

  UiNodeBase *layer = &s_CheatsLayer.root.base;
  std::memset(static_cast<void *>(&s_CheatsLayer), 0, sizeof(s_CheatsLayer));
  layer->vtable = &g_InGameCheatsLayerVtable;
  layer->parent = root;
  layer->nextSibling = UI_NODE_NONE;
  layer->firstChild = &s_CheatsPanel.root.base;
  layer->rightAnchorQ31 = CHEATS_ANCHOR_FULL;
  layer->bottomAnchorQ31 = CHEATS_ANCHOR_FULL;
  layer->left = root->left;
  layer->top = root->top;
  layer->right = root->right;
  layer->bottom = root->bottom;
  layer->layoutWidth = layer->right - layer->left;
  layer->layoutHeight = layer->bottom - layer->top;

  const UiNodeBase &worldArea = InGameUi_Image(root)->worldViewArea.base;
  const int32_t areaW = worldArea.right - worldArea.left;
  const int32_t areaH = worldArea.bottom - worldArea.top;
  const int32_t panelW = std::max(360, std::min(CHEATS_PANEL_WIDTH, areaW - 2 * CHEATS_PANEL_MARGIN));
  const int32_t panelH = std::max(300, std::min(CHEATS_PANEL_HEIGHT, areaH - 2 * CHEATS_PANEL_MARGIN));
  const int32_t centerX = (worldArea.left + worldArea.right) / 2 - (layer->left + layer->right) / 2;
  const int32_t centerY = (worldArea.top + worldArea.bottom) / 2 - (layer->top + layer->bottom) / 2;
  const int32_t leftOff = centerX - panelW / 2;
  const int32_t topOff = centerY - panelH / 2;

  std::memset(static_cast<void *>(&s_CheatsPanel), 0, sizeof(s_CheatsPanel));
  InGameCheats_InitNode(&s_CheatsPanel.root.base, &g_InGameCheatsPanelVtable, layer, UI_NODE_NONE, &s_CheatsList,
                        CHEATS_ANCHOR_HALF, leftOff, CHEATS_ANCHOR_HALF, topOff,
                        CHEATS_ANCHOR_HALF, leftOff + panelW, CHEATS_ANCHOR_HALF, topOff + panelH,
                        FromBits<UiNodeFlags>(0));
  s_CheatsPanel.root.rootFlags = UI_ROOT_TILED_BACKGROUND | UI_ROOT_FRAME;

  const int32_t listTop = CHEATS_PANEL_INSET + CHEATS_TITLE_HEIGHT + 4;
  const int32_t listBottom = -CHEATS_PANEL_INSET - CHEATS_BUTTON_HEIGHT - CHEATS_GAP - CHEATS_STATUS_HEIGHT - CHEATS_GAP;
  InGameCheats_InitNode(&s_CheatsList, &g_InGameCheatsListVtable, &s_CheatsPanel.root.base,
                        &s_CheatsBackButton.selectable.base, UI_NODE_NONE,
                        0, CHEATS_PANEL_INSET, 0, listTop,
                        CHEATS_ANCHOR_FULL, -CHEATS_PANEL_INSET, CHEATS_ANCHOR_FULL, listBottom,
                        UI_NODE_FALLBACK_FOCUS_TARGET);

  std::memset(static_cast<void *>(&s_CheatsBackButton), 0, sizeof(s_CheatsBackButton));
  InGameCheats_InitNode(&s_CheatsBackButton.selectable.base, &g_UiFramedTextButtonControlVtable,
                        &s_CheatsPanel.root.base, UI_NODE_NONE, UI_NODE_NONE,
                        CHEATS_ANCHOR_FULL, -CHEATS_PANEL_INSET - CHEATS_BUTTON_WIDTH,
                        CHEATS_ANCHOR_FULL, -CHEATS_PANEL_INSET - CHEATS_BUTTON_HEIGHT,
                        CHEATS_ANCHOR_FULL, -CHEATS_PANEL_INSET,
                        CHEATS_ANCHOR_FULL, -CHEATS_PANEL_INSET,
                        UI_NODE_FALLBACK_FOCUS_TARGET);
  s_CheatsBackButton.selectable.stateFlags = UI_BUTTON_PLAY_ACTIVATION_SOUND |
                                             UI_SELECTABLE_ACTIVATE_ON_ENTER |
                                             UI_SELECTABLE_ACTIVATE_ON_ESCAPE;
  s_CheatsBackButton.selectable.actionId = INGAME_CHEATS_ACTION_BACK;
  s_CheatsBackButton.textResourceId = TEXT_ID_KEYS_PANEL_BUTTON_BACK;
  s_CheatsBackButton.activationSound = g_UiButtonSoundVoiceSets7[3];

  if (root->firstChild == UI_NODE_NONE) {
    root->firstChild = layer;
  }
  else {
    UiNodeBase *last = root->firstChild;
    while (last->nextSibling != UI_NODE_NONE) {
      last = last->nextSibling;
    }
    last->nextSibling = layer;
  }
  s_CheatsOverlayOpen = true;
  layer->vtable->layout(layer);
  UiKeyboardFocus_Set(&s_CheatsBackButton.selectable.base);
  UiNode_InvalidateRoot(root);
}

void InGameCheatsOverlay_Close()
{
  if (!s_CheatsOverlayOpen) {
    return;
  }
  UiNodeBase *layer = &s_CheatsLayer.root.base;
  if (InGameCheatsOverlay_Contains(g_UiPointerCaptureTarget)) {
    g_UiPointerCaptureTarget = UI_NODE_NONE;
    g_UiPointerCaptureButton = UI_POINTER_CAPTURE_NONE;
  }
  if (InGameCheatsOverlay_Contains(g_UiTooltipState.targetNode)) {
    g_UiTooltipState.targetNode = nullptr;
  }
  if (g_UiImageControlHoverTarget != nullptr &&
      InGameCheatsOverlay_Contains(&g_UiImageControlHoverTarget->selectable.base)) {
    g_UiImageControlHoverTarget = nullptr;
  }
  UiNodeBase *root = layer->parent;
  if (root != nullptr && root != UI_NODE_NONE) {
    if (root->firstChild == layer) {
      root->firstChild = layer->nextSibling;
    }
    else {
      for (UiNodeBase *n = root->firstChild; n != UI_NODE_NONE && n != nullptr; n = n->nextSibling) {
        if (n->nextSibling == layer) {
          n->nextSibling = layer->nextSibling;
          break;
        }
      }
    }
  }
  layer->parent = UI_NODE_NONE;
  layer->nextSibling = UI_NODE_NONE;
  layer->firstChild = UI_NODE_NONE;
  s_CheatsOverlayOpen = false;
  if (g_UiKeyboardFocusNode == UI_NODE_NONE || InGameCheatsOverlay_Contains(g_UiKeyboardFocusNode)) {
    UiKeyboardFocus_Set(s_CheatsPreviousFocus);
  }
  s_CheatsPreviousFocus = UI_NODE_NONE;
  if (root != nullptr && root != UI_NODE_NONE) {
    UiNode_InvalidateRoot(root);
  }
}

bool InGameCheatsOverlay_IsOpen()
{
  return s_CheatsOverlayOpen;
}

UiNodeVtable g_InGameCheatsLayerVtable = {
    .relocate = UI_SLOT(InGameCheats_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(InGameCheats_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(InGameCheats_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(UiContainer_HitTestChildren),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(InGameCheats_IgnorePress)};

UiNodeVtable g_InGameCheatsPanelVtable = {
    .relocate = UI_SLOT(InGameCheats_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(InGameCheatsPanel_Draw),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(InGameCheats_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(InGameCheats_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(UiContainer_HitTestChildren),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(InGameCheats_IgnorePress)};

UiNodeVtable g_InGameCheatsListVtable = {
    .relocate = UI_SLOT(InGameCheats_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(InGameCheatsList_Draw),
    .layout = UI_SLOT(InGameCheatsList_Layout),
    .nonRightPress = UI_SLOT(InGameCheatsList_Press),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(InGameCheatsList_Press),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(InGameCheatsList_HitTest),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(InGameCheats_IgnorePress)};
