/*
 * Open Thandor
 * File: src/gameplay/sandbox/sandbox.cpp
 * The sandbox mode (not part of the original game); see include/thandor/gameplay/sandbox/sandbox.h.
 */

#include <thandor/gameplay/sandbox/sandbox.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thandor/thandor.h>
#include <thandor/core/settings/original_mode.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/mod_catalog.h>
#include <thandor/platform/bootstrap/image.h>

/* Module data. */

struct SandboxSettings {
  bool enabled;            /* sandkasten */
  bool researchAll;        /* alles_erforscht */
  bool infiniteResources;  /* rohstoffe_unendlich */
  bool infiniteEnergy;     /* energie_unendlich */
  bool aiPaused;           /* ki_baut_nicht */
  bool peace;              /* frieden */
  bool seesAll;            /* alles_sehen */
};

static constexpr SandboxSettings SANDBOX_DEFAULT_SETTINGS = {
    .enabled = false,
    .researchAll = true,
    .infiniteResources = true,
    .infiniteEnergy = true,
    .aiPaused = true,
    .peace = true,
    .seesAll = true,
};

/* the stock every active faction is topped up to each step (Q4); far above any price, and tritium * 16 (the
   energy supply formula) stays well inside 32 bits */
static constexpr uint32_t SANDBOX_STOCK_Q4 = 50000u << Q4_SHIFT;
/* the energy supply with "energie_unendlich" (Q4) */
static constexpr uint32_t SANDBOX_ENERGY_SUPPLY_Q4 = 0x10000000u;

static SandboxSettings g_SandboxSettings = SANDBOX_DEFAULT_SETTINGS;
static bool g_SandboxSettingsLoaded = false;
static bool g_SandboxSetupDone = false;      /* research and peace applied in this session */
static bool g_SandboxSwitchRequested = false; /* Ctrl+Alt+P pressed, carried out at the next step */
static bool g_SandboxMapImageRequested = false; /* Ctrl+Alt+K pressed, written at the next step */
static bool g_SandboxRanThisSession = false;  /* latched at the first sandbox step, cleared at the session start */
static uint32_t g_SandboxMapImageCount = 0;   /* map images written in this session */
static bool g_SandboxAiReleaseRequested = false; /* Ctrl+Alt+L pressed, carried out at the next step */
static bool g_SandboxAiReleased = false;      /* the AI plays: no more AI pause, peace, endless resources/energy */
static uint32_t g_SandboxSavedRelations[8];   /* packed relation states before the sandbox's peace */
static uint32_t g_SandboxSavedRelationUiFlags = 0;

static bool Sandbox_SinglePlayer()
{
  return (g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) == SESSION_NETWORK_ROLE_LOCAL;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* v18l: the mod "sandkasten" (mods\sandkasten.ini, gameplay/ai/mod_catalog.h) instead of sandkasten.ini and the  */
/* separate build                                                                                               */

void Sandbox_LoadSettings()
{
  SandboxSettings settings = SANDBOX_DEFAULT_SETTINGS;
  settings.enabled = AiMods_IsActive(ModCatalog::MOD_SANDKASTEN);
  settings.researchAll = AiMods_EffectiveSwitch("alles_erforscht");
  settings.infiniteResources = AiMods_EffectiveSwitch("rohstoffe_unendlich");
  settings.infiniteEnergy = AiMods_EffectiveSwitch("energie_unendlich");
  settings.aiPaused = AiMods_EffectiveSwitch("ki_baut_nicht");
  settings.peace = AiMods_EffectiveSwitch("frieden");
  settings.seesAll = AiMods_EffectiveSwitch("alles_sehen");
  /* test switch: OPEN_THANDOR_SANDBOX=an turns the sandbox on without the file (then with every switch on) */
  const char *value = getenv("OPEN_THANDOR_SANDBOX");
  if (value != nullptr && (!strcmp(value,"an") || !strcmp(value,"1") || !strcmp(value,"on"))) {
    settings = SANDBOX_DEFAULT_SETTINGS;
    settings.enabled = true;
  }
  else if (value != nullptr && (!strcmp(value,"aus") || !strcmp(value,"0") || !strcmp(value,"off"))) {
    settings.enabled = false;
  }
  g_SandboxSettings = settings;
  g_SandboxSettingsLoaded = true;
  g_SandboxSetupDone = false;
  g_SandboxSwitchRequested = false;
  g_SandboxMapImageRequested = false;
  g_SandboxRanThisSession = false;
  g_SandboxMapImageCount = 0;
  g_SandboxAiReleaseRequested = false;
  g_SandboxAiReleased = false;
  if (settings.enabled) {
    Thandor_Log("Sandkasten: an (erforscht %d, Rohstoffe %d, Energie %d, KI baut nicht %d, Frieden %d, alles sehen %d)",
                (int)settings.researchAll,(int)settings.infiniteResources,(int)settings.infiniteEnergy,
                (int)settings.aiPaused,(int)settings.peace,(int)settings.seesAll);
  }
}

bool Sandbox_Active()
{
  return g_SandboxSettingsLoaded && g_SandboxSettings.enabled && Sandbox_SinglePlayer() && !OriginalMode_IsOn();
}

bool Sandbox_InfiniteResources()
{
  return Sandbox_Active() && !g_SandboxAiReleased && g_SandboxSettings.infiniteResources;
}

bool Sandbox_InfiniteEnergy()
{
  return Sandbox_Active() && !g_SandboxAiReleased && g_SandboxSettings.infiniteEnergy;
}

bool Sandbox_SkipsAiPlanning()
{
  return Sandbox_Active() && !g_SandboxAiReleased && g_SandboxSettings.aiPaused;
}

bool Sandbox_SeesAll()
{
  return Sandbox_Active() && g_SandboxSettings.seesAll;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* In the game                                                                                                  */

static bool Sandbox_FactionActive(uint32_t factionIndex)
{
  return factionIndex >= 1 && factionIndex <= 7 &&
         g_GameFactionRuntimeImage.tail.factionLifecycleStates[factionIndex] == FACTION_RUNTIME_LIFECYCLE_ACTIVE;
}

static void Sandbox_ShowMessage(const char *text)
{
  if (g_InGameRuntimeRoot == nullptr) {
    return;
  }
  uint16_t wide[120];
  size_t length = 0;
  for (; text[length] != 0 && length < (sizeof wide / sizeof wide[0]) - 1; length++) {
    wide[length] = (uint16_t)(uint8_t)text[length];
  }
  wide[length] = 0;
  InGameRecentTextHistory_InsertAndRebuild8(wide);
}

/* Every technology record of the map's tech.tec that is in use (not all zero) for every active faction. The
   announcements are held back as at the session start (WAITING_FOR_PLAYERS), else the local player would get
   one message per technology. */
static uint32_t Sandbox_UnlockAllTechnologies()
{
  static const TechnologyRecord emptyRecord = {};
  uint32_t unlocked = 0;
  if (g_TechnologyAsset == nullptr) {
    return 0;
  }
  const bool waiting = Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS);
  g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags | UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  for (uint32_t factionIndex = 1; factionIndex <= 7; factionIndex++) {
    if (!Sandbox_FactionActive(factionIndex)) continue;
    for (uint32_t technologyIndex = 0; technologyIndex < TECHNOLOGY_RECORD_COUNT; technologyIndex++) {
      if (memcmp(&g_TechnologyAsset->records[technologyIndex],&emptyRecord,sizeof emptyRecord) == 0) continue;
      if (!Technology_IsUnlockedForFaction((PckTechnologyIdCatalog)technologyIndex,(FactionRuntimeIndex)factionIndex)) continue; /* inverted: already unlocked */
      Technology_UnlockForFaction(0,0,technologyIndex,(FactionRuntimeIndex)factionIndex);
      unlocked++;
    }
  }
  if (!waiting) {
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags & ~UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  }
  return unlocked;
}

static uint32_t Sandbox_RelationState(uint32_t fromFactionIndex,uint32_t towardFactionIndex)
{
  return g_GameFactionRuntimeImage.records[fromFactionIndex].packedRelationStates >> ((towardFactionIndex * 4) & 31) &
         FACTION_RELATION_STATE_MASK;
}

/* Every pair of active factions below "friendly" becomes friendly (4/4, as the level's initial groups are set),
   and states 4 and up are frozen, so no faction turns hostile again. */
static uint32_t Sandbox_MakePeace()
{
  uint32_t changed = 0;
  for (uint32_t index = 0; index < 8; index++) {
    g_SandboxSavedRelations[index] = g_GameFactionRuntimeImage.records[index].packedRelationStates;
  }
  g_SandboxSavedRelationUiFlags = ToBits(g_GameFactionRuntimeImage.tail.relationUiFlags);
  for (uint32_t first = 1; first <= 7; first++) {
    if (!Sandbox_FactionActive(first)) continue;
    for (uint32_t second = first + 1; second <= 7; second++) {
      if (!Sandbox_FactionActive(second)) continue;
      if (Sandbox_RelationState(first,second) >= (uint32_t)FACTION_RELATION_STATE_FRIENDLY &&
          Sandbox_RelationState(second,first) >= (uint32_t)FACTION_RELATION_STATE_FRIENDLY) continue;
      GameFactionRuntime_ApplyPairwiseRelationTransition(32,32,FACTION_RELATION_STATE_FRIENDLY,
                                                         FACTION_RELATION_STATE_FRIENDLY,(FactionRuntimeIndex)second,
                                                         (FactionRuntimeIndex)first);
      changed++;
    }
  }
  g_GameFactionRuntimeImage.tail.relationUiFlags =
      g_GameFactionRuntimeImage.tail.relationUiFlags | FACTION_RELATION_FREEZE_FRIENDLY;
  return changed;
}

/* The local player takes over the next active faction after the shown one: the player block (the AI loop skips
   that faction from now on, the one left behind is a computer faction again), the selection block (commands and
   selection), the shown faction (HUD, fog, build menus), an empty selection and the camera on its headquarters. */
static void Sandbox_SwitchFactionNow()
{
  InGameRuntimeRoot *root = g_InGameRuntimeRoot;
  if (root == nullptr) {
    return;
  }
  WorldRuntimeContext *world = &root->worldRuntime;
  const uint32_t current = world->activeFactionRuntimeIndex;
  uint32_t next = 0;
  for (uint32_t step = 1; step <= 7 && next == 0; step++) {
    uint32_t candidate = (current + step - 1) % 7 + 1;
    if (candidate != current && Sandbox_FactionActive(candidate)) next = candidate;
  }
  if (next == 0) {
    Sandbox_ShowMessage("Sandkasten: es gibt keine andere Partei.");
    return;
  }
  FrontendPlayerRuntimeRecord *playerBlock = g_FrontendPlayerRuntimeBlocks;
  for (FrontendPlayerRuntimeBlockCount remaining = g_FrontendPlayerRuntimeBlockCount; remaining != 0;
       remaining--, playerBlock++) {
    if ((uint32_t)playerBlock->playerRuntimeId == g_LocalPlayerRuntimeId) {
      (playerBlock->factionAssignment).factionAssignmentIndex = next;
    }
  }
  SelectionPlayerRuntimeBlock *selectionBlock = g_SelectionPlayerRuntimeBlockPointers[g_LocalPlayerRuntimeId];
  SelectionPointerArray_Clear32(&selectionBlock->selection);
  selectionBlock->factionIndex = next;
  world->activeFactionRuntimeIndex = (FactionRuntimeIndex)next;
  InGameSelectionDetailPanel_Rebuild();
  InGameArmyStock_RebuildGrid(&root->rootUi.base);
  InGameSpecialBuildCatalog_RebuildGrid(&root->rootUi.base);
  InGameBuildCatalog_RebuildGrid(&root->rootUi.base);
  InGameHud_UpdateCurrentFactionMetricCache();
  /* camera on the first model of runtime class 11 (the headquarters, as the key B) */
  for (WorldOwnerListNode *ownerNode = world->ownerListHead; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
    if (ownerNode->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *modelRuntime = WorldOwnerNode_ModelRuntime(ownerNode);
    if ((uint32_t)modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex == next &&
        modelRuntime->definitionOrSavedId.runtimeDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_11) {
      WorldRuntime_PointCameraAtTarget((world->motion).pitchAngle,(world->motion).headingAngle,
                                       (world->motion).committedDistanceQ12,ownerNode->worldZQ12,
                                       ownerNode->worldYQ12,ownerNode->worldXQ12,world);
      break;
    }
  }
  char text[64];
  snprintf(text,sizeof text,"Sandkasten: du spielst jetzt Partei %u.",next);
  Sandbox_ShowMessage(text);
  Thandor_Log("Sandkasten: Partei %u -> Partei %u",current,next);
}

void Sandbox_SwitchToNextFaction()
{
  if (!Sandbox_Active()) {
    return;
  }
  /* carried out inside the simulation step (as the original's faction merge), or at once while the game is
     paused and no step runs */
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PAUSED)) {
    Sandbox_SwitchFactionNow();
  }
  else {
    g_SandboxSwitchRequested = true;
  }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Map image (Ctrl+Alt+K)                                                                                       */

/* The level's base name in small letters, everything but a-z, 0-9 and _ becomes _ (as map_sites.cpp). */
static void Sandbox_LevelFileName(char *out,size_t size)
{
  InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  size_t used = 0;
  if (storage != nullptr) {
    const uint16_t *name = (storage->levelImage).header.levelFileNameUtf16;
    int start = 0;
    int length = 0;
    for (int i = 0; i < 56 && name[i] != 0; i++) {
      length = i + 1;
      if (name[i] == '\\' || name[i] == '/') start = i + 1;
    }
    for (int i = start; i < length && used + 1 < size; i++) {
      uint16_t character = name[i];
      if (character == '.') break;
      if (character >= 'A' && character <= 'Z') character = (uint16_t)(character - 'A' + 'a');
      const bool plain = (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ||
                         character == '_';
      out[used++] = plain ? (char)character : '_';
    }
  }
  if (used == 0) {
    snprintf(out,size,"karte");
    return;
  }
  out[used] = 0;
}

/* The model's name from the game texts, plain ASCII (umlauts written out). */
static void Sandbox_ModelName(const ModelDefinition *definition,char *out,size_t capacity)
{
  size_t length = 0;
  out[0] = 0;
  if (definition == nullptr || capacity < 4) return;
  const uint16_t *text = TextResource_Resolve(definition->nameTextIndex + TEXT_ID_MODEL_NAME_BASE);
  if (text == nullptr) return;
  for (int i = 0; i < 48 && text[i] != 0 && length + 3 < capacity; i++) {
    uint16_t c = text[i];
    const char *replacement = nullptr;
    switch (c) {
    case 0xE4: replacement = "ae"; break;
    case 0xF6: replacement = "oe"; break;
    case 0xFC: replacement = "ue"; break;
    case 0xC4: replacement = "Ae"; break;
    case 0xD6: replacement = "Oe"; break;
    case 0xDC: replacement = "Ue"; break;
    case 0xDF: replacement = "ss"; break;
    default: break;
    }
    if (replacement != nullptr) {
      out[length++] = replacement[0];
      out[length++] = replacement[1];
    }
    else if (c >= 0x20 && c < 0x7F && c != ';') {
      out[length++] = (char)c;
    }
  }
  while (length > 0 && out[length - 1] == ' ') length--;
  out[length] = 0;
}

struct SandboxMapObject {
  int faction;
  uint32_t armyAssetId;
  int32_t worldX;
  int32_t worldY;
  int32_t worldZ;
  int column;
  int row;
  int headingDegrees;
  char name[52];
};

static void Sandbox_PutPixel(uint8_t *pixels,int width,int height,int x,int y,uint32_t rgb)
{
  if (x < 0 || y < 0 || x >= width || y >= height) return;
  uint8_t *p = pixels + ((size_t)(height - 1 - y) * (size_t)width + (size_t)x) * 3; /* BMP rows bottom-up */
  p[0] = (uint8_t)(rgb & 0xFF);
  p[1] = (uint8_t)((rgb >> 8) & 0xFF);
  p[2] = (uint8_t)((rgb >> 16) & 0xFF);
}

static void Sandbox_WriteU16(FILE *out,uint32_t value)
{
  fputc((int)(value & 0xFF),out);
  fputc((int)((value >> 8) & 0xFF),out);
}

static void Sandbox_WriteU32(FILE *out,uint32_t value)
{
  Sandbox_WriteU16(out,value & 0xFFFF);
  Sandbox_WriteU16(out,value >> 16);
}

/* Writes sandkasten_<map>_<n>.txt and .bmp into the folder kartenabbilder next to the game (the user's wish of
   22.11.2026; before that briefly protokolle, and until then the current directory, which is not the game folder when the game is started from a shortcut or a
   launcher, so the user found nothing). <n> skips numbers already there, so an earlier game's images stay. */
static void Sandbox_WriteMapImageNow()
{
  InGameRuntimeRoot *root = g_InGameRuntimeRoot;
  if (root == nullptr || root->worldRuntime.fieldGrid == nullptr) {
    return;
  }
  WorldRuntimeContext *world = &root->worldRuntime;
  FieldGridAsset *grid = world->fieldGrid;
  const int gridWidth = (int)grid->gridWidth;
  const int gridHeight = (int)grid->gridHeight;
  if (gridWidth <= 0 || gridHeight <= 0) return;

  char mapName[64];
  char folder[300];
  char name[96];
  char base[400];
  char path[420];
  Sandbox_LevelFileName(mapName,sizeof mapName);
  Thandor_FolderBesideExecutable("kartenabbilder",folder,sizeof folder);
  for (;;) {
    g_SandboxMapImageCount++;
    snprintf(name,sizeof name,"sandkasten_%s_%u",mapName,g_SandboxMapImageCount);
    snprintf(base,sizeof base,"%s%s",folder,name);
    snprintf(path,sizeof path,"%s.txt",base);
    FILE *existing = fopen(path,"r");
    if (existing == nullptr || g_SandboxMapImageCount >= 9999) {
      break;
    }
    fclose(existing);
  }

  /* the world extent of the grid and the cell pitch, for the cell lookup and the picture */
  int32_t minX = INT32_MAX, maxX = INT32_MIN, minY = INT32_MAX, maxY = INT32_MIN;
  int32_t minH = INT32_MAX, maxH = INT32_MIN;
  for (int i = 0; i < gridWidth * gridHeight; i++) {
    const FieldGridCell &cell = grid->cells[i];
    if (cell.worldX < minX) minX = cell.worldX;
    if (cell.worldX > maxX) maxX = cell.worldX;
    if (cell.worldY < minY) minY = cell.worldY;
    if (cell.worldY > maxY) maxY = cell.worldY;
    if (cell.terrainHeight < minH) minH = cell.terrainHeight;
    if (cell.terrainHeight > maxH) maxH = cell.terrainHeight;
  }
  const double pitchX = gridWidth > 1 ? (double)(maxX - minX) / (double)(gridWidth - 1) : 1.0;
  const double pitchY = gridHeight > 1 ? (double)(maxY - minY) / (double)(gridHeight - 1) : 1.0;

  /* the objects: one line per army (its main model), with the nearest field cell */
  static SandboxMapObject objects[2048];
  int objectCount = 0;
  for (WorldOwnerListNode *node = world->ownerListHead; node != nullptr && objectCount < 2048; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (army == nullptr || army->modelNodeRuntime == nullptr || army->modelRuntimeOrSavedOffset.modelRuntime != model) {
      continue;
    }
    SandboxMapObject &object = objects[objectCount++];
    const GraphicsFixedMatrix3x4 &transform = army->modelNodeRuntime->worldTransform;
    object.faction = army->factionIndex;
    object.armyAssetId = (uint32_t)army->armyAssetId;
    object.worldX = transform.translation.x;
    object.worldY = transform.translation.y;
    object.worldZ = transform.translation.z;
    object.headingDegrees = (int)lround(atan2((double)transform.basisRow0[1],(double)transform.basisRow0[0]) *
                                        180.0 / 3.14159265358979);
    if (object.headingDegrees < 0) object.headingDegrees += 360;
    Sandbox_ModelName(model->definitionOrSavedId.runtimeDefinition,object.name,sizeof object.name);
    /* scenery of the neutral faction (trees, rocks) has no name of its own in the texts */
    if (object.faction == 0 && object.armyAssetId >= 500) {
      snprintf(object.name,sizeof object.name,"Landschaft");
    }
    int bestIndex = 0;
    int64_t bestDistance = INT64_MAX;
    for (int i = 0; i < gridWidth * gridHeight; i++) {
      const FieldGridCell &cell = grid->cells[i];
      int64_t dx = (int64_t)cell.worldX - object.worldX;
      int64_t dy = (int64_t)cell.worldY - object.worldY;
      if (dx * dx + dy * dy < bestDistance) {
        bestDistance = dx * dx + dy * dy;
        bestIndex = i;
      }
    }
    object.column = bestIndex % gridWidth;
    object.row = bestIndex / gridWidth;
  }

  /* text */
  snprintf(path,sizeof path,"%s.txt",base);
  FILE *out = fopen(path,"w");
  if (out == nullptr) {
    Sandbox_ShowMessage("Sandkasten: Kartenabbild konnte nicht geschrieben werden.");
    return;
  }
  fprintf(out,"# Open Thandor Sandkasten: Kartenabbild\n");
  fprintf(out,"# Karte %s, Feld %d x %d, Spielschritt %u, du spielst Partei %d\n",mapName,gridWidth,gridHeight,
          (unsigned)g_GameFactionRuntimeImage.tail.simulationTick,(int)world->activeFactionRuntimeIndex);
  fprintf(out,"# Weltkoordinaten in Einheiten (1 Einheit = 4096), Feld = Spalte/Zeile des naechsten Feldes\n");
  fprintf(out,"# Gebaeude ab ARM 300, darunter Fahrzeuge und Flugzeuge; Partei 0 ab ARM 500 = Landschaft\n");
  fprintf(out,"#\n# OBJ;partei;arm;name;x;y;hoehe;spalte;zeile;richtung_grad\n");
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < objectCount; i++) {
      const SandboxMapObject &object = objects[i];
      const bool building = object.armyAssetId >= 300;
      if (building != (pass == 0)) continue;
      fprintf(out,"OBJ;%d;%u;%s;%.2f;%.2f;%.2f;%d;%d;%d\n",object.faction,object.armyAssetId,
              object.name[0] != 0 ? object.name : "?",object.worldX / 4096.0,object.worldY / 4096.0,
              object.worldZ / 4096.0,object.column,object.row,object.headingDegrees);
    }
  }
  fprintf(out,"#\n# FELD;spalte;zeile;x;y;hoehe;rohstoff (X = Xenit, T = Tritium, - = keiner)\n");
  for (int r = 0; r < gridHeight; r++) {
    for (int c = 0; c < gridWidth; c++) {
      const FieldGridCell &cell = grid->cells[r * gridWidth + c];
      const uint32_t bits = ToBits(cell.flagsAndMaterial);
      const char deposit = (bits & ToBits(FIELD_CELL_XENITE_SUPPORT)) ? 'X' :
                           (bits & ToBits(FIELD_CELL_TRITIUM_SUPPORT)) ? 'T' : '-';
      fprintf(out,"FELD;%d;%d;%.2f;%.2f;%.2f;%c\n",c,r,cell.worldX / 4096.0,cell.worldY / 4096.0,
              cell.terrainHeight / 4096.0,deposit);
    }
  }
  fclose(out);

  /* picture: 6 pixels per cell pitch, terrain grey/green by height, deposits blue (Xenite) / yellow (Tritium),
     buildings as filled squares and vehicles as small squares in the faction colours, scenery as dark dots */
  static const uint32_t factionColours[8] = {0x808080,0x2060FF,0xFF3030,0x30D030,0xFFD000,0xC040FF,0x00E0E0,0xFF8000};
  const int scale = 6;
  const int width = (int)lround((double)(maxX - minX) / pitchX * scale) + scale * 2;
  const int height = (int)lround((double)(maxY - minY) / pitchY * scale) + scale * 2;
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return;
  const int rowBytes = width * 3;
  const int padding = (4 - rowBytes % 4) % 4;
  uint8_t *pixels = static_cast<uint8_t *>(calloc((size_t)width * (size_t)height,3));
  if (pixels == nullptr) return;
  auto toPixelX = [&](int32_t worldX) { return (int)lround((double)(worldX - minX) / pitchX * scale) + scale; };
  /* row 0 (world y 0) at the top: the rows run towards negative y */
  auto toPixelY = [&](int32_t worldY) { return (int)lround((double)(maxY - worldY) / pitchY * scale) + scale; };
  for (int i = 0; i < gridWidth * gridHeight; i++) {
    const FieldGridCell &cell = grid->cells[i];
    const uint32_t bits = ToBits(cell.flagsAndMaterial);
    const int shade = (maxH > minH) ? (int)(40 + 180LL * (cell.terrainHeight - minH) / (maxH - minH)) : 120;
    uint32_t rgb = ((uint32_t)(shade * 3 / 4) << 16) | ((uint32_t)shade << 8) | (uint32_t)(shade / 2);
    if (bits & ToBits(FIELD_CELL_XENITE_SUPPORT)) rgb = 0x3080FF;
    else if (bits & ToBits(FIELD_CELL_TRITIUM_SUPPORT)) rgb = 0xF0E040;
    const int px = toPixelX(cell.worldX);
    const int py = toPixelY(cell.worldY);
    for (int dy = -scale / 2; dy < scale - scale / 2; dy++) {
      for (int dx = -scale / 2; dx < scale - scale / 2; dx++) {
        Sandbox_PutPixel(pixels,width,height,px + dx,py + dy,rgb);
      }
    }
  }
  for (int i = 0; i < objectCount; i++) {
    const SandboxMapObject &object = objects[i];
    const uint32_t rgb = factionColours[object.faction & 7];
    const bool building = object.armyAssetId >= 300;
    if (object.faction == 0 && object.armyAssetId >= 500) {
      for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
          Sandbox_PutPixel(pixels,width,height,toPixelX(object.worldX) + dx,toPixelY(object.worldY) + dy,0x203020);
        }
      }
      continue;
    }
    const int half = building ? scale : scale / 2;
    const int px = toPixelX(object.worldX);
    const int py = toPixelY(object.worldY);
    for (int dy = -half; dy <= half; dy++) {
      for (int dx = -half; dx <= half; dx++) {
        const bool edge = dy == -half || dy == half || dx == -half || dx == half;
        Sandbox_PutPixel(pixels,width,height,px + dx,py + dy,edge ? 0x000000 : rgb);
      }
    }
  }
  snprintf(path,sizeof path,"%s.bmp",base);
  FILE *picture = fopen(path,"wb");
  if (picture != nullptr) {
    const uint32_t imageBytes = (uint32_t)((rowBytes + padding) * height);
    fputc('B',picture);
    fputc('M',picture);
    Sandbox_WriteU32(picture,54 + imageBytes);
    Sandbox_WriteU32(picture,0);
    Sandbox_WriteU32(picture,54);
    Sandbox_WriteU32(picture,40);
    Sandbox_WriteU32(picture,(uint32_t)width);
    Sandbox_WriteU32(picture,(uint32_t)height);
    Sandbox_WriteU16(picture,1);
    Sandbox_WriteU16(picture,24);
    Sandbox_WriteU32(picture,0);
    Sandbox_WriteU32(picture,imageBytes);
    Sandbox_WriteU32(picture,2835);
    Sandbox_WriteU32(picture,2835);
    Sandbox_WriteU32(picture,0);
    Sandbox_WriteU32(picture,0);
    static const uint8_t zeros[4] = {0,0,0,0};
    for (int y = 0; y < height; y++) {
      fwrite(pixels + (size_t)y * (size_t)rowBytes,1,(size_t)rowBytes,picture);
      fwrite(zeros,1,(size_t)padding,picture);
    }
    fclose(picture);
  }
  free(pixels);
  char text[120];
  snprintf(text,sizeof text,"Kartenabbild: kartenabbilder\\%s",name);
  Sandbox_ShowMessage(text);
  Thandor_Log("Sandkasten: Kartenabbild %s.txt/.bmp, %d Objekte",base,objectCount);
}

/* Ctrl+Alt+L (the user's wish of 22.11.2026: build the bases by hand, then let the AI play from there): the
   computer factions plan, buy and attack again, the relations go back to what they were before the sandbox's
   peace, and resources and energy are no longer endless. Research stays unlocked, the map stays open if
   alles_sehen is on, and the game still cannot be saved. Once per game. */
static void Sandbox_ReleaseAiNow()
{
  if (g_SandboxAiReleased) {
    return;
  }
  g_SandboxAiReleased = true;
  uint32_t restored = 0;
  if (g_SandboxSettings.peace) {
    g_GameFactionRuntimeImage.tail.relationUiFlags = static_cast<GameRelationUiFlags>(g_SandboxSavedRelationUiFlags);
    for (uint32_t first = 1; first <= 7; first++) {
      if (!Sandbox_FactionActive(first)) continue;
      for (uint32_t second = first + 1; second <= 7; second++) {
        if (!Sandbox_FactionActive(second)) continue;
        const uint32_t firstToward = g_SandboxSavedRelations[first] >> ((second * 4) & 31) & FACTION_RELATION_STATE_MASK;
        const uint32_t secondToward = g_SandboxSavedRelations[second] >> ((first * 4) & 31) & FACTION_RELATION_STATE_MASK;
        if (firstToward == Sandbox_RelationState(first,second) && secondToward == Sandbox_RelationState(second,first)) continue;
        GameFactionRuntime_ApplyPairwiseRelationTransition(32,32,(FactionRelationStateNibble)firstToward,
                                                           (FactionRelationStateNibble)secondToward,
                                                           (FactionRuntimeIndex)first,(FactionRuntimeIndex)second);
        restored++;
      }
    }
  }
  Thandor_Log("Sandkasten: KI spielt ab jetzt (Strg+Alt+L), %u Beziehungen wie vor dem Frieden",restored);
  Sandbox_ShowMessage("Sandkasten: die KI spielt jetzt.");
}

void Sandbox_ReleaseAi()
{
  if (!Sandbox_Active() || g_SandboxAiReleased) {
    return;
  }
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PAUSED)) {
    Sandbox_ReleaseAiNow();
  }
  else {
    g_SandboxAiReleaseRequested = true;
  }
}

void Sandbox_RequestMapImage()
{
  if (!Sandbox_Active()) {
    return;
  }
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_PAUSED)) {
    Sandbox_WriteMapImageNow();
  }
  else {
    g_SandboxMapImageRequested = true;
  }
}

bool Sandbox_RanThisSession()
{
  return g_SandboxRanThisSession;
}

/* The user's wish of 22.11.2026: the normal save is the fallback for Ctrl+Alt+K (on his Windows the keys did not
   arrive) - a sandbox game is still never saved, but saving writes the map image instead. */
void Sandbox_NoteSaveRefused()
{
  if (!Sandbox_Active()) {
    Sandbox_ShowMessage("Sandkasten: kein Speichern.");
    return;
  }
  Sandbox_WriteMapImageNow();
}

void Sandbox_OnSimulationStep()
{
  if (!Sandbox_Active()) {
    return;
  }
  g_SandboxRanThisSession = true;
  if (!g_SandboxSetupDone) {
    g_SandboxSetupDone = true;
    uint32_t technologies = g_SandboxSettings.researchAll ? Sandbox_UnlockAllTechnologies() : 0;
    uint32_t pairs = g_SandboxSettings.peace ? Sandbox_MakePeace() : 0;
    Thandor_Log("Sandkasten: %u Forschungen freigeschaltet, %u Paare befreundet",technologies,pairs);
    Sandbox_ShowMessage("Strg+Alt: P = Partei, K = Abbild, L = KI spielt");
  }
  if (g_SandboxSwitchRequested) {
    g_SandboxSwitchRequested = false;
    Sandbox_SwitchFactionNow();
  }
  if (g_SandboxMapImageRequested) {
    g_SandboxMapImageRequested = false;
    Sandbox_WriteMapImageNow();
  }
  if (g_SandboxAiReleaseRequested) {
    g_SandboxAiReleaseRequested = false;
    Sandbox_ReleaseAiNow();
  }
  if (g_SandboxSettings.infiniteResources && !g_SandboxAiReleased) {
    for (uint32_t factionIndex = 1; factionIndex <= 7; factionIndex++) {
      if (!Sandbox_FactionActive(factionIndex)) continue;
      GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
      if (record->xeniteCurrentQ4 < SANDBOX_STOCK_Q4) record->xeniteCurrentQ4 = SANDBOX_STOCK_Q4;
      if (record->tritiumCurrentQ4 < SANDBOX_STOCK_Q4 || record->tritiumCurrentQ4 > 2 * SANDBOX_STOCK_Q4) {
        record->tritiumCurrentQ4 = SANDBOX_STOCK_Q4;
      }
    }
  }
}

uint32_t Sandbox_EnergySupplyQ4()
{
  return SANDBOX_ENERGY_SUPPLY_Q4;
}
