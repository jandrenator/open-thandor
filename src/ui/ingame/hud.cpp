/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/ui/ingame/hud.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <thandor/ui/ingame/hud.h>
#include <thandor/platform/bootstrap/runtime.h>
#include <algorithm>
#include <thandor/gameplay/sandbox/sandbox.h>
#include <thandor/thandor.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/diplomacy.h>
#include <thandor/graphics/resources/texture.h>
#include <thandor/ui/ingame/treaty_icon_core.h>

/* Module data. */

THANDOR_ALIGN(4) uint16_t *g_InGameFactionStatusTextScratchUtf16 = nullptr;
int32_t g_InGameFactionStatusWidestLine = 0;

namespace {

/* Jdnr "punkte_fenster": the status text with every colour black, drawn around the text as its outline. */
constexpr size_t FACTION_STATUS_OUTLINE_UNITS = INGAME_FACTION_STATUS_TEXT_BYTES / 2;
uint16_t s_FactionStatusOutlineText[FACTION_STATUS_OUTLINE_UNITS] = {};

/* The ARGB value of a literal colour record (command unit and eight digits; see RICHTEXT_OP_LITERAL_COLOR). */
uint32_t ScoreWindow_ReadColor(const uint16_t *record)
{
  return ((uint32_t)(record[1] & 0xf) << 4 | (record[2] & 0xf)) | ((uint32_t)(record[3] & 0xf) << 4 | (record[4] & 0xf)) << 8 |
         ((uint32_t)(record[5] & 0xf) << 4 | (record[6] & 0xf)) << 16 | ((uint32_t)(record[7] & 0xf) << 4 | (record[8] & 0xf)) << 24;
}

void ScoreWindow_WriteColor(uint16_t *record,uint32_t argb)
{
  for (int byteIndex = 0; byteIndex < 4; byteIndex++) {
    record[1 + byteIndex * 2] = (uint16_t)(argb >> (byteIndex * 8 + 4) & 0xf);
    record[2 + byteIndex * 2] = (uint16_t)(argb >> (byteIndex * 8) & 0xf);
  }
}

/* Units of the record that starts with this code unit (a glyph is one). */
size_t ScoreWindow_RecordUnits(uint16_t unit)
{
  if ((unit & RICHTEXT_COMMAND_FLAG) == 0) {
    return 1;
  }
  switch (unit & RICHTEXT_OPCODE_MASK) {
  case RICHTEXT_OP_LITERAL_COLOR:
    return RICHTEXT_RECORD_UNITS_LITERAL_COLOR;
  case RICHTEXT_OP_INLINE_VALUE_0:
  case RICHTEXT_OP_INLINE_VALUE_1:
  case RICHTEXT_OP_INLINE_VALUE_2:
    return RICHTEXT_RECORD_UNITS_INLINE_VALUE;
  case RICHTEXT_OP_CALL_NESTED:
  case RICHTEXT_OP_JUMP_NESTED:
    return RICHTEXT_RECORD_UNITS_NESTED;
  case RICHTEXT_OP_INLINE_IMAGE:
    return RICHTEXT_RECORD_UNITS_INLINE_IMAGE;
  default:
    return 1;
  }
}

/* Lightens every literal colour of one copied line towards white (35 %, as in Open Thandor Rust), so that the dark
   faction colours stay readable on the dark window. */
void ScoreWindow_LightenLine(uint16_t *line,const uint16_t *end)
{
  while (line < end && *line != 0) {
    const size_t units = ScoreWindow_RecordUnits(*line);
    if (line + units > end) {
      return;
    }
    if ((*line & RICHTEXT_COMMAND_FLAG) != 0 && (*line & RICHTEXT_OPCODE_MASK) == RICHTEXT_OP_LITERAL_COLOR) {
      const uint32_t argb = ScoreWindow_ReadColor(line);
      uint32_t lifted = argb & 0xff000000u;
      for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t channel = argb >> shift & 0xffu;
        lifted |= (channel + (255u - channel) * 35u / 100u) << shift;
      }
      ScoreWindow_WriteColor(line,lifted);
    }
    line += units;
  }
}

/* The outline copy: the text with a black literal colour in front and every colour command made black (a palette
   colour becomes a literal black record). Nested streams are copied as they are. */
void ScoreWindow_BuildOutline(const uint16_t *text)
{
  uint16_t *out = s_FactionStatusOutlineText;
  uint16_t *const last = s_FactionStatusOutlineText + FACTION_STATUS_OUTLINE_UNITS - 1;
  auto black = [&](uint32_t alpha) {
    if (out + RICHTEXT_RECORD_UNITS_LITERAL_COLOR > last) return false;
    out[0] = (uint16_t)(RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_LITERAL_COLOR);
    ScoreWindow_WriteColor(out,alpha);
    out += RICHTEXT_RECORD_UNITS_LITERAL_COLOR;
    return true;
  };
  black(0xff000000u);
  while (text != nullptr && *text != 0) {
    const uint16_t unit = *text;
    const size_t units = ScoreWindow_RecordUnits(unit);
    const bool command = (unit & RICHTEXT_COMMAND_FLAG) != 0;
    const int opcode = unit & RICHTEXT_OPCODE_MASK;
    if (command && opcode == RICHTEXT_OP_LITERAL_COLOR) {
      if (!black(ScoreWindow_ReadColor(text) & 0xff000000u)) break;
    }
    else if (command && opcode <= RICHTEXT_OP_COLOR_PALETTE_3) {
      if (!black(0xff000000u)) break;
    }
    else {
      if (out + units > last) break;
      for (size_t i = 0; i < units; i++) out[i] = text[i];
      out += units;
    }
    text += units;
  }
  *out = 0;
}

} // namespace

uint16_t *InGameHud_FactionStatusOutlineText()
{
  return s_FactionStatusOutlineText;
}

static uint16_t g_InGameHudNumberTextUtf16[16] = {};

/* The controls of one of the seven diplomacy rows (action 0x1012) in the in-game UI image. The original kept
   one byte-offset table per control. */
struct InGameDiplomacyRowControls {
  UiLayoutContainerControl<2> InGameUiImage::*page; /* page 0 filled row, page 1 empty row */
  UiFocusProxyControl InGameUiImage::*factionLabel;
  UiFocusProxyControl InGameUiImage::*playerNumberLabel;
  UiFocusProxyControl InGameUiImage::*relationLabel;
  UiFocusProxyControl InGameUiImage::*playerNameLabel;
  UiCommandSpriteButtonWithDetails InGameUiImage::*relationButton;
};

static constexpr InGameDiplomacyRowControls g_InGameDiplomacyRows[7] = {
    {&InGameUiImage::diplomacyRow1, &InGameUiImage::diplomacyRow1FactionLabel, &InGameUiImage::diplomacyRow1PlayerNumberLabel,
     &InGameUiImage::diplomacyRow1RelationLabel, &InGameUiImage::diplomacyRow1PlayerNameLabel,
     &InGameUiImage::diplomacyRow1RelationButton},
    {&InGameUiImage::diplomacyRow2, &InGameUiImage::diplomacyRow2FactionLabel, &InGameUiImage::diplomacyRow2PlayerNumberLabel,
     &InGameUiImage::diplomacyRow2RelationLabel, &InGameUiImage::diplomacyRow2PlayerNameLabel,
     &InGameUiImage::diplomacyRow2RelationButton},
    {&InGameUiImage::diplomacyRow3, &InGameUiImage::diplomacyRow3FactionLabel, &InGameUiImage::diplomacyRow3PlayerNumberLabel,
     &InGameUiImage::diplomacyRow3RelationLabel, &InGameUiImage::diplomacyRow3PlayerNameLabel,
     &InGameUiImage::diplomacyRow3RelationButton},
    {&InGameUiImage::diplomacyRow4, &InGameUiImage::diplomacyRow4FactionLabel, &InGameUiImage::diplomacyRow4PlayerNumberLabel,
     &InGameUiImage::diplomacyRow4RelationLabel, &InGameUiImage::diplomacyRow4PlayerNameLabel,
     &InGameUiImage::diplomacyRow4RelationButton},
    {&InGameUiImage::diplomacyRow5, &InGameUiImage::diplomacyRow5FactionLabel, &InGameUiImage::diplomacyRow5PlayerNumberLabel,
     &InGameUiImage::diplomacyRow5RelationLabel, &InGameUiImage::diplomacyRow5PlayerNameLabel,
     &InGameUiImage::diplomacyRow5RelationButton},
    {&InGameUiImage::diplomacyRow6, &InGameUiImage::diplomacyRow6FactionLabel, &InGameUiImage::diplomacyRow6PlayerNumberLabel,
     &InGameUiImage::diplomacyRow6RelationLabel, &InGameUiImage::diplomacyRow6PlayerNameLabel,
     &InGameUiImage::diplomacyRow6RelationButton},
    {&InGameUiImage::diplomacyRow7, &InGameUiImage::diplomacyRow7FactionLabel, &InGameUiImage::diplomacyRow7PlayerNumberLabel,
     &InGameUiImage::diplomacyRow7RelationLabel, &InGameUiImage::diplomacyRow7PlayerNameLabel,
     &InGameUiImage::diplomacyRow7RelationButton}};

/* uint32_t[11]: sprite subresource index (0xA9..0xAB) of the diplomacy row's relation icon per relation state */
static const uint32_t g_UiAction1012SubresourceByState[11] = {0xA9, 0xA9, 0xA9, 0xA9, 0xAA, 0xAA, 0xAA, 0xA9, 0xAB, 0xAB, 0xAB};

static uint32_t g_UiAction1012TargetPlayerIndices[7] = {};

/* open-thandor v18d (ki.ini "friedensvertrag", the user's wish of 28.11.2026): the peace treaty of the diplomacy
   panel. A row whose computer faction is still in its grace period (and that the player does not count as a friend)
   shows the treaty symbol in place of the relation icon - two grey triangles tip to tip since v18f (treaty_icon_core.h) -
   and the time left in the player name field, which stays empty in a single player game. A right click on the
   symbol ends that faction's grace period (AiImproved_EndPeaceTreaty), a left click changes the relation as
   before. The symbol is a 'gfx' asset of its own with one direct-colour subresource the size of the relation icon;
   the button's primaryTextureSource points to it while the row shows a treaty (the pressed frame comes from the
   alternate texture as before). */
namespace {

constexpr int DIPLOMACY_TREATY_ICON_MAX = 64;
constexpr size_t DIPLOMACY_TREATY_PIXELS_OFFSET = GFX_ASSET_HEADER_SIZE + GFX_SUBRESOURCE_RECORD_SIZE;

THANDOR_ALIGN(8) uint8_t s_DiplomacyTreatyAsset[DIPLOMACY_TREATY_PIXELS_OFFSET +
                                                DIPLOMACY_TREATY_ICON_MAX * DIPLOMACY_TREATY_ICON_MAX * 4] = {};
int s_DiplomacyTreatyIconWidth = 0;
int s_DiplomacyTreatyIconHeight = 0;
/* per row: the texture the relation icon had before the treaty took it, and the faction of the treaty (0: none) */
GraphicsTextureSourceAsset *s_DiplomacyTreatyOriginalSource[7] = {};
uint32_t s_DiplomacyTreatyRowFaction[7] = {};
/* the treaty mask the panel was last rebuilt for (InGameDiplomacyPanel_UpdatePeaceTreaties rebuilds on a change) */
uint32_t s_DiplomacyTreatyMaskShown = 0;
/* the time text of the rows (all rows run on the same clock): green colour command, "Friedensvertrag 2:04 h" */
uint16_t s_DiplomacyTreatyText[48] = {};

GraphicsTextureSourceAsset *DiplomacyTreaty_Asset()
{
  return reinterpret_cast<GraphicsTextureSourceAsset *>(s_DiplomacyTreatyAsset);
}

/* The treaty symbol at the size of subresource iconSubresource of iconSource (the relation icon), built on first
   use and again when that size changes; nullptr when the relation icon cannot be read. */
GraphicsTextureSourceAsset *DiplomacyTreaty_IconFor(GraphicsTextureSourceAsset *iconSource,uint32_t iconSubresource)
{
  if (iconSource == nullptr || iconSource == DiplomacyTreaty_Asset() || iconSource->common.magic != ASSET_MAGIC_GFX ||
      iconSubresource >= iconSource->tableDescriptor.subresourceCount) {
    return nullptr;
  }
  const GraphicsTextureSourceEntry &icon = GraphicsTextureSource_Entries(iconSource)[iconSubresource];
  int width = (int)icon.pixelWidth;
  int height = (int)icon.pixelHeight;
  if (width < 8 || height < 8) {
    return nullptr;
  }
  if (width > DIPLOMACY_TREATY_ICON_MAX) width = DIPLOMACY_TREATY_ICON_MAX;
  if (height > DIPLOMACY_TREATY_ICON_MAX) height = DIPLOMACY_TREATY_ICON_MAX;
  GraphicsTextureSourceAsset *asset = DiplomacyTreaty_Asset();
  if (width != s_DiplomacyTreatyIconWidth || height != s_DiplomacyTreatyIconHeight) {
    asset->common.magic = ASSET_MAGIC_GFX;
    asset->tableDescriptor.subresourceCount = 1;
    asset->tableDescriptor.paletteBankCount = 0;
    asset->tableDescriptor.subresourceTableOffset = GFX_ASSET_HEADER_SIZE;
    GraphicsTextureSourceEntry &entry = GraphicsTextureSource_Entries(asset)[0];
    entry.logicalWidth = icon.logicalWidth;
    entry.logicalHeight = icon.logicalHeight;
    entry.paletteIndex = -1;
    entry.dataOffset = (uint32_t)DIPLOMACY_TREATY_PIXELS_OFFSET;
    entry.originX = icon.originX;
    entry.originY = icon.originY;
    entry.pixelWidth = (uint32_t)width;
    entry.pixelHeight = (uint32_t)height;
    uint32_t pixels[DIPLOMACY_TREATY_ICON_MAX * DIPLOMACY_TREATY_ICON_MAX];
    TreatyIcon::Render(pixels,width,height);
    for (int index = 0; index < width * height; index++) {
      Thandor_StoreU32(s_DiplomacyTreatyAsset + DIPLOMACY_TREATY_PIXELS_OFFSET + (size_t)index * 4,pixels[index]);
    }
    s_DiplomacyTreatyIconWidth = width;
    s_DiplomacyTreatyIconHeight = height;
    Thandor_Log("diplomacy: peace treaty symbol %dx%d",width,height);
  }
  return asset;
}

/* The rules of FillRow that hide the relation icon (the level freezes this relation), and with the panel shown only
   for a treaty (relationUiFlags FREEZE_ALL) every relation. */
bool DiplomacyTreaty_RelationFrozen(uint32_t relationState)
{
  const auto flags = g_GameFactionRuntimeImage.tail.relationUiFlags;
  if (Any(flags & FACTION_RELATION_FREEZE_ALL)) {
    return true;
  }
  return Any(flags & FACTION_RELATION_FREEZE_ALLIED) &&
         (7 < relationState || (Any(flags & FACTION_RELATION_FREEZE_FRIENDLY) && 3 < relationState));
}

/* The time text of the rows from the grace period's seconds left. */
void DiplomacyTreaty_WriteText(uint32_t secondsLeft)
{
  char time[24];
  TreatyIcon::FormatTime(time,sizeof time,secondsLeft);
  char line[40];
  snprintf(line,sizeof line,"Friedensvertrag %s",time);
  uint16_t *cursor = s_DiplomacyTreatyText;
  *cursor++ = (uint16_t)(RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_LITERAL_COLOR);
  const uint32_t colour = 0xFF60E060u; /* the green of the countdown */
  for (int colourByte = 0; colourByte < 4; colourByte++) {
    const uint32_t value = (colour >> (colourByte * 8)) & 0xFF;
    *cursor++ = (uint16_t)(value >> 4);
    *cursor++ = (uint16_t)(value & 0xF);
  }
  for (const char *c = line; *c != 0 && cursor < s_DiplomacyTreatyText + 47; c++) {
    *cursor++ = (uint16_t)(uint8_t)*c;
  }
  *cursor = 0;
}

/* gefecht.ini, group "diplomatie": the note of each row (capitulation, price, betrayal, joint target) */
uint16_t s_DiplomacyNoteText[7][48] = {};

void DiplomacyNote_Write(uint32_t slotIndex)
{
  char note[40];
  Diplomacy_RowStatus((FactionRuntimeIndex)g_UiAction1012TargetPlayerIndices[slotIndex],note,sizeof note);
  uint16_t *cursor = s_DiplomacyNoteText[slotIndex];
  if (note[0] == 0 && s_DiplomacyTreatyRowFaction[slotIndex] != 0) {
    memcpy(cursor,s_DiplomacyTreatyText,sizeof s_DiplomacyNoteText[slotIndex]); /* else the peace treaty's time */
    return;
  }
  if (note[0] != 0) {
    *cursor++ = (uint16_t)(RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_LITERAL_COLOR);
    const uint32_t colour = 0xFFFFC040u; /* amber */
    for (int colourByte = 0; colourByte < 4; colourByte++) {
      const uint32_t value = (colour >> (colourByte * 8)) & 0xFF;
      *cursor++ = (uint16_t)(value >> 4);
      *cursor++ = (uint16_t)(value & 0xF);
    }
    for (const char *c = note; *c != 0; c++) {
      *cursor++ = (uint16_t)(uint8_t)*c;
    }
  }
  *cursor = 0;
}

/* The click on a relation icon with Alt or Shift, or on a faction that capitulates; false: the usual click. */
bool DiplomacyClick_Issue(UiCommandActivationStateFlags input,FactionRuntimeIndex rowFaction,
                          FactionRuntimeIndex localFaction)
{
  if (!Diplomacy_AnyActive()) {
    return false;
  }
  const uint32_t keys = ToBits(input);
  const bool shift = (keys & ToBits(KEYBOARD_STATE_SHIFT)) != 0;
  const bool alt = (keys & ToBits(KEYBOARD_STATE_ALT)) != 0;
  const bool right = Any(input & UI_COMMAND_ACTIVATION_ALTERNATE_BUTTON);
  DiplomacyAction action;
  if (alt && shift && !right) action = DiplomacyAction::Bribe;
  else if (alt) action = right ? DiplomacyAction::GiftTritium : DiplomacyAction::GiftXenite;
  else if (shift) action = right ? DiplomacyAction::AskForResources : DiplomacyAction::JointAttack;
  else if (Diplomacy_CapitulationPending(rowFaction)) {
    action = right ? DiplomacyAction::RefuseCapitulation : DiplomacyAction::AcceptCapitulation;
  }
  else return false;
  InGameCommand_Issue<Diplomacy_PlayerAction>((uint32_t)action,rowFaction,localFaction);
  return true;
}

} // namespace

uint16_t *g_InGamePlayerListTextScratchUtf16 = nullptr;

InGamePlayerStatusTextSlot g_InGamePlayerStatusTextSlots[8] = {};

uint16_t g_EmptyFrontendPlayerNameUtf16[1] = {};

uint32_t g_InGameReadyStateToggleFlags = 0;

uint16_t g_FrontendCurrentFactionPrimaryResourceTextUtf16[16] = {};

/* UI action 0x1000 (g_InGameUiActionHandlersPage10[0]): a click on the minimap (InGameUiImage.minimapView).
   Latches the clicked grid
   cell (selectedSourceX/YQ12 = grid column/row into sourceOriginX/YQ12), converts it to world coordinates and
   moves both camera points of the
   world runtime (the worldView node of the same in-game UI copy) by the distance to the new centre, then clears
   the field grid dirty flag.
*/
void InGameMapAction_RecenterViewFromGridCoordinates(UiNodeBase *mapControl)

{
  int64_t scaledProduct;
  int xDelta;
  int yComponent;
  
  UiSelectionGeometryControl *minimap = THANDOR_CONTAINER_OF(mapControl, UiSelectionGeometryControl, base);

  yComponent = minimap->selectedSourceYQ12;
  minimap->sourceOriginXQ12 = minimap->selectedSourceXQ12;
  minimap->sourceOriginYQ12 = yComponent;
  /* isometric grid to world: x = (2*gx + gy) * FIELD_GRID_WORLD_COLUMN_STEP_X / 2^13,
     y = gy * FIELD_GRID_WORLD_ROW_STEP_Y / 2^12 (64-bit products) */
  scaledProduct = (int64_t)(yComponent + minimap->selectedSourceXQ12 * 2) * FIELD_GRID_WORLD_COLUMN_STEP_X;
  /* the world runtime is the worldView node of the same in-game UI copy */
  WorldRuntimeContext *const mapWorld =
       InGameUi_WorldRuntime(THANDOR_CONTAINER_OF(mapControl, InGameUiImage, minimapView));
  xDelta = (FIXED_PRODUCT_SHR(scaledProduct, Q12_SHIFT + 1)) -
          mapWorld->motion.targetPositionXQ12;
  yComponent = FIXED_PRODUCT_SHR((int64_t)yComponent * FIELD_GRID_WORLD_ROW_STEP_Y, Q12_SHIFT) -
          mapWorld->motion.targetPositionYQ12;
  mapWorld->motion.targetPositionXQ12 = mapWorld->motion.targetPositionXQ12 + xDelta;
  mapWorld->motion.targetPositionYQ12 = mapWorld->motion.targetPositionYQ12 + yComponent;
  mapWorld->motion.positionXQ12 = mapWorld->motion.positionXQ12 + xDelta;
  mapWorld->motion.positionYQ12 = mapWorld->motion.positionYQ12 + yComponent;
  WorldRuntime_ClearFieldGridDirtyFlag(mapWorld);
}

/* Network games: writes the roster of faction factionIndex into g_InGamePlayerListTextScratchUtf16 (player
   names separated by ", ", each followed by "  P" while a pause is requested, "  x<n>" for a game speed n > 1
   and a coloured "  W" while the player renders slowly) and returns the number of players on that faction.
   The original writes without a capacity check, so five or more players with long names (sent by the peers)
   on one faction run past the INGAME_PLAYER_LIST_TEXT_BYTES heap buffer. Bounded here: a piece that does not
   fit (with room for the terminator) ends the text there; the players are still counted. When the text fits,
   the output is the original's. */
static int InGameHud_FormatFactionRoster(uint32_t factionIndex)

{
  static bool s_rosterTruncationLogged = false;
  SelectionPlayerRuntimeBlock *selectionBlock;
  uint32_t stepTicks;
  uint32_t playerIndex;
  FrontendPlayerRuntimeRecord *playerBlock;
  uint16_t *rosterCursor;
  uint16_t *rosterEnd;
  uint32_t copiedByteCount;
  uint32_t nameCapacityBytes;
  bool truncated;
  int rosterCount;

  rosterCount = 0;
  truncated = false;
  playerBlock = g_FrontendPlayerRuntimeBlocks;
  rosterCursor = g_InGamePlayerListTextScratchUtf16;
  rosterEnd = g_InGamePlayerListTextScratchUtf16 + INGAME_PLAYER_LIST_TEXT_BYTES / sizeof(uint16_t);
  /* The original is a do-while that runs once and then wraps on a player count of 0; skipped here. */
  for (playerIndex = 0; playerIndex < g_FrontendPlayerRuntimeBlockCount; playerIndex++, playerBlock++) {
    if (factionIndex != (playerBlock->factionAssignment).factionAssignmentIndex) {
      continue;
    }
    if (truncated) {
      rosterCount++;
      continue;
    }
    if (rosterCount != 0) {
      if (rosterEnd - rosterCursor < 2 + 1) {
        truncated = true;
        rosterCount++;
        continue;
      }
      rosterCursor[0] = L',';
      rosterCursor[1] = L' ';
      rosterCursor += 2;
    }
    rosterCount++;
    /* the name gets at most 40 bytes (with its terminator), less when the buffer end is closer */
    nameCapacityBytes = 40;
    if ((uint32_t)(rosterEnd - rosterCursor) * 2 < nameCapacityBytes) {
      nameCapacityBytes = (uint32_t)(rosterEnd - rosterCursor) * 2;
    }
    if (RichTextCommandStream_CopyExpanded
          (nameCapacityBytes,rosterCursor,(playerBlock->playerName).textUtf16,&copiedByteCount)) {
      rosterCursor = reinterpret_cast<uint16_t *>(reinterpret_cast<uint8_t *>(rosterCursor) + copiedByteCount);
      selectionBlock = g_SelectionPlayerRuntimeBlockPointers[playerBlock->playerRuntimeId];
      stepTicks = selectionBlock->simulationStepTicks;
      if (Any(selectionBlock->sessionFlags & PLAYER_SESSION_FLAG_PAUSE_REQUESTED)) {
        /* "  P" */
        if (rosterEnd - rosterCursor < 4) {
          truncated = true;
          continue;
        }
        rosterCursor[0] = L' ';
        rosterCursor[1] = L' ';
        rosterCursor[2] = L'P';
        rosterCursor[3] = 0;
        rosterCursor += 3;
      }
      if (1 < stepTicks) {
        /* "  x<n>": the original stores 'x' and '0' + stepTicks as one dword (the low 16 bits of the sum) */
        if (rosterEnd - rosterCursor < 4 + 1) {
          truncated = true;
          continue;
        }
        rosterCursor[0] = L' ';
        rosterCursor[1] = L' ';
        rosterCursor[2] = L'x';
        rosterCursor[3] = (uint16_t)(L'0' + stepTicks);
        rosterCursor += 4;
      }
      if (Any(selectionBlock->sessionFlags & PLAYER_SESSION_FLAG_SLOW_RENDERING)) {
        /* "  W" in rich-text save colour / palette colour 3 ... restore colour */
        if (rosterEnd - rosterCursor < 6 + 1) {
          truncated = true;
          continue;
        }
        rosterCursor[0] = L' ';
        rosterCursor[1] = L' ';
        rosterCursor[2] = RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_SAVE_COLOR;
        rosterCursor[3] = RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_COLOR_PALETTE_3;
        rosterCursor[4] = L'W';
        rosterCursor[5] = RICHTEXT_COMMAND_FLAG | RICHTEXT_OP_RESTORE_COLOR;
        rosterCursor += 6;
      }
    }
    else if (nameCapacityBytes < 40) {
      /* the name was cut at the buffer end (CopyExpanded terminated it there) */
      truncated = true;
    }
    /* Original quirk: a name longer than 40 bytes is left cut and terminated, the cursor is not advanced and
       its marks are skipped, so the next separator overwrites it. */
  }
  if (truncated && !s_rosterTruncationLogged) {
    Thandor_Log("hud: roster of faction %u cut at %u code units",factionIndex,
                (uint32_t)(rosterEnd - g_InGamePlayerListTextScratchUtf16));
    s_rosterTruncationLogged = true;
  }
  *rosterCursor = 0;
  return rosterCount;
}

/* Per-tick HUD text update. Every 20 ticks (one second) it formats the render statistics into the debug overlay
   and reports the local player as slow (fewer than 13 frames in that second) or no longer slow; every tick it
   formats the camera pose, the selection point, free memory and the elapsed game time, and builds the faction
   status lines (name, player roster with pause/speed/slow marks, a counter) for the active factions 1..7.
*/
void InGameHud_UpdateStatusCountersAndSessionPrompts()

{
  uint64_t elapsedMinutes;
  uint32_t value;
  uint32_t frameDivisor;
  uint32_t factionIndex;
  WorldRuntimeContext *world;
  GameFactionRuntimeRecord *factionRecord;
  int rosterCount;
  uint16_t *rosterText;
  uint16_t *destination;
  uint32_t copiedByteCount;
  uint16_t *factionName;
  uint16_t *statusTemplate;
  WorldCameraPosition cameraPosition;
  WorldCameraOrientation cameraOrientation;
  InGameRuntimeRoot *runtimeRoot;

  frameDivisor = g_RenderedFrameCountSinceDebugRefresh;
  g_DebugOverlayCounterRefreshCountdown--;
  if (g_DebugOverlayCounterRefreshCountdown == 0) {
    g_DebugOverlayCounterRefreshCountdown = 20;
    /* frames, then draw calls / texture binds / texture reloads per frame (2 decimals) */
    WideNumber_FormatUtf16
              (WIDE_FORMAT_WRITE_TERMINATOR,0,10,1,g_RenderedFrameCountSinceDebugRefresh,
               g_FrontendDebugOverlayTextSlot00Utf16);
    if (frameDivisor == 0) {
      frameDivisor = 1;
    }
    WideNumber_FormatUtf16
              (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_FIXED_FRACTION_WIDTH,2,10,frameDivisor,
               g_PrimitiveDrawCallCount,g_FrontendDebugOverlayTextSlot01Utf16);
    /* texture binds and texture reloads: the original's hardware counters; the software renderer has
       neither, so both print 0 */
    WideNumber_FormatUtf16
              (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_FIXED_FRACTION_WIDTH,2,10,frameDivisor,
               0,g_FrontendDebugOverlayTextSlot02Utf16);
    WideNumber_FormatUtf16
              (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_FIXED_FRACTION_WIDTH,2,10,frameDivisor,
               0,g_FrontendDebugOverlayTextSlot03Utf16);
    /* bit 0 of g_InGameReadyStateToggleFlags: the slow state is currently reported */
    if ((g_InGameReadyStateToggleFlags & 1) == 0) {
      if (g_RenderedFrameCountSinceDebugRefresh < 13) {
        InGameCommand_Issue<FrontendPlayerRuntime_SetSlowRenderingFlagById>(0,0,ToBits(PLAYER_SESSION_FLAG_SLOW_RENDERING));
        g_InGameReadyStateToggleFlags = g_InGameReadyStateToggleFlags ^ 1;
      }
    }
    else if (12 < g_RenderedFrameCountSinceDebugRefresh) {
      InGameCommand_Issue<FrontendPlayerRuntime_SetSlowRenderingFlagById>(0,0,0);
      g_InGameReadyStateToggleFlags = g_InGameReadyStateToggleFlags ^ 1;
    }
    g_RenderedFrameCountSinceDebugRefresh = 0;
    g_PrimitiveDrawCallCount = 0;
  }
  runtimeRoot = g_InGameRuntimeRoot;
  world = &g_InGameRuntimeRoot->worldRuntime;
  cameraPosition = WorldRuntime_GetCameraPosition(world);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraPosition.xQ12,g_FrontendDebugOverlayTextSlot04Utf16);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraPosition.yQ12,g_FrontendDebugOverlayTextSlot05Utf16);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraPosition.zQ12,g_FrontendDebugOverlayTextSlot06Utf16);
  cameraOrientation = WorldRuntime_GetCameraOrientation(world);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraOrientation.magnitudeQ12,g_FrontendDebugOverlayTextSlot07Utf16);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraOrientation.headingAngle,g_FrontendDebugOverlayTextSlot08Utf16);
  WideNumber_FormatUtf16
            (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,
             1,cameraOrientation.pitchAngle,g_FrontendDebugOverlayTextSlot09Utf16);
  /* selection point, or "-" while pointerSurfaceHitDepth holds the 0x7FFFFFFF "none" marker */
  if ((runtimeRoot->worldRuntime).selection.pointerSurfaceHitDepth == INT32_MAX) {
    g_FrontendDebugOverlayTextSlot10Utf16[0] = L'-';
    g_FrontendDebugOverlayTextSlot10Utf16[1] = 0;
    g_FrontendDebugOverlayTextSlot11Utf16[0] = L'-';
    g_FrontendDebugOverlayTextSlot11Utf16[1] = 0;
  }
  else {
    WideNumber_FormatUtf16
              (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,
               10,1,(runtimeRoot->worldRuntime).selection.pointerSurfaceHitWorldX,
               g_FrontendDebugOverlayTextSlot10Utf16);
    WideNumber_FormatUtf16
              (WIDE_FORMAT_GROUP_THOUSANDS|WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,
               10,1,(runtimeRoot->worldRuntime).selection.pointerSurfaceHitWorldY,
               g_FrontendDebugOverlayTextSlot11Utf16);
  }
  value = g_MemoryApi.queryFreeBytes();
  WideNumber_FormatUtf16
            (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_HEXADECIMAL,0,10,1,value,
             g_FrontendDebugOverlayTextSlot12Utf16);
  /* 1200 simulation ticks = one minute at 20 ticks per second; rounded up, shown as hours and minutes */
  elapsedMinutes = (uint64_t)(g_GameFactionRuntimeImage.tail.simulationTick + 1199) / 1200;
  g_LocaleFormatTimeFieldsUtf16
            ((uint32_t)(elapsedMinutes / 60),(uint32_t)(elapsedMinutes % 60),g_FrontendDebugOverlayTextSlot13Utf16);
  /* faction 0 is skipped */
  factionRecord = &g_GameFactionRuntimeImage.records[1];
  destination = g_InGameFactionStatusTextScratchUtf16;
  const bool scoreWindow = AiImproved_ScoreWindowActive();
  int32_t widestLine = 0;
  for (factionIndex = 1; factionIndex <= 7; factionIndex++, factionRecord++) {
    if ((g_GameFactionRuntimeImage.tail.factionLifecycleStates[factionIndex] != 0) &&
       (g_GameFactionRuntimeImage.tail.factionLifecycleStates[factionIndex] <
        FACTION_RUNTIME_LIFECYCLE_ENDED_OR_TRANSITIONED)) {
      g_WideNumberFormatUtf16
                (WIDE_FORMAT_WRITE_TERMINATOR|WIDE_FORMAT_SIGNED_VALUE,0,10,1,
                 factionRecord->economyProgressScore + factionRecord->relationScore,g_InGameHudNumberTextUtf16);
      rosterCount = 0;
      if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) !=
          SESSION_NETWORK_ROLE_LOCAL) {
        rosterCount = InGameHud_FormatFactionRoster(factionIndex);
      }
      if (rosterCount == 0) {
        /* Local session or no player on this faction: status template without a roster. */
        rosterText = TextResource_Resolve(TEXT_ID_FACTION_NO_ROSTER);
      }
      else {
        rosterText = TextResource_Resolve(TEXT_ID_FACTION_ROSTER_TEMPLATE);
        RichTextCommandStream_PatchPayloadBySelector(0,g_InGamePlayerListTextScratchUtf16,rosterText);
      }
      /* faction name, roster, and economyProgressScore + relationScore */
      factionName = TextResource_Resolve(factionRecord->colorIndex + TEXT_ID_FACTION_NAME_BASE);
      statusTemplate = TextResource_Resolve(TEXT_ID_FACTION_STATUS_TEMPLATE);
      RichTextCommandStream_PatchPayloadBySelector(0,factionName,statusTemplate);
      RichTextCommandStream_PatchPayloadBySelector(1,rosterText,statusTemplate);
      RichTextCommandStream_PatchPayloadBySelector(2,g_InGameHudNumberTextUtf16,statusTemplate);
      if (RichTextCommandStream_CopyExpanded(1024,destination,statusTemplate,&copiedByteCount)) {
        uint16_t *lineEnd = reinterpret_cast<uint16_t *>(reinterpret_cast<uint8_t *>(destination) + copiedByteCount);
        if (scoreWindow) {
          /* Jdnr "punkte_fenster": lighter colours */
          ScoreWindow_LightenLine(destination,lineEnd);
        }
        destination = lineEnd;
      }
    }
  }
  if (scoreWindow) {
    /* the widest line for the window: every stretch up to a line break, measured on its own */
    *destination = 0;
    uint16_t *line = g_InGameFactionStatusTextScratchUtf16;
    while (line < destination && *line != 0) {
      widestLine = std::max<int32_t>(widestLine,(int32_t)RichTextCommandStream_MeasureLine(g_UiTextStyleNormal,line).widthPixels);
      while (line < destination && *line != 0 &&
             !((*line & RICHTEXT_COMMAND_FLAG) != 0 && (*line & RICHTEXT_OPCODE_MASK) == RICHTEXT_OP_LINE_BREAK)) {
        line += ScoreWindow_RecordUnits(*line);
      }
      if (line < destination && *line != 0) line++; /* behind the line break */
    }
    ScoreWindow_BuildOutline(g_InGameFactionStatusTextScratchUtf16);
  }
  else {
    s_FactionStatusOutlineText[0] = 0;
  }
  g_InGameFactionStatusWidestLine = widestLine;
}

/* Network games only: resizes the in-game player status box to one text line per player and formats each
   line into g_InGamePlayerStatusTextSlots (text 0xFF05 or 0xFF06 depending on the player's ready/wait state,
   with the player's name patched in). Runs under the in-game tick spin lock because the network code updates
   the player records.
*/
void InGamePanel_RebuildPlayerStatusRows(void *inGameRoot)

{
  FrontendPlayerRuntimeRecord *playerRecord;
  TextResourceId resourceId;
  FrontendPlayerRuntimeBlockCount remainingPlayers;
  int panelHalfHeight;
  InGamePlayerStatusTextSlot *destination;
  RichTextExtent textExtent;
  uint16_t *resolvedText;
  GraphicsTextureLogicalSize windowTextureSize;
  UiConditionalActionControl *statusBox;

  const SpinLockGuard tickLock(&g_InGameStateTickSpinLock);
  remainingPlayers = g_FrontendPlayerRuntimeBlockCount;
  playerRecord = g_FrontendPlayerRuntimeBlocks;
  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) !=
      SESSION_NETWORK_ROLE_LOCAL) {
    windowTextureSize = g_GraphicsTextureSourceGetLogicalSize(114,g_UiWindowTextureSource);
    textExtent = RichTextCommandStream_MeasureLine
                      (g_UiTextStyleNormal,g_GfxPanelPanel0GfxPathUtf16);
    panelHalfHeight = (textExtent.heightPixels * remainingPlayers >> 1) + windowTextureSize.logicalHeightPixels;
    destination = g_InGamePlayerStatusTextSlots;
    statusBox = UiConditionalActionTextBox_AsControl(&InGameUi_Image(inGameRoot)->playerStatusBox);
    statusBox->lineCount = remainingPlayers;
    (statusBox->base).bottomOffset = panelHalfHeight;
    (statusBox->base).topOffset = -panelHalfHeight;
    UiContainer_LayoutChildren((statusBox->base).parent);
    /* The original is a do-while that runs once and then wraps on a player count of 0; skipped here. */
    for (; remainingPlayers != 0; remainingPlayers--) {
      if ((playerRecord->factionAssignment).readyOrWaitState == 0) {
        resourceId = TEXT_ID_PLAYER_STATUS_STATE_ZERO;
      }
      else {
        resourceId = TEXT_ID_PLAYER_STATUS_STATE_SET;
      }
      resolvedText = TextResource_Resolve(resourceId);
      RichTextCommandStream_PatchPayloadBySelector(0,&playerRecord->playerName,resolvedText);
      RichTextCommandStream_CopyExpanded(128,destination->text,resolvedText,nullptr);
      destination++;
      playerRecord++;
    }
  }
}

/* Fills diplomacy row slotIndex for faction factionIndex (its record factionRecord): remembers the faction for
   the row button, shows the row page, sets the faction name, player number and relation texts, the name of
   the network player on that faction, and the relation icon (hidden again by the relationUiFlags rules). */
static void InGameDiplomacyPanel_FillRow(UiNodeBase *node,uint32_t slotIndex,uint32_t factionIndex,
          GameFactionRuntimeRecord *factionRecord)

{
  uint32_t relationState;
  UiFocusProxyControl *playerNameText;
  UiCommandSpriteButtonWithDetails *iconButton;
  uint32_t iconSubresource;
  FrontendPlayerRuntimeRecord *playerBlock;
  FrontendPlayerRuntimeBlockCount remainingPlayerBlocks;
  InGameUiImage *image = InGameUi_Image(node);
  const InGameDiplomacyRowControls &row = g_InGameDiplomacyRows[slotIndex];

  g_UiAction1012TargetPlayerIndices[slotIndex] = factionIndex;
  UiPageStack_SetActiveIndex(0,UiLayoutContainerControl_AsPageStack(&(image->*row.page)));
  /* the text fields hold text resource ids; the colour name of the faction's colorIndex */
  (image->*row.factionLabel).text = reinterpret_cast<uint16_t *>(static_cast<uintptr_t>(factionRecord->colorIndex + TEXT_ID_FACTION_NAME_BASE));
  (image->*row.playerNumberLabel).text = reinterpret_cast<uint16_t *>(static_cast<uintptr_t>(factionIndex + TEXT_ID_PLAYER_NUMBER_BASE));
  relationState = g_GameFactionRuntimeImage.records
                  [InGameUi_WorldRuntime(image)->activeFactionRuntimeIndex]
                  .packedRelationStates >> ((uint8_t)(factionIndex << 2) & SHIFT_COUNT_MASK) &
                  FACTION_RELATION_STATE_MASK;
  /* the original shifts the index left and back right around the nibble shift, which only clears its top
     two bits: the index itself is unchanged */
  factionIndex = factionIndex & 0x3fffffff;
  (image->*row.relationLabel).text = reinterpret_cast<uint16_t *>(static_cast<uintptr_t>(relationState + TEXT_ID_DIPLOMATIC_RELATION_BASE));
  /* player name: empty, or in network games the name of the player assigned to this faction */
  playerNameText = &(image->*row.playerNameLabel);
  playerNameText->text = g_EmptyFrontendPlayerNameUtf16;
  if ((g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) != SESSION_NETWORK_ROLE_LOCAL) {
    playerBlock = g_FrontendPlayerRuntimeBlocks;
    remainingPlayerBlocks = g_FrontendPlayerRuntimeBlockCount;
    /* The original is a do-while that runs once and then wraps on a player count of 0; skipped here. */
    for (; remainingPlayerBlocks != 0; remainingPlayerBlocks--) {
      if ((playerBlock->factionAssignment).factionAssignmentIndex == factionIndex) {
        playerNameText->text = playerBlock->playerName.textUtf16;
        break;
      }
      playerBlock++;
    }
  }
  /* the row's relation icon button: shown, with the sprite of the relation state; hidden again by the
     relationUiFlags rules */
  iconButton = &(image->*row.relationButton);
  iconSubresource = g_UiAction1012SubresourceByState[relationState];
  iconButton->sprite.selectable.base.nodeFlags = iconButton->sprite.selectable.base.nodeFlags & ~UI_NODE_SUPPRESSED;
  iconButton->sprite.normalSubresourceStartOrDescriptor = iconSubresource;
  if (Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_ALLIED) &&
     ((7 < relationState ||
      ((Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_FRIENDLY) &&
       ((3 < relationState || Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_ALL)))))))) {
    iconButton->sprite.selectable.base.nodeFlags = iconButton->sprite.selectable.base.nodeFlags | UI_NODE_SUPPRESSED;
  }
  /* v18d: the panel is only shown under FREEZE_ALL for a peace treaty - then no relation icon of the original */
  if (Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_ALL)) {
    iconButton->sprite.selectable.base.nodeFlags = iconButton->sprite.selectable.base.nodeFlags | UI_NODE_SUPPRESSED;
  }
  /* v18d: the peace treaty in place of the relation icon */
  s_DiplomacyTreatyRowFaction[slotIndex] = 0;
  GraphicsTextureSourceAsset *treatyIcon = nullptr;
  if ((AiImproved_PeaceTreatyMask() & (1u << factionIndex)) != 0 && relationState < FACTION_RELATION_STATE_FRIENDLY) {
    GraphicsTextureSourceAsset *current = iconButton->sprite.primaryTextureSource;
    if (current != DiplomacyTreaty_Asset()) {
      s_DiplomacyTreatyOriginalSource[slotIndex] = current;
    }
    treatyIcon = DiplomacyTreaty_IconFor(s_DiplomacyTreatyOriginalSource[slotIndex],iconSubresource);
  }
  if (treatyIcon != nullptr) {
    iconButton->sprite.primaryTextureSource = treatyIcon;
    iconButton->sprite.normalSubresourceStartOrDescriptor = 0;
    iconButton->sprite.selectable.base.nodeFlags = iconButton->sprite.selectable.base.nodeFlags & ~UI_NODE_SUPPRESSED;
    s_DiplomacyTreatyRowFaction[slotIndex] = factionIndex;
    DiplomacyTreaty_WriteText(AiImproved_GraceSecondsLeft());
    playerNameText->text = s_DiplomacyTreatyText;
  }
  else if (iconButton->sprite.primaryTextureSource == DiplomacyTreaty_Asset()) {
    iconButton->sprite.primaryTextureSource = s_DiplomacyTreatyOriginalSource[slotIndex];
  }
  /* the whole icon takes the click: beside its drawn pixels a right click would close the panel */
  iconButton->sprite.selectable.stateFlags = iconButton->sprite.selectable.stateFlags & ~UI_SPRITE_BUTTON_RECT_HIT_TEST;
  if (Diplomacy_AnyActive()) { /* single player: no player name in this line */
    iconButton->sprite.selectable.stateFlags = iconButton->sprite.selectable.stateFlags | UI_SPRITE_BUTTON_RECT_HIT_TEST;
    DiplomacyNote_Write(slotIndex);
    playerNameText->text = s_DiplomacyNoteText[slotIndex];
  }
}

/* Rebuilds the diplomacy panel: one row (at most seven) per other active faction with its faction name,
   player number, relation state text and icon, and the name of the network player who controls it. The
   frame is sized for the row count (smaller offsets below 800 pixels width); the panel stays hidden with no
   other faction, while the world input is disabled, or when relationUiFlags bit 4 is set, and unused rows
   are switched to their empty page. g_UiAction1012TargetPlayerIndices keeps the faction of each row for the
   row buttons (action 0x1012).
*/
void InGameOtherPlayerCommand_RebuildTargetEntries(UiNodeBase *node)

{
  int countedFactionIndex;
  uint32_t candidateFactionIndex;
  GameFactionRuntimeRecord *candidateRecord;
  uint32_t remainingFactions;
  int frameExtraWidth;
  int frameExtraHeight;
  uint32_t slotIndex;
  UiGridDimensions gridDimensions;
  UiControlCount otherActiveCount;
  UiControlCount remainingRows;

  /* node becomes the in-game UI root (parent -1) */
  while (node->parent != UI_NODE_NONE) {
    node = node->parent;
  }
  InGameUiImage *image = InGameUi_Image(node);
  /* the world view node is the session's WorldRuntimeContext */
  WorldRuntimeContext *world = reinterpret_cast<WorldRuntimeContext *>(&image->worldView);
  countedFactionIndex = 1;
  otherActiveCount = 0;
  remainingFactions = g_GameFactionRuntimeImage.tail.activeFactionCount;
  /* Factions 1..activeFactionCount. The original is a do-while that runs once and then wraps on a count of 0,
     and a count of 8 or more (level data) reads past factionLifecycleStates[8]; bounded here to index 7. */
  for (; (remainingFactions != 0) && (countedFactionIndex < 8); remainingFactions--) {
    if (((g_GameFactionRuntimeImage.tail.factionLifecycleStates[countedFactionIndex] ==
          FACTION_RUNTIME_LIFECYCLE_ACTIVE) &&
         (countedFactionIndex != world->activeFactionRuntimeIndex)) &&
       (!Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WORLD_INPUT_DISABLED))) {
      otherActiveCount++;
    }
    countedFactionIndex++;
  }
  if (remainingFactions != 0) {
    static bool s_factionCountLogged = false;
    if (!s_factionCountLogged) {
      Thandor_Log("diplomacy: activeFactionCount %u bounded to 7",g_GameFactionRuntimeImage.tail.activeFactionCount);
      s_factionCountLogged = true;
    }
  }
  gridDimensions = UiGrid_OneColumnDimensionsPacked(otherActiveCount);
  frameExtraWidth = (int)gridDimensions.columnCount * g_InGamePanelTextureSubresource32Width +
        g_InGamePanelTextureSubresource19Width + g_InGamePanelTextureSubresource20Width;
  frameExtraHeight = (int)gridDimensions.rowCount * g_InGamePanelTextureSubresource32Height +
        g_InGamePanelTextureSubresource18Height + g_InGamePanelTextureSubresource23Height;
  if ((int)g_FramebufferWidth < 800) {
    image->diplomacyFrame.base.leftOffset = -31;
    image->diplomacyFrame.base.rightOffset = -31;
    image->diplomacyFrame.base.topOffset = -100;
    image->diplomacyFrame.base.bottomOffset = -100;
  }
  else {
    image->diplomacyFrame.base.leftOffset = -39;
    image->diplomacyFrame.base.rightOffset = -39;
    image->diplomacyFrame.base.topOffset = -126;
    image->diplomacyFrame.base.bottomOffset = -126;
  }
  image->diplomacyFrame.base.leftOffset = image->diplomacyFrame.base.leftOffset - frameExtraWidth;
  image->diplomacyFrame.base.topOffset = image->diplomacyFrame.base.topOffset - frameExtraHeight;
  image->diplomacyPanel.selectable.base.nodeFlags =
       image->diplomacyPanel.selectable.base.nodeFlags | UI_NODE_SUPPRESSED;
  /* v18d: also under FREEZE_ALL while a peace treaty runs (the rows then show only the treaties) */
  s_DiplomacyTreatyMaskShown = AiImproved_PeaceTreatyMask();
  if ((otherActiveCount != 0) &&
      (!Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_ALL) ||
       s_DiplomacyTreatyMaskShown != 0)) {
    image->diplomacyPanel.selectable.base.nodeFlags =
         image->diplomacyPanel.selectable.base.nodeFlags & ~UI_NODE_SUPPRESSED;
  }
  (*image->diplomacyPanel.selectable.base.vtable->layout)(&image->diplomacyPanel.selectable.base);
  /* fill one row per other active faction, then switch the unused rows to their empty page */
  slotIndex = 0;
  candidateFactionIndex = 1;
  candidateRecord = &g_GameFactionRuntimeImage.records[1];
  for (remainingRows = otherActiveCount; remainingRows != 0; candidateFactionIndex++, candidateRecord++) {
    if ((candidateFactionIndex != world->activeFactionRuntimeIndex) &&
       (g_GameFactionRuntimeImage.tail.factionLifecycleStates[candidateFactionIndex] ==
        FACTION_RUNTIME_LIFECYCLE_ACTIVE)) {
      InGameDiplomacyPanel_FillRow(node,slotIndex,candidateFactionIndex,candidateRecord);
      slotIndex++;
      remainingRows--;
    }
  }
  for (; slotIndex < 7; slotIndex++) {
    UiPageStack_SetActiveIndex(1,UiLayoutContainerControl_AsPageStack(&(image->*g_InGameDiplomacyRows[slotIndex].page)));
  }
}

/* UI action 0x1012 (g_InGameUiActionHandlersPage10[18]): one of the seven relation buttons of the diplomacy
   rows. Finds the button's row through g_InGameDiplomacyRows and advances the relation of the local
   faction towards that row's faction (g_UiAction1012TargetPlayerIndices), or resets it when the activation
   carries UI_COMMAND_ACTIVATION_RELATION_RESET_REQUEST_MASK. Ignored while paused or with world input disabled.
*/
void InGameOtherPlayerCommand_DispatchSelectedTarget(UiCommandSpriteButtonControl *control)

{
  UiNodeBase *rootControl;
  CommandPayload rowFactionIndex;
  FactionRuntimeIndex rootFactionValue;
  int slotIndex;

  /* the original reads rootControl[21].sprite.primaryTextureSource, which on the 32-bit layout is this field */
  static_assert(
                21 * sizeof(UiCommandSpriteButtonControl) +
                offsetof(UiCommandSpriteButtonControl,sprite.primaryTextureSource) ==
                offsetof(InGameUiImage,worldView) + offsetof(WorldRuntimeContext,activeFactionRuntimeIndex),
                "rootControl[21].sprite.primaryTextureSource overlays the world view's activeFactionRuntimeIndex");

  if (!Any(g_UiCommandRuntimeFlags &
       (UI_COMMAND_RUNTIME_FLAG_WORLD_INPUT_DISABLED | UI_COMMAND_RUNTIME_FLAG_PAUSED))) {
    rootControl = &control->sprite.selectable.base;
    while (rootControl->parent != UI_NODE_NONE) {
      rootControl = rootControl->parent;
    }
    slotIndex = 6;
    while (control != &(InGameUi_Image(rootControl)->*g_InGameDiplomacyRows[slotIndex].relationButton)) {
      slotIndex--;
      if (slotIndex < 0) {
        return;
      }
    }
    rowFactionIndex = g_UiAction1012TargetPlayerIndices[slotIndex];
    /* v18d: the peace treaty - a right click ends it, a left click changes the relation as before unless the
       level freezes it */
    const uint32_t localFaction = InGameUi_WorldRuntime(rootControl)->activeFactionRuntimeIndex;
    const uint32_t relationState = g_GameFactionRuntimeImage.records[localFaction].packedRelationStates >>
                                   ((uint8_t)(rowFactionIndex << 2) & SHIFT_COUNT_MASK) & FACTION_RELATION_STATE_MASK;
    if (DiplomacyClick_Issue(control->activationInputState,rowFactionIndex,localFaction)) {
      return;
    }
    /* the right button refuses and gives notice as the Ctrl key does in the original; for the treaty always, its
       message says so */
    const bool resetKeys = Any(control->activationInputState & UI_COMMAND_ACTIVATION_RELATION_RESET_REQUEST_MASK);
    const bool rightButton = Any(control->activationInputState & UI_COMMAND_ACTIVATION_ALTERNATE_BUTTON);
    if (s_DiplomacyTreatyRowFaction[slotIndex] == (uint32_t)rowFactionIndex &&
        control->sprite.primaryTextureSource == DiplomacyTreaty_Asset()) {
      if (resetKeys || rightButton) {
        AiImproved_EndPeaceTreaty((int)rowFactionIndex);
        InGameOtherPlayerCommand_RebuildTargetEntries(rootControl);
        return;
      }
      if (DiplomacyTreaty_RelationFrozen(relationState)) {
        AiImproved_ShowPlayerMessage("Friedensvertrag: Rechtsklick auf das Zeichen beendet ihn. Die Beziehung "
                                     "legt in dieser Mission die Karte fest.");
        return;
      }
    }
    /* v18d: the panel is only shown under FREEZE_ALL for the treaties - the relations stay as the level says */
    if (Any(g_GameFactionRuntimeImage.tail.relationUiFlags & FACTION_RELATION_FREEZE_ALL)) {
      return;
    }
    /* the local faction: the activeFactionRuntimeIndex of the in-game root's world runtime (the original
       reads it as rootControl[21].sprite.primaryTextureSource, see the static_assert above) */
    if (!resetKeys && !(rightButton && Diplomacy_AnyActive())) {
      rootFactionValue =
           InGameUi_WorldRuntime(rootControl)->activeFactionRuntimeIndex;
      InGameCommand_Issue<GameFactionRuntime_AdvancePairwiseRelationState>(0,rowFactionIndex,rootFactionValue);
    }
    else if (Diplomacy_AnyActive() && (relationState == 6 || relationState == 10)) {
      /* an open offer of the other faction: only the offer is refused, the peace or alliance stays (in the original
         this ends the peace) - the step back as the one that made the offer takes it */
      InGameCommand_Issue<GameFactionRuntime_ResetPairwiseRelationState>(0,localFaction,rowFactionIndex);
    }
    else {
      rootFactionValue =
           InGameUi_WorldRuntime(rootControl)->activeFactionRuntimeIndex;
      InGameCommand_Issue<GameFactionRuntime_ResetPairwiseRelationState>(0,rowFactionIndex,rootFactionValue);
    }
  }
}

/* The relation icon of the open diplomacy panel at this place, for a right press (hoverTarget: the open panel);
   UI_NODE_NONE: none, or the right button has no meaning there. In the original a right press always closes the panel
   and never reached the icons. */
UiNodeBase *InGameDiplomacyPanel_RightPressTarget(UiPixelCoordinate pointerY,UiPixelCoordinate pointerX,
          UiImageControl *hoverTarget)
{
  if (hoverTarget == nullptr || g_InGameRuntimeRoot == nullptr ||
      (!Diplomacy_AnyActive() && AiImproved_PeaceTreatyMask() == 0)) {
    return UI_NODE_NONE;
  }
  UiNodeBase *rootNode = &hoverTarget->selectable.base;
  while (rootNode->parent != UI_NODE_NONE) {
    rootNode = rootNode->parent;
  }
  if (rootNode != &g_InGameRuntimeRoot->rootUi.base) {
    return UI_NODE_NONE; /* a menu or another panel outside the battle's screen */
  }
  UiNodeBase *hitNode = UiContainer_HitTestChildren(pointerY,pointerX,&hoverTarget->selectable.base);
  InGameUiImage *image = InGameUi_Image(rootNode);
  for (uint32_t slotIndex = 0; slotIndex < 7; slotIndex++) {
    if (hitNode == &(image->*g_InGameDiplomacyRows[slotIndex].relationButton).sprite.selectable.base) {
      return hitNode;
    }
  }
  return UI_NODE_NONE;
}

/* v18d: once per frame from the in-game root: rebuilds the diplomacy panel when a peace treaty began or ended
   (time up, broken by a hit or by entering the base, Ctrl+Alt+S, a right click) and keeps the rows' time text
   running. */
void InGameDiplomacyPanel_UpdatePeaceTreaties(UiNodeBase *rootNode)
{
  if (rootNode == nullptr) {
    return;
  }
  const uint32_t mask = AiImproved_PeaceTreatyMask();
  if (mask != s_DiplomacyTreatyMaskShown) {
    InGameOtherPlayerCommand_RebuildTargetEntries(rootNode);
  }
  if (mask != 0) {
    DiplomacyTreaty_WriteText(AiImproved_GraceSecondsLeft());
  }
  if (Diplomacy_AnyActive()) {
    for (uint32_t slotIndex = 0; slotIndex < 7; slotIndex++) {
      DiplomacyNote_Write(slotIndex);
    }
  }
}

/* Refreshes the HUD resource numbers of the active faction in the in-game root: Xenite and Tritium
   (current / storage limit), Energy demand / generation capacity, and baseline Energy supply plus the Tritium
   extraction rate. Q4 amounts are shown as whole units (>> 4); the Xenite amount is also formatted as text.
*/
void InGameHud_UpdateCurrentFactionMetricCache()

{
  XeniteAmountQ4 xeniteStorageLimit;
  TritiumAmountQ4 tritiumStorageLimit;
  int xeniteCurrentDisplay;
  FactionProgressAmountQ4 baselineEnergySupplyQ4;
  FactionProgressAmountQ4 energyGenerationCapacityQ4;
  FactionArmyContributionValue tritiumExtractionRate;
  InGameRuntimeRoot *runtimeRoot;
  int activeFactionIndex;
  
  runtimeRoot = g_InGameRuntimeRoot;
  activeFactionIndex = g_InGameRuntimeRoot->worldRuntime.activeFactionRuntimeIndex;
  xeniteStorageLimit = g_GameFactionRuntimeImage.records[activeFactionIndex].xeniteStorageLimitQ4;
  xeniteCurrentDisplay = (int)g_GameFactionRuntimeImage.records[activeFactionIndex].xeniteCurrentQ4 >> 4;
  g_InGameRuntimeRoot->primaryResourceDisplayCurrent = xeniteCurrentDisplay;
  runtimeRoot->primaryResourceDisplayLimit = (int)xeniteStorageLimit >> 4;
  /* decimal, no fraction digits */
  g_WideNumberFormatUtf16
            (WIDE_FORMAT_WRITE_TERMINATOR,0,10,1,xeniteCurrentDisplay,
             g_FrontendCurrentFactionPrimaryResourceTextUtf16);
  tritiumStorageLimit = g_GameFactionRuntimeImage.records[activeFactionIndex].tritiumStorageLimitQ4;
  baselineEnergySupplyQ4 = g_GameFactionRuntimeImage.records[activeFactionIndex].baselineEnergySupplyQ4;
  runtimeRoot->secondaryResourceDisplayCurrent =
       (int)g_GameFactionRuntimeImage.records[activeFactionIndex].tritiumCurrentQ4 >> 4;
  runtimeRoot->secondaryResourceDisplayLimit = (int)tritiumStorageLimit >> 4;
  energyGenerationCapacityQ4 = g_GameFactionRuntimeImage.records[activeFactionIndex].energyGenerationCapacityQ4;
  tritiumExtractionRate =
       g_GameFactionRuntimeImage.records[activeFactionIndex].tritiumExtractionRateQ4PerTick;
  runtimeRoot->energyDemandDisplay =
       (int)(g_GameFactionRuntimeImage.records[activeFactionIndex].suppliedEnergyDemandQ4 +
            g_GameFactionRuntimeImage.records[activeFactionIndex].unpoweredEnergyDemandQ4) >> 4;
  runtimeRoot->energyCapacityDisplay = (int)energyGenerationCapacityQ4 >> 4;
  /* open-thandor: in the sandbox (mod sandkasten) the stocks run above the storage limits and the demand above
     the capacity; the shown limits follow, so the bars stay full instead of overrunning */
  if (Sandbox_InfiniteResources()) {
    if (runtimeRoot->primaryResourceDisplayLimit < runtimeRoot->primaryResourceDisplayCurrent) {
      runtimeRoot->primaryResourceDisplayLimit = runtimeRoot->primaryResourceDisplayCurrent;
    }
    if (runtimeRoot->secondaryResourceDisplayLimit < runtimeRoot->secondaryResourceDisplayCurrent) {
      runtimeRoot->secondaryResourceDisplayLimit = runtimeRoot->secondaryResourceDisplayCurrent;
    }
  }
  if (Sandbox_InfiniteEnergy() && runtimeRoot->energyCapacityDisplay < runtimeRoot->energyDemandDisplay) {
    runtimeRoot->energyCapacityDisplay = runtimeRoot->energyDemandDisplay;
  }
  /* the extraction rate is added unshifted, as in the original */
  runtimeRoot->baselineEnergySupplyDisplay =
       ((int)baselineEnergySupplyQ4 >> 4) + tritiumExtractionRate;
}
