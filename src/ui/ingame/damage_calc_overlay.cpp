/*
 * Open Thandor (ThJaNDoR)
 * In-game ESC-menu "Kampfrechner" button and modal damage calculator overlay.
 * Uses 100% original Thandor data from DATEN.PCK / PATCH00.PCK (including dual-weapon loadouts,
 * original buildings/turrets, corrected Ionenstrahler/Ionenwerfer names, and ThJaNDoR level 0..10 armor).
 */

#include <thandor/ui/ingame/damage_calc_overlay.h>
#include <thandor/thandor.h>
#include <thandor/assets/text/resources.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/controls/text_buttons.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static constexpr UiActionHandlerPageIndex INGAME_DMGCALC_ACTION_PAGE = 0x35;
static constexpr UiActionId INGAME_DMGCALC_ACTION_OPEN = (INGAME_DMGCALC_ACTION_PAGE << 8) | 0;
static constexpr UiActionId INGAME_DMGCALC_ACTION_BACK = (INGAME_DMGCALC_ACTION_PAGE << 8) | 1;

static constexpr UiAnchorFractionQ31 DMGCALC_ANCHOR_HALF = 0x40000000;
static constexpr UiAnchorFractionQ31 DMGCALC_ANCHOR_FULL = 0x80000000;

static constexpr int32_t DMGCALC_PANEL_WIDTH = 584;
static constexpr int32_t DMGCALC_PANEL_HEIGHT = 412;
static constexpr int32_t DMGCALC_PANEL_MARGIN = 8;
static constexpr int32_t DMGCALC_PANEL_INSET = 14;
static constexpr int32_t DMGCALC_TITLE_HEIGHT = 24;
static constexpr int32_t DMGCALC_ROW_HEIGHT = 24;
static constexpr int32_t DMGCALC_CELL_WIDTH = 340;
static constexpr int32_t DMGCALC_RESULT_HEIGHT = 82;
static constexpr int32_t DMGCALC_STATUS_HEIGHT = 20;
static constexpr int32_t DMGCALC_BUTTON_HEIGHT = 24;
static constexpr int32_t DMGCALC_BUTTON_WIDTH = 112;
static constexpr int32_t DMGCALC_GAP = 8;

namespace {

enum TargetKind : uint8_t { TK_UNIT = 0, TK_BUILDING = 1, TK_TURRET = 2 };

struct WeaponStageData {
  int hp;
  int rateX100;  /* shots per second * 100 */
  int rangeX10;  /* range * 10 */
  int dmg[8];    /* damage per hit against target classes 0..7 */
};

struct WeaponData {
  int id;
  const char *name; /* Latin-1 */
  const char *cat;
  WeaponStageData stages[3];
};

struct TargetData {
  int id;
  const char *name; /* Latin-1 */
  int cls;          /* 1..7 */
  TargetKind kind;
  int hp[3];
};

struct PresetData {
  const char *name; /* Latin-1 */
  int w1Id;         /* 0 = free */
  int w2Id;         /* -1 = none, -2 = same as w1, >0 = specific weapon id */
};

/* 100% original Thandor weapons from DATEN.PCK (MDL 211 = Ionenstrahler Cat A, MDL 230 = Ionenwerfer Cat B). */
static const WeaponData kWeapons[] = {
    {223, "MG", "A", {
        {500, 154, 180, {100,150,100,80,120,100,100,100}},
        {1000, 154, 234, {100,150,100,80,120,100,100,100}},
        {1000, 154, 234, {150,150,100,80,120,100,100,100}}}},
    {216, "Doppel-MG", "A", {
        {600, 222, 180, {100,150,80,70,120,100,80,100}},
        {1200, 222, 234, {100,150,80,70,120,100,80,100}},
        {1200, 222, 234, {150,225,120,105,180,150,120,150}}}},
    {224, "Laser", "A", {
        {600, 143, 234, {130,90,60,220,128,200,70,64}},
        {1200, 143, 270, {130,90,60,220,128,200,70,64}},
        {1200, 143, 270, {195,135,90,330,192,300,105,96}}}},
    {210, "Dual-Laser", "A", {
        {1000, 182, 234, {130,100,70,230,136,220,80,70}},
        {1300, 182, 270, {130,100,70,230,136,220,80,70}},
        {1600, 182, 270, {195,150,105,345,204,330,120,105}}}},
    {211, "Ionenstrahler", "A", {
        {1000, 56, 262, {500,386,386,242,216,600,386,440}},
        {2000, 56, 330, {500,386,386,242,216,600,386,440}},
        {2000, 56, 330, {750,579,579,363,324,900,579,660}}}},
    {219, "Kanone", "A", {
        {2500, 30, 195, {1000,772,772,500,500,900,772,840}},
        {3500, 30, 234, {1000,772,772,500,500,900,772,840}},
        {3500, 30, 234, {1500,1158,1158,750,750,1350,1158,1260}}}},
    {222, "Flak", "A", {
        {700, 77, 300, {100,120,100,198,400,2000,100,100}},
        {1400, 77, 338, {100,120,100,198,400,2000,100,100}},
        {1400, 77, 338, {150,180,150,297,600,3000,150,150}}}},
    {214, "Raketenwerfer", "A", {
        {1000, 36, 195, {600,516,738,570,332,600,600,398}},
        {1400, 36, 225, {600,516,738,570,332,600,600,398}},
        {1800, 36, 225, {900,774,1107,855,498,900,900,597}}}},
    {232, "Lenk-Raketen", "A", {
        {1000, 33, 195, {700,832,500,900,1100,1400,556,300}},
        {1400, 33, 225, {700,832,500,900,1100,1400,556,300}},
        {1800, 33, 225, {1050,1248,750,1350,1650,2100,834,450}}}},
    {218, "M\xf6""rser", "A", {
        {1000, 33, 155, {800,1500,1600,1296,960,600,600,1454}},
        {2000, 33, 164, {800,1500,1600,1296,960,600,600,1454}},
        {2000, 33, 173, {1200,2250,2400,1944,1440,900,900,2181}}}},
    {217, "Haubitze", "A", {
        {1000, 25, 422, {1100,600,600,640,480,800,800,1584}},
        {2000, 25, 422, {1100,600,600,640,480,800,800,1584}},
        {2000, 25, 422, {1650,900,900,960,720,1200,1200,2376}}}},
    {200, "Maschinenkanone (MK)", "B", {
        {800, 400, 234, {70,120,70,100,134,70,56,60}},
        {1600, 400, 288, {70,120,70,100,134,70,56,60}},
        {1600, 400, 288, {105,180,105,150,201,105,84,90}}}},
    {201, "Zwillingskanone", "B", {
        {3500, 20, 240, {1800,3570,1784,1084,1500,1800,1800,1666}},
        {5000, 20, 288, {1800,3570,1784,1084,1500,1800,1800,1666}},
        {5000, 20, 288, {2700,5355,2676,1626,2250,2700,2700,2499}}}},
    {202, "Flakgesch\xfc""tz", "B", {
        {2500, 200, 300, {100,120,100,198,400,2000,100,100}},
        {4000, 200, 338, {100,120,100,198,400,2000,100,100}},
        {4500, 200, 338, {150,180,150,297,600,3000,150,150}}}},
    {221, "Lasergesch\xfc""tz", "B", {
        {2500, 36, 252, {800,840,468,1600,1200,1400,500,490}},
        {3200, 36, 276, {800,840,468,1600,1200,1400,500,490}},
        {4000, 36, 276, {1200,1260,702,2400,1800,2100,750,735}}}},
    {230, "Ionenwerfer", "B", {
        {2500, 50, 300, {1000,858,714,500,480,850,714,792}},
        {3000, 50, 376, {1000,858,714,500,480,850,714,792}},
        {3600, 50, 376, {1500,1287,1071,750,720,1275,1071,1188}}}},
    {212, "Raketenbatterie", "B", {
        {2400, 36, 285, {900,1032,1234,900,666,650,650,648}},
        {3000, 36, 308, {900,1032,1234,900,666,650,650,648}},
        {3600, 36, 308, {1350,1548,1851,1350,999,975,975,972}}}},
    {231, "ThermoRaketen", "B", {
        {2400, 36, 315, {700,832,500,900,1100,1400,556,300}},
        {3000, 36, 352, {700,832,500,900,1100,1400,556,300}},
        {3600, 36, 352, {1050,1248,750,1350,1650,2100,834,450}}}},
    {228, "Flammenwerfer", "B", {
        {1200, 90, 158, {800,458,276,436,660,600,276,500}},
        {1400, 90, 228, {800,458,276,436,660,600,276,500}},
        {1600, 90, 228, {1200,687,414,654,990,900,414,750}}}},
    {233, "Reparaturmodul", "B", {
        {1000, 200, 112, {-100,-100,-150,-100,-100,-100,-150,-150}},
        {1000, 200, 112, {-150,-150,-225,-150,-150,-150,-225,-225}},
        {1000, 200, 112, {-200,-200,-300,-200,-200,-200,-300,-300}}}},
    {225, "Laserturm", "C", {
        {8000, 61, 360, {850,826,412,1450,942,1000,450,440}},
        {10000, 61, 384, {850,826,412,1450,942,1000,450,440}},
        {12000, 61, 384, {1275,1239,618,2175,1413,1500,675,660}}}},
    {220, "Ionenkanone", "C", {
        {8500, 30, 382, {2000,2358,1768,1206,1056,1750,1768,1992}},
        {11000, 30, 435, {2000,2358,1768,1206,1056,1750,1768,1992}},
        {13000, 30, 435, {3000,3537,2652,1809,1584,2625,2652,2988}}}},
    {213, "Raketenrampe", "C", {
        {8000, 15, 330, {3000,4156,4434,3126,2128,3500,3500,2364}},
        {10000, 15, 382, {3000,4156,4434,3126,2128,3500,3500,2364}},
        {12000, 15, 382, {4500,6234,6651,4689,3192,5250,5250,3546}}}},
    {215, "Artillerie", "C", {
        {9000, 40, 492, {1300,1250,938,1078,800,1000,1250,1510}},
        {12000, 40, 492, {1300,1250,938,1078,800,1000,1250,1510}},
        {14000, 40, 492, {1950,1875,1407,1617,1200,1500,1875,2265}}}},
    {227, "Laserspule", "Geb.", {
        {6000, 9, 400, {12000,12000,12000,12000,12000,12000,12000,6000}},
        {7000, 9, 450, {12000,12000,12000,12000,12000,12000,12000,6000}},
        {8000, 9, 450, {18000,18000,18000,18000,18000,18000,18000,9000}}}},
};

static const TargetData kTargets[] = {
    {100, "Jeep Wiesel (Rad)", 1, TK_UNIT, {1500, 2000, 2600}},
    {101, "PSW Dingo (Rad)", 1, TK_UNIT, {3000, 4100, 5200}},
    {103, "Pionierfahrzeug (Rad)", 1, TK_UNIT, {4000, 5500, 7000}},
    {102, "PW Wolf (Rad)", 1, TK_UNIT, {5000, 6800, 8700}},
    {111, "PNZ-3 Dachs (Panzer)", 2, TK_UNIT, {6000, 8200, 10500}},
    {112, "PNZ-5 Panther (Panzer)", 2, TK_UNIT, {10000, 13500, 17500}},
    {113, "PNZ-9 Goliath (Panzer)", 2, TK_UNIT, {15000, 21000, 26000}},
    {120, "WLK-1 Emu (Walker)", 3, TK_UNIT, {4200, 5800, 7500}},
    {121, "WLK-2 Orang (Walker)", 3, TK_UNIT, {7800, 10500, 14000}},
    {122, "WLK-3 Gorilla (Walker)", 3, TK_UNIT, {11500, 15500, 20000}},
    {130, "GLT-1 Moskito (Gleiter)", 4, TK_UNIT, {2500, 3200, 4200}},
    {132, "GLT-2 Libelle (Gleiter)", 4, TK_UNIT, {3600, 4900, 6200}},
    {131, "GLT-3 Hornisse (Gleiter)", 4, TK_UNIT, {7200, 9800, 12500}},
    {133, "GLT-3 Hummel/schwer (Gleiter)", 4, TK_UNIT, {9600, 13200, 16800}},
    {143, "SP-F Kr\xe4""he (Flugzeug)", 5, TK_UNIT, {1000, 1400, 1750}},
    {142, "B-12 Habicht (Flugzeug)", 5, TK_UNIT, {2000, 2700, 3500}},
    {141, "B-18 Adler (Flugzeug)", 5, TK_UNIT, {4000, 5500, 7000}},
    {150, "Delfin-Klasse (Schiff)", 6, TK_UNIT, {2500, 3400, 4400}},
    {152, "Orkan-Klasse (Schiff)", 6, TK_UNIT, {10000, 13500, 17500}},
    {151, "Taifun-Klasse (Schiff)", 6, TK_UNIT, {15000, 21000, 26000}},
    {153, "Landungsboot (Schiff)", 6, TK_UNIT, {6000, 8200, 10500}},
    {312, "Leichter Gesch\xfc""tzturm", 7, TK_TURRET, {6500, 9000, 11500}},
    {314, "Gesch\xfc""tzturm (mittel)", 7, TK_TURRET, {10500, 14500, 18000}},
    {322, "Schwerer Gesch\xfc""tzturm", 7, TK_TURRET, {16000, 22000, 28000}},
    {315, "Laserspule (Turm-Sockel)", 7, TK_TURRET, {14000, 19000, 24500}},
    {301, "Hauptquartier (Geb\xe4""ude)", 7, TK_BUILDING, {40000, 40000, 40000}},
    {300, "Schwere Fabrik/Flughafen", 7, TK_BUILDING, {20000, 20000, 20000}},
    {318, "Leichte Waffenfabrik", 7, TK_BUILDING, {10000, 10000, 10000}},
    {305, "Kraftwerk (Geb\xe4""ude)", 7, TK_BUILDING, {10000, 10000, 10000}},
    {326, "Forschungslabor", 7, TK_BUILDING, {12000, 12000, 12000}},
    {303, "Xenit-Mine / Tritium-Pumpe", 7, TK_BUILDING, {15000, 15000, 15000}},
    {308, "Xenit-Silo / Tritium-Tank", 7, TK_BUILDING, {3000, 3000, 3000}},
    {323, "AR-R Silo", 7, TK_BUILDING, {7000, 7000, 7000}},
    {320, "Panzersperre", 7, TK_BUILDING, {6500, 6500, 6500}},
    {319, "Mauer", 7, TK_BUILDING, {10000, 10000, 10000}},
    {329, "Hohe Mauer", 7, TK_BUILDING, {15000, 15000, 15000}},
};

static const PresetData kPresets[] = {
    {"Freie Waffenwahl", 0, -1},
    {"WLK-3 Gorilla: 2x Lasergesch\xfc""tz", 221, -2},
    {"WLK-3 Gorilla: 2x Ionenwerfer", 230, -2},
    {"WLK-3 Gorilla: 2x Zwillingskanone", 201, -2},
    {"WLK-3 Gorilla: 2x Raketenbatterie", 212, -2},
    {"WLK-3 Gorilla: 2x MK", 200, -2},
    {"WLK-3 Gorilla: 2x ThermoRaketen", 231, -2},
    {"WLK-2 Orang: Lasergesch. + Laser", 221, 224},
    {"WLK-2 Orang: Ionenwerf. + Strahler", 230, 211},
    {"WLK-2 Orang: Zwil.kanone + Kanone", 201, 219},
    {"WLK-2 Orang: Rak.batt. + Werfer", 212, 214},
    {"WLK-1 Emu: 2x Dual-Laser", 210, -2},
    {"GLT-3 Hornisse: 2x Lasergesch\xfc""tz", 221, -2},
    {"GLT-3 Hornisse: 2x Ionenwerfer", 230, -2},
    {"GLT-3 Hornisse: 2x MK", 200, -2},
    {"GLT-2 Libelle: 2x Dual-Laser", 210, -2},
    {"PNZ-9 Goliath: Ionenkanone", 220, -1},
    {"PNZ-9 Goliath: Laserturm", 225, -1},
    {"PNZ-9 Goliath: Raketenrampe", 213, -1},
    {"PNZ-9 Goliath: Artillerie", 215, -1},
    {"Laserspule (Geb\xe4""ude)", 227, -1},
};

struct AiArmorOption {
  const char *label;
  int unitPct;
  int buildingPct;
  int turretPct;
};

static const AiArmorOption kAiArmors[] = {
    {"Spieler / Stufe 0-5 (1,0x)", 100, 100, 100},
    {"Stufe 6 - J\xf6""tunn (alle 1,3x)", 130, 130, 130},
    {"Stufe 7 - Fenrir (1x / 2x / 2x)", 100, 200, 200},
    {"Stufe 8 - J\xf6""rmungandr (1,5/2,5/3x)", 150, 250, 300},
    {"Stufe 9 - Surtur (2,5/3,5/4x)", 250, 350, 400},
    {"Stufe 10 - Ragnar\xf6""k (5x / 7x / 8x)", 500, 700, 800},
};

static constexpr int kWeaponCount = static_cast<int>(sizeof(kWeapons) / sizeof(kWeapons[0]));
static constexpr int kTargetCount = static_cast<int>(sizeof(kTargets) / sizeof(kTargets[0]));
static constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));
static constexpr int kAiArmorCount = static_cast<int>(sizeof(kAiArmors) / sizeof(kAiArmors[0]));

enum class CalcRow : int {
  Preset = 0,
  Weapon1,
  Stage1,
  Weapon2,
  Stage2,
  Target,
  TargetStage,
  AiArmor,
  Count
};

static const char *const kRowLabels[static_cast<int>(CalcRow::Count)] = {
    "Schnellwahl Einheit",
    "Waffe 1 (Prim\xe4""r)",
    "Stufe Waffe 1",
    "Waffe 2 (Doppelbew.)",
    "Stufe Waffe 2",
    "Ziel-Objekt",
    "Panzerungsstufe Ziel",
    "KI-Panzerung (Stufe)",
};

static const char *const kWeaponStageLabels[3] = {
    "Grundstufe", "Stufe I (Reichweite)", "Stufe II (+50 % Schaden)"
};
static const char *const kTargetStageLabels[3] = {
    "Grundstufe", "Stufe A (+)", "Stufe B (++)"
};
static const char *const kClassNames[8] = {
    "Aufbau", "Radfahrz.", "Panzer", "Walker", "Gleiter", "Flugzeug", "Schiff", "Geb\xe4""ude"
};

int FindWeaponIndexById(int id)
{
  for (int i = 0; i < kWeaponCount; i++) {
    if (kWeapons[i].id == id) return i;
  }
  return 0;
}

int AiArmorIndexForCurrentLevel()
{
  if (!AiImproved_IsActive()) return 0;
  const int lvl = AiImproved_Level();
  if (lvl <= 5) return 0;
  if (lvl == 6) return 1;
  if (lvl == 7) return 2;
  if (lvl == 8) return 3;
  if (lvl == 9) return 4;
  return 5;
}

} // namespace

/* Module UI state. */
extern UiNodeVtable g_InGameDmgCalcLayerVtable;
extern UiNodeVtable g_InGameDmgCalcPanelVtable;
extern UiNodeVtable g_InGameDmgCalcBodyVtable;

static UiFramedTextButtonControl s_DmgCalcMenuButton;
static UiPanelControl s_DmgCalcLayer;
static UiPanelControl s_DmgCalcPanel;
static UiNodeBase s_DmgCalcBody;
static UiFramedTextButtonControl s_DmgCalcBackButton;
static UiActionHandlerPage s_DmgCalcActionPage;
static bool s_DmgCalcOpen = false;
static UiNodeBase *s_DmgCalcPrevFocus = UI_NODE_NONE;

static int s_PresetIdx = 1;       /* Gorilla: 2x Lasergeschuetz */
static int s_Weapon1Idx = 14;     /* Lasergeschuetz */
static int s_Stage1 = 0;
static int s_Weapon2Mode = 1;     /* 0 = none, 1 = 2x same as w1, 2.. = kWeapons[mode-2] */
static int s_Stage2 = 0;
static int s_TargetIdx = 5;       /* PNZ-5 Panther */
static int s_TargetStage = 0;
static int s_AiArmorIdx = 0;

static void DmgCalc_ToUtf16(const char *src, uint16_t *dst, size_t cap)
{
  if (cap == 0) return;
  size_t i = 0;
  while (src[i] != '\0' && i + 1 < cap) {
    dst[i] = static_cast<uint16_t>(static_cast<uint8_t>(src[i]));
    i++;
  }
  dst[i] = 0;
}

static void DmgCalc_InitNode(UiNodeBase *node, UiNodeVtable *vtable, UiNodeBase *parent,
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

static void DmgCalc_ApplyPreset(int presetIdx)
{
  if (presetIdx <= 0 || presetIdx >= kPresetCount) return;
  const PresetData &p = kPresets[presetIdx];
  s_Weapon1Idx = FindWeaponIndexById(p.w1Id);
  if (p.w2Id == -1) s_Weapon2Mode = 0;
  else if (p.w2Id == -2) s_Weapon2Mode = 1;
  else s_Weapon2Mode = 2 + FindWeaponIndexById(p.w2Id);
}

static void DmgCalc_StepRow(int row, int delta)
{
  const auto wrap = [](int val, int count, int d) {
    int r = (val + d) % count;
    return r < 0 ? r + count : r;
  };
  switch (static_cast<CalcRow>(row)) {
  case CalcRow::Preset:
    s_PresetIdx = wrap(s_PresetIdx, kPresetCount, delta);
    DmgCalc_ApplyPreset(s_PresetIdx);
    break;
  case CalcRow::Weapon1:
    s_Weapon1Idx = wrap(s_Weapon1Idx, kWeaponCount, delta);
    s_PresetIdx = 0;
    break;
  case CalcRow::Stage1:
    s_Stage1 = wrap(s_Stage1, 3, delta);
    break;
  case CalcRow::Weapon2:
    s_Weapon2Mode = wrap(s_Weapon2Mode, kWeaponCount + 2, delta);
    s_PresetIdx = 0;
    break;
  case CalcRow::Stage2:
    if (s_Weapon2Mode != 0) {
      s_Stage2 = wrap(s_Stage2, 3, delta);
    }
    break;
  case CalcRow::Target:
    s_TargetIdx = wrap(s_TargetIdx, kTargetCount, delta);
    break;
  case CalcRow::TargetStage:
    s_TargetStage = wrap(s_TargetStage, 3, delta);
    break;
  case CalcRow::AiArmor:
    s_AiArmorIdx = wrap(s_AiArmorIdx, kAiArmorCount, delta);
    break;
  default:
    return;
  }
  if (g_UiButtonSoundVoiceSets7[3] != nullptr) {
    g_SoundPlayOneShot(g_SoundEffectsGainQ15, g_SoundEffectsGainQ15, g_UiButtonSoundVoiceSets7[3], nullptr);
  }
  if (s_DmgCalcOpen) {
    UiNode_InvalidateRoot(&s_DmgCalcLayer.root.base);
  }
}

static void DmgCalc_FormatRowValue(int row, char *out, size_t cap)
{
  switch (static_cast<CalcRow>(row)) {
  case CalcRow::Preset:
    std::snprintf(out, cap, "%s", kPresets[s_PresetIdx].name);
    break;
  case CalcRow::Weapon1:
    std::snprintf(out, cap, "%s (%s)", kWeapons[s_Weapon1Idx].name, kWeapons[s_Weapon1Idx].cat);
    break;
  case CalcRow::Stage1:
    std::snprintf(out, cap, "%s", kWeaponStageLabels[s_Stage1]);
    break;
  case CalcRow::Weapon2:
    if (s_Weapon2Mode == 0) std::snprintf(out, cap, "Keine (Einzelwaffe)");
    else if (s_Weapon2Mode == 1) std::snprintf(out, cap, "2x wie Waffe 1 (%s)", kWeapons[s_Weapon1Idx].name);
    else std::snprintf(out, cap, "%s (%s)", kWeapons[s_Weapon2Mode - 2].name, kWeapons[s_Weapon2Mode - 2].cat);
    break;
  case CalcRow::Stage2:
    std::snprintf(out, cap, "%s", s_Weapon2Mode == 0 ? "-" : kWeaponStageLabels[s_Stage2]);
    break;
  case CalcRow::Target:
    std::snprintf(out, cap, "%s", kTargets[s_TargetIdx].name);
    break;
  case CalcRow::TargetStage:
    std::snprintf(out, cap, "%s (%d HP)", kTargetStageLabels[s_TargetStage], kTargets[s_TargetIdx].hp[s_TargetStage]);
    break;
  case CalcRow::AiArmor:
    std::snprintf(out, cap, "%s", kAiArmors[s_AiArmorIdx].label);
    break;
  default:
    out[0] = '\0';
    break;
  }
}

static void DmgCalc_IgnorePress(UiPointerWheelDelta, UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *) {}
static void DmgCalc_Relocate(UiSerializedRelocationDelta, UiNodeBase *) {}

static void DmgCalcPanel_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                              UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft,
                              UiNodeBase *node)
{
  UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren(clipBottom, clipRight, clipTop, clipLeft, &s_DmgCalcPanel);
  if (g_GraphicsFramebufferBeginAccess()) {
    return;
  }
  uint32_t lineHeight = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &lineHeight);
  uint16_t buf[160];
  DmgCalc_ToUtf16("Kampfrechner (Originaldaten + Doppelbewaffnung)", buf, sizeof(buf) / sizeof(buf[0]));
  const int32_t titleTop = node->top + DMGCALC_PANEL_INSET;
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, titleTop + DMGCALC_TITLE_HEIGHT),
                                       std::min(clipRight, node->right - DMGCALC_PANEL_INSET),
                                       std::max(clipTop, titleTop),
                                       std::max(clipLeft, node->left + DMGCALC_PANEL_INSET),
                                       g_UiTextStyleSelected, buf,
                                       titleTop + (DMGCALC_TITLE_HEIGHT - static_cast<int32_t>(lineHeight)) / 2,
                                       node->left + DMGCALC_PANEL_INSET);

  const int32_t hintTop = node->bottom - DMGCALC_PANEL_INSET - DMGCALC_BUTTON_HEIGHT;
  DmgCalc_ToUtf16("Linksklick/Rad: weiter  |  Rechtsklick: zur\xfc""ck  |  Esc: Schlie\xdf""en",
                  buf, sizeof(buf) / sizeof(buf[0]));
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, hintTop + DMGCALC_BUTTON_HEIGHT),
                                       std::min(clipRight, node->right - DMGCALC_PANEL_INSET - DMGCALC_BUTTON_WIDTH - 8),
                                       std::max(clipTop, hintTop),
                                       std::max(clipLeft, node->left + DMGCALC_PANEL_INSET),
                                       g_UiTextStyleNormal, buf,
                                       hintTop + (DMGCALC_BUTTON_HEIGHT - static_cast<int32_t>(lineHeight)) / 2,
                                       node->left + DMGCALC_PANEL_INSET);
  g_GraphicsFramebufferEndAccess();
}

static void DmgCalcBody_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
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
  const int32_t textOffsetY = (DMGCALC_ROW_HEIGHT - static_cast<int32_t>(lineHeight)) / 2;
  const int32_t cellRight = node->right - 2;
  const int32_t cellWidth = std::min(DMGCALC_CELL_WIDTH, std::max(180, (node->right - node->left) * 58 / 100));
  const int32_t cellLeft = cellRight - cellWidth;

  uint16_t buf[160];
  char narrow[160];
  const int rowCount = static_cast<int>(CalcRow::Count);
  for (int i = 0; i < rowCount; i++) {
    const int32_t rowTop = node->top + i * DMGCALC_ROW_HEIGHT;
    DmgCalc_ToUtf16(kRowLabels[i], buf, sizeof(buf) / sizeof(buf[0]));
    RichTextCommandStream_DrawSingleLine(clipBottom, std::min(clipRight, cellLeft - 8), clipTop, clipLeft,
                                         g_UiListTextStyle, buf, rowTop + textOffsetY, node->left + 4);
    const UiPixelRect cell = {cellLeft, rowTop + 1, cellRight, rowTop + DMGCALC_ROW_HEIGHT - 1};
    UiFramedFrame_Draw(cell, UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME,
                       UiPixelRect{clipLeft, clipTop, clipRight, clipBottom});
    DmgCalc_FormatRowValue(i, narrow, sizeof(narrow));
    DmgCalc_ToUtf16(narrow, buf, sizeof(buf) / sizeof(buf[0]));
    const bool highlight = (i == static_cast<int>(CalcRow::Weapon2) && s_Weapon2Mode != 0) ||
                           (i == static_cast<int>(CalcRow::AiArmor) && s_AiArmorIdx != 0);
    RichTextCommandStream_DrawSingleLine(std::min(clipBottom, cell.bottom - 2),
                                         std::min(clipRight, cell.right - 6),
                                         std::max(clipTop, cell.top + 2),
                                         std::max(clipLeft, cell.left + 6),
                                         highlight ? g_UiTextStyleSelected : g_UiTextStyleNormal,
                                         buf, rowTop + textOffsetY, cell.left + 8);
  }

  /* Live result box below the selector rows. */
  const int32_t resTop = node->top + rowCount * DMGCALC_ROW_HEIGHT + 10;
  const int32_t resBottom = std::min(node->bottom, resTop + DMGCALC_RESULT_HEIGHT);
  const UiPixelRect resBox = {node->left + 2, resTop, node->right - 2, resBottom};
  UiFramedFrame_Draw(resBox, UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME,
                     UiPixelRect{clipLeft, clipTop, clipRight, clipBottom});

  const WeaponData &w1 = kWeapons[s_Weapon1Idx];
  const WeaponStageData &st1 = w1.stages[s_Stage1];
  const WeaponData *w2 = nullptr;
  const WeaponStageData *st2 = nullptr;
  if (s_Weapon2Mode == 1) {
    w2 = &w1;
    st2 = &w1.stages[s_Stage2];
  }
  else if (s_Weapon2Mode >= 2) {
    w2 = &kWeapons[s_Weapon2Mode - 2];
    st2 = &w2->stages[s_Stage2];
  }
  const TargetData &tgt = kTargets[s_TargetIdx];
  const int baseHp = tgt.hp[s_TargetStage];
  const AiArmorOption &arm = kAiArmors[s_AiArmorIdx];
  const int armPct = (tgt.kind == TK_TURRET) ? arm.turretPct
                   : (tgt.kind == TK_BUILDING ? arm.buildingPct : arm.unitPct);

  auto scaleDmg = [&](int raw) -> int {
    if (raw <= 0 || armPct <= 100) return raw;
    const int s = (raw * 100 + armPct / 2) / armPct;
    return s < 1 ? 1 : s;
  };
  const int d1 = scaleDmg(st1.dmg[tgt.cls]);
  const double dps1 = d1 * (st1.rateX100 / 100.0);
  int d2 = 0;
  double dps2 = 0.0;
  if (w2 != nullptr && st2 != nullptr) {
    d2 = scaleDmg(st2->dmg[tgt.cls]);
    dps2 = d2 * (st2->rateX100 / 100.0);
  }
  const double totalDps = dps1 + dps2;

  char line1[160], line2[160], line3[160];
  if (totalDps < -0.001) {
    const double sec = baseHp / (-totalDps);
    std::snprintf(line1, sizeof(line1), "Vollreparatur: %.1f s  |  Heilung: %d /s%s",
                  sec, static_cast<int>(std::lround(-totalDps)), w2 != nullptr ? " (Doppel)" : "");
  }
  else if (totalDps > 0.001) {
    const double sec = baseHp / totalDps;
    std::snprintf(line1, sizeof(line1), "Zeit bis Zerst\xf6""rung: %.1f s  |  Gesamt: %d Schaden/s%s",
                  sec, static_cast<int>(std::lround(totalDps)), w2 != nullptr ? " (Doppel)" : "");
  }
  else {
    std::snprintf(line1, sizeof(line1), "Kein Schaden gegen diese Zielklasse (%s)", kClassNames[tgt.cls]);
  }

  const int effHp = (baseHp * armPct + 50) / 100;
  if (armPct > 100) {
    std::snprintf(line2, sizeof(line2), "Ziel: %d HP (x%.1f = %d eff. HP)  |  Klasse: %s",
                  baseHp, armPct / 100.0, effHp, kClassNames[tgt.cls]);
  }
  else {
    std::snprintf(line2, sizeof(line2), "Ziel: %d HP (Standard 1,0x)  |  Klasse: %s",
                  baseHp, kClassNames[tgt.cls]);
  }

  if (w2 != nullptr && st2 != nullptr) {
    std::snprintf(line3, sizeof(line3), "W1: %d/Tr. (%.2f/s, Rw %.1f)  +  W2: %d/Tr. (%.2f/s, Rw %.1f)",
                  d1, st1.rateX100 / 100.0, st1.rangeX10 / 10.0,
                  d2, st2->rateX100 / 100.0, st2->rangeX10 / 10.0);
  }
  else if (d1 > 0) {
    const int hits = (baseHp + d1 - 1) / d1;
    std::snprintf(line3, sizeof(line3), "Waffe 1: %d/Treffer  |  %.2f Schuss/s  |  %d Treffer  |  Rw %.1f",
                  d1, st1.rateX100 / 100.0, hits, st1.rangeX10 / 10.0);
  }
  else {
    std::snprintf(line3, sizeof(line3), "Waffe 1: %d/Treffer  |  %.2f Schuss/s  |  Reichweite %.1f",
                  d1, st1.rateX100 / 100.0, st1.rangeX10 / 10.0);
  }

  const int32_t padX = resBox.left + 10;
  const int32_t rowStep = 23;
  const int32_t y0 = resBox.top + 8;
  const char *lines[3] = {line1, line2, line3};
  for (int k = 0; k < 3; k++) {
    DmgCalc_ToUtf16(lines[k], buf, sizeof(buf) / sizeof(buf[0]));
    RichTextCommandStream_DrawSingleLine(std::min(clipBottom, resBox.bottom - 2),
                                         std::min(clipRight, resBox.right - 8),
                                         std::max(clipTop, resBox.top + 2),
                                         std::max(clipLeft, resBox.left + 4),
                                         k == 0 ? g_UiTextStyleSelected : g_UiTextStyleNormal,
                                         buf, y0 + k * rowStep, padX);
  }
  g_GraphicsFramebufferEndAccess();
}

static void DmgCalcBody_LeftPress(UiPointerWheelDelta, UiPixelCoordinate pointerY,
                                  UiPixelCoordinate, UiNodeBase *node)
{
  if (pointerY < node->top) return;
  const int row = (pointerY - node->top) / DMGCALC_ROW_HEIGHT;
  if (row >= 0 && row < static_cast<int>(CalcRow::Count)) {
    DmgCalc_StepRow(row, +1);
  }
}

static void DmgCalcBody_RightPress(UiPointerWheelDelta, UiPixelCoordinate pointerY,
                                   UiPixelCoordinate, UiNodeBase *node)
{
  if (pointerY < node->top) return;
  const int row = (pointerY - node->top) / DMGCALC_ROW_HEIGHT;
  if (row >= 0 && row < static_cast<int>(CalcRow::Count)) {
    DmgCalc_StepRow(row, -1);
  }
}

static void DmgCalcBody_Wheel(UiPointerWheelDelta wheelDelta, UiPixelCoordinate pointerY,
                              UiPixelCoordinate, UiNodeBase *node)
{
  if (pointerY < node->top || wheelDelta == 0) return;
  const int row = (pointerY - node->top) / DMGCALC_ROW_HEIGHT;
  if (row >= 0 && row < static_cast<int>(CalcRow::Count)) {
    DmgCalc_StepRow(row, wheelDelta > 0 ? -1 : +1);
  }
}

static void DmgCalcBody_Layout(UiNodeBase *node)
{
  node->layoutWidth = node->right - node->left;
  node->layoutHeight = node->bottom - node->top;
}

static UiNodeBase *DmgCalcBody_HitTest(UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *node)
{
  return node;
}

static void DmgCalcAction_Open(void *source)
{
  InGameDamageCalcOverlay_Open(static_cast<UiNodeBase *>(source));
}

static void DmgCalcAction_Back(void *)
{
  InGameDamageCalcOverlay_Close();
}

static void DmgCalc_RegisterActions()
{
  s_DmgCalcActionPage.handlers[INGAME_DMGCALC_ACTION_OPEN & 0xFF] = &DmgCalcAction_Open;
  s_DmgCalcActionPage.handlers[INGAME_DMGCALC_ACTION_BACK & 0xFF] = &DmgCalcAction_Back;
  UiActionHandlers_SetPage(INGAME_DMGCALC_ACTION_PAGE, &s_DmgCalcActionPage);
}

void InGameDamageCalc_ResetSession()
{
  s_DmgCalcOpen = false;
  s_DmgCalcPrevFocus = UI_NODE_NONE;
  s_DmgCalcLayer.root.base.parent = UI_NODE_NONE;
  s_DmgCalcLayer.root.base.nextSibling = UI_NODE_NONE;
  s_DmgCalcLayer.root.base.firstChild = UI_NODE_NONE;
  s_DmgCalcMenuButton.selectable.base.parent = UI_NODE_NONE;
  s_DmgCalcMenuButton.selectable.base.nextSibling = UI_NODE_NONE;
}

void InGameDamageCalcOverlay_EnsureMenuButton(UiNodeBase *gameMenuWindow,
                                              UiFramedTextButtonControl *styleSource,
                                              bool wanted,
                                              bool cheatsButtonShown)
{
  if (gameMenuWindow == nullptr || gameMenuWindow == UI_NODE_NONE || styleSource == nullptr) {
    return;
  }
  DmgCalc_RegisterActions();
  UiNodeBase *button = &s_DmgCalcMenuButton.selectable.base;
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
      if (g_UiKeyboardFocusNode == button) UiKeyboardFocus_Set(UI_NODE_NONE);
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
  const int32_t topOff = cheatsButtonShown ? 80 : 48;
  const int32_t bottomOff = topOff + 24;
  if (!present) {
    std::memset(static_cast<void *>(&s_DmgCalcMenuButton), 0, sizeof(s_DmgCalcMenuButton));
    DmgCalc_InitNode(button, &g_UiFramedTextButtonControlVtable, gameMenuWindow, UI_NODE_NONE, UI_NODE_NONE,
                     DMGCALC_ANCHOR_HALF, -208, DMGCALC_ANCHOR_HALF, topOff,
                     DMGCALC_ANCHOR_HALF, -96, DMGCALC_ANCHOR_HALF, bottomOff,
                     FromBits<UiNodeFlags>(0x20));
    s_DmgCalcMenuButton.selectable.stateFlags = styleSource->selectable.stateFlags;
    s_DmgCalcMenuButton.selectable.actionId = INGAME_DMGCALC_ACTION_OPEN;
    s_DmgCalcMenuButton.textResourceId = TEXT_ID_INGAME_DAMAGE_CALC_BUTTON;
    s_DmgCalcMenuButton.activationSound = styleSource->activationSound;
    if (gameMenuWindow->firstChild == UI_NODE_NONE) {
      gameMenuWindow->firstChild = button;
    }
    else {
      UiNodeBase *last = gameMenuWindow->firstChild;
      while (last->nextSibling != UI_NODE_NONE) last = last->nextSibling;
      last->nextSibling = button;
    }
  }
  else {
    button->topOffset = topOff;
    button->bottomOffset = bottomOff;
  }
  const int32_t width = gameMenuWindow->right - gameMenuWindow->left;
  const int32_t height = gameMenuWindow->bottom - gameMenuWindow->top;
  button->left = gameMenuWindow->left + width / 2 - 208;
  button->top = gameMenuWindow->top + height / 2 + topOff;
  button->right = gameMenuWindow->left + width / 2 - 96;
  button->bottom = gameMenuWindow->top + height / 2 + bottomOff;
  button->vtable->layout(button);
  UiNode_InvalidateRoot(gameMenuWindow);
}

static bool DmgCalc_Contains(UiNodeBase *node)
{
  for (; node != nullptr && node != UI_NODE_NONE; node = node->parent) {
    if (node == &s_DmgCalcLayer.root.base) return true;
  }
  return false;
}

void InGameDamageCalcOverlay_Open(UiNodeBase *sourceNode)
{
  if (sourceNode == nullptr || sourceNode == UI_NODE_NONE) {
    return;
  }
  DmgCalc_RegisterActions();
  UiNodeBase *root = sourceNode;
  while (root->parent != UI_NODE_NONE) root = root->parent;
  InGameDamageCalcOverlay_Close();
  s_DmgCalcPrevFocus = g_UiKeyboardFocusNode;
  s_AiArmorIdx = AiArmorIndexForCurrentLevel();

  UiNodeBase *layer = &s_DmgCalcLayer.root.base;
  std::memset(static_cast<void *>(&s_DmgCalcLayer), 0, sizeof(s_DmgCalcLayer));
  layer->vtable = &g_InGameDmgCalcLayerVtable;
  layer->parent = root;
  layer->nextSibling = UI_NODE_NONE;
  layer->firstChild = &s_DmgCalcPanel.root.base;
  layer->rightAnchorQ31 = DMGCALC_ANCHOR_FULL;
  layer->bottomAnchorQ31 = DMGCALC_ANCHOR_FULL;
  layer->left = root->left;
  layer->top = root->top;
  layer->right = root->right;
  layer->bottom = root->bottom;
  layer->layoutWidth = layer->right - layer->left;
  layer->layoutHeight = layer->bottom - layer->top;

  const UiNodeBase &worldArea = InGameUi_Image(root)->worldViewArea.base;
  const int32_t areaW = worldArea.right - worldArea.left;
  const int32_t areaH = worldArea.bottom - worldArea.top;
  const int32_t panelW = std::max(420, std::min(DMGCALC_PANEL_WIDTH, areaW - 2 * DMGCALC_PANEL_MARGIN));
  const int32_t panelH = std::max(340, std::min(DMGCALC_PANEL_HEIGHT, areaH - 2 * DMGCALC_PANEL_MARGIN));
  const int32_t centerX = (worldArea.left + worldArea.right) / 2 - (layer->left + layer->right) / 2;
  const int32_t centerY = (worldArea.top + worldArea.bottom) / 2 - (layer->top + layer->bottom) / 2;
  const int32_t leftOff = centerX - panelW / 2;
  const int32_t topOff = centerY - panelH / 2;

  std::memset(static_cast<void *>(&s_DmgCalcPanel), 0, sizeof(s_DmgCalcPanel));
  DmgCalc_InitNode(&s_DmgCalcPanel.root.base, &g_InGameDmgCalcPanelVtable, layer, UI_NODE_NONE, &s_DmgCalcBody,
                   DMGCALC_ANCHOR_HALF, leftOff, DMGCALC_ANCHOR_HALF, topOff,
                   DMGCALC_ANCHOR_HALF, leftOff + panelW, DMGCALC_ANCHOR_HALF, topOff + panelH,
                   FromBits<UiNodeFlags>(0));
  s_DmgCalcPanel.root.rootFlags = UI_ROOT_TILED_BACKGROUND | UI_ROOT_FRAME;

  const int32_t bodyTop = DMGCALC_PANEL_INSET + DMGCALC_TITLE_HEIGHT + 6;
  const int32_t bodyBottom = -DMGCALC_PANEL_INSET - DMGCALC_BUTTON_HEIGHT - DMGCALC_GAP;
  DmgCalc_InitNode(&s_DmgCalcBody, &g_InGameDmgCalcBodyVtable, &s_DmgCalcPanel.root.base,
                   &s_DmgCalcBackButton.selectable.base, UI_NODE_NONE,
                   0, DMGCALC_PANEL_INSET, 0, bodyTop,
                   DMGCALC_ANCHOR_FULL, -DMGCALC_PANEL_INSET, DMGCALC_ANCHOR_FULL, bodyBottom,
                   UI_NODE_FALLBACK_FOCUS_TARGET);

  std::memset(static_cast<void *>(&s_DmgCalcBackButton), 0, sizeof(s_DmgCalcBackButton));
  DmgCalc_InitNode(&s_DmgCalcBackButton.selectable.base, &g_UiFramedTextButtonControlVtable,
                   &s_DmgCalcPanel.root.base, UI_NODE_NONE, UI_NODE_NONE,
                   DMGCALC_ANCHOR_FULL, -DMGCALC_PANEL_INSET - DMGCALC_BUTTON_WIDTH,
                   DMGCALC_ANCHOR_FULL, -DMGCALC_PANEL_INSET - DMGCALC_BUTTON_HEIGHT,
                   DMGCALC_ANCHOR_FULL, -DMGCALC_PANEL_INSET,
                   DMGCALC_ANCHOR_FULL, -DMGCALC_PANEL_INSET,
                   UI_NODE_FALLBACK_FOCUS_TARGET);
  s_DmgCalcBackButton.selectable.stateFlags = UI_BUTTON_PLAY_ACTIVATION_SOUND |
                                              UI_SELECTABLE_ACTIVATE_ON_ENTER |
                                              UI_SELECTABLE_ACTIVATE_ON_ESCAPE;
  s_DmgCalcBackButton.selectable.actionId = INGAME_DMGCALC_ACTION_BACK;
  s_DmgCalcBackButton.textResourceId = TEXT_ID_KEYS_PANEL_BUTTON_BACK;
  s_DmgCalcBackButton.activationSound = g_UiButtonSoundVoiceSets7[3];

  if (root->firstChild == UI_NODE_NONE) {
    root->firstChild = layer;
  }
  else {
    UiNodeBase *last = root->firstChild;
    while (last->nextSibling != UI_NODE_NONE) last = last->nextSibling;
    last->nextSibling = layer;
  }
  s_DmgCalcOpen = true;
  layer->vtable->layout(layer);
  UiKeyboardFocus_Set(&s_DmgCalcBackButton.selectable.base);
  UiNode_InvalidateRoot(root);
}

void InGameDamageCalcOverlay_Close()
{
  if (!s_DmgCalcOpen) return;
  UiNodeBase *layer = &s_DmgCalcLayer.root.base;
  if (DmgCalc_Contains(g_UiPointerCaptureTarget)) {
    g_UiPointerCaptureTarget = UI_NODE_NONE;
    g_UiPointerCaptureButton = UI_POINTER_CAPTURE_NONE;
  }
  if (DmgCalc_Contains(g_UiTooltipState.targetNode)) {
    g_UiTooltipState.targetNode = nullptr;
  }
  if (g_UiImageControlHoverTarget != nullptr &&
      DmgCalc_Contains(&g_UiImageControlHoverTarget->selectable.base)) {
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
  s_DmgCalcOpen = false;
  if (g_UiKeyboardFocusNode == UI_NODE_NONE || DmgCalc_Contains(g_UiKeyboardFocusNode)) {
    UiKeyboardFocus_Set(s_DmgCalcPrevFocus);
  }
  s_DmgCalcPrevFocus = UI_NODE_NONE;
  if (root != nullptr && root != UI_NODE_NONE) {
    UiNode_InvalidateRoot(root);
  }
}

bool InGameDamageCalcOverlay_IsOpen()
{
  return s_DmgCalcOpen;
}

UiNodeVtable g_InGameDmgCalcLayerVtable = {
    .relocate = UI_SLOT(DmgCalc_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(DmgCalc_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(DmgCalc_IgnorePress),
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
    .pointerWheel = UI_SLOT(DmgCalc_IgnorePress)};

UiNodeVtable g_InGameDmgCalcPanelVtable = {
    .relocate = UI_SLOT(DmgCalc_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(DmgCalcPanel_Draw),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(DmgCalc_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(DmgCalc_IgnorePress),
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
    .pointerWheel = UI_SLOT(DmgCalc_IgnorePress)};

UiNodeVtable g_InGameDmgCalcBodyVtable = {
    .relocate = UI_SLOT(DmgCalc_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(DmgCalcBody_Draw),
    .layout = UI_SLOT(DmgCalcBody_Layout),
    .nonRightPress = UI_SLOT(DmgCalcBody_LeftPress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(DmgCalcBody_RightPress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(DmgCalcBody_HitTest),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(DmgCalcBody_Wheel)};
