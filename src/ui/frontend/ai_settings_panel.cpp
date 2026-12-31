/*
 * Open Thandor
 * File: src/ui/frontend/ai_settings_panel.cpp
 * The page "KI-Einstellungen" of the options menu (own edition v17u, not part of the original game); see
 * include/thandor/ui/frontend/ai_settings_panel.h. Built like the key binding panel (ui/core/key_bindings_panel.cpp):
 *
 *   root      g_AiSettingsPanelVtable: the box; draws the status line, lays out the children
 *     scroller  g_UiScrollableControlVtable: frame style A, a vertical bar when needed
 *       list    g_AiSettingsPanelListVtable: the rows; a left press takes the next value, a right press the one before
 *     defaults  g_UiFramedTextButtonControlVtable, action AI_SETTINGS_PANEL_ACTION_DEFAULTS
 *     back      g_UiFramedTextButtonControlVtable, action AI_SETTINGS_PANEL_ACTION_BACK (also Esc)
 */

#include <thandor/ui/frontend/ai_settings_panel.h>
#include <thandor/thandor.h>
#include <thandor/core/settings/original_mode.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/core/key_bindings_panel.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/mod_catalog.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

/* The panel's own action handler page (0x31 is used by no other page; the key binding panel has 0x30). */
static constexpr UiActionHandlerPageIndex AI_SETTINGS_PANEL_ACTION_PAGE = 0x31;
static constexpr UiActionId AI_SETTINGS_PANEL_ACTION_DEFAULTS = 0x3100;
static constexpr UiActionId AI_SETTINGS_PANEL_ACTION_BACK = 0x3101;
static constexpr UiActionId AI_SETTINGS_PANEL_ACTION_OPEN_MODS = 0x3102; /* v18h: the options page's button "Mods" */
static constexpr UiActionId AI_SETTINGS_PANEL_ACTION_OPEN_GRAFIK = 0x3103; /* the options page's button "Grafik" */

/* The box on the page as the key binding panel's: below the page title, 608 x 284. */
static constexpr UiPixelRect AI_SETTINGS_PANEL_RECT = {-304,-132,304,152};
static constexpr int32_t AI_SETTINGS_ROW_EXTRA = 8;
static constexpr int32_t AI_SETTINGS_TEXT_INSET = 6;
static constexpr int32_t AI_SETTINGS_CELL_WIDTH = 168;
static constexpr int32_t AI_SETTINGS_CELL_GAP = 8;
static constexpr int32_t AI_SETTINGS_STATUS_HEIGHT = 20;
static constexpr int32_t AI_SETTINGS_BUTTON_HEIGHT = 24;
static constexpr int32_t AI_SETTINGS_BUTTON_WIDTH = 112;
static constexpr int32_t AI_SETTINGS_GAP = 6;
static constexpr PackedArgb32 AI_SETTINGS_BUTTON_FIELD_ARGB = 0x50000000; /* behind a name that opens a page */
static constexpr uint32_t AI_SETTINGS_STATUS_UNITS = 192;
static constexpr UiAnchorFractionQ31 AI_SETTINGS_ANCHOR_FULL = 0x80000000;

/* The kinds of rows: a group title, a switch (an/aus), one of a list, a row that opens another view (Open: the
   computer opponents; Mod: an installed mod, its cell switches it on and off; Group (v18k): a group of a mod, its
   cell switches the whole group), a line of text (Info). */
enum class AiSettingKind : uint8_t { Title, Switch, Choice, Open, Mod, Group, Info };

struct AiSettingRow {
  AiSettingKind kind;
  int mod;              /* -1: the keys of ki.ini itself; else the mod (ModCatalog::MODS index) the key belongs to */
  const char *key;      /* ini key ("aktiv" for the mod switch, "gruppe_<id>" for a group; Title/Open/Info: none) */
  const char *label;    /* Latin-1 */
  const char *choices;  /* Choice: the values in order, separated by '|' */
  int group;            /* a group's row or its switch: the group (index in the mod's groups); -1 otherwise */
};

/* v18h (the user's wish of 30.11.2026): the page "Jdnr". The overview lists the main mod, the computer opponents
   (ki.ini) and every installed mod (its file mods\<id>.ini is there); a click on a row opens its own view, a click on
   a mod's cell switches the mod on or off. v18k: a mod's view shows its groups; a click on a group's name opens the
   group's view with the single switches, a click on its cell switches the whole group. */
static constexpr int AI_SETTINGS_VIEW_OVERVIEW = -2;
/* Jan's wish of 30.12.2026: the mod "grafik" with every switch of all its groups on one page, opened by the options
   page's own button "Grafik"; "Zurueck" returns to the options page */
static constexpr int AI_SETTINGS_VIEW_GRAFIK = -3;
static constexpr int AI_SETTINGS_VIEW_GROUP_BASE = 1000; /* + mod * 32 + group */

static bool AiSettings_IsGroupView(int view) { return view >= AI_SETTINGS_VIEW_GROUP_BASE; }
static int AiSettings_GroupViewMod(int view) { return (view - AI_SETTINGS_VIEW_GROUP_BASE) / 32; }
static int AiSettings_GroupViewGroup(int view) { return (view - AI_SETTINGS_VIEW_GROUP_BASE) % 32; }

/* The computer opponents' own keys (ki.ini); their groups follow in the same view. */
static const AiSettingRow s_AiSettingKiRows[] = {
    {AiSettingKind::Choice,-1,"stufe","Stufe der KI (Schwierigkeitsgrad)","0|1|2|3|4|5|6|7|8|9|10",-1},
    {AiSettingKind::Choice,-1,"schonfrist_minuten","Schonfrist in Minuten (-1 = nach Stufe)","-1|0|5|10|15|20|30|45|60|90|120",-1},
    {AiSettingKind::Switch,-1,"reparaturen","Reparaturen der Original-KI",nullptr,-1},
    {AiSettingKind::Switch,-1,"zuschauen","Zuschauen: der Computer spielt auch deine Partei",nullptr,-1},
    {AiSettingKind::Switch,-1,"zuschauen_alles","Beim Zuschauen alles aufgedeckt",nullptr,-1},
    {AiSettingKind::Switch,-1,"zusammenschluss","Computerparteien schlie\xdf""en sich zusammen",nullptr,-1},
    {AiSettingKind::Switch,-1,"forschung_teilen","Verb\xfc""ndete bekommen alle Forschung",nullptr,-1},
};

static int s_AiSettingsView = AI_SETTINGS_VIEW_OVERVIEW;
static std::vector<AiSettingRow> s_AiSettingRows;
static std::vector<std::string> s_AiSettingsValues;
static std::string s_AiSettingsGroupTitle;
static std::string s_AiSettingsGroupsTitle;
static int AiSettings_RowCount() { return (int)s_AiSettingRows.size(); }

/* "gruppe_<id>" of every group, kept for the rows' key pointers */
static const char *AiSettings_GroupKey(int mod,int group)
{
  static std::vector<std::string> s_Keys;
  if (s_Keys.empty()) {
    s_Keys.resize((size_t)ModCatalog::MOD_COUNT * 32);
    for (int each = 0; each < ModCatalog::MOD_COUNT; each++) {
      for (int row = 0; row < ModCatalog::MODS[each].groupCount && row < 32; row++) {
        s_Keys[(size_t)each * 32 + row] = ModCatalog::GroupKey(ModCatalog::MODS[each].groups[row]);
      }
    }
  }
  return s_Keys[(size_t)mod * 32 + group].c_str();
}

static void AiSettings_PushSetting(int mod,const ModCatalog::ModSetting &row)
{
  s_AiSettingRows.push_back({row.kind == ModCatalog::ModKind::Choice ? AiSettingKind::Choice : AiSettingKind::Switch,mod,
                             row.key,row.label,row.choices,-1});
}

/* Why a mod's groups do nothing although they may say "an": the main mod or the mod itself is off; empty while the
   mod acts. */
static const char *AiSettings_RestText(int mod)
{
  if (AiMods_IsActive(mod)) return "";
  if (mod != ModCatalog::MOD_JDNR && !AiMods_MainActive()) return " (ruht: Hauptmod ist aus)";
  return " (ruht: Mod ist aus)";
}

/* The rows of the current view. */
static void AiSettings_BuildRows()
{
  s_AiSettingRows.clear();
  if (AiSettings_IsGroupView(s_AiSettingsView)) {
    const int mod = AiSettings_GroupViewMod(s_AiSettingsView);
    const int group = AiSettings_GroupViewGroup(s_AiSettingsView);
    const ModCatalog::ModGroup &row = ModCatalog::MODS[mod].groups[group];
    s_AiSettingsGroupTitle = std::string(ModCatalog::MODS[mod].title) + " - " + row.label + AiSettings_RestText(mod);
    s_AiSettingRows.push_back({AiSettingKind::Title,mod,nullptr,s_AiSettingsGroupTitle.c_str(),nullptr,-1});
    s_AiSettingRows.push_back({AiSettingKind::Switch,mod,AiSettings_GroupKey(mod,group),"Gruppe aktiv",nullptr,group});
    for (int setting = 0; setting < row.settingCount; setting++) AiSettings_PushSetting(mod,row.settings[setting]);
    return;
  }
  if (s_AiSettingsView == AI_SETTINGS_VIEW_GRAFIK) {
    const int mod = ModCatalog::MOD_GRAFIK;
    const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
    s_AiSettingsGroupTitle = std::string(entry.title) + AiSettings_RestText(mod);
    s_AiSettingRows.push_back({AiSettingKind::Title,mod,nullptr,s_AiSettingsGroupTitle.c_str(),nullptr,-1});
    s_AiSettingRows.push_back({AiSettingKind::Switch,mod,"aktiv","Alle Grafikverbesserungen",nullptr,-1});
    for (int group = 0; group < entry.groupCount; group++) {
      char value[24] = {};
      if (AiMods_Value(mod,AiSettings_GroupKey(mod,group),value,sizeof value) && !strcmp(value,"weg")) continue;
      const ModCatalog::ModGroup &row = entry.groups[group];
      s_AiSettingRows.push_back({AiSettingKind::Title,mod,nullptr,row.label,nullptr,-1});
      s_AiSettingRows.push_back({AiSettingKind::Switch,mod,AiSettings_GroupKey(mod,group),"Gruppe aktiv",nullptr,group});
      for (int setting = 0; setting < row.settingCount; setting++) AiSettings_PushSetting(mod,row.settings[setting]);
    }
    return;
  }
  if (s_AiSettingsView >= 0 && s_AiSettingsView < ModCatalog::MOD_COUNT) {
    const int mod = s_AiSettingsView;
    const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
    s_AiSettingRows.push_back({AiSettingKind::Title,mod,nullptr,entry.title,nullptr,-1});
    if (entry.hasSwitch) s_AiSettingRows.push_back({AiSettingKind::Switch,mod,"aktiv","Mod aktiv",nullptr,-1});
    if (mod == ModCatalog::MOD_KI) {
      for (const AiSettingRow &row : s_AiSettingKiRows) s_AiSettingRows.push_back(row);
    }
    for (int setting = 0; setting < entry.settingCount; setting++) AiSettings_PushSetting(mod,entry.settings[setting]);
    if (entry.groupCount > 0) {
      s_AiSettingsGroupsTitle = std::string("Gruppen") + AiSettings_RestText(mod);
      s_AiSettingRows.push_back({AiSettingKind::Title,mod,nullptr,s_AiSettingsGroupsTitle.c_str(),nullptr,-1});
      for (int group = 0; group < entry.groupCount; group++) {
        /* v18m: "gruppe_<id> = weg" in the file hides the group (off and not offered; the Jdnr Demo
           leaves out the enemy side this way) */
        char value[24] = {};
        if (AiMods_Value(mod,AiSettings_GroupKey(mod,group),value,sizeof value) && !strcmp(value,"weg")) continue;
        s_AiSettingRows.push_back({AiSettingKind::Group,mod,AiSettings_GroupKey(mod,group),entry.groups[group].label,
                                   nullptr,group});
      }
    }
    return;
  }
  /* v18i: the main mod first; without it (or with it off) the others rest */
  const bool main = AiMods_MainActive();
  s_AiSettingRows.push_back({AiSettingKind::Title,-1,nullptr,"Hauptmod",nullptr,-1});
  s_AiSettingRows.push_back({AiSettingKind::Mod,ModCatalog::MOD_JDNR,"aktiv",ModCatalog::MODS[ModCatalog::MOD_JDNR].title,
                             nullptr,-1});
  if (!main) {
    s_AiSettingRows.push_back({AiSettingKind::Info,-1,nullptr,"Hauptmod aus: alles l\xe4""uft wie Open Thandor 1.0.8.",nullptr,-1});
  }
  s_AiSettingRows.push_back({AiSettingKind::Title,-1,nullptr,"Computergegner",nullptr,-1});
  if (AiImproved_KiInstalled()) {
    s_AiSettingRows.push_back({AiSettingKind::Open,-1,"stufe","Computergegner ...",nullptr,-1});
  }
  else {
    s_AiSettingRows.push_back({AiSettingKind::Info,-1,nullptr,"Nicht installiert: Original-KI.",nullptr,-1});
  }
  s_AiSettingRows.push_back({AiSettingKind::Title,-1,nullptr,"Mods (Ordner mods)",nullptr,-1});
  int installed = 0;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    if (mod != ModCatalog::MOD_JDNR && mod != ModCatalog::MOD_KI && AiMods_Installed(mod)) {
      s_AiSettingRows.push_back({AiSettingKind::Mod,mod,"aktiv",ModCatalog::MODS[mod].title,nullptr,-1});
      installed++;
    }
  }
  if (installed == 0) {
    s_AiSettingRows.push_back({AiSettingKind::Info,-1,nullptr,"Keine weitere Mod im Ordner mods.",nullptr,-1});
  }
}


struct AiSettingsPanelNodes {
  UiPanelControl root;
  UiScrollableControl scroller;
  UiNodeBase list;
  UiFramedTextButtonControl defaultsButton;
  UiFramedTextButtonControl backButton;
};

extern UiNodeVtable g_AiSettingsPanelVtable;
extern UiNodeVtable g_AiSettingsPanelListVtable;

static AiSettingsPanelNodes s_AiSettingsPanel;
static bool s_AiSettingsPanelAttached = false;
static UiNodeBase *s_AiSettingsPanelHostPage = nullptr;
static int32_t s_AiSettingsRowHeight = 22;
static uint16_t s_AiSettingsStatus[AI_SETTINGS_STATUS_UNITS];
static bool s_AiSettingsStatusIsHint = true;
static UiActionHandlerPage s_AiSettingsActionPage = {};

/* ---- texts ---- */

/* Latin-1 to UTF-16 (with terminator), cut to capacity. */
static void AiSettings_Utf16(const char *text,uint16_t *out,uint32_t capacity,uint32_t *length)
{
  for (; text != nullptr && *text != 0 && *length + 1 < capacity; text++) {
    out[(*length)++] = (uint16_t)(unsigned char)*text;
  }
  out[*length] = 0;
}

static bool AiSettings_IsOn(const char *value)
{
  return !strcmp(value,"an") || !strcmp(value,"on") || !strcmp(value,"1") || !strcmp(value,"ja");
}

static const char *AiSettings_LevelName(const char *value)
{
  static const char *const kNames[AI_IMPROVED_LEVEL_MAXIMUM + 1] = {
      "Draugr","Warg","Troll","Berserker","Einherjer","Walk\xfcre","J\xf6tunn","Fenrir","J\xf6rmungandr","Surtur","Ragnar\xf6k"};
  if (value == nullptr || value[0] < '0' || value[0] > '9') {
    return nullptr;
  }
  char *end = nullptr;
  const long lvl = strtol(value, &end, 10);
  if (end == value || *end != '\0' || lvl < 0 || lvl > AI_IMPROVED_LEVEL_MAXIMUM) {
    return nullptr;
  }
  return kNames[lvl];
}

/* How a value is shown: "an" / "aus", "nach Stufe" for the grace period -1, "Stufe n - Name" on the opponents'
   row, "n - Name" on the difficulty row, the value otherwise. */
static std::string AiSettings_ValueText(int row)
{
  const AiSettingRow &setting = s_AiSettingRows[row];
  const char *value = s_AiSettingsValues[row].c_str();
  if (setting.kind == AiSettingKind::Switch || setting.kind == AiSettingKind::Mod || setting.kind == AiSettingKind::Group) {
    return AiSettings_IsOn(value) ? "an" : "aus";
  }
  if (setting.kind == AiSettingKind::Open) {
    const char *name = AiSettings_LevelName(value);
    if (name != nullptr) {
      return std::string("Stufe ") + value + " - " + name;
    }
    return std::string("Stufe ") + value;
  }
  if (setting.key != nullptr && !strcmp(setting.key,"stufe")) {
    const char *name = AiSettings_LevelName(value);
    if (name != nullptr) {
      return std::string(value) + " - " + name;
    }
  }
  if (setting.key != nullptr && !strcmp(setting.key,"schonfrist_minuten") && !strcmp(value,"-1")) {
    return "nach Stufe";
  }
  return value;
}

static void AiSettings_ShowHint()
{
  s_AiSettingsStatusIsHint = true;
  s_AiSettingsStatus[0] = 0;
}

static void AiSettings_ShowStatusText(const char *text)
{
  uint32_t length = 0;
  AiSettings_Utf16(text,s_AiSettingsStatus,AI_SETTINGS_STATUS_UNITS,&length);
  s_AiSettingsStatusIsHint = false;
}

/* ---- values ---- */

static void AiSettings_ReadValues()
{
  s_AiSettingsValues.assign(s_AiSettingRows.size(),std::string());
  for (int row = 0; row < AiSettings_RowCount(); row++) {
    const AiSettingRow &setting = s_AiSettingRows[row];
    if (setting.key == nullptr) continue;
    char value[24] = {};
    const bool found = setting.mod >= 0 ? AiMods_Value(setting.mod,setting.key,value,sizeof value)
                                        : AiImproved_IniValue(setting.key,value,sizeof value);
    if (!found) {
      /* a key an older ki.ini does not have yet shows its default */
      if (!AiImproved_IniDefaultValue(setting.key,value,sizeof value)) {
        snprintf(value,sizeof value,"%s",setting.kind == AiSettingKind::Switch ? "an" : "0");
      }
    }
    s_AiSettingsValues[row] = value;
  }
}

static bool AiSettings_Write(const AiSettingRow &setting,const char *value)
{
  return setting.mod >= 0 ? AiMods_SetValue(setting.mod,setting.key,value) : AiImproved_IniSetValue(setting.key,value);
}

/* The next (step +1) or previous (step -1) value of a row. */
static void AiSettings_StepValue(int row,int step,char *out,size_t size)
{
  const AiSettingRow &setting = s_AiSettingRows[row];
  if (setting.kind == AiSettingKind::Switch || setting.kind == AiSettingKind::Mod || setting.kind == AiSettingKind::Group) {
    snprintf(out,size,"%s",AiSettings_ValueText(row) == "an" ? "aus" : "an");
    return;
  }
  /* the choices; a value that is not one of them goes to the first */
  char choices[128];
  const char *items[24];
  int count = 0;
  snprintf(choices,sizeof choices,"%s",setting.choices);
  for (char *cursor = choices; *cursor != 0 && count < 24;) {
    items[count++] = cursor;
    char *bar = strchr(cursor,'|');
    if (bar == nullptr) break;
    *bar = 0;
    cursor = bar + 1;
  }
  int current = -1;
  for (int index = 0; index < count; index++) {
    if (s_AiSettingsValues[row] == items[index]) current = index;
  }
  const int next = current < 0 ? 0 : (current + step + count) % count;
  snprintf(out,size,"%s",items[next]);
}

static void AiSettings_Change(int row,int step)
{
  char value[24];
  AiSettings_StepValue(row,step,value,sizeof value);
  const AiSettingRow setting = s_AiSettingRows[row]; /* a copy: the rows are built again below */
  bool written = AiSettings_Write(setting,value);
  /* a group switched on acts only while its mod is on: the mod goes on with it (a player had the group "Gegenseite"
     on and the mod off, and played Ares as ever) */
  bool modSwitchedOn = false;
  if (written && setting.mod >= 0 && setting.group >= 0 && AiSettings_IsOn(value) &&
      ModCatalog::MODS[setting.mod].hasSwitch) {
    char active[24] = {};
    const bool found = AiMods_Value(setting.mod,"aktiv",active,sizeof active);
    if (found ? !AiSettings_IsOn(active) : !ModCatalog::MODS[setting.mod].defaultActive) {
      modSwitchedOn = AiMods_SetValue(setting.mod,"aktiv","an");
      written = modSwitchedOn;
    }
  }
  const std::string label = setting.kind == AiSettingKind::Mod ? std::string("Mod ") + setting.label
                            : (setting.mod >= 0 && !strcmp(setting.key,"aktiv"))
                                ? std::string("Mod ") + ModCatalog::MODS[setting.mod].title
                            : setting.group >= 0
                                ? std::string("Gruppe ") + ModCatalog::MODS[setting.mod].groups[setting.group].label
                                : std::string(setting.label);
  const char *modNote = "";
  if (modSwitchedOn) {
    modNote = ", Mod jetzt auch an";
  }
  else if (setting.mod >= 0 && setting.mod != ModCatalog::MOD_JDNR && AiSettings_IsOn(value) && !AiMods_MainActive()) {
    modNote = ", ruht: Hauptmod ist aus";
  }
  AiSettings_BuildRows(); /* the titles say whether the mod acts; the row numbers stay */
  AiSettings_ReadValues();
  char status[200];
  snprintf(status,sizeof status,"%s: %s%s%s",label.c_str(),AiSettings_ValueText(row).c_str(),modNote,
           !written ? (setting.mod >= 0 ? " - Mod-Datei nicht geschrieben!" : " - nicht gespeichert!")
           : OriginalMode_IsOn() ? " (gilt, sobald Original Thandor aus ist)" : " (gilt ab dem n\xe4""chsten Spiel)");
  AiSettings_ShowStatusText(status);
}

static void AiSettingsPanel_ShowView(int view);
static void AiSettingsPanel_FitList();

/* ---- list node ---- */

static void AiSettingsPanel_Invalidate()
{
  if (s_AiSettingsPanelAttached) {
    UiNode_InvalidateRoot(&s_AiSettingsPanel.root.root.base);
  }
}

static int AiSettingsPanel_RowAt(UiPixelCoordinate pointerY)
{
  const UiNodeBase &list = s_AiSettingsPanel.list;
  if (pointerY < list.top || s_AiSettingsRowHeight <= 0) {
    return -1;
  }
  const int row = (pointerY - list.top) / s_AiSettingsRowHeight;
  return row < AiSettings_RowCount() ? row : -1;
}

static void AiSettingsPanelList_Draw
          (UiPixelCoordinate clipBottom,UiPixelCoordinate clipRight,UiPixelCoordinate clipTop,UiPixelCoordinate clipLeft,
           UiNodeBase *node)
{
  const int32_t rowHeight = s_AiSettingsRowHeight;
  uint32_t lineHeight = 0;
  uint16_t text[128];

  clipLeft = std::max(clipLeft,node->left);
  clipTop = std::max(clipTop,node->top);
  clipRight = std::min(clipRight,node->right);
  clipBottom = std::min(clipBottom,node->bottom);
  if (clipLeft >= clipRight || clipTop >= clipBottom || rowHeight <= 0) {
    return;
  }
  const int first = std::max(0,(clipTop - node->top) / rowHeight);
  const int last = std::min(AiSettings_RowCount() - 1,(clipBottom - node->top) / rowHeight);
  if (g_GraphicsFramebufferBeginAccess()) {
    return;
  }
  FontGlyph_GetLogicalSizeActiveFont(0,&lineHeight);
  const int32_t textOffsetY = (rowHeight - static_cast<int32_t>(lineHeight)) / 2;
  const int32_t cellRight = node->right - 2;
  const int32_t cellLeft = cellRight - AI_SETTINGS_CELL_WIDTH;
  const bool locked = OriginalMode_IsOn();
  for (int index = first; index <= last; index++) {
    const AiSettingRow &row = s_AiSettingRows[index];
    const int32_t rowTop = node->top + index * rowHeight;
    uint32_t length = 0;
    AiSettings_Utf16(row.label,text,(uint32_t)std::size(text),&length);
    if (row.kind == AiSettingKind::Title || row.kind == AiSettingKind::Info) {
      RichTextCommandStream_DrawSingleLine(clipBottom,clipRight,clipTop,clipLeft,
                                           row.kind == AiSettingKind::Title ? g_UiTextStyleSelected : g_UiListTextStyle,
                                           text,rowTop + textOffsetY,node->left + AI_SETTINGS_TEXT_INSET - 2);
      continue;
    }
    const UiPackedTextStyle style = locked ? g_UiTextStyleDisabled : g_UiListTextStyle;
    if (row.kind == AiSettingKind::Open || row.kind == AiSettingKind::Mod || row.kind == AiSettingKind::Group) {
      /* Jan's wish of 31.12.2026: a name that opens its own page looks like a button (raised frame, darker field) */
      const UiPixelRect button = {node->left + AI_SETTINGS_TEXT_INSET,rowTop + 1,cellLeft - AI_SETTINGS_CELL_GAP,
                                  rowTop + rowHeight - 1};
      g_GraphicsFramebufferFillRectArgb(clipBottom,clipRight,clipTop,clipLeft,button.bottom - 1,button.right - 1,
                                        button.top + 1,button.left + 1,AI_SETTINGS_BUTTON_FIELD_ARGB,g_FramebufferAccess);
      UiFramedFrame_Draw(button,UI_WINDOW_SUBRESOURCE_BUTTON_FRAME,UiPixelRect{clipLeft,clipTop,clipRight,clipBottom});
    }
    RichTextCommandStream_DrawSingleLine(clipBottom,std::min(clipRight,cellLeft - AI_SETTINGS_CELL_GAP),clipTop,clipLeft,
                                         style,text,rowTop + textOffsetY,node->left + AI_SETTINGS_TEXT_INSET + 8);
    const UiPixelRect cell = {cellLeft,rowTop + 1,cellRight,rowTop + rowHeight - 1};
    UiFramedFrame_Draw(cell,locked ? UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME_DISABLED : UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME,
                       UiPixelRect{clipLeft,clipTop,clipRight,clipBottom});
    length = 0;
    const std::string valueText = AiSettings_ValueText(index);
    AiSettings_Utf16(valueText.c_str(),text,(uint32_t)std::size(text),&length);
    const bool on = (row.kind == AiSettingKind::Switch || row.kind == AiSettingKind::Mod || row.kind == AiSettingKind::Group) &&
                    valueText == "an";
    RichTextCommandStream_DrawSingleLine(std::min(clipBottom,cell.bottom - 2),std::min(clipRight,cell.right - 4),
                                         std::max(clipTop,cell.top + 2),std::max(clipLeft,cell.left + 4),
                                         locked ? g_UiTextStyleDisabled : (on ? g_UiTextStyleSelected : style),text,
                                         rowTop + textOffsetY,cell.left + AI_SETTINGS_TEXT_INSET);
  }
  g_GraphicsFramebufferEndAccess();
}

static void AiSettingsPanelList_NonRightPress
          (UiPointerWheelDelta wheelDelta,UiPixelCoordinate pointerY,UiPixelCoordinate pointerX,UiNodeBase *node)
{
  (void)wheelDelta;
  const int row = AiSettingsPanel_RowAt(pointerY);
  if (row < 0 || s_AiSettingRows[row].kind == AiSettingKind::Title || s_AiSettingRows[row].kind == AiSettingKind::Info) {
    return;
  }
  /* the computer opponents' row opens their view; a mod's row its view, its cell (at the right) switches it */
  const int32_t cellLeft = node->right - 2 - AI_SETTINGS_CELL_WIDTH;
  if (s_AiSettingRows[row].kind == AiSettingKind::Open) {
    AiSettingsPanel_ShowView(ModCatalog::MOD_KI);
    return;
  }
  if (s_AiSettingRows[row].kind == AiSettingKind::Mod && pointerX < cellLeft) {
    AiSettingsPanel_ShowView(s_AiSettingRows[row].mod);
    return;
  }
  if (s_AiSettingRows[row].kind == AiSettingKind::Group && pointerX < cellLeft) {
    AiSettingsPanel_ShowView(AI_SETTINGS_VIEW_GROUP_BASE + s_AiSettingRows[row].mod * 32 + s_AiSettingRows[row].group);
    return;
  }
  AiSettings_Change(row,+1);
  if (s_AiSettingsView == AI_SETTINGS_VIEW_OVERVIEW && s_AiSettingRows[row].mod == ModCatalog::MOD_JDNR) {
    AiSettings_BuildRows();
    AiSettings_ReadValues();
    AiSettingsPanel_FitList();
  }
  AiSettingsPanel_Invalidate();
}

static void AiSettingsPanelList_RightPress
          (UiPointerWheelDelta wheelDelta,UiPixelCoordinate pointerY,UiPixelCoordinate pointerX,UiNodeBase *node)
{
  (void)wheelDelta;
  (void)pointerX;
  (void)node;
  const int row = AiSettingsPanel_RowAt(pointerY);
  if (row < 0 || s_AiSettingRows[row].kind == AiSettingKind::Title || s_AiSettingRows[row].kind == AiSettingKind::Info ||
      s_AiSettingRows[row].kind == AiSettingKind::Open) {
    return;
  }
  AiSettings_Change(row,-1);
  if (s_AiSettingsView == AI_SETTINGS_VIEW_OVERVIEW && s_AiSettingRows[row].mod == ModCatalog::MOD_JDNR) {
    AiSettings_BuildRows();
    AiSettings_ReadValues();
    AiSettingsPanel_FitList();
  }
  AiSettingsPanel_Invalidate();
}

static void AiSettingsPanelList_Layout(UiNodeBase *node)
{
  node->layoutWidth = node->right - node->left;
  node->layoutHeight = node->bottom - node->top;
}

static UiNodeBase *AiSettingsPanelList_HitTest(UiPixelCoordinate pointerY,UiPixelCoordinate pointerX,UiNodeBase *node)
{
  (void)pointerY;
  (void)pointerX;
  return node;
}

static void AiSettingsPanel_Relocate(UiSerializedRelocationDelta relocationDelta,UiNodeBase *node)
{
  (void)relocationDelta;
  (void)node;
}

/* ---- root node ---- */

static void AiSettingsPanel_Draw
          (UiPixelCoordinate clipBottom,UiPixelCoordinate clipRight,UiPixelCoordinate clipTop,UiPixelCoordinate clipLeft,
           UiNodeBase *node)
{
  uint32_t lineHeight = 0;
  uint16_t hint[AI_SETTINGS_STATUS_UNITS];

  UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren(clipBottom,clipRight,clipTop,clipLeft,&s_AiSettingsPanel.root);
  if (g_GraphicsFramebufferBeginAccess()) {
    return;
  }
  FontGlyph_GetLogicalSizeActiveFont(0,&lineHeight);
  const int32_t statusTop = node->bottom - AI_SETTINGS_BUTTON_HEIGHT - AI_SETTINGS_GAP - AI_SETTINGS_STATUS_HEIGHT;
  uint16_t *status = s_AiSettingsStatus;
  if (s_AiSettingsStatusIsHint) {
    uint32_t length = 0;
    AiSettings_Utf16(OriginalMode_IsOn()
                         ? "Original Thandor ist an: die Werte gelten erst, wenn der Schalter aus ist"
                         : s_AiSettingsView == AI_SETTINGS_VIEW_OVERVIEW
                             ? "Klick auf den Namen: Einstellungen, Klick auf an/aus: Mod an oder aus."
                         : (s_AiSettingsView >= 0 && s_AiSettingsView < ModCatalog::MOD_COUNT &&
                            ModCatalog::MODS[s_AiSettingsView].groupCount > 0)
                             ? "Name einer Gruppe: einzeln einstellen, an/aus: ganze Gruppe."
                             : "Klick: n\xe4""chster Wert, Rechtsklick: Wert davor. Gilt ab dem n\xe4""chsten Spiel.",
                     hint,AI_SETTINGS_STATUS_UNITS,&length);
    status = hint;
  }
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom,statusTop + AI_SETTINGS_STATUS_HEIGHT),
                                       std::min(clipRight,node->right),std::max(clipTop,statusTop),
                                       std::max(clipLeft,node->left),g_UiTextStyleNormal,status,
                                       statusTop + (AI_SETTINGS_STATUS_HEIGHT - (int32_t)lineHeight) / 2,node->left + 2);
  g_GraphicsFramebufferEndAccess();
}

/* The list fills the scroll frame's width (less the frame and the vertical bar). */
static void AiSettingsPanel_FitList()
{
  UiScrollableControl *scroller = &s_AiSettingsPanel.scroller;
  const GraphicsTextureLogicalSize frame =
            g_GraphicsTextureSourceGetLogicalSize(UI_WINDOW_SUBRESOURCE_FRAME_A_FIRST,g_UiWindowTextureSource);
  const GraphicsTextureLogicalSize bar =
            g_GraphicsTextureSourceGetLogicalSize(UI_WINDOW_SUBRESOURCE_VERTICAL_ARROW,g_UiWindowTextureSource);
  const int32_t width = std::max<int32_t>(0,(scroller->base.right - scroller->base.left) -
                                             2 * (int32_t)frame.logicalWidthPixels - (int32_t)bar.logicalWidthPixels);
  s_AiSettingsPanel.list.rightOffset = width;
  s_AiSettingsPanel.list.bottomOffset = AiSettings_RowCount() * s_AiSettingsRowHeight;
  scroller->base.vtable->layout(&scroller->base);
}

static void AiSettingsPanel_Layout(UiNodeBase *node)
{
  UiContainer_LayoutChildren(node);
  AiSettingsPanel_FitList();
}

/* ---- buttons ---- */

/* One mod's values back to the defaults (onlyGroup: only that group, -1: the whole mod); returns how many changed. */
static int AiSettings_ModDefaults(int mod,int onlyGroup)
{
  int changed = 0;
  char current[24];
  const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
  auto reset = [&](const char *key,const char *value) {
    if (AiMods_Value(mod,key,current,sizeof current) && strcmp(current,value) != 0) {
      AiMods_SetValue(mod,key,value);
      changed++;
    }
  };
  if (onlyGroup < 0) {
    if (entry.hasSwitch) reset("aktiv",entry.defaultActive ? "an" : "aus");
    for (int setting = 0; setting < entry.settingCount; setting++) {
      reset(entry.settings[setting].key,entry.settings[setting].defaultValue);
    }
  }
  for (int group = 0; group < entry.groupCount; group++) {
    if (onlyGroup >= 0 && group != onlyGroup) continue;
    /* a group the file leaves out ("weg") stays out */
    if (AiMods_Value(mod,AiSettings_GroupKey(mod,group),current,sizeof current) && !strcmp(current,"weg")) continue;
    const ModCatalog::ModGroup &row = entry.groups[group];
    reset(AiSettings_GroupKey(mod,group),row.defaultActive ? "an" : "aus");
    for (int setting = 0; setting < row.settingCount; setting++) reset(row.settings[setting].key,row.settings[setting].defaultValue);
  }
  return changed;
}

/* The computer opponents' own keys back to the defaults. */
static int AiSettings_KiDefaults()
{
  int changed = 0;
  char value[24];
  char current[24];
  for (const AiSettingRow &row : s_AiSettingKiRows) {
    if (row.key != nullptr && AiImproved_IniDefaultValue(row.key,value,sizeof value) &&
        AiImproved_IniValue(row.key,current,sizeof current) && strcmp(value,current) != 0) {
      AiImproved_IniSetValue(row.key,value);
      changed++;
    }
  }
  return changed;
}

static void AiSettingsPanelAction_Defaults(void *source)
{
  (void)source;
  int changed = 0;
  /* the current view's values; in the overview the opponents and every installed mod */
  if (AiSettings_IsGroupView(s_AiSettingsView)) {
    changed += AiSettings_ModDefaults(AiSettings_GroupViewMod(s_AiSettingsView),AiSettings_GroupViewGroup(s_AiSettingsView));
  }
  else if (s_AiSettingsView == AI_SETTINGS_VIEW_OVERVIEW) {
    if (AiImproved_KiInstalled()) changed += AiSettings_KiDefaults();
    for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
      if (AiMods_Installed(mod)) changed += AiSettings_ModDefaults(mod,-1);
    }
  }
  else if (s_AiSettingsView == AI_SETTINGS_VIEW_GRAFIK) {
    changed += AiSettings_ModDefaults(ModCatalog::MOD_GRAFIK,-1);
  }
  else {
    if (s_AiSettingsView == ModCatalog::MOD_KI && AiImproved_KiInstalled()) changed += AiSettings_KiDefaults();
    if (AiMods_Installed(s_AiSettingsView)) changed += AiSettings_ModDefaults(s_AiSettingsView,-1);
  }
  AiSettings_BuildRows(); /* the titles say whether the mod acts */
  AiSettings_ReadValues();
  char status[120];
  snprintf(status,sizeof status,"Standardwerte gesetzt (%d ge\xe4""ndert)",changed);
  AiSettings_ShowStatusText(status);
  AiSettingsPanel_Invalidate();
}

static void AiSettingsPanel_Detach();

static void AiSettingsPanelAction_Back(void *source)
{
  (void)source;
  /* one level up: group -> its mod -> overview */
  if (AiSettings_IsGroupView(s_AiSettingsView)) {
    AiSettingsPanel_ShowView(AiSettings_GroupViewMod(s_AiSettingsView));
    return;
  }
  if (s_AiSettingsView != AI_SETTINGS_VIEW_OVERVIEW && s_AiSettingsView != AI_SETTINGS_VIEW_GRAFIK) {
    AiSettingsPanel_ShowView(AI_SETTINGS_VIEW_OVERVIEW);
    return;
  }
  UiNodeBase *host = s_AiSettingsPanelHostPage;
  AiSettingsPanel_Detach();
  /* back to the options page, as the other option pages' back buttons (action 0x2010 with the page as context) */
  UiActionQueue_Enqueue(0x2010,host);
}

/* ---- attach / detach ---- */

static void AiSettingsPanel_InitNode(UiNodeBase *node,UiNodeVtable *vtable,UiNodeBase *parent,UiNodeBase *nextSibling,
                                     UiNodeBase *firstChild,UiAnchorFractionQ31 leftAnchor,int32_t leftOffset,
                                     UiAnchorFractionQ31 topAnchor,int32_t topOffset,UiAnchorFractionQ31 rightAnchor,
                                     int32_t rightOffset,UiAnchorFractionQ31 bottomAnchor,int32_t bottomOffset,
                                     UiNodeFlags flags)
{
  std::memset(static_cast<void *>(node),0,sizeof(*node));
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

static void AiSettingsPanel_InitButton(UiFramedTextButtonControl *button,UiNodeBase *nextSibling,
                                       UiAnchorFractionQ31 horizontalAnchor,int32_t left,int32_t right,
                                       UiActionId actionId,UiSelectableStateFlags stateFlags,TextResourceId textId)
{
  std::memset(static_cast<void *>(button),0,sizeof(*button));
  AiSettingsPanel_InitNode(&button->selectable.base,&g_UiFramedTextButtonControlVtable,&s_AiSettingsPanel.root.root.base,
                           nextSibling,UI_NODE_NONE,horizontalAnchor,left,AI_SETTINGS_ANCHOR_FULL,-AI_SETTINGS_BUTTON_HEIGHT,
                           horizontalAnchor,right,AI_SETTINGS_ANCHOR_FULL,0,UI_NODE_FALLBACK_FOCUS_TARGET);
  button->selectable.stateFlags = stateFlags;
  button->selectable.actionId = actionId;
  button->textResourceId = textId;
  button->activationSound = g_UiButtonSoundVoiceSets7[3];
}

static bool AiSettingsPanel_Contains(UiNodeBase *node)
{
  for (; node != nullptr && node != UI_NODE_NONE; node = node->parent) {
    if (node == &s_AiSettingsPanel.root.root.base) {
      return true;
    }
  }
  return false;
}

static void AiSettingsPanel_Detach()
{
  UiNodeBase *root = &s_AiSettingsPanel.root.root.base;
  if (!s_AiSettingsPanelAttached) {
    return;
  }
  const bool hadFocus = AiSettingsPanel_Contains(g_UiKeyboardFocusNode);
  if (AiSettingsPanel_Contains(g_UiPointerCaptureTarget)) {
    g_UiPointerCaptureTarget = UI_NODE_NONE;
    g_UiPointerCaptureButton = UI_POINTER_CAPTURE_NONE;
  }
  if (AiSettingsPanel_Contains(g_UiTooltipState.targetNode)) {
    g_UiTooltipState.targetNode = nullptr;
  }
  if (g_UiImageControlHoverTarget != nullptr && AiSettingsPanel_Contains(&g_UiImageControlHoverTarget->selectable.base)) {
    g_UiImageControlHoverTarget = nullptr;
  }
  UiNodeBase *parent = root->parent;
  if (parent->firstChild == root) {
    parent->firstChild = root->nextSibling;
  }
  else {
    for (UiNodeBase *node = parent->firstChild; node != UI_NODE_NONE; node = node->nextSibling) {
      if (node->nextSibling == root) {
        node->nextSibling = root->nextSibling;
        break;
      }
    }
  }
  root->nextSibling = UI_NODE_NONE;
  root->parent = UI_NODE_NONE;
  s_AiSettingsPanelAttached = false;
  if (hadFocus) {
    UiKeyboardFocus_Set(UI_NODE_NONE);
    UiKeyboardFocus_SelectInitial(parent);
  }
  UiNode_InvalidateRoot(parent);
}

static void AiSettingsPanel_RegisterActions();

static void AiSettingsPanel_Attach(UiNodeBase *parent)
{
  AiSettingsPanelNodes &nodes = s_AiSettingsPanel;
  UiNodeBase *root = &nodes.root.root.base;
  const UiAnchorFractionQ31 half = 0x40000000;
  const UiPixelRect rect = AI_SETTINGS_PANEL_RECT;
  uint32_t lineHeight = 0;

  AiSettingsPanel_Detach();
  s_AiSettingsPanelHostPage = parent;
  AiSettings_ShowHint();
  s_AiSettingsView = AI_SETTINGS_VIEW_OVERVIEW;
  AiSettings_BuildRows();
  AiSettings_ReadValues();
  FontGlyph_GetLogicalSizeActiveFont(0,&lineHeight);
  s_AiSettingsRowHeight = static_cast<int32_t>(lineHeight) + AI_SETTINGS_ROW_EXTRA;

  std::memset(static_cast<void *>(&nodes.root),0,sizeof(nodes.root));
  AiSettingsPanel_InitNode(root,&g_AiSettingsPanelVtable,parent,UI_NODE_NONE,&nodes.scroller.base,half,rect.left,half,
                           rect.top,half,rect.right,half,rect.bottom,FromBits<UiNodeFlags>(0));
  std::memset(static_cast<void *>(&nodes.scroller),0,sizeof(nodes.scroller));
  AiSettingsPanel_InitNode(&nodes.scroller.base,&g_UiScrollableControlVtable,root,&nodes.defaultsButton.selectable.base,
                           &nodes.list,0,0,0,0,AI_SETTINGS_ANCHOR_FULL,0,AI_SETTINGS_ANCHOR_FULL,
                           -AI_SETTINGS_BUTTON_HEIGHT - AI_SETTINGS_GAP - AI_SETTINGS_STATUS_HEIGHT - AI_SETTINGS_GAP,
                           FromBits<UiNodeFlags>(0));
  nodes.scroller.scrollStateFlags = UI_SCROLL_FRAME_STYLE_A | FromBits<UiScrollableStateFlags>(0x80);
  nodes.scroller.autoScrollStepX = 15;
  nodes.scroller.autoScrollStepY = 15;
  AiSettingsPanel_InitNode(&nodes.list,&g_AiSettingsPanelListVtable,&nodes.scroller.base,UI_NODE_NONE,UI_NODE_NONE,0,0,0,0,
                           0,0,0,0,UI_NODE_FALLBACK_FOCUS_TARGET);
  AiSettingsPanel_InitButton(&nodes.defaultsButton,&nodes.backButton.selectable.base,0,0,AI_SETTINGS_BUTTON_WIDTH,
                             AI_SETTINGS_PANEL_ACTION_DEFAULTS,UI_BUTTON_PLAY_ACTIVATION_SOUND,
                             TEXT_ID_KEYS_PANEL_BUTTON_DEFAULTS);
  AiSettingsPanel_InitButton(&nodes.backButton,UI_NODE_NONE,AI_SETTINGS_ANCHOR_FULL,-AI_SETTINGS_BUTTON_WIDTH,0,
                             AI_SETTINGS_PANEL_ACTION_BACK,
                             UI_BUTTON_PLAY_ACTIVATION_SOUND | UI_SELECTABLE_ACTIVATE_ON_ENTER | UI_SELECTABLE_ACTIVATE_ON_ESCAPE,
                             TEXT_ID_KEYS_PANEL_BUTTON_BACK);
  AiSettingsPanel_RegisterActions();

  if (parent->firstChild == UI_NODE_NONE) {
    parent->firstChild = root;
  }
  else {
    UiNodeBase *last = parent->firstChild;
    while (last->nextSibling != UI_NODE_NONE) {
      last = last->nextSibling;
    }
    last->nextSibling = root;
  }
  s_AiSettingsPanelAttached = true;
  const int32_t parentWidth = parent->right - parent->left;
  const int32_t parentHeight = parent->bottom - parent->top;
  root->left = parent->left + parentWidth / 2 + rect.left;
  root->top = parent->top + parentHeight / 2 + rect.top;
  root->right = parent->left + parentWidth / 2 + rect.right;
  root->bottom = parent->top + parentHeight / 2 + rect.bottom;
  nodes.scroller.scrollOffsetX = 0;
  nodes.scroller.scrollOffsetY = 0;
  root->vtable->layout(root);
  UiKeyboardFocus_Set(&nodes.list);
  Thandor_Log("Jdnr: Seite offen, %d Zeilen",AiSettings_RowCount());
  UiNode_InvalidateRoot(root);
}

/* Another view of the page (overview, the computer opponents, a mod): new rows, scrolled to the top. */
static void AiSettingsPanel_ShowView(int view)
{
  s_AiSettingsView = view;
  AiSettings_BuildRows();
  AiSettings_ReadValues();
  AiSettings_ShowHint();
  if (s_AiSettingsPanelAttached) {
    s_AiSettingsPanel.scroller.scrollOffsetX = 0;
    s_AiSettingsPanel.scroller.scrollOffsetY = 0;
    UiNodeBase *root = &s_AiSettingsPanel.root.root.base;
    root->vtable->layout(root);
    UiKeyboardFocus_Set(&s_AiSettingsPanel.list);
  }
  AiSettingsPanel_Invalidate();
}

static UiNodeBase *AiSettingsPanel_FrontendRoot(UiNodeBase *node)
{
  while (node->parent != UI_NODE_NONE) {
    node = node->parent;
  }
  return node;
}

void FrontendAiSettingsAction_OpenPage(UiNodeBase *sourceNode)
{
  UiNodeBase *frontendRoot = AiSettingsPanel_FrontendRoot(sourceNode);
  FrontendUiImage *ui = FrontendUi_Image(frontendRoot);
  FrontendModelPointerContextFlags *menuRoomContextFlags;

  /* the host: the key binding page (settingsSubPageStack page 1) with this page's title */
  if (KeyBindingsPanel_IsAttached()) {
    KeyBindingsPanel_Detach();
  }
  UiPageStack_SetActiveIndex(FRONTEND_PAGE_DISPLAY_SETTINGS,UiLayoutContainerControl_AsPageStack(&ui->frontendPageStack));
  UiPageStack_SetActiveIndex(FRONTEND_DISPLAY_SUBPAGE_MORE,UiLayoutContainerControl_AsPageStack(&ui->displayPageStack));
  UiPageStack_SetActiveIndex(FRONTEND_SETTINGS_SUBPAGE_KEY_BINDINGS,
                             UiLayoutContainerControl_AsPageStack(&ui->settingsSubPageStack));
  ui->keyBindingsTitle.text = THANDOR_PTR32_BITS(TEXT_ID_AI_SETTINGS_TITLE);
  if ((int)g_FramebufferWidth < FRONTEND_COMPACT_LAYOUT_MAX_WIDTH + 1) {
    menuRoomContextFlags = &ui->menuRoomModelView.contextFlags;
    *menuRoomContextFlags = *menuRoomContextFlags | FRONTEND_MENU_ROOM_RENDER_SUPPRESSED;
  }
  AiSettingsPanel_Attach(&ui->keyBindingsPage.base);
  UiNode_InvalidateRoot(&ui->keyBindingsPage.base);
}

/* ---- v18h: the button "Mods" of the options page ----
   Below "Tastatur" (the template's column moved up 32 pixels for it); added at run time to the options page's
   children, as the original template has no node for it. Opens this page as the page "Erweitert"'s button does. */

static UiFramedTextButtonControl s_ModsButton;
static UiFramedTextButtonControl s_GrafikButton; /* the mod "grafik", above "Anzeige" */

static void AiSettingsPanelAction_OpenMods(void *source)
{
  FrontendAiSettingsAction_OpenPage(static_cast<UiNodeBase *>(source));
}

static void AiSettingsPanelAction_OpenGrafik(void *source)
{
  FrontendAiSettingsAction_OpenPage(static_cast<UiNodeBase *>(source));
  AiSettingsPanel_ShowView(AI_SETTINGS_VIEW_GRAFIK);
}

static void AiSettingsPanel_RegisterActions()
{
  s_AiSettingsActionPage.handlers[AI_SETTINGS_PANEL_ACTION_DEFAULTS & 0xFF] = &AiSettingsPanelAction_Defaults;
  s_AiSettingsActionPage.handlers[AI_SETTINGS_PANEL_ACTION_BACK & 0xFF] = &AiSettingsPanelAction_Back;
  s_AiSettingsActionPage.handlers[AI_SETTINGS_PANEL_ACTION_OPEN_MODS & 0xFF] = &AiSettingsPanelAction_OpenMods;
  s_AiSettingsActionPage.handlers[AI_SETTINGS_PANEL_ACTION_OPEN_GRAFIK & 0xFF] = &AiSettingsPanelAction_OpenGrafik;
  UiActionHandlers_SetPage(AI_SETTINGS_PANEL_ACTION_PAGE,&s_AiSettingsActionPage);
}

/* Puts one run-time button into the options page's left column (top: its upper edge from the page's middle), or takes
   it out while it is not wanted. */
static void AiSettingsPanel_EnsureOptionsButton(UiNodeBase *optionsPage,UiFramedTextButtonControl *styleSource,
                                                UiFramedTextButtonControl *control,bool wanted,int32_t top,
                                                UiActionId actionId,TextResourceId textId)
{
  UiNodeBase *button = &control->selectable.base;
  /* in the page's children? (a rebuilt frontend image starts again from the template, without it) */
  bool present = false;
  for (UiNodeBase *child = optionsPage->firstChild; child != UI_NODE_NONE && child != nullptr; child = child->nextSibling) {
    if (child == button) present = true;
  }
  /* an unwanted button leaves the page (a suppressed button was still drawn greyed - Testlauf 30.11.) */
  if (!wanted) {
    if (present) {
      if (g_UiKeyboardFocusNode == button) UiKeyboardFocus_Set(UI_NODE_NONE);
      if (optionsPage->firstChild == button) {
        optionsPage->firstChild = button->nextSibling;
      }
      else {
        for (UiNodeBase *node = optionsPage->firstChild; node != UI_NODE_NONE && node != nullptr; node = node->nextSibling) {
          if (node->nextSibling == button) {
            node->nextSibling = button->nextSibling;
            break;
          }
        }
      }
      button->nextSibling = UI_NODE_NONE;
      button->parent = UI_NODE_NONE;
      UiNode_InvalidateRoot(optionsPage);
    }
    return;
  }
  if (!present) {
    std::memset(static_cast<void *>(control),0,sizeof *control);
    const UiAnchorFractionQ31 half = 0x40000000;
    AiSettingsPanel_InitNode(button,&g_UiFramedTextButtonControlVtable,optionsPage,UI_NODE_NONE,UI_NODE_NONE,half,-256,half,
                             top,half,-144,half,top + AI_SETTINGS_BUTTON_HEIGHT,FromBits<UiNodeFlags>(0x20));
    control->selectable.stateFlags = styleSource->selectable.stateFlags;
    control->selectable.actionId = actionId;
    control->textResourceId = textId;
    control->activationSound = styleSource->activationSound;
    if (optionsPage->firstChild == UI_NODE_NONE) {
      optionsPage->firstChild = button;
    }
    else {
      UiNodeBase *last = optionsPage->firstChild;
      while (last->nextSibling != UI_NODE_NONE) last = last->nextSibling;
      last->nextSibling = button;
    }
  }
  const int32_t width = optionsPage->right - optionsPage->left;
  const int32_t height = optionsPage->bottom - optionsPage->top;
  button->left = optionsPage->left + width / 2 - 256;
  button->top = optionsPage->top + height / 2 + top;
  button->right = optionsPage->left + width / 2 - 144;
  button->bottom = optionsPage->top + height / 2 + top + AI_SETTINGS_BUTTON_HEIGHT;
  button->vtable->layout(button);
  UiNode_InvalidateRoot(optionsPage);
}

void FrontendModsButton_Ensure(UiNodeBase *optionsPage,UiFramedTextButtonControl *styleSource)
{
  AiSettingsPanel_RegisterActions();
  /* v18i: the button "Jdnr" only while the main mod's file is there; v18m: the Jdnr Demo build has no tab "Jdnr"
     (everything is in ki.ini) */
  const bool mods = !AI_IMPROVED_DEMO && AiMods_Installed(ModCatalog::MOD_JDNR);
  AiSettingsPanel_EnsureOptionsButton(optionsPage,styleSource,&s_ModsButton,mods,80,AI_SETTINGS_PANEL_ACTION_OPEN_MODS,
                                      TEXT_ID_AI_SETTINGS_MODS_BUTTON);
  /* "Grafik" above "Anzeige" only while mods\grafik.ini is there too */
  AiSettingsPanel_EnsureOptionsButton(optionsPage,styleSource,&s_GrafikButton,
                                      mods && AiMods_Installed(ModCatalog::MOD_GRAFIK),-112,
                                      AI_SETTINGS_PANEL_ACTION_OPEN_GRAFIK,TEXT_ID_AI_SETTINGS_GRAFIK_BUTTON);
}

void FrontendAiSettingsPage_ReleaseHost(UiNodeBase *frontendRoot)
{
  AiSettingsPanel_Detach();
  FrontendUi_Image(frontendRoot)->keyBindingsTitle.text = THANDOR_PTR32_BITS(TEXT_ID_KEYS_TITLE);
}

/* Class vtables. */

UiNodeVtable g_AiSettingsPanelVtable = {
        .relocate = UI_SLOT(AiSettingsPanel_Relocate),
        .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
        .drawClipped = UI_SLOT(AiSettingsPanel_Draw),
        .layout = UI_SLOT(AiSettingsPanel_Layout),
        .nonRightPress = UI_SLOT(UiNode_DefaultNonRightPress),
        .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
        .rightPress = UI_SLOT(UiNode_ForwardRightPressToParent),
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
        .pointerWheel = UI_SLOT(UiNode_ForwardPointerWheelToParent)};

UiNodeVtable g_AiSettingsPanelListVtable = {
        .relocate = UI_SLOT(AiSettingsPanel_Relocate),
        .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
        .drawClipped = UI_SLOT(AiSettingsPanelList_Draw),
        .layout = UI_SLOT(AiSettingsPanelList_Layout),
        .nonRightPress = UI_SLOT(AiSettingsPanelList_NonRightPress),
        .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
        .rightPress = UI_SLOT(AiSettingsPanelList_RightPress),
        .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
        .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
        .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
        .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
        .hitTest = UI_SLOT(AiSettingsPanelList_HitTest),
        .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
        .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
        .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
        .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
        .tick = UI_SLOT(UiNode_DefaultTick),
        .pointerWheel = UI_SLOT(UiNode_ForwardPointerWheelToParent)};
