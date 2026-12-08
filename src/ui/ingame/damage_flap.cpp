/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/ui/ingame/damage_flap.cpp
 * Project code (not in the original game)
 */

/* The damage flap of the side panel (include/thandor/ui/ingame/damage_flap.h; the sums, delays and the way down
   are in damage_flap_core.h).

   Where it is: the pieces of the side panel are placed from the top with fixed sizes (InGameUiRuntime_
   SizeSidePanelFrame), so the THANDOR plate always ends at logical line 600 - at 800x600 the side panel ends with
   it. Below it the bottom piece (panel0.gfx subresource 5, sidePanelFrameBottomCap) goes on: two lattice rails
   and between them a grey plate with a handle, as far down as the window reaches. The shaft between the rails is
   FLAP_LEFT_INSET from the side panel's left edge and FLAP_RIGHT_INSET from its right edge (measured on the
   project's screenshot docs/images/hero.jpg, 1280x720 at UI scale 1: rails at x 1153 and 1267 of a side panel
   from 1143 to 1280).

   How it moves: the node covers the shaft from line 600 down and is drawn right after the bottom piece. For a
   flap that is offset pixels down it draws the bottom piece again, offset pixels lower and clipped to the shaft
   below the opened part (over a black fill, so nothing of the unmoved plate shows through), and above it the
   opened part: a dark field with the text lines, clipped to what is open. The text stays in place and the plate
   uncovers it. Should the bottom piece of a data set not reach below the THANDOR plate, only the dark field is
   drawn, growing downwards over whatever is there.

   All drawing goes through the framebuffer slots in logical pixels like every other control, so the GPU renderers
   record it and scale it with the UI scale; with the high-resolution font of 1.0.8 the text is sharp at UI scale
   2 and 3. */

#include <thandor/ui/ingame/damage_flap.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/ingame/damage_flap_core.h>
#include <thandor/ui/ingame/world_input.h>

namespace {

/* The shaft below the THANDOR plate, in logical pixels: from the side panel's edges, and from its top. */
constexpr int32_t FLAP_LEFT_INSET = 12;
constexpr int32_t FLAP_RIGHT_INSET = 13;
constexpr int32_t FLAP_TOP = 600;
/* Of the plate this much stays in view below the opened flap (its handle). */
constexpr int32_t FLAP_PLATE_REST = 22;
/* Room around the text and between the lines. */
constexpr int32_t FLAP_PADDING_X = 4;
constexpr int32_t FLAP_PADDING_Y = 4;
constexpr int32_t FLAP_LINE_GAP = 1;
/* Room between a label and its value. */
constexpr int32_t FLAP_VALUE_GAP = 4;
/* The opened part: nearly black, with a dim edge at the top and the sides; black behind the moved plate. */
constexpr PackedArgb32 FLAP_FIELD_ARGB = 0xFF07090C;
constexpr PackedArgb32 FLAP_EDGE_ARGB = 0xFF2B3138;
constexpr PackedArgb32 FLAP_SHAFT_ARGB = 0xFF000000;
/* The numbers are renewed this often while the pointer rests on a target. */
constexpr std::chrono::milliseconds FLAP_REFRESH_INTERVAL{150};
/* A frame longer than this (loading, a dragged window) moves the flap no further than this. */
constexpr int FLAP_MAX_FRAME_MS = 100;

constexpr size_t FLAP_TEXT_UNITS = 48;
constexpr int FLAP_MAX_ROWS = 5;
using FlapText = std::array<uint16_t, FLAP_TEXT_UNITS>;

/* One line: label on the left (the whole line when value is empty), value on the right. */
struct FlapRow {
    FlapText label{};
    FlapText value{};
    bool highlight = false; /* the name line, in the highlight colour */
};

struct FlapContent {
    int rowCount = 0;
    std::array<FlapRow, FLAP_MAX_ROWS> rows{};

    bool operator==(const FlapContent &other) const
    {
        if (rowCount != other.rowCount) {
            return false;
        }
        for (int row = 0; row < rowCount; row++) {
            if (rows[row].label != other.rows[row].label || rows[row].value != other.rows[row].value ||
                rows[row].highlight != other.rows[row].highlight) {
                return false;
            }
        }
        return true;
    }
};

struct FlapState {
    InGameRuntimeRoot *root = nullptr; /* the root the node is linked into */
    DamageFlapCore::Gate gate;
    int position = 0;    /* 0 closed .. DamageFlapCore::POSITION_OPEN */
    FlapContent content; /* kept while the flap goes up */
    const GameEntityRuntime *builtFor = nullptr; /* the unit of the last attempt to build the lines (never read) */
    bool builtOk = false;                        /* and whether it gave lines */
    bool hasFrameTime = false;
    std::chrono::steady_clock::time_point lastFrame{};
    std::chrono::steady_clock::time_point nextRefresh{};
};

FlapState s_Flap;

/* The node: the shaft from below the THANDOR plate to the bottom of the side panel (offsets set on linking). */
UiNodeBase s_FlapNode = {
    .nextSibling = UI_NODE_NONE, .firstChild = UI_NODE_NONE, .parent = UI_NODE_NONE,
    .vtable = THANDOR_PTR(&g_InGameDamageFlapVtable),
    .leftAnchorQ31 = 0x80000000, .rightAnchorQ31 = 0x80000000, .bottomAnchorQ31 = 0x80000000};

InGameUiImage *Flap_Image()
{
    if (s_Flap.root == nullptr || s_Flap.root != g_InGameRuntimeRoot) {
        return nullptr;
    }
    return InGameUi_Image(s_Flap.root);
}

bool Flap_German()
{
    return TextResource_ProjectTextsAreGerman();
}

void Flap_Set(FlapText &text, const char16_t *source)
{
    text.fill(0);
    DamageFlapCore::Append(text.data(), text.size(), 0, source);
}

void Flap_SetNumber(FlapText &text, int64_t value)
{
    text.fill(0);
    DamageFlapCore::FormatNumber(text.data(), text.size(), value);
}

/* A model name as one plain line: rich-text commands left out, control characters and runs of blanks as one
   blank (some names carry a line break). */
void Flap_SetName(FlapText &text, const uint16_t *name)
{
    text.fill(0);
    size_t count = 0;
    bool blank = true; /* no leading blank */
    for (size_t index = 0; name != nullptr && name[index] != 0 && count + 1 < text.size(); index++) {
        uint16_t unit = name[index];
        if ((unit & RICHTEXT_COMMAND_FLAG) != 0) {
            continue;
        }
        if (unit <= 0x20) {
            if (!blank) {
                text[count++] = u' ';
            }
            blank = true;
            continue;
        }
        text[count++] = unit;
        blank = false;
    }
    while (count != 0 && text[count - 1] == u' ') {
        text[--count] = 0;
    }
}

int32_t Flap_TextWidth(UiPackedTextStyle style, const FlapText &text)
{
    return static_cast<int32_t>(
        RichTextCommandStream_MeasureLine(style, const_cast<uint16_t *>(text.data())).widthPixels);
}

size_t Flap_Length(const FlapText &text)
{
    size_t count = 0;
    while (count < text.size() && text[count] != 0) {
        count++;
    }
    return count;
}

/* text cut to maxWidth: its longest beginning (trailing blanks dropped) with full stops behind it. */
FlapText Flap_Fit(const FlapText &text, UiPackedTextStyle style, int32_t maxWidth)
{
    if (Flap_TextWidth(style, text) <= maxWidth) {
        return text;
    }
    FlapText fitted{};
    for (size_t keep = Flap_Length(text); keep > 0;) {
        keep--;
        while (keep > 0 && text[keep - 1] == u' ') {
            keep--;
        }
        if (keep + 3 >= fitted.size()) {
            continue;
        }
        fitted.fill(0);
        std::copy_n(text.begin(), keep, fitted.begin());
        fitted[keep] = u'.';
        fitted[keep + 1] = u'.';
        if (Flap_TextWidth(style, fitted) <= maxWidth) {
            return fitted;
        }
    }
    fitted.fill(0);
    return fitted;
}

/* Adds the weapons of one model and of the models mounted on it: every living model with a reload time and a shot
   (as ModelRuntimeHierarchy_AccumulateDerivedSelectionMetrics counts the armed models), with the shot's value for
   targetClass. A positive value passes through the armour of the improved AI's levels 6 and 7 as a hit would. */
void Flap_AddWeaponsOf(DamageFlapCore::Totals &totals, ModelRuntimeSlot *model, uint32_t targetClass,
                       FactionRuntimeIndex sourceFaction, ModelRuntimeSlot *targetModel, int depth)
{
    if (model == nullptr || depth > 6) {
        return;
    }
    ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
    if (definition != nullptr && static_cast<int>(model->health) > 0 &&
        !Any(model->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED) && definition->reloadTicks != 0) {
        ShotDefinition *shot = definition->shotDefinitionReference.definition;
        if (shot != nullptr) {
            int32_t damage = static_cast<int32_t>(shot->targetClassImpactDamageQ12[targetClass]);
            if (damage > 0) {
                damage = AiImproved_PreviewDamageFromPlayer(sourceFaction, targetModel, damage);
            }
            DamageFlapCore::AddWeapon(totals, damage, AiImproved_WeaponShotsPerReload(definition),
                                      static_cast<int32_t>(definition->reloadTicks));
        }
    }
    int attachments = static_cast<int>(model->attachmentCount);
    for (int index = 0; index < attachments && index < 8; index++) {
        Flap_AddWeaponsOf(totals, model->attachments[index].childModelRuntimeOrSavedOffset, targetClass,
                          sourceFaction, targetModel, depth + 1);
    }
}

/* The armour a whole unit has when nothing is damaged (the sum of its models' maximumHealth). */
int64_t Flap_FullArmourOf(ModelRuntimeSlot *model, int depth)
{
    if (model == nullptr || depth > 6) {
        return 0;
    }
    ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
    int64_t sum = definition != nullptr ? static_cast<int64_t>(definition->maximumHealth) : 0;
    int attachments = static_cast<int>(model->attachmentCount);
    for (int index = 0; index < attachments && index < 8; index++) {
        sum += Flap_FullArmourOf(model->attachments[index].childModelRuntimeOrSavedOffset, depth + 1);
    }
    return sum;
}

/* The lines for the selection against target; false when there is nothing to show (no living target, nothing
   selected that acts on it). */
bool Flap_BuildContent(ArmyRuntimeSlot *target, FlapContent *content)
{
    InGameRuntimeRoot *root = s_Flap.root;
    if (root == nullptr || target == nullptr || g_SelectionInfoEntitySlots == nullptr) {
        return false;
    }
    ModelRuntimeSlot *targetModel = target->modelRuntimeOrSavedOffset.modelRuntime;
    if (targetModel == nullptr || static_cast<int>(targetModel->health) <= 0) {
        return false;
    }
    ModelDefinition *targetDefinition = targetModel->definitionOrSavedId.runtimeDefinition;
    if (targetDefinition == nullptr || static_cast<uint32_t>(targetDefinition->targetClassIndex) >= 8) {
        return false;
    }
    const uint32_t targetClass = static_cast<uint32_t>(targetDefinition->targetClassIndex);
    const FactionRuntimeIndex localFaction = (root->worldRuntime).activeFactionRuntimeIndex;
    /* the test of the cursor: a faction the local one is not on good terms with is attacked, another one repaired */
    const bool hostile =
        GameFactionRuntime_TestCapabilityBitClear(static_cast<uint32_t>(target->factionIndex), localFaction);
    DamageFlapCore::Totals totals;
    for (int index = 0; index < SELECTION_ENTRY_CAPACITY; index++) {
        GameEntityRuntime *entry = g_SelectionInfoEntitySlots->entries[index];
        if (entry == nullptr) {
            continue;
        }
        ArmyRuntimeSlot *army = ModelView_Cast<ArmyRuntimeSlot>(entry);
        if (army == target || army->factionIndex != localFaction) {
            continue;
        }
        Flap_AddWeaponsOf(totals, army->modelRuntimeOrSavedOffset.modelRuntime, targetClass, localFaction,
                          targetModel, 0);
    }
    if (hostile ? totals.damageWeapons + totals.harmlessWeapons == 0 : totals.repairWeapons == 0) {
        return false;
    }
    const bool german = Flap_German();
    const int64_t armour = ModelRuntimeHierarchy_SumArmour(target);
    FlapContent built;
    FlapRow *row = &built.rows[0];
    Flap_SetName(row->label, TextResource_Resolve(targetDefinition->nameTextIndex + TEXT_ID_MODEL_NAME_BASE));
    row->highlight = true;
    row++;
    Flap_Set(row->label, german ? u"Panzerung" : u"Armour");
    Flap_SetNumber(row->value, armour);
    row++;
    if (hostile && AiImproved_GraceShieldsBuilding(localFaction, target)) {
        /* v18c: the player on the opposing side cannot hurt buildings in a grace period */
        Flap_Set(row->label, german ? u"Schonfrist" : u"Grace period");
        Flap_Set(row->value, german ? u"gesch\u00fctzt" : u"protected");
        row++;
    } else if (hostile && totals.damageWeapons == 0) {
        Flap_Set(row->label, german ? u"kein Schaden" : u"no damage");
        row++;
    } else {
        const int64_t volley = hostile ? totals.damageVolley : totals.repairVolley;
        const int64_t perSecondQ8 = hostile ? totals.damagePerSecondQ8 : totals.repairPerSecondQ8;
        const int64_t amount = hostile ? armour : std::max<int64_t>(0, Flap_FullArmourOf(targetModel, 0) - armour);
        Flap_Set(row->label, hostile ? (german ? u"Schaden" : u"Damage") : (german ? u"Reparatur" : u"Repair"));
        Flap_SetNumber(row->value, volley);
        row++;
        Flap_Set(row->label, german ? u"pro Sek." : u"per sec.");
        Flap_SetNumber(row->value, DamageFlapCore::PerSecond(perSecondQ8));
        row++;
        Flap_Set(row->label, german ? u"Dauer" : u"Time");
        row->value.fill(0);
        DamageFlapCore::FormatDuration(row->value.data(), row->value.size(),
                                       DamageFlapCore::SecondsFor(amount, perSecondQ8), german ? u"ca." : u"~");
        row++;
    }
    built.rowCount = static_cast<int>(row - &built.rows[0]);
    *content = built;
    return true;
}

/* Height of one text line (the normal UI font). */
int32_t Flap_LineHeight()
{
    static constexpr std::array<uint16_t, 3> SAMPLE = {u'0', u'g', 0};
    return static_cast<int32_t>(
        RichTextCommandStream_MeasureLine(g_UiTextStyleNormal, const_cast<uint16_t *>(SAMPLE.data())).heightPixels);
}

/* How far the flap opens in the shaft (0: no room for the name and one value) and with how many lines. */
int32_t Flap_OpenHeight(const UiPixelRect &shaft, int32_t lineHeight, int *outRows)
{
    int rows = DamageFlapCore::LinesThatFit(s_Flap.content.rowCount, lineHeight, FLAP_LINE_GAP, FLAP_PADDING_Y,
                                            (shaft.bottom - shaft.top) - FLAP_PLATE_REST);
    if (rows < 2 || shaft.right - shaft.left < 4 * FLAP_PADDING_X) {
        rows = 0;
    }
    if (outRows != nullptr) {
        *outRows = rows;
    }
    return DamageFlapCore::HeightOfLines(rows, lineHeight, FLAP_LINE_GAP, FLAP_PADDING_Y);
}

UiPixelRect Flap_Intersect(UiPixelRect a, UiPixelRect b)
{
    return UiPixelRect{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right),
                       std::min(a.bottom, b.bottom)};
}

bool Flap_Empty(const UiPixelRect &rect)
{
    return rect.left >= rect.right || rect.top >= rect.bottom;
}

void Flap_Fill(const UiPixelRect &clip, const UiPixelRect &rect, PackedArgb32 argb)
{
    g_GraphicsFramebufferFillRectArgb(clip.bottom, clip.right, clip.top, clip.left, rect.bottom, rect.right, rect.top,
                                      rect.left, argb, g_FramebufferAccess);
}

void Flap_Invalidate()
{
    if (Flap_Image() != nullptr) {
        UiNode_InvalidateRoot(&s_FlapNode);
    }
}

/* The setting, and the states the flap has no place in: the map editor, an end movie. */
bool Flap_Allowed()
{
    InGameRuntimeRoot *root = s_Flap.root;
    return root != nullptr && AiImproved_DamageFlapActive() &&
           !Any((root->worldRuntime).runtimeFlags & INGAME_WORLD_FLAG_EDITOR) &&
           root->activeEndMovieRuntime == nullptr;
}

} // namespace

/* drawClipped of g_InGameDamageFlapVtable: the plate moved down, then the opened part with its lines. */
void InGameDamageFlap_DrawClipped(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight, UiPixelCoordinate clipTop,
                                  UiPixelCoordinate clipLeft, UiNodeBase *node)
{
    InGameUiImage *image = Flap_Image();
    if (image == nullptr || s_Flap.position <= 0 || s_Flap.content.rowCount == 0 || !Flap_Allowed()) {
        return;
    }
    const UiPixelRect shaft{node->left, node->top, node->right, node->bottom};
    const int32_t lineHeight = Flap_LineHeight();
    int rows = 0;
    const int32_t offset = DamageFlapCore::Offset(s_Flap.position, Flap_OpenHeight(shaft, lineHeight, &rows));
    const UiPixelRect clip = Flap_Intersect(UiPixelRect{clipLeft, clipTop, clipRight, clipBottom}, shaft);
    if (offset <= 0 || Flap_Empty(clip) || g_GraphicsFramebufferBeginAccess()) {
        return;
    }
    const int32_t openBottom = shaft.top + offset;
    /* the plate: the side panel's bottom piece once more, offset pixels lower, in the shaft below the opened part */
    const UiImagePanelControl &cap = image->sidePanelFrameBottomCap;
    if (cap.textureSource != nullptr) {
        GraphicsTextureLogicalSize size = g_GraphicsTextureSourceGetLogicalSize(cap.subresource, cap.textureSource);
        const int32_t pieceBottom = cap.base.top + static_cast<int32_t>(size.logicalHeightPixels);
        if (pieceBottom > shaft.top + FLAP_PLATE_REST) { /* the piece goes on below the THANDOR plate */
            const UiPixelRect moved = Flap_Intersect(
                clip, UiPixelRect{shaft.left, openBottom, shaft.right, std::min(shaft.bottom, pieceBottom + offset)});
            if (!Flap_Empty(moved)) {
                Flap_Fill(moved, moved, FLAP_SHAFT_ARGB);
                g_GraphicsTextureSourceBlitSourceAlpha(moved.bottom, moved.right, moved.top, moved.left,
                                                       cap.base.top + offset, cap.base.left, cap.subresource,
                                                       cap.textureSource, g_FramebufferAccess);
            }
        }
    }
    /* the opened part */
    const UiPixelRect open = Flap_Intersect(clip, UiPixelRect{shaft.left, shaft.top, shaft.right, openBottom});
    if (!Flap_Empty(open)) {
        Flap_Fill(open, UiPixelRect{shaft.left, shaft.top, shaft.right, openBottom}, FLAP_FIELD_ARGB);
        Flap_Fill(open, UiPixelRect{shaft.left, shaft.top, shaft.right, shaft.top + 1}, FLAP_EDGE_ARGB);
        Flap_Fill(open, UiPixelRect{shaft.left, shaft.top, shaft.left + 1, openBottom}, FLAP_EDGE_ARGB);
        Flap_Fill(open, UiPixelRect{shaft.right - 1, shaft.top, shaft.right, openBottom}, FLAP_EDGE_ARGB);
        const int32_t textLeft = shaft.left + FLAP_PADDING_X;
        const int32_t textRight = shaft.right - FLAP_PADDING_X;
        const int32_t textClipRight = std::min(open.right, textRight);
        int32_t lineTop = shaft.top + FLAP_PADDING_Y;
        for (int index = 0; index < rows; index++, lineTop += lineHeight + FLAP_LINE_GAP) {
            const FlapRow &row = s_Flap.content.rows[index];
            const UiPackedTextStyle style = row.highlight ? g_UiTextStyleSelected : g_UiTextStyleNormal;
            int32_t valueWidth = 0;
            if (row.value[0] != 0) {
                valueWidth = Flap_TextWidth(g_UiTextStyleNormal, row.value);
                RichTextCommandStream_DrawSingleLine(open.bottom, textClipRight, open.top, open.left,
                                                     g_UiTextStyleNormal, const_cast<uint16_t *>(row.value.data()),
                                                     lineTop, textRight - valueWidth);
                valueWidth += FLAP_VALUE_GAP;
            }
            FlapText label = Flap_Fit(row.label, style, (textRight - textLeft) - valueWidth);
            RichTextCommandStream_DrawSingleLine(open.bottom, std::min(textClipRight, textRight - valueWidth),
                                                 open.top, open.left, style, label.data(), lineTop, textLeft);
        }
    }
    g_GraphicsFramebufferEndAccess();
}

/* hitTest of g_InGameDamageFlapVtable: the flap never takes the pointer. */
UiNodeBase *InGameDamageFlap_HitTest(UiPixelCoordinate pointerY, UiPixelCoordinate pointerX, UiNodeBase *node)
{
    (void)pointerY;
    (void)pointerX;
    (void)node;
    return UI_NODE_NONE;
}

UiNodeVtable g_InGameDamageFlapVtable = {
    .relocate = UI_SLOT(UiContainer_RelocateChildren),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(InGameDamageFlap_DrawClipped),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(UiNode_DefaultNonRightPress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(UiNode_ForwardRightPressToParent),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(InGameDamageFlap_HitTest),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(UiNode_ForwardPointerWheelToParent)};

void DamageFlap_AttachToRoot(InGameRuntimeRoot *root)
{
    if (root == nullptr) {
        return;
    }
    InGameUiImage *image = InGameUi_Image(root);
    UiNodeBase &cap = image->sidePanelFrameBottomCap.base;
    s_Flap = FlapState{};
    s_Flap.root = root;
    /* sibling right after the side panel's bottom piece: drawn above it, part of the side panel's page */
    s_FlapNode.parent = cap.parent;
    s_FlapNode.nextSibling = cap.nextSibling;
    s_FlapNode.firstChild = UI_NODE_NONE;
    s_FlapNode.nodeFlags = UiNodeFlags{};
    /* the shaft: both sides from the side panel's right edge (anchors 1), the top from its top, down to its bottom */
    s_FlapNode.leftOffset = image->sidePanelFrameLeftEdge.base.leftOffset + FLAP_LEFT_INSET;
    s_FlapNode.rightOffset = -FLAP_RIGHT_INSET;
    s_FlapNode.topOffset = FLAP_TOP;
    s_FlapNode.bottomOffset = 0;
    cap.nextSibling = &s_FlapNode;
    /* laid out as the side panel's layout will do it, until the next root layout */
    const UiNodeBase &panel = image->sidePanelStack.base;
    const int32_t panelRight = panel.left + panel.layoutWidth;
    s_FlapNode.left = panelRight + s_FlapNode.leftOffset;
    s_FlapNode.right = panelRight + s_FlapNode.rightOffset;
    s_FlapNode.top = panel.top + s_FlapNode.topOffset;
    s_FlapNode.bottom = panel.top + panel.layoutHeight;
    s_FlapNode.layoutWidth = s_FlapNode.right - s_FlapNode.left;
    s_FlapNode.layoutHeight = s_FlapNode.bottom - s_FlapNode.top;
}

void DamageFlap_DetachFromRoot(InGameRuntimeRoot *root)
{
    if (root == nullptr || s_Flap.root != root) {
        return;
    }
    InGameUiImage *image = InGameUi_Image(root);
    /* unlink from the side panel's sibling chain (the node stays right after the bottom piece) */
    for (UiNodeBase *node = &image->sidePanelFrameLeftEdge.base; node != UI_NODE_NONE; node = node->nextSibling) {
        if (node->nextSibling.get() == &s_FlapNode) {
            node->nextSibling = s_FlapNode.nextSibling;
            break;
        }
    }
    s_FlapNode.nextSibling = UI_NODE_NONE;
    s_FlapNode.parent = UI_NODE_NONE;
    s_Flap = FlapState{};
}

void DamageFlap_UpdateFrame(uint32_t cursorFrame)
{
    InGameRuntimeRoot *root = s_Flap.root;
    if (root == nullptr || root != g_InGameRuntimeRoot) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    int elapsedMs = 0;
    if (s_Flap.hasFrameTime) {
        elapsedMs = static_cast<int>(std::min<int64_t>(
            FLAP_MAX_FRAME_MS,
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_Flap.lastFrame).count()));
    }
    s_Flap.hasFrameTime = true;
    s_Flap.lastFrame = now;
    /* the pointer rests on a unit the selection acts on: the world view's hover callback of this frame
       (InGameWorldInput_ResolveContextActionAndCursor) gave the target cursor and recorded the army */
    bool aiming = false;
    bool redraw = false;
    if (Flap_Allowed() && cursorFrame == static_cast<uint32_t>(WORLD_CURSOR_TARGET)) {
        GameEntityRuntime *entity = (root->worldRuntime).selection.selectedEntity;
        if (entity != nullptr) {
            /* the lines: for another unit at once, for the same one every FLAP_REFRESH_INTERVAL */
            if (entity != s_Flap.builtFor || now >= s_Flap.nextRefresh) {
                FlapContent content;
                s_Flap.builtFor = entity;
                s_Flap.builtOk = Flap_BuildContent(ModelView_Cast<ArmyRuntimeSlot>(entity), &content);
                s_Flap.nextRefresh = now + FLAP_REFRESH_INTERVAL;
                if (s_Flap.builtOk && !(content == s_Flap.content)) {
                    s_Flap.content = content;
                    redraw = s_Flap.position > 0;
                }
            }
            aiming = s_Flap.builtOk;
        }
    }
    if (!aiming) {
        s_Flap.builtFor = nullptr; /* the same unit pointed at again starts anew */
        s_Flap.builtOk = false;
    }
    DamageFlapCore::StepGate(s_Flap.gate, aiming, elapsedMs);
    const int position = DamageFlapCore::StepPosition(s_Flap.position, s_Flap.gate.open, elapsedMs);
    if (position != s_Flap.position) {
        s_Flap.position = position;
        redraw = true;
    }
    if (redraw) {
        Flap_Invalidate();
    }
    if (s_Flap.position == 0 && !s_Flap.gate.open && !aiming) {
        s_Flap.content = FlapContent{}; /* closed: the lines of the last target are gone */
    }
}
