/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/gameplay/ai/map_sites.cpp
 *
 * Improved AI (version 17): the sites of a map from ki-plaetze/<level>.txt, see map_sites.h.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <queue>
#include <unordered_map>
#include <vector>
#include <sys/stat.h>
#include <thandor/gameplay/ai/map_sites.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/assets/scenario/custom_maps.h>
#include <thandor/platform/process/helper_process.h>

/* ---------------------------------------------------------------------------------------------------------------- */
/* Data of the level                                                                                                */

static constexpr int AI_MAP_SITES_ROW_CELLS = 16;
/* route distances are kept in Q12 / 16 (16 bits reach 16 fields) */
static constexpr int AI_MAP_SITES_DISTANCE_SHIFT = 4;
static constexpr uint16_t AI_MAP_SITES_FAR = 0xffff;
/* the widest vehicle (GLT-3 Hornisse, 1.3 fields): this much stays free on both sides of a route line */
static constexpr int64_t AI_MAP_SITES_STRIP_Q12 = 13 * (int64_t)Q12_ONE / 10;
/* buildings other than towers keep this far (plus their footprint) from a chosen wall row */
static constexpr int64_t AI_MAP_SITES_WALL_EDGE_Q12 = 6 * (int64_t)Q12_ONE / 5;
/* v17h: distance of a silo or tank to the rows of every narrow place and to the own wall pieces (first pass; 5/6 and
   2/3 of it in the later ones) */
static constexpr int64_t AI_MAP_SITES_STORAGE_KEEP_Q12 = 3 * (int64_t)Q12_ONE;
/* a wall row belongs to a base when its crossing is this near to one of the faction's buildings (Manhattan) and
   at least this far from the middle of the base */
static constexpr int64_t AI_MAP_SITES_ROW_REACH_Q12 = 7 * (int64_t)Q12_ONE;
static constexpr int64_t AI_MAP_SITES_ROW_CORE_Q12 = 7 * (int64_t)Q12_ONE / 2;
/* two rows of the same narrow place keep this far apart (room for towers between them) */
static constexpr int64_t AI_MAP_SITES_ROW_SPACING_Q12 = 5 * (int64_t)Q12_ONE / 2;
/* a wall piece counts as standing on a row cell within this distance */
static constexpr int64_t AI_MAP_SITES_PIECE_Q12 = 45 * (int64_t)Q12_ONE / 100;
static constexpr uint32_t AI_MAP_SITES_PLAN_INTERVAL_TICKS = 20 * 20;

struct AiMapWallRow {
  uint32_t crossing; /* cell index where the row crosses the route */
  uint32_t cells[AI_MAP_SITES_ROW_CELLS];
  uint8_t cellCount;
  int32_t primary;   /* the map's own row of this narrow place (its own index for such a row) */
};

struct AiMapPoint {
  Q12 x;
  Q12 y;
  uint32_t value; /* walls: asset id, towers: footprint radius */
};

struct AiMapFactionWalls {
  std::vector<uint8_t> primaryPlanned;
  std::vector<int32_t> chosen;
  uint32_t planTick;
  bool everPlanned;
};

static bool s_loadPending = false;
static bool s_loaded = false;
static FieldGridAsset *s_grid = nullptr;
static uint32_t s_cellCount = 0;
static std::unordered_map<uint64_t,uint32_t> s_cellByPosition;
static std::vector<uint16_t> s_routeDistance[8]; /* 0: routes between the bases, 1..7: the faction's deposit routes */
static std::vector<AiMapWallRow> s_rows;
static uint32_t s_primaryCount = 0;
static std::vector<std::vector<int32_t>> s_rowsOfPrimary;
static std::vector<uint32_t> s_towerSites;
static std::vector<uint32_t> s_depositRouteCells[8];
static std::vector<uint8_t> s_depositRouteMark[8];
static AiMapFactionWalls s_walls[8];
/* v17j: cells within AI_MAP_SITES_NARROW_Q12 of a wall row of a narrow place (AiMapSites_InNarrowPlace) */
static std::vector<uint8_t> s_narrow;
static constexpr int64_t AI_MAP_SITES_NARROW_Q12 = 5 * (int64_t)Q12_ONE / 2;

/* the planning faction */
static FactionRuntimeIndex s_faction = 0;
static WorldRuntimeContext *s_world = nullptr;
static std::vector<AiMapPoint> s_ownWalls;
static std::vector<AiMapPoint> s_ownStorage; /* v17h: own silos and tanks */
static bool s_storageBridge = false;         /* v17h: a storage building of the bridge rule is being placed */
static std::vector<AiMapPoint> s_ownTowers;
static std::vector<AiMapPoint> s_ownBuildings;

/* v17n: the route network between the bases ("weg" and its detours "wegalt") as a graph of field cells, for the
   split routes of an attack group (AiMapSites_AlternativeRoutes) */
struct AiMapRouteEdge {
  uint32_t to;        /* node */
  uint32_t edge;      /* index into s_routeEdgeLength */
};
static std::vector<uint32_t> s_routeNodeCell;
static std::unordered_map<uint32_t,uint32_t> s_routeNodeOfCell;
static std::vector<std::vector<AiMapRouteEdge>> s_routeAdjacency;
static std::vector<int64_t> s_routeEdgeLength;

static uint64_t AiMapSites_Key(Q12 x,Q12 y)
{
  return ((uint64_t)(uint32_t)x << 32) | (uint32_t)y;
}

static int64_t AiMapSites_Distance(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  const double dx = (double)ax - bx;
  const double dy = (double)ay - by;
  return (int64_t)sqrt(dx * dx + dy * dy);
}

static int64_t AiMapSites_Manhattan(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  int64_t dx = (int64_t)ax - bx;
  int64_t dy = (int64_t)ay - by;
  return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

static uint32_t AiMapSites_Mix(uint32_t a,uint32_t b,uint32_t c,uint32_t d)
{
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 0x165667B1u) * 0xC2B2AE35u ^
               (d + 0x27D4EB2Fu) * 0x2545F491u;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return h;
}

/* The cell of a position from the file: the exact cell, else the nearest one (the file was made from the same
   level, so the search only runs for a file that does not belong to it). */
static bool AiMapSites_CellAt(Q12 x,Q12 y,uint32_t *outCell,uint32_t *misses)
{
  auto found = s_cellByPosition.find(AiMapSites_Key(x,y));
  if (found != s_cellByPosition.end()) {
    *outCell = found->second;
    return true;
  }
  (*misses)++;
  int64_t best = (int64_t)Q12_ONE; /* farther than one field: not this level */
  bool any = false;
  const FieldGridCell *cell = s_grid->cells;
  for (uint32_t i = 0; i < s_cellCount; i++, cell++) {
    const int64_t distance = AiMapSites_Manhattan(x,y,cell->worldX,cell->worldY);
    if (distance < best) {
      best = distance;
      *outCell = i;
      any = true;
    }
  }
  return any;
}

/* Marks the distance to the route cell `cell` in the field of route class `kind` (a window of 5 fields around it). */
static void AiMapSites_SpreadRouteCell(int kind,uint32_t cell)
{
  std::vector<uint16_t> &field = s_routeDistance[kind];
  if (field[cell] == 0) {
    return; /* already a route cell of this class */
  }
  const int width = (int)s_grid->gridWidth;
  const int height = (int)s_grid->gridHeight;
  const int column = (int)(cell % (uint32_t)width);
  const int row = (int)(cell / (uint32_t)width);
  const FieldGridCell *centre = &s_grid->cells[cell];
  static constexpr int WINDOW = 11;
  for (int r = row - WINDOW; r <= row + WINDOW; r++) {
    if (r < 0 || r >= height) continue;
    for (int c = column - WINDOW; c <= column + WINDOW; c++) {
      if (c < 0 || c >= width) continue;
      const uint32_t index = (uint32_t)(r * width + c);
      const FieldGridCell *other = &s_grid->cells[index];
      int64_t distance = AiMapSites_Distance(centre->worldX,centre->worldY,other->worldX,other->worldY) >>
                         AI_MAP_SITES_DISTANCE_SHIFT;
      if (distance > 0xfffe) distance = 0xfffe;
      if ((uint16_t)distance < field[index]) field[index] = (uint16_t)distance;
    }
  }
}

/* v17n: the node of a route cell (a new node on first sight) */
static uint32_t AiMapSites_RouteNode(uint32_t cell)
{
  auto found = s_routeNodeOfCell.find(cell);
  if (found != s_routeNodeOfCell.end()) {
    return found->second;
  }
  const uint32_t node = (uint32_t)s_routeNodeCell.size();
  s_routeNodeCell.push_back(cell);
  s_routeAdjacency.emplace_back();
  s_routeNodeOfCell[cell] = node;
  return node;
}

/* v17n: an edge of the route network in both directions */
static void AiMapSites_AddRouteEdge(uint32_t cellA,uint32_t cellB)
{
  if (cellA == cellB) {
    return;
  }
  const uint32_t a = AiMapSites_RouteNode(cellA);
  const uint32_t b = AiMapSites_RouteNode(cellB);
  for (const AiMapRouteEdge &edge : s_routeAdjacency[a]) {
    if (edge.to == b) return;
  }
  const FieldGridCell &ca = s_grid->cells[cellA];
  const FieldGridCell &cb = s_grid->cells[cellB];
  const uint32_t index = (uint32_t)s_routeEdgeLength.size();
  s_routeEdgeLength.push_back(std::max<int64_t>(1,AiMapSites_Distance(ca.worldX,ca.worldY,cb.worldX,cb.worldY)));
  s_routeAdjacency[a].push_back({b,index});
  s_routeAdjacency[b].push_back({a,index});
}

/* File name of the level: the level's base name in small letters, everything but a-z, 0-9 and _ becomes _. */
static bool AiMapSites_LevelFileName(char *out,size_t size)
{
  InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  if (storage == nullptr || size < 2) {
    return false;
  }
  const uint16_t *name = (storage->levelImage).header.levelFileNameUtf16;
  int start = 0;
  int length = 0;
  for (int i = 0; i < 56 && name[i] != 0; i++) {
    length = i + 1;
    if (name[i] == '\\' || name[i] == '/') start = i + 1;
  }
  size_t used = 0;
  for (int i = start; i < length && used + 1 < size; i++) {
    uint16_t character = name[i];
    if (character == '.') break;
    if (character >= 'A' && character <= 'Z') character = (uint16_t)(character - 'A' + 'a');
    const bool plain = (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ||
                       character == '_';
    out[used++] = plain ? (char)character : '_';
  }
  out[used] = 0;
  return used != 0;
}

bool AiMapSites_LevelFileNameOf(char *out,size_t size)
{
  return AiMapSites_LevelFileName(out,size);
}

static void AiMapSites_Clear()
{
  s_loaded = false;
  s_grid = nullptr;
  s_cellCount = 0;
  s_cellByPosition.clear();
  for (auto &field : s_routeDistance) field.clear();
  s_rows.clear();
  s_primaryCount = 0;
  s_rowsOfPrimary.clear();
  s_towerSites.clear();
  s_narrow.clear();
  s_routeNodeCell.clear();
  s_routeNodeOfCell.clear();
  s_routeAdjacency.clear();
  s_routeEdgeLength.clear();
  for (auto &cells : s_depositRouteCells) cells.clear();
  for (auto &mark : s_depositRouteMark) mark.clear();
  for (auto &walls : s_walls) {
    walls.primaryPlanned.clear();
    walls.chosen.clear();
    walls.planTick = 0;
    walls.everPlanned = false;
  }
}

static bool AiMapSites_ReadRow(char *cursor,uint32_t *misses,AiMapWallRow *row)
{
  const Q12 crossingX = (Q12)strtol(cursor,&cursor,10);
  const Q12 crossingY = (Q12)strtol(cursor,&cursor,10);
  long count = strtol(cursor,&cursor,10);
  if (count < 1 || !AiMapSites_CellAt(crossingX,crossingY,&row->crossing,misses)) {
    return false;
  }
  row->cellCount = 0;
  for (long i = 0; i < count; i++) {
    const Q12 x = (Q12)strtol(cursor,&cursor,10);
    const Q12 y = (Q12)strtol(cursor,&cursor,10);
    uint32_t cell;
    if (row->cellCount < AI_MAP_SITES_ROW_CELLS && AiMapSites_CellAt(x,y,&cell,misses)) {
      row->cells[row->cellCount++] = cell;
    }
  }
  return row->cellCount != 0;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* v17n: the file of a map that has none (a map of the map editor in maps\) is computed by ki_plaetze.exe (Ed's route
   planner, tools/ki-plaetze) next to thandor.exe, in the background; the AI builds without it until it is there.   */

enum AiMapSitesGeneration { AI_MAP_SITES_GENERATION_NONE, AI_MAP_SITES_GENERATION_RUNNING,
                            AI_MAP_SITES_GENERATION_DONE };
static AiMapSitesGeneration s_generation = AI_MAP_SITES_GENERATION_NONE;
static uint32_t s_generationStartMs = 0;
static constexpr uint32_t AI_MAP_SITES_GENERATION_TIMEOUT_MS = 180000;
static void *s_generationProcess = nullptr;

/* The level path the tool reads: maps\<name>.thmap for a map of the map editor, else level\...\<name>.lev; and
   whether it is a map editor map. False when the level has no name. */
static bool AiMapSites_ToolLevelPath(char *out,size_t size,bool *outCustom)
{
  InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  if (storage == nullptr || size < 16) {
    return false;
  }
  const uint16_t *name = (storage->levelImage).header.levelFileNameUtf16;
  *outCustom = CustomMaps_IsCustomIdentifier(name);
  size_t used = 0;
  for (int i = 0; i < 56 && name[i] != 0 && used + 8 < size; i++) {
    if (name[i] == '.') break;
    if (name[i] > 0x7E || name[i] < 0x20) return false; /* the tool takes a plain path */
    out[used++] = (name[i] == '/') ? '\\' : (char)name[i];
  }
  if (used == 0) {
    return false;
  }
  snprintf(out + used,size - used,"%s",*outCustom ? ".thmap" : ".lev");
  return true;
}

/* Starts ki_plaetze.exe for the level when there is no file for it (or the map editor map is newer than its file).
   True while it runs (the caller tries again at the next planning pass). */
static bool AiMapSites_GenerationPending(const char *filePath)
{
  if (s_generation == AI_MAP_SITES_GENERATION_RUNNING) {
    int code = 1;
    const int state = HelperProcess_Poll(s_generationProcess,&code);
    const uint32_t elapsed = HelperProcess_Milliseconds() - s_generationStartMs;
    if (state == 0 && elapsed < AI_MAP_SITES_GENERATION_TIMEOUT_MS) {
      return true;
    }
    if (state == 0) {
      HelperProcess_Kill(s_generationProcess);
      Thandor_Log("KI-Plaetze: ki_plaetze.exe nach %u s abgebrochen",elapsed / 1000);
    }
    else {
      Thandor_Log("KI-Plaetze: ki_plaetze.exe fertig nach %.1f s (Code %d)",elapsed / 1000.0,code);
    }
    HelperProcess_Release(s_generationProcess);
    s_generationProcess = nullptr;
    s_generation = AI_MAP_SITES_GENERATION_DONE;
    return false;
  }
  if (s_generation == AI_MAP_SITES_GENERATION_DONE) {
    return false; /* one try per session */
  }
  s_generation = AI_MAP_SITES_GENERATION_DONE;
  char levelPath[160];
  bool custom = false;
  if (!AiMapSites_ToolLevelPath(levelPath,sizeof levelPath,&custom)) {
    return false;
  }
  struct stat fileState;
  const bool haveFile = stat(filePath,&fileState) == 0;
  if (haveFile) {
    /* a map editor map that was saved again after its file was computed */
    struct stat mapState;
    if (!custom || stat(levelPath,&mapState) != 0 || mapState.st_mtime <= fileState.st_mtime) {
      return false;
    }
  }
  struct stat toolState;
  if (stat("ki_plaetze.exe",&toolState) != 0) {
    Thandor_Log("KI-Plaetze: keine Datei %s und kein ki_plaetze.exe neben thandor.exe",filePath);
    return false;
  }
  HelperProcess_CreateDirectory("ki-plaetze");
  char commandLine[512];
  snprintf(commandLine,sizeof commandLine,"\"ki_plaetze.exe\" \"%s\" \".\" \"%s\" --spiel",filePath,levelPath);
  if (!HelperProcess_Start("ki_plaetze.exe",commandLine,&s_generationProcess)) {
    Thandor_Log("KI-Plaetze: ki_plaetze.exe startet nicht, die KI baut ohne Wege");
    return false;
  }
  s_generationStartMs = HelperProcess_Milliseconds();
  s_generation = AI_MAP_SITES_GENERATION_RUNNING;
  Thandor_Log("KI-Plaetze: %s fuer %s, berechne die Wege mit ki_plaetze.exe (Eds Wegeplanung) im Hintergrund",
              haveFile ? "Karte neuer als ihre Datei" : "keine Datei",levelPath);
  return true;
}

static void AiMapSites_Load(WorldRuntimeContext *worldRuntime)
{
  AiMapSites_Clear();
  if (!AiImproved_IsActive() || worldRuntime == nullptr || worldRuntime->fieldGrid == nullptr) {
    return;
  }
  char name[64];
  if (!AiMapSites_LevelFileName(name,sizeof name)) {
    return;
  }
  char path[128];
  snprintf(path,sizeof path,"ki-plaetze/%s.txt",name);
  /* v17n: no file yet: computed in the background, read at a later planning pass */
  if (AiMapSites_GenerationPending(path)) {
    s_loadPending = true;
    return;
  }
  FILE *file = fopen(path,"rb");
  if (file == nullptr) {
    Thandor_Log("KI-Plaetze: keine Datei %s, die KI baut ohne Wege und Mauerreihen wie bisher",path);
    return;
  }
  s_grid = worldRuntime->fieldGrid;
  s_cellCount = s_grid->gridWidth * s_grid->gridHeight;
  s_cellByPosition.reserve(s_cellCount * 2);
  for (uint32_t i = 0; i < s_cellCount; i++) {
    s_cellByPosition[AiMapSites_Key(s_grid->cells[i].worldX,s_grid->cells[i].worldY)] = i;
  }
  for (auto &field : s_routeDistance) field.assign(s_cellCount,AI_MAP_SITES_FAR);
  for (auto &mark : s_depositRouteMark) mark.assign(s_cellCount,0);
  std::vector<AiMapWallRow> variants;
  uint32_t misses = 0;
  uint32_t routeEdges = 0;
  uint32_t detourEdges = 0;
  static char line[4096];
  while (fgets(line,sizeof line,file) != nullptr) {
    char *cursor = line;
    while (*cursor == ' ') cursor++;
    char *word = cursor;
    while (*cursor != 0 && *cursor != ' ' && *cursor != '\r' && *cursor != '\n') cursor++;
    if (*cursor == 0) continue;
    *cursor++ = 0;
    if (strcmp(word,"wegalt") == 0) {
      /* v17n: a detour of the routes between the bases, only for the split routes */
      const Q12 x1 = (Q12)strtol(cursor,&cursor,10);
      const Q12 y1 = (Q12)strtol(cursor,&cursor,10);
      const Q12 x2 = (Q12)strtol(cursor,&cursor,10);
      const Q12 y2 = (Q12)strtol(cursor,&cursor,10);
      uint32_t a;
      uint32_t b;
      if (AiMapSites_CellAt(x1,y1,&a,&misses) && AiMapSites_CellAt(x2,y2,&b,&misses)) {
        AiMapSites_AddRouteEdge(a,b);
        detourEdges++;
      }
    }
    else if (strcmp(word,"weg") == 0 || strcmp(word,"quellweg") == 0) {
      const Q12 x1 = (Q12)strtol(cursor,&cursor,10);
      const Q12 y1 = (Q12)strtol(cursor,&cursor,10);
      const Q12 x2 = (Q12)strtol(cursor,&cursor,10);
      const Q12 y2 = (Q12)strtol(cursor,&cursor,10);
      const long first = strtol(cursor,&cursor,10);
      const long second = (word[0] == 'q') ? strtol(cursor,&cursor,10) : 0;
      uint32_t a;
      uint32_t b;
      if (!AiMapSites_CellAt(x1,y1,&a,&misses) || !AiMapSites_CellAt(x2,y2,&b,&misses)) continue;
      routeEdges++;
      if (word[0] == 'w') {
        AiMapSites_SpreadRouteCell(0,a);
        AiMapSites_SpreadRouteCell(0,b);
        AiMapSites_AddRouteEdge(a,b);
      }
      else {
        /* the faction's own way to its deposits (not the detours) */
        for (int faction = 1; faction <= 7; faction++) {
          if (((first | second) & (1L << (faction - 1))) != 0) {
            for (uint32_t cell : {a,b}) {
              if (s_depositRouteMark[faction][cell] == 0) {
                s_depositRouteMark[faction][cell] = 1;
                s_depositRouteCells[faction].push_back(cell);
              }
            }
          }
          if ((first & (1L << (faction - 1))) == 0) continue;
          AiMapSites_SpreadRouteCell(faction,a);
          AiMapSites_SpreadRouteCell(faction,b);
        }
      }
    }
    else if (strcmp(word,"mauer") == 0) {
      AiMapWallRow row;
      if (AiMapSites_ReadRow(cursor,&misses,&row)) {
        row.primary = (int32_t)s_rows.size();
        s_rows.push_back(row);
      }
      else {
        /* keeps the numbering of the file for the rows that follow */
        row.cellCount = 0;
        row.crossing = 0;
        row.primary = (int32_t)s_rows.size();
        s_rows.push_back(row);
      }
    }
    else if (strcmp(word,"mauerwahl") == 0) {
      AiMapWallRow row;
      const long primary = strtol(cursor,&cursor,10);
      if (primary >= 0 && AiMapSites_ReadRow(cursor,&misses,&row)) {
        row.primary = (int32_t)primary;
        variants.push_back(row);
      }
    }
    else if (strcmp(word,"turm") == 0) {
      const Q12 x = (Q12)strtol(cursor,&cursor,10);
      const Q12 y = (Q12)strtol(cursor,&cursor,10);
      uint32_t cell;
      if (AiMapSites_CellAt(x,y,&cell,&misses)) s_towerSites.push_back(cell);
    }
  }
  fclose(file);
  s_primaryCount = (uint32_t)s_rows.size();
  s_rowsOfPrimary.assign(s_primaryCount,std::vector<int32_t>());
  for (uint32_t i = 0; i < s_primaryCount; i++) {
    if (s_rows[i].cellCount != 0) s_rowsOfPrimary[i].push_back((int32_t)i);
  }
  for (const AiMapWallRow &row : variants) {
    if ((uint32_t)row.primary >= s_primaryCount) continue;
    s_rowsOfPrimary[(uint32_t)row.primary].push_back((int32_t)s_rows.size());
    s_rows.push_back(row);
  }
  for (auto &walls : s_walls) walls.primaryPlanned.assign(s_primaryCount,0);
  /* v17j: the narrow places as an area: every cell near a cell of one of their wall rows */
  s_narrow.assign(s_cellCount,0);
  {
    const int width = (int)s_grid->gridWidth;
    const int height = (int)s_grid->gridHeight;
    uint32_t narrowCells = 0;
    for (const AiMapWallRow &row : s_rows) {
      for (uint8_t k = 0; k < row.cellCount; k++) {
        const uint32_t centre = row.cells[k];
        if (centre >= s_cellCount) continue;
        const FieldGridCell &centreCell = s_grid->cells[centre];
        const int centreColumn = (int)(centre % (uint32_t)width);
        const int centreRow = (int)(centre / (uint32_t)width);
        for (int r = centreRow - 4; r <= centreRow + 4; r++) {
          if (r < 0 || r >= height) continue;
          for (int c = centreColumn - 7; c <= centreColumn + 7; c++) {
            if (c < 0 || c >= width) continue;
            const uint32_t index = (uint32_t)(r * width + c);
            if (s_narrow[index] != 0) continue;
            const FieldGridCell &cell = s_grid->cells[index];
            if (AiMapSites_Distance(cell.worldX,cell.worldY,centreCell.worldX,centreCell.worldY) >
                AI_MAP_SITES_NARROW_Q12) continue;
            s_narrow[index] = 1;
            narrowCells++;
          }
        }
      }
    }
    Thandor_Log("KI-Plaetze: %u Felder gelten als Engstelle (Abstand halten)",narrowCells);
  }
  s_loaded = true;
  Thandor_Log("KI-Plaetze: %s gelesen: %u Wegstuecke, %u Umwegstuecke (Wegenetz %u Knoten), %u Mauerreihen "
              "(%u mit Auswahl), %u Turmplaetze%s",path,routeEdges,detourEdges,(unsigned)s_routeNodeCell.size(),
              s_primaryCount,(unsigned)variants.size(),(unsigned)s_towerSites.size(),
              misses != 0 ? ", einige Stellen passen nicht genau zur Karte" : "");
}

void AiMapSites_OnSessionStart()
{
  AiMapSites_Clear();
  s_loadPending = true;
  if (s_generationProcess != nullptr) {
    /* still running from the last map: let it finish its own file, but do not wait for it */
    HelperProcess_Release(s_generationProcess);
    s_generationProcess = nullptr;
  }
  s_generation = AI_MAP_SITES_GENERATION_NONE;
}

bool AiMapSites_Loaded()
{
  return s_loaded;
}

bool AiMapSites_InNarrowPlace(Q12 worldX,Q12 worldY)
{
  if (!s_loaded || s_grid == nullptr || s_narrow.size() != s_cellCount) {
    return false;
  }
  /* world -> field grid coordinate (as editor_tools.cpp: column skewed by half the row) */
  const int64_t scaledY = (int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20;
  const int64_t halfRowQ12 = scaledY >> 21;
  const int64_t columnQ12 = (((int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20) >> 20) - halfRowQ12;
  const int64_t rowQ12 = halfRowQ12 * 2;
  const int64_t column = (columnQ12 + Q12_ONE / 2) >> 12;
  const int64_t row = (rowQ12 + Q12_ONE / 2) >> 12;
  if (column < 0 || row < 0 || column >= (int64_t)s_grid->gridWidth || row >= (int64_t)s_grid->gridHeight) {
    return false;
  }
  return s_narrow[(size_t)(row * s_grid->gridWidth + column)] != 0;
}

const std::vector<uint32_t> *AiMapSites_DepositRouteCells(FactionRuntimeIndex factionIndex,const FieldGridAsset *grid)
{
  if (!s_loaded || grid == nullptr || grid != s_grid || factionIndex < 1 || factionIndex > 7 ||
      s_depositRouteCells[factionIndex].empty()) {
    return nullptr;
  }
  return &s_depositRouteCells[factionIndex];
}

void AiMapSites_BeginFaction(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (s_loadPending) {
    s_loadPending = false;
    /* v17k: ki.ini "kartendatei = aus" - the AI builds without the map file (as on a map that has none) */
    if (!AiImproved_IsActive() || AiImproved_Module(AI_MODULE_MAP_FILE)) {
      AiMapSites_Load(worldRuntime);
    }
    else {
      Thandor_Log("KI-Plaetze: Kartendatei abgeschaltet (ki.ini kartendatei = aus)");
    }
  }
  s_faction = factionIndex;
  s_world = worldRuntime;
  s_ownWalls.clear();
  s_ownStorage.clear();
  s_ownTowers.clear();
  s_ownBuildings.clear();
  if (!s_loaded || worldRuntime == nullptr || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  if (worldRuntime->fieldGrid != s_grid) {
    /* another field than the one the file was read for: do without the sites */
    AiMapSites_Clear();
    return;
  }
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *modelRuntime = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *ownerArmy = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (ownerArmy == nullptr || ownerArmy->factionIndex != factionIndex) continue;
    ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
    if (Any(modelRuntime->classState.stateFlags &
            (ARMY_RUNTIME_FLAG_DESTROYED | ARMY_MODEL_STATE_DISMANTLING | ARMY_MODEL_STATE_DISMANTLED))) continue;
    /* every wall piece counts, whether or not it is the root model of its army and although it moves (it lowers
       for the own units): in the run of 15.11.2026 the pieces were missed and the same places walled up again and
       again (Massiver Angriff, faction 5: four pieces on 48/-15) */
    if (definition->runtimeClassId == MODEL_RUNTIME_CLASS_23) {
      ModelRuntimeNode *wallNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
      if (wallNode != nullptr) {
        AiMapPoint wall;
        wall.x = (wallNode->worldTransform).translation.x;
        wall.y = (wallNode->worldTransform).translation.y;
        wall.value = (uint32_t)ownerArmy->armyAssetId;
        s_ownWalls.push_back(wall);
      }
      continue;
    }
    if (definition->accelerationPerTick != 0 || definition->runtimeClassId == MODEL_RUNTIME_CLASS_00 ||
        definition->runtimeClassId == MODEL_RUNTIME_CLASS_12) continue;
    ModelRuntimeNode *modelNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
    if (modelNode == nullptr || modelRuntime != ownerArmy->modelRuntimeOrSavedOffset.modelRuntime) continue;
    AiMapPoint point;
    point.x = (modelNode->worldTransform).translation.x;
    point.y = (modelNode->worldTransform).translation.y;
    const uint32_t assetId = (uint32_t)ownerArmy->armyAssetId;
    if (assetId == (uint32_t)ARM_0331_BUILDING_MDL0308 || assetId == (uint32_t)ARM_0333_BUILDING_MDL0307) {
      AiMapPoint storagePoint = point;
      storagePoint.value = definition->footprintRadius;
      s_ownStorage.push_back(storagePoint);
    }
    if (definition->runtimeClassId == MODEL_RUNTIME_CLASS_23) {
      point.value = assetId;
      s_ownWalls.push_back(point);
    }
    else if (assetId >= (uint32_t)ARM_0340_BUILDING_MDL0314 && assetId < (uint32_t)ARM_0380_BUILDING_MDL0329) {
      point.value = definition->footprintRadius;
      s_ownTowers.push_back(point);
    }
    else if (assetId >= (uint32_t)ARM_0300_BUILDING_MDL0301 && definition->supportRadius > 0) {
      point.value = definition->footprintRadius;
      s_ownBuildings.push_back(point);
    }
  }
}

static int64_t AiMapSites_RouteClearance(uint32_t cell,FactionRuntimeIndex factionIndex)
{
  uint16_t distance = s_routeDistance[0][cell];
  if (factionIndex >= 1 && factionIndex <= 7 && s_routeDistance[factionIndex][cell] < distance) {
    distance = s_routeDistance[factionIndex][cell];
  }
  return distance == AI_MAP_SITES_FAR ? INT64_MAX : (int64_t)distance << AI_MAP_SITES_DISTANCE_SHIFT;
}

int64_t AiMapSites_RouteDistanceAt(Q12 worldX,Q12 worldY,FactionRuntimeIndex factionIndex)
{
  if (!s_loaded) {
    return INT64_MAX;
  }
  auto found = s_cellByPosition.find(AiMapSites_Key(worldX,worldY));
  return found == s_cellByPosition.end() ? INT64_MAX : AiMapSites_RouteClearance(found->second,factionIndex);
}

bool AiMapSites_NearestRoutePoint(Q12 worldX,Q12 worldY,FactionRuntimeIndex factionIndex,int64_t reachQ12,Q12 *outX,
                                  Q12 *outY)
{
  if (!s_loaded) {
    return false;
  }
  int64_t best = reachQ12;
  bool found = false;
  for (uint32_t i = 0; i < s_cellCount; i++) {
    const FieldGridCell *cell = &s_grid->cells[i];
    if (llabs((int64_t)cell->worldX - worldX) > best || llabs((int64_t)cell->worldY - worldY) > best) continue;
    if (AiMapSites_RouteClearance(i,factionIndex) > (int64_t)Q12_ONE / 2) continue;
    const int64_t distance = AiMapSites_Distance(worldX,worldY,cell->worldX,cell->worldY);
    if (distance <= best) {
      best = distance;
      *outX = cell->worldX;
      *outY = cell->worldY;
      found = true;
    }
  }
  return found;
}

static ModelDefinition *AiMapSites_AssetDefinition(PckArmyAssetIdCatalog armyAssetId)
{
  ArmyAssetRecordPrefix *armyAsset;
  if (ArmyAssetRegistry_FindById(armyAssetId,&armyAsset) != 0) {
    return nullptr;
  }
  return reinterpret_cast<ModelDefinition *>(ModelDefinitionRegistry_FindById(
       Thandor_U32ToPointer<AiLinkedDefinitionListView>(armyAsset->rootNodeOffsetOrPointer)->definitionIds[0])); /* 32-bit format field */
}

bool AiMapSites_BuildingAllowed(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY,int pass)
{
  if (!s_loaded || !AiImproved_IsActive()) {
    return true;
  }
  const uint32_t assetId = (uint32_t)armyAssetId;
  /* v17g: a storage building keeps off the wall rows in every pass, also in the last one without rules (the user's
     game of 16.11.2026: tanks of the storage bridge stood between the walls - runs of 16.11.2026: factions 1 and 3
     put their bridge tanks into their own wall rows at 65..69/-44 and 18..23/-7..-11) */
  const bool storage = assetId == (uint32_t)ARM_0331_BUILDING_MDL0308 || assetId == (uint32_t)ARM_0333_BUILDING_MDL0307;
  if (pass >= 2 && !storage) {
    return true;
  }
  if (assetId == (uint32_t)ARM_0330_BUILDING_MDL0303 || assetId == (uint32_t)ARM_0332_BUILDING_MDL0302 ||
      (assetId >= (uint32_t)ARM_0380_BUILDING_MDL0329 && assetId < (uint32_t)ARM_0390_BUILDING_MDL0321)) {
    return true;
  }
  auto found = s_cellByPosition.find(AiMapSites_Key(worldX,worldY));
  if (found == s_cellByPosition.end()) {
    return true;
  }
  ModelDefinition *definition = AiMapSites_AssetDefinition(armyAssetId);
  const int64_t radius = definition != nullptr ? (int64_t)definition->footprintRadius : 0;
  const int64_t strip = (pass == 0) ? AI_MAP_SITES_STRIP_Q12 : AI_MAP_SITES_STRIP_Q12 / 2;
  if (pass < 2 && AiMapSites_RouteClearance(found->second,s_faction) < radius + strip) {
    return false;
  }
  const bool tower = assetId >= (uint32_t)ARM_0340_BUILDING_MDL0314 && assetId < (uint32_t)ARM_0380_BUILDING_MDL0329;
  /* v17h: storage keeps clear of every narrow place, not only of the rows already chosen, and of the own wall pieces
     standing. The user's game of 16.11.2026 (Massiver Angriff, picture 2): the first tank came at 0:16-0:31, the walls
     were planned at 5:55 and put two fields beside it (P2 tank 71/-26, barriers 71/-28 and 72/-29; P5 tank 52/-12,
     barriers 52/-15), so the tank stood between the walls. The user puts tanks next to the pump and silos next to the
     mine, inside the base. A tank of the bridge rule is left out: it has to stand toward its deposit (without it
     faction 5 of Massiver Angriff never reached its first mine at 52/-12, test run of 16.11.2026); the wall planner
     keeps its rows away from it instead (AiMapSites_PlanWalls). */
  if (storage && !s_storageBridge && s_faction >= 1 && s_faction <= 7) {
    const int64_t keep = radius + ((pass == 0) ? AI_MAP_SITES_STORAGE_KEEP_Q12 :
                                   (pass == 1) ? AI_MAP_SITES_STORAGE_KEEP_Q12 * 5 / 6 : AI_MAP_SITES_STORAGE_KEEP_Q12 * 2 / 3);
    for (const AiMapWallRow &row : s_rows) {
      const FieldGridCell *rowCrossing = &s_grid->cells[row.crossing];
      if (AiMapSites_Manhattan(worldX,worldY,rowCrossing->worldX,rowCrossing->worldY) > keep + 8 * (int64_t)Q12_ONE) continue;
      for (int i = 0; i < row.cellCount; i++) {
        const FieldGridCell *cell = &s_grid->cells[row.cells[i]];
        if (AiMapSites_Distance(worldX,worldY,cell->worldX,cell->worldY) < keep) {
          return false;
        }
      }
    }
    for (const AiMapPoint &wall : s_ownWalls) {
      if (AiMapSites_Distance(worldX,worldY,wall.x,wall.y) < keep) {
        return false;
      }
    }
  }
  if (!tower && s_faction >= 1 && s_faction <= 7) {
    /* nothing but towers at the edge of a wall (storage in the last pass: at least not on the row) */
    const int64_t edge = radius + ((pass == 0) ? AI_MAP_SITES_WALL_EDGE_Q12 :
                                   (pass == 1) ? AI_MAP_SITES_WALL_EDGE_Q12 / 2 : AI_MAP_SITES_WALL_EDGE_Q12 / 4);
    for (int32_t rowIndex : s_walls[s_faction].chosen) {
      const AiMapWallRow &row = s_rows[(uint32_t)rowIndex];
      for (int i = 0; i < row.cellCount; i++) {
        const FieldGridCell *cell = &s_grid->cells[row.cells[i]];
        if (AiMapSites_Distance(worldX,worldY,cell->worldX,cell->worldY) < edge) {
          return false;
        }
      }
    }
  }
  return true;
}

void AiMapSites_SetStorageBridge(bool active)
{
  s_storageBridge = active;
}

/* v17h: true when no cell of the row comes within AI_MAP_SITES_STORAGE_KEEP_Q12 (plus the footprint) of an own silo
   or tank */
static bool AiMapSites_RowClearOfStorage(const AiMapWallRow &row)
{
  for (const AiMapPoint &storage : s_ownStorage) {
    for (int i = 0; i < row.cellCount; i++) {
      const FieldGridCell *cell = &s_grid->cells[row.cells[i]];
      if (AiMapSites_Distance(storage.x,storage.y,cell->worldX,cell->worldY) <
          (int64_t)storage.value + AI_MAP_SITES_STORAGE_KEEP_Q12) {
        return false;
      }
    }
  }
  return true;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* Wall rows                                                                                                        */

static int AiMapSites_RowsPerPlace()
{
  const int level = AiImproved_Level();
  return level >= 7 ? 3 : (level >= 4 ? 2 : 1);
}

/* asset id of an own wall piece standing on the row, 0 when none stands */
static uint32_t AiMapSites_RowWallType(const AiMapWallRow &row)
{
  for (int i = 0; i < row.cellCount; i++) {
    const FieldGridCell *cell = &s_grid->cells[row.cells[i]];
    for (const AiMapPoint &wall : s_ownWalls) {
      if (AiMapSites_Distance(wall.x,wall.y,cell->worldX,cell->worldY) < AI_MAP_SITES_PIECE_Q12) {
        return wall.value;
      }
    }
  }
  return 0;
}

static bool AiMapSites_RowSpaced(const AiMapWallRow &row,const std::vector<int32_t> &taken)
{
  const FieldGridCell *crossing = &s_grid->cells[row.crossing];
  for (int32_t other : taken) {
    const FieldGridCell *otherCrossing = &s_grid->cells[s_rows[(uint32_t)other].crossing];
    if (AiMapSites_Distance(crossing->worldX,crossing->worldY,otherCrossing->worldX,otherCrossing->worldY) <
        AI_MAP_SITES_ROW_SPACING_Q12) {
      return false;
    }
  }
  return true;
}

/* The row lies at the edge of the base, not inside it: none of the faction's buildings within ten fields stands
   beyond it (seen from the middle of the base). In the level-7 run of 15.11.2026 faction 2 of Massiver Angriff,
   whose base fills a system of gorges, planned twelve rows with 65 pieces, most of them between its own
   buildings. */
/* v18e (ki.ini "huegelketten", the user's game of 27.11.2026: faction 2 put two wall rows at 46/-15 and 49/-16 in front
   of the user's base and rebuilt the barriers there six times; faction 3 walled 21..32/-29..-31 in faction 4's land):
   a row belongs to the faction only when its crossing and at least half of its pieces lie outside other factions'
   land - a row on the hill chain itself (nobody's land) stays allowed. */
static bool AiMapSites_RowInOwnLand(const AiMapWallRow &row,FactionRuntimeIndex factionIndex)
{
  const FieldGridCell *crossing = &s_grid->cells[row.crossing];
  if (AiImproved_InForeignLand((int)factionIndex,crossing->worldX,crossing->worldY)) {
    return false;
  }
  int foreign = 0;
  for (int i = 0; i < row.cellCount; i++) {
    const FieldGridCell *cell = &s_grid->cells[row.cells[i]];
    foreign += AiImproved_InForeignLand((int)factionIndex,cell->worldX,cell->worldY) ? 1 : 0;
  }
  return 2 * foreign <= row.cellCount;
}

static bool AiMapSites_RowAtBaseEdge(const AiMapWallRow &row,Q12 baseX,Q12 baseY)
{
  const FieldGridCell *crossing = &s_grid->cells[row.crossing];
  double normalX = (double)crossing->worldX - baseX;
  double normalY = (double)crossing->worldY - baseY;
  if (row.cellCount >= 2) {
    const FieldGridCell *first = &s_grid->cells[row.cells[0]];
    const FieldGridCell *last = &s_grid->cells[row.cells[row.cellCount - 1]];
    const double alongX = (double)last->worldX - first->worldX;
    const double alongY = (double)last->worldY - first->worldY;
    /* across the row, pointing away from the base */
    const bool flip = (-alongY * normalX + alongX * normalY) < 0;
    normalX = flip ? alongY : -alongY;
    normalY = flip ? -alongX : alongX;
  }
  const double length = sqrt(normalX * normalX + normalY * normalY);
  if (length < 1.0) {
    return true;
  }
  const double margin = 1.5 * Q12_ONE;
  for (const AiMapPoint &building : s_ownBuildings) {
    if (AiMapSites_Distance(building.x,building.y,crossing->worldX,crossing->worldY) > 10 * (int64_t)Q12_ONE) continue;
    const double beyond = (((double)building.x - crossing->worldX) * normalX +
                           ((double)building.y - crossing->worldY) * normalY) / length;
    if (beyond > margin) {
      return false;
    }
  }
  return true;
}

/* Chooses the rows of the narrow places that have come into reach of the faction's base. Each place gets as many
   rows as the level allows (1, 2 or 3); which of the place's rows - the map's own or one of the others between the
   same slopes - is drawn from the game's wall seed, so the wall stands somewhere else in the next game and in the
   same place for the whole of this one. A row that already carries a wall (a saved game) stays chosen. */
static void AiMapSites_PlanWalls(FactionRuntimeIndex factionIndex)
{
  AiMapFactionWalls &walls = s_walls[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (walls.everPlanned && now - walls.planTick < AI_MAP_SITES_PLAN_INTERVAL_TICKS) {
    return;
  }
  walls.everPlanned = true;
  walls.planTick = now;
  Q12 baseX;
  Q12 baseY;
  if (s_ownBuildings.empty() || !AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return;
  }
  const uint32_t seed = AiImproved_WallSeed();
  const int rowsWanted = AiMapSites_RowsPerPlace();
  for (uint32_t primary = 0; primary < s_primaryCount; primary++) {
    if (walls.primaryPlanned[primary] != 0 || s_rowsOfPrimary[primary].empty()) continue;
    const AiMapWallRow &own = s_rows[(uint32_t)s_rowsOfPrimary[primary][0]];
    const FieldGridCell *crossing = &s_grid->cells[own.crossing];
    if (AiMapSites_Distance(crossing->worldX,crossing->worldY,baseX,baseY) < AI_MAP_SITES_ROW_CORE_Q12) continue;
    int64_t nearest = INT64_MAX;
    for (const AiMapPoint &building : s_ownBuildings) {
      const int64_t distance = AiMapSites_Manhattan(crossing->worldX,crossing->worldY,building.x,building.y);
      if (distance < nearest) nearest = distance;
    }
    if (nearest > AI_MAP_SITES_ROW_REACH_Q12) continue;
    /* a place between the faction's own buildings is looked at again later (the base may change) */
    if (!AiMapSites_RowAtBaseEdge(own,baseX,baseY)) continue;
    walls.primaryPlanned[primary] = 1;
    const std::vector<int32_t> &candidates = s_rowsOfPrimary[primary];
    std::vector<int32_t> taken;
    int foreignRows = 0;
    for (int32_t candidate : candidates) {
      if ((int)taken.size() < rowsWanted && AiMapSites_RowWallType(s_rows[(uint32_t)candidate]) != 0 &&
          std::find(walls.chosen.begin(),walls.chosen.end(),candidate) == walls.chosen.end()) {
        taken.push_back(candidate);
      }
    }
    /* v17h: only rows that keep clear of the own silos and tanks (the user's game of 16.11.2026: the walls were put
       two fields beside the first tank). A place may get fewer rows for that, or none (level-7 run of 16.11.2026:
       the third row of faction 5 at 56/-14 went to 52/-15 beside its bridge tank 52/-12 when that was still allowed
       as a last resort). */
    for (int round = 0; round < 1; round++) {
    for (int pick = 0; (int)taken.size() < rowsWanted && pick < rowsWanted; pick++) {
      const uint32_t start = AiMapSites_Mix(seed,(uint32_t)factionIndex,primary,(uint32_t)pick) %
                             (uint32_t)candidates.size();
      for (uint32_t step = 0; step < (uint32_t)candidates.size(); step++) {
        const int32_t candidate = candidates[(start + step) % (uint32_t)candidates.size()];
        if (std::find(taken.begin(),taken.end(),candidate) != taken.end()) continue;
        if (round == 0 && !AiMapSites_RowClearOfStorage(s_rows[(uint32_t)candidate])) continue;
        /* apart from the rows of this place and from those of the neighbouring places */
        if (!AiMapSites_RowSpaced(s_rows[(uint32_t)candidate],taken) ||
            !AiMapSites_RowSpaced(s_rows[(uint32_t)candidate],walls.chosen)) continue;
        if (!AiMapSites_RowAtBaseEdge(s_rows[(uint32_t)candidate],baseX,baseY)) continue;
        if (!AiMapSites_RowInOwnLand(s_rows[(uint32_t)candidate],factionIndex)) {
          foreignRows++;
          continue;
        }
        taken.push_back(candidate);
        break;
      }
    }
    }
    /* v18e: a place whose rows all lie in another faction's land is looked at again later (the land may change) */
    if (taken.empty() && foreignRows > 0) {
      walls.primaryPlanned[primary] = 0;
    }
    for (int32_t candidate : taken) {
      walls.chosen.push_back(candidate);
      const AiMapWallRow &row = s_rows[(uint32_t)candidate];
      const FieldGridCell *rowCrossing = &s_grid->cells[row.crossing];
      AiImproved_Log("Partei %d: Mauerreihe geplant bei %d/%d (%d Stuecke%s), Engstelle %d/%d, %d von %d Reihen",
                     factionIndex,rowCrossing->worldX / Q12_ONE,rowCrossing->worldY / Q12_ONE,(int)row.cellCount,
                     candidate == candidates[0] ? "" : ", versetzt",crossing->worldX / Q12_ONE,
                     crossing->worldY / Q12_ONE,(int)taken.size(),rowsWanted);
    }
  }
}

bool AiMapSites_HasWallPlan(FactionRuntimeIndex factionIndex)
{
  return s_loaded && factionIndex >= 1 && factionIndex <= 7 && !s_walls[factionIndex].chosen.empty();
}

/* heading of a wall piece: along its row (for a single piece: across the way out of the base) */
static uint32_t AiMapSites_RowHeading(const AiMapWallRow &row)
{
  const FieldGridCell *first = &s_grid->cells[row.cells[0]];
  const FieldGridCell *last = &s_grid->cells[row.cells[row.cellCount - 1]];
  if (row.cellCount >= 2) {
    return FixedMath_Atan2Angle16(last->worldY - first->worldY,last->worldX - first->worldX) & FIXED_ANGLE16_MASK;
  }
  Q12 baseX;
  Q12 baseY;
  if (!AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return 0;
  }
  return (FixedMath_Atan2Angle16(first->worldY - baseY,first->worldX - baseX) + FIXED_ANGLE16_FULL_TURN / 4) &
         FIXED_ANGLE16_MASK;
}

bool AiMapSites_NextWallPiece(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
                              const uint32_t *types,int typeCount,uint32_t forcedType,
                              FieldGridCell **outCell,uint32_t *outAssetId,uint32_t *outHeading)
{
  if (!s_loaded || factionIndex < 1 || factionIndex > 7 || factionIndex != s_faction ||
      (forcedType == 0 && typeCount <= 0)) {
    return false;
  }
  AiMapSites_PlanWalls(factionIndex);
  const uint32_t seed = AiImproved_WallSeed();
  for (int32_t rowIndex : s_walls[factionIndex].chosen) {
    const AiMapWallRow &row = s_rows[(uint32_t)rowIndex];
    /* v18e: a row chosen before (a saved game, or before the land changed) that now lies in another faction's land
       gets no more pieces */
    if (!AiMapSites_RowInOwnLand(row,factionIndex)) continue;
    uint32_t type = forcedType;
    if (type == 0) {
      /* the row keeps the kind of wall it began with, a new row draws one of the kinds the faction can build */
      type = AiMapSites_RowWallType(row);
      bool producible = false;
      for (int i = 0; i < typeCount; i++) producible = producible || types[i] == type;
      if (!producible) {
        type = types[AiMapSites_Mix(seed,(uint32_t)factionIndex,(uint32_t)rowIndex,977u) % (uint32_t)typeCount];
      }
    }
    const uint32_t heading = AiMapSites_RowHeading(row);
    for (int i = 0; i < row.cellCount; i++) {
      FieldGridCell *cell = &s_grid->cells[row.cells[i]];
      bool standing = false;
      for (const AiMapPoint &wall : s_ownWalls) {
        if (AiMapSites_Distance(wall.x,wall.y,cell->worldX,cell->worldY) < AI_MAP_SITES_PIECE_Q12) {
          standing = true;
          break;
        }
      }
      if (standing) continue;
      if (AiImproved_InForeignLand((int)factionIndex,cell->worldX,cell->worldY)) continue;
      if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,heading,cell->worldY,cell->worldX,
                                                   (PckArmyAssetIdCatalog)type,factionIndex,worldRuntime,nullptr)) {
        continue;
      }
      *outCell = cell;
      *outAssetId = type;
      *outHeading = heading;
      return true;
    }
  }
  return false;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* Towers                                                                                                           */

void AiMapSites_CollectTowerCandidates(FactionRuntimeIndex factionIndex,int towerRadiusQ12,
                                       std::vector<AiMapTowerCandidate> *outCandidates)
{
  outCandidates->clear();
  Q12 baseX;
  Q12 baseY;
  if (!s_loaded || factionIndex < 1 || factionIndex > 7 || factionIndex != s_faction ||
      !AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return;
  }
  const int width = (int)s_grid->gridWidth;
  const int height = (int)s_grid->gridHeight;
  const int64_t nearLimit = (int64_t)towerRadiusQ12 + 45 * (int64_t)Q12_ONE / 100;
  const int64_t farLimit = (int64_t)towerRadiusQ12 + 2 * (int64_t)Q12_ONE;
  const int64_t sideReach = 7 * (int64_t)Q12_ONE / 2;
  for (int32_t rowIndex : s_walls[factionIndex].chosen) {
    const AiMapWallRow &row = s_rows[(uint32_t)rowIndex];
    if (!AiMapSites_RowInOwnLand(row,factionIndex)) continue; /* v18e */
    const FieldGridCell *crossing = &s_grid->cells[row.crossing];
    const double outX = (double)crossing->worldX - baseX;
    const double outY = (double)crossing->worldY - baseY;
    const double outLength = sqrt(outX * outX + outY * outY);
    if (outLength < 1.0) continue;
    const uint32_t heading = FixedMath_Atan2Angle16(crossing->worldY - baseY,crossing->worldX - baseX) &
                             FIXED_ANGLE16_MASK;
    /* one tower on each side of the route: a side that has its tower is done */
    bool sideTaken[2] = {false,false};
    for (const AiMapPoint &tower : s_ownTowers) {
      if (AiMapSites_Distance(tower.x,tower.y,crossing->worldX,crossing->worldY) >
          sideReach + (int64_t)row.cellCount * Q12_ONE / 2) continue;
      const double across = outX * ((double)tower.y - crossing->worldY) - outY * ((double)tower.x - crossing->worldX);
      sideTaken[across > 0 ? 1 : 0] = true;
    }
    if (sideTaken[0] && sideTaken[1]) continue;
    const int column = (int)(row.crossing % (uint32_t)width);
    const int line = (int)(row.crossing / (uint32_t)width);
    static constexpr int WINDOW = 14;
    for (int r = line - WINDOW; r <= line + WINDOW; r++) {
      if (r < 0 || r >= height) continue;
      for (int c = column - WINDOW; c <= column + WINDOW; c++) {
        if (c < 0 || c >= width) continue;
        const uint32_t index = (uint32_t)(r * width + c);
        FieldGridCell *cell = &s_grid->cells[index];
        int64_t nearest = INT64_MAX;
        for (int i = 0; i < row.cellCount; i++) {
          const FieldGridCell *rowCell = &s_grid->cells[row.cells[i]];
          const int64_t distance = AiMapSites_Distance(cell->worldX,cell->worldY,rowCell->worldX,rowCell->worldY);
          if (distance < nearest) nearest = distance;
        }
        if (nearest < nearLimit || nearest > farLimit) continue;
        const double relX = (double)cell->worldX - crossing->worldX;
        const double relY = (double)cell->worldY - crossing->worldY;
        /* behind the wall or level with it, not in front of it */
        if ((relX * outX + relY * outY) / outLength > 0.4 * Q12_ONE) continue;
        /* the middle stays free: the tower stands beside the route strip */
        if (AiMapSites_RouteClearance(index,factionIndex) < (int64_t)towerRadiusQ12 + AI_MAP_SITES_STRIP_Q12) continue;
        const double across = outX * relY - outY * relX;
        if (sideTaken[across > 0 ? 1 : 0]) continue;
        if (AiImproved_InForeignLand((int)factionIndex,cell->worldX,cell->worldY)) continue; /* v18e */
        AiMapTowerCandidate candidate;
        candidate.cell = cell;
        candidate.heading = heading;
        candidate.score = nearest;
        candidate.atWall = true;
        outCandidates->push_back(candidate);
      }
    }
  }
  /* the map's tower sites in reach of the base */
  for (uint32_t site : s_towerSites) {
    FieldGridCell *cell = &s_grid->cells[site];
    int64_t nearest = INT64_MAX;
    for (const AiMapPoint &building : s_ownBuildings) {
      const int64_t distance = AiMapSites_Manhattan(cell->worldX,cell->worldY,building.x,building.y);
      if (distance < nearest) nearest = distance;
    }
    if (nearest > AI_MAP_SITES_ROW_REACH_Q12) continue;
    if (AiImproved_InForeignLand((int)factionIndex,cell->worldX,cell->worldY)) continue; /* v18e */
    AiMapTowerCandidate candidate;
    candidate.cell = cell;
    candidate.heading = FixedMath_Atan2Angle16(cell->worldY - baseY,cell->worldX - baseX) & FIXED_ANGLE16_MASK;
    /* the outer sites first */
    candidate.score = -AiMapSites_Distance(cell->worldX,cell->worldY,baseX,baseY);
    candidate.atWall = false;
    outCandidates->push_back(candidate);
  }
  std::stable_sort(outCandidates->begin(),outCandidates->end(),
                   [](const AiMapTowerCandidate &a,const AiMapTowerCandidate &b) {
                     if (a.atWall != b.atWall) return a.atWall;
                     return a.score < b.score;
                   });
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* v17n: split routes of an attack group                                                                            */

/* Shortest route through the network from node `from` to node `to`; an edge costs its length times
   (1 + 4 x its use by the routes found before). Fills the nodes and edges of the route; false when unreachable. */
static bool AiMapSites_ShortestRoute(uint32_t from,uint32_t to,const std::vector<uint16_t> &edgeUse,
                                     std::vector<uint32_t> *outNodes,std::vector<uint32_t> *outEdges)
{
  const size_t nodeCount = s_routeNodeCell.size();
  std::vector<int64_t> cost(nodeCount,INT64_MAX);
  std::vector<uint32_t> previousNode(nodeCount,UINT32_MAX);
  std::vector<uint32_t> previousEdge(nodeCount,UINT32_MAX);
  typedef std::pair<int64_t,uint32_t> Entry;
  std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> open;
  cost[from] = 0;
  open.push({0,from});
  while (!open.empty()) {
    const Entry entry = open.top();
    open.pop();
    if (entry.first != cost[entry.second]) continue;
    if (entry.second == to) break;
    for (const AiMapRouteEdge &edge : s_routeAdjacency[entry.second]) {
      const int64_t step = s_routeEdgeLength[edge.edge] * (1 + 4 * (int64_t)edgeUse[edge.edge]);
      if (entry.first + step < cost[edge.to]) {
        cost[edge.to] = entry.first + step;
        previousNode[edge.to] = entry.second;
        previousEdge[edge.to] = edge.edge;
        open.push({cost[edge.to],edge.to});
      }
    }
  }
  if (cost[to] == INT64_MAX) {
    return false;
  }
  outNodes->clear();
  outEdges->clear();
  for (uint32_t node = to; node != from; node = previousNode[node]) {
    outNodes->push_back(node);
    outEdges->push_back(previousEdge[node]);
  }
  outNodes->push_back(from);
  std::reverse(outNodes->begin(),outNodes->end());
  std::reverse(outEdges->begin(),outEdges->end());
  return true;
}

static uint32_t AiMapSites_NearestRouteNode(Q12 x,Q12 y,int64_t *outDistance)
{
  uint32_t best = UINT32_MAX;
  int64_t bestDistance = INT64_MAX;
  for (uint32_t node = 0; node < s_routeNodeCell.size(); node++) {
    const FieldGridCell &cell = s_grid->cells[s_routeNodeCell[node]];
    const int64_t distance = AiMapSites_Distance(x,y,cell.worldX,cell.worldY);
    if (distance < bestDistance) {
      bestDistance = distance;
      best = node;
    }
  }
  *outDistance = bestDistance;
  return best;
}

int AiMapSites_AlternativeRoutes(Q12 fromX,Q12 fromY,Q12 toX,Q12 toY,int maxRoutes,AiMapRouteVia *outRoutes,
                                 int *outDetourPercent,const char **outReason)
{
  *outReason = "kein Wegenetz";
  if (!s_loaded || s_grid == nullptr || s_routeNodeCell.size() < 4 || maxRoutes < 1) {
    return 0;
  }
  /* both ends must lie near the network (the group in or near its base, the target near a route) */
  static constexpr int64_t END_REACH_Q12 = 18 * (int64_t)Q12_ONE;
  int64_t fromDistance;
  int64_t toDistance;
  const uint32_t from = AiMapSites_NearestRouteNode(fromX,fromY,&fromDistance);
  const uint32_t to = AiMapSites_NearestRouteNode(toX,toY,&toDistance);
  if (from == UINT32_MAX || to == UINT32_MAX || from == to) {
    *outReason = "Start und Ziel am selben Wegpunkt";
    return 0;
  }
  if (fromDistance > END_REACH_Q12) {
    *outReason = "Gruppe weit weg vom Wegenetz";
    return 0;
  }
  if (toDistance > END_REACH_Q12) {
    *outReason = "Ziel weit weg vom Wegenetz";
    return 0;
  }
  *outReason = "kein Umweg (alle laenger als 60 % oder zu nah am direkten Weg)";
  std::vector<uint16_t> edgeUse(s_routeEdgeLength.size(),0);
  std::vector<uint32_t> nodes;
  std::vector<uint32_t> edges;
  if (!AiMapSites_ShortestRoute(from,to,edgeUse,&nodes,&edges)) {
    *outReason = "kein Weg im Wegenetz";
    return 0;
  }
  int64_t directLength = 0;
  for (uint32_t edge : edges) {
    directLength += s_routeEdgeLength[edge];
    edgeUse[edge]++;
  }
  /* the cells of the routes taken so far (a new route must leave them for a while) */
  std::vector<uint32_t> takenNodes(nodes);
  static constexpr int64_t APART_Q12 = 3 * (int64_t)Q12_ONE;
  static constexpr int64_t MIN_APART_LENGTH_Q12 = 5 * (int64_t)Q12_ONE;
  int found = 0;
  for (int attempt = 0; attempt < maxRoutes * 3 && found < maxRoutes; attempt++) {
    if (!AiMapSites_ShortestRoute(from,to,edgeUse,&nodes,&edges)) {
      break;
    }
    int64_t length = 0;
    for (uint32_t edge : edges) {
      length += s_routeEdgeLength[edge];
      edgeUse[edge]++;
    }
    /* a detour: at most 60 % (and 12 fields) longer than the direct route */
    if (length * 10 > directLength * 16 + 120 * (int64_t)Q12_ONE) {
      continue;
    }
    /* the longest stretch of this route away from the routes taken so far */
    size_t bestStart = 0;
    size_t bestEnd = 0;
    int64_t bestStretch = 0;
    size_t runStart = 0;
    int64_t runLength = 0;
    bool inRun = false;
    for (size_t i = 0; i < nodes.size(); i++) {
      const FieldGridCell &cell = s_grid->cells[s_routeNodeCell[nodes[i]]];
      int64_t nearest = INT64_MAX;
      for (uint32_t taken : takenNodes) {
        const FieldGridCell &other = s_grid->cells[s_routeNodeCell[taken]];
        const int64_t distance = AiMapSites_Manhattan(cell.worldX,cell.worldY,other.worldX,other.worldY);
        if (distance < nearest) nearest = distance;
        if (nearest <= APART_Q12) break;
      }
      const bool apart = nearest > APART_Q12;
      if (apart) {
        if (!inRun) {
          inRun = true;
          runStart = i;
          runLength = 0;
        }
        else {
          runLength += s_routeEdgeLength[edges[i - 1]];
        }
        if (runLength > bestStretch || (bestStretch == 0 && bestEnd == 0)) {
          bestStretch = runLength;
          bestStart = runStart;
          bestEnd = i;
        }
      }
      else {
        inRun = false;
      }
    }
    if (bestStretch < MIN_APART_LENGTH_Q12) {
      continue;
    }
    /* two points along that stretch (a third and two thirds of the way), so the unit stays in it */
    AiMapRouteVia &route = outRoutes[found];
    const size_t span = bestEnd - bestStart;
    const size_t picks[2] = {bestStart + span / 3,bestStart + (2 * span) / 3};
    route.count = (span >= 4) ? 2 : 1;
    for (int k = 0; k < route.count; k++) {
      const size_t index = (route.count == 1) ? bestStart + span / 2 : picks[k];
      const FieldGridCell &cell = s_grid->cells[s_routeNodeCell[nodes[index]]];
      route.x[k] = cell.worldX;
      route.y[k] = cell.worldY;
    }
    outDetourPercent[found] = directLength > 0 ? (int)((length - directLength) * 100 / directLength) : 0;
    found++;
    takenNodes.insert(takenNodes.end(),nodes.begin(),nodes.end());
  }
  return found;
}
