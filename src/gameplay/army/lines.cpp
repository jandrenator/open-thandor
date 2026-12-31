/*
 * Open Thandor
 * File: src/gameplay/army/lines.cpp
 * The own pathing of the own edition (v17t, not part of the original game); see
 * include/thandor/gameplay/army/lines.h.
 */

#include <thandor/gameplay/army/lines.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include <queue>
#include <unordered_map>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/map_sites.h>
#include <thandor/gameplay/army/evade.h>
#include <thandor/gameplay/army/move_orders.h>
#include <thandor/world/pathing/route.h>

namespace {

constexpr double Q = 4096.0;

/* ------------------------------------------------------------------------------------------------------------ */
/* The network                                                                                                    */

struct LineEdge {
  uint32_t to;
  uint32_t edge;
};

struct LineNode {
  double x;
  double y;
  double width;   /* free terrain across the line (Q12), 0 = not measured */
  int section;    /* narrow section or -1 */
  std::vector<LineEdge> adjacency;
};

struct LineSection {
  std::vector<uint32_t> nodes;
  std::vector<uint32_t> ends;   /* nodes with a neighbour outside the section */
  double axisX = 1.0;           /* unit vector from one end to the other */
  double axisY = 0.0;
  double length = 0.0;          /* Q12 */
  int lastEntrant[2] = {-1,-1}; /* army slot of the last unit let in, per direction (0: along the axis, 1: against) */
  uint32_t lastEntrantTick[2] = {0,0};
};

std::vector<LineNode> s_nodes;
std::vector<double> s_edgeLength;
std::unordered_map<uint64_t,uint32_t> s_nodeOfPosition;
std::unordered_map<uint64_t,std::vector<uint32_t>> s_buckets;
std::vector<LineSection> s_sections;
constexpr double BUCKET_Q12 = 2.0 * Q;

bool s_loaded = false;
bool s_gaveUp = false;
uint32_t s_nextLoadTry = 0;
int s_loadTries = 0;
int s_terrainClass = 6;
uint32_t s_ticks = 0;
uint32_t s_stepTicks = 1; /* game ticks of one simulation step (5 at the fastest speed) */

/* "just now": within the last two simulation steps */
bool JustNow(uint32_t tick)
{
  return s_ticks - tick <= 2u * s_stepTicks + 1u;
}

uint64_t PositionKey(int32_t x,int32_t y)
{
  return ((uint64_t)(uint32_t)x << 32) | (uint32_t)y;
}

uint64_t BucketKey(int64_t bx,int64_t by)
{
  return ((uint64_t)(uint32_t)(int32_t)bx << 32) | (uint32_t)(int32_t)by;
}

int64_t BucketOf(double v)
{
  return (int64_t)floor(v / BUCKET_Q12);
}

double Distance(double ax,double ay,double bx,double by)
{
  const double dx = ax - bx;
  const double dy = ay - by;
  return sqrt(dx * dx + dy * dy);
}

uint32_t NodeAt(int32_t x,int32_t y)
{
  auto found = s_nodeOfPosition.find(PositionKey(x,y));
  if (found != s_nodeOfPosition.end()) {
    return found->second;
  }
  const uint32_t index = (uint32_t)s_nodes.size();
  LineNode node;
  node.x = x;
  node.y = y;
  node.width = 0.0;
  node.section = -1;
  s_nodes.push_back(node);
  s_nodeOfPosition[PositionKey(x,y)] = index;
  s_buckets[BucketKey(BucketOf(x),BucketOf(y))].push_back(index);
  return index;
}

void AddEdge(int32_t x1,int32_t y1,int32_t x2,int32_t y2)
{
  if (x1 == x2 && y1 == y2) {
    return;
  }
  const uint32_t a = NodeAt(x1,y1);
  const uint32_t b = NodeAt(x2,y2);
  for (const LineEdge &edge : s_nodes[a].adjacency) {
    if (edge.to == b) return;
  }
  const uint32_t index = (uint32_t)s_edgeLength.size();
  s_edgeLength.push_back(std::max(1.0,Distance(x1,y1,x2,y2)));
  s_nodes[a].adjacency.push_back({b,index});
  s_nodes[b].adjacency.push_back({a,index});
}

/* The nearest node within maxDistance (Q12), or -1. */
int NearestNode(double x,double y,double maxDistance)
{
  const int64_t bx = BucketOf(x);
  const int64_t by = BucketOf(y);
  const int64_t reach = (int64_t)ceil(maxDistance / BUCKET_Q12);
  int best = -1;
  double bestDistance = maxDistance;
  for (int64_t i = bx - reach; i <= bx + reach; i++) {
    for (int64_t j = by - reach; j <= by + reach; j++) {
      auto found = s_buckets.find(BucketKey(i,j));
      if (found == s_buckets.end()) continue;
      for (uint32_t node : found->second) {
        const double distance = Distance(x,y,s_nodes[node].x,s_nodes[node].y);
        if (distance < bestDistance) {
          bestDistance = distance;
          best = (int)node;
        }
      }
    }
  }
  return best;
}

/* All nodes within maxDistance (Q12). */
void NodesNear(double x,double y,double maxDistance,std::vector<uint32_t> *out)
{
  out->clear();
  const int64_t bx = BucketOf(x);
  const int64_t by = BucketOf(y);
  const int64_t reach = (int64_t)ceil(maxDistance / BUCKET_Q12);
  for (int64_t i = bx - reach; i <= bx + reach; i++) {
    for (int64_t j = by - reach; j <= by + reach; j++) {
      auto found = s_buckets.find(BucketKey(i,j));
      if (found == s_buckets.end()) continue;
      for (uint32_t node : found->second) {
        if (Distance(x,y,s_nodes[node].x,s_nodes[node].y) <= maxDistance) out->push_back(node);
      }
    }
  }
  std::sort(out->begin(),out->end());
}

/* The scratch cell of a world point (as base_reach.cpp). */
void WorldToScratchCell(Q12 worldX,Q12 worldY,int *outRow,int *outColumn)
{
  const int64_t productX = (int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20;
  const int64_t productY = (int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20;
  const int32_t rowTerm = (int32_t)(productY >> 21);
  const int32_t columnTerm = (int32_t)(productX >> 20);
  *outColumn = (columnTerm - rowTerm + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  *outRow = (rowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
}

/* The terrain alone closes the point for the ground class (map edge, slope, water); models do not count. */
bool TerrainClosed(double x,double y)
{
  if (g_GridScratchPrimary == nullptr) {
    return true;
  }
  int row;
  int column;
  WorldToScratchCell((Q12)x,(Q12)y,&row,&column);
  if (row < 0 || column < 0 || row >= (int)g_GridScratchHeight || column >= (int)g_GridScratchWidth) {
    return true;
  }
  const uint32_t state = (uint32_t)g_GridScratchPrimary[(size_t)row * g_GridScratchWidth + (size_t)column].stateMask;
  return (state & (GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << s_terrainClass))) != 0;
}

/* The width of the free ground across the line at a node: the line's direction is the mean of its edges (as an
   axis, so both ways of a straight line agree), and from the node the ground is walked to both sides until the
   terrain closes, at most a little more than the narrow width each way. */
double MeasureWidth(uint32_t index)
{
  const LineNode &node = s_nodes[index];
  if (node.adjacency.empty() || TerrainClosed(node.x,node.y)) {
    return 99.0 * Q; /* a line over closed ground (a bridge, a gap in the file): never narrow */
  }
  double c = 0.0;
  double s = 0.0;
  for (const LineEdge &edge : node.adjacency) {
    const double angle = atan2(s_nodes[edge.to].y - node.y,s_nodes[edge.to].x - node.x);
    c += cos(2.0 * angle);
    s += sin(2.0 * angle);
  }
  const double axis = atan2(s,c) / 2.0;
  const double px = -sin(axis);
  const double py = cos(axis);
  /* each side up to the narrow width itself: a line along the edge of a wide passage is not narrow */
  constexpr double STEP = 0.2 * Q;
  constexpr double MAX_SIDE = (double)LINES_NARROW_WIDTH_Q12 + 0.4 * Q;
  double width = 0.0;
  for (int side = -1; side <= 1; side += 2) {
    double reach = MAX_SIDE;
    for (double t = STEP; t <= MAX_SIDE; t += STEP) {
      if (TerrainClosed(node.x + side * px * t,node.y + side * py * t)) {
        reach = t - STEP;
        break;
      }
    }
    width += reach;
  }
  return width;
}

/* Narrow sections: connected runs of narrow nodes, at least 3 nodes. */
void FindSections()
{
  s_sections.clear();
  const size_t count = s_nodes.size();
  std::vector<uint8_t> narrow(count,0);
  for (size_t i = 0; i < count; i++) {
    narrow[i] = s_nodes[i].width < (double)LINES_NARROW_WIDTH_Q12 ? 1 : 0;
  }
  std::vector<uint8_t> seen(count,0);
  std::vector<uint32_t> queue;
  for (size_t start = 0; start < count; start++) {
    if (narrow[start] == 0 || seen[start] != 0) continue;
    queue.clear();
    queue.push_back((uint32_t)start);
    seen[start] = 1;
    for (size_t head = 0; head < queue.size(); head++) {
      for (const LineEdge &edge : s_nodes[queue[head]].adjacency) {
        if (narrow[edge.to] == 0 || seen[edge.to] != 0) continue;
        seen[edge.to] = 1;
        queue.push_back(edge.to);
      }
    }
    if (queue.size() < 3) continue;
    LineSection section;
    section.nodes = queue;
    for (uint32_t node : queue) {
      for (const LineEdge &edge : s_nodes[node].adjacency) {
        if (narrow[edge.to] == 0) {
          section.ends.push_back(node);
          break;
        }
      }
    }
    /* the axis: the two ends farthest apart (all nodes when there are fewer than two ends) */
    const std::vector<uint32_t> &candidates = section.ends.size() >= 2 ? section.ends : section.nodes;
    double best = -1.0;
    uint32_t first = candidates[0];
    uint32_t second = candidates[0];
    for (size_t i = 0; i < candidates.size(); i++) {
      for (size_t j = i + 1; j < candidates.size(); j++) {
        const double d = Distance(s_nodes[candidates[i]].x,s_nodes[candidates[i]].y,s_nodes[candidates[j]].x,
                                  s_nodes[candidates[j]].y);
        if (d > best) {
          best = d;
          first = candidates[i];
          second = candidates[j];
        }
      }
    }
    if (best < (double)LINES_SECTION_MIN_LENGTH_Q12) continue; /* a pinch of a few cells, not a passage */
    section.length = best;
    section.axisX = (s_nodes[second].x - s_nodes[first].x) / best;
    section.axisY = (s_nodes[second].y - s_nodes[first].y) / best;
    const int id = (int)s_sections.size();
    for (uint32_t node : queue) s_nodes[node].section = id;
    s_sections.push_back(section);
  }
}

/* The most common terrain class of the wheeled and tracked vehicles on the map (6 when there are none). */
int GroundTerrainClass()
{
  int counts[8] = {};
  if (g_ArmyRuntimeSlots != nullptr) {
    for (int i = 0; i < ARMY_RUNTIME_SLOT_COUNT; i++) {
      ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[i];
      if (army->modelNodeRuntime == nullptr) continue;
      ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
      if (model == nullptr || model->definitionOrSavedId.runtimeDefinition == nullptr) continue;
      ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
      if (definition->runtimeClassId != MODEL_RUNTIME_CLASS_01_GROUND &&
          definition->runtimeClassId != MODEL_RUNTIME_CLASS_02_TRACKED) continue;
      const uint32_t terrainClass = definition->terrainTraversalClass;
      if (terrainClass < 8) counts[terrainClass]++;
    }
  }
  int best = 6;
  for (int i = 1; i < 7; i++) {
    if (counts[i] > counts[best]) best = i;
  }
  return best;
}

void ClearNetwork()
{
  s_nodes.clear();
  s_edgeLength.clear();
  s_nodeOfPosition.clear();
  s_buckets.clear();
  s_sections.clear();
  s_loaded = false;
}

/* Reads the route network of the map file. False while there is no file yet (ki_plaetze.exe may still compute it). */
bool LoadNetwork()
{
  ClearNetwork();
  char name[64];
  if (!AiMapSites_LevelFileNameOf(name,sizeof name)) {
    s_gaveUp = true;
    return false;
  }
  char path[128];
  snprintf(path,sizeof path,"ki-plaetze/%s.txt",name);
  FILE *file = fopen(path,"rb");
  if (file == nullptr) {
    return false;
  }
  uint32_t edges[3] = {};
  static char line[4096];
  while (fgets(line,sizeof line,file) != nullptr) {
    char *cursor = line;
    while (*cursor == ' ') cursor++;
    char *word = cursor;
    while (*cursor != 0 && *cursor != ' ' && *cursor != '\r' && *cursor != '\n') cursor++;
    if (*cursor == 0) continue;
    *cursor++ = 0;
    int kind;
    if (strcmp(word,"weg") == 0) kind = 0;
    else if (strcmp(word,"wegalt") == 0) kind = 1;
    else if (strcmp(word,"quellweg") == 0) kind = 2;
    else continue;
    const int32_t x1 = (int32_t)strtol(cursor,&cursor,10);
    const int32_t y1 = (int32_t)strtol(cursor,&cursor,10);
    const int32_t x2 = (int32_t)strtol(cursor,&cursor,10);
    const int32_t y2 = (int32_t)strtol(cursor,&cursor,10);
    AddEdge(x1,y1,x2,y2);
    edges[kind]++;
  }
  fclose(file);
  if (s_nodes.size() < 8) {
    ClearNetwork();
    s_gaveUp = true;
    Thandor_Log("Linien: %s hat kein Wegenetz, die Einheiten fahren wie bisher",path);
    return false;
  }
  s_terrainClass = GroundTerrainClass();
  uint32_t narrowNodes = 0;
  for (uint32_t i = 0; i < s_nodes.size(); i++) {
    s_nodes[i].width = MeasureWidth(i);
    if (s_nodes[i].width < (double)LINES_NARROW_WIDTH_Q12) narrowNodes++;
  }
  FindSections();
  uint32_t sectionNodes = 0;
  double longest = 0.0;
  for (const LineSection &section : s_sections) {
    sectionNodes += (uint32_t)section.nodes.size();
    longest = std::max(longest,section.length);
  }
  s_loaded = true;
  Thandor_Log("Linien: Wegenetz aus %s: %u Knoten, %u Wegstuecke, %u Umwegstuecke, %u Quellwegstuecke; "
              "%u enge Knoten (unter %.2f Einheiten frei, Gelaendeklasse %d), %u Engstellen mit %u Knoten "
              "(laengste %.1f Einheiten)",
              path,(unsigned)s_nodes.size(),edges[0],edges[1],edges[2],narrowNodes,
              LINES_NARROW_WIDTH_Q12 / Q,s_terrainClass,(unsigned)s_sections.size(),sectionNodes,longest / Q);
  if (getenv("OPEN_THANDOR_LINES_DUMP") != nullptr) {
    /* test aid: the network on the terrain as a picture (8 pixels per unit): closed ground dark, open ground light,
       wide nodes green, narrow nodes blue, nodes of a section red, section ends yellow */
    double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
    for (const LineNode &node : s_nodes) {
      minX = std::min(minX,node.x); minY = std::min(minY,node.y);
      maxX = std::max(maxX,node.x); maxY = std::max(maxY,node.y);
    }
    minX -= 4.0 * Q; minY -= 4.0 * Q; maxX += 4.0 * Q; maxY += 4.0 * Q;
    const int scale = 8;
    const int w = (int)((maxX - minX) / Q * scale) + 1;
    const int h = (int)((maxY - minY) / Q * scale) + 1;
    std::vector<unsigned char> picture((size_t)w * h * 3,0);
    for (int py = 0; py < h; py++) {
      for (int px = 0; px < w; px++) {
        const double wx = minX + (px + 0.5) * Q / scale;
        const double wy = maxY - (py + 0.5) * Q / scale;
        const unsigned char v = TerrainClosed(wx,wy) ? 60 : 200;
        unsigned char *p = &picture[((size_t)py * w + px) * 3];
        p[0] = p[1] = p[2] = v;
      }
    }
    auto plot = [&](double wx,double wy,unsigned char r,unsigned char g,unsigned char b) {
      const int px = (int)((wx - minX) / Q * scale);
      const int py = (int)((maxY - wy) / Q * scale);
      for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
          if (px + dx < 0 || py + dy < 0 || px + dx >= w || py + dy >= h) continue;
          unsigned char *p = &picture[((size_t)(py + dy) * w + px + dx) * 3];
          p[0] = r; p[1] = g; p[2] = b;
        }
      }
    };
    for (const LineNode &node : s_nodes) {
      if (node.section >= 0) plot(node.x,node.y,220,30,30);
      else if (node.width < (double)LINES_NARROW_WIDTH_Q12) plot(node.x,node.y,40,80,230);
      else plot(node.x,node.y,30,160,30);
    }
    for (const LineSection &section : s_sections) {
      for (uint32_t end : section.ends) plot(s_nodes[end].x,s_nodes[end].y,250,220,0);
    }
    char picturePath[160];
    snprintf(picturePath,sizeof picturePath,"linien_%s.ppm",name);
    FILE *out = fopen(picturePath,"wb");
    if (out != nullptr) {
      fprintf(out,"P6\n%d %d\n255\n",w,h);
      fwrite(picture.data(),1,picture.size(),out);
      fclose(out);
      Thandor_Log("Linien: (Testhilfe) Bild %s, links oben %.1f/%.1f, %d Pixel je Einheit",picturePath,minX / Q,
                  maxY / Q,scale);
    }
  }
  for (size_t i = 0; i < s_sections.size() && i < 40; i++) {
    const LineSection &section = s_sections[i];
    double cx = 0.0;
    double cy = 0.0;
    double narrowest = 99.0 * Q;
    for (uint32_t node : section.nodes) {
      cx += s_nodes[node].x;
      cy += s_nodes[node].y;
      narrowest = std::min(narrowest,s_nodes[node].width);
    }
    cx /= (double)section.nodes.size();
    cy /= (double)section.nodes.size();
    Thandor_Log("Linien: Engstelle %u bei %d/%d, %u Knoten, %.1f Einheiten lang, schmalste Stelle %.2f, %u Enden",
                (unsigned)i,(int)(cx / Q),(int)(cy / Q),(unsigned)section.nodes.size(),section.length / Q,
                narrowest / Q,(unsigned)section.ends.size());
  }
  return true;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* The units                                                                                                      */

struct LineUnit {
  const void *model = nullptr;   /* the model the state belongs to (a reused slot starts afresh) */
  /* route along the network */
  bool route = false;
  Q12 finalX = 0;
  Q12 finalY = 0;
  std::vector<int32_t> pointX;
  std::vector<int32_t> pointY;
  uint32_t next = 0;
  /* narrow sections */
  int section = -1;
  int sign = 0;                  /* 0: along the section's axis, 1: against */
  bool admitted = false;
  uint32_t admitTick = 0;
  Q12 admitX = 0;
  Q12 admitY = 0;
  bool queued = false;
  bool queuedOpposite = false;   /* it waits for the other direction to clear (not only for its turn or the gap) */
  int queueSection = -1;
  int queueSign = 0;
  uint32_t queuedSince = 0;
  Q12 lastX = 0;
  Q12 lastY = 0;
  uint32_t lastMoveTick = 0;
  Q12 snapX = 0;               /* position at the last snapshot (every 2 s) */
  Q12 snapY = 0;
  uint32_t snapTick = 0;
  bool progressing = false;    /* moved at least half a field in the last 2 s */
  /* blocked */
  uint32_t blockedSince = 0;
  uint32_t blockedLast = 0;
  int blocker = -2;              /* army slot, -1 = no unit (a building or wreck without its army) */
  /* backing off */
  bool reversing = false;
  Q12 reverseX = 0;
  Q12 reverseY = 0;
  uint32_t reverseUntil = 0;
  uint32_t holdUntil = 0;
  uint32_t lastReverse = 0;
  uint32_t reverseStart = 0;      /* when the rear-first driving began (any kind) */
  uint32_t noReverseUntil = 0;    /* after backing up was cut short: forwards only until then */
  uint32_t doorStepUntil = 0;     /* Fabriktor: leaving a factory's door lane, no waiting before a section until then */
  /* going back to its place */
  bool returnPending = false;
  Q12 returnX = 0;
  Q12 returnY = 0;
  Q12 stepX = 0;
  Q12 stepY = 0;
  uint32_t returnAt = 0;
  uint32_t returnGiveUp = 0;
  uint32_t returnCount = 0;
  uint32_t returnWindowStart = 0;
};

std::vector<LineUnit> s_units;

struct LineBatch {
  bool used = false;
  uint32_t tick = 0;
  int faction = 0;
  double startX = 0.0;
  double startY = 0.0;
  double targetX = 0.0;
  double targetY = 0.0;
  int routeCount = 0;
  std::vector<uint32_t> nodes[LINES_MAX_ROUTES];
  double length[LINES_MAX_ROUTES] = {};
  int assigned[LINES_MAX_ROUTES] = {};
  uint32_t members = 0;
  bool counted = false;
};

constexpr int BATCH_COUNT = 16;
LineBatch s_batches[BATCH_COUNT];
int s_batchNext = 0;

struct LineStats {
  uint32_t trips = 0;
  uint32_t noRoute = 0;
  uint32_t spreadGroups = 0;
  uint32_t spreadLines = 0;
  uint32_t waits = 0;
  uint32_t longestWait = 0;
  uint32_t waitTimeouts = 0;
  uint32_t admitted = 0;
  uint32_t pushStanding = 0;
  uint32_t pushMoving = 0;
  uint32_t stepBack = 0;
  uint32_t stepBackReverse = 0;
  uint32_t selfReverse = 0;
  uint32_t selfReverseHeadOn = 0;
  uint32_t returns = 0;
  uint32_t staggeredJoins = 0;
  uint32_t repairWaits = 0;     /* ticks held for damaged units coming home */
  uint32_t reverseCut = 0;      /* backing up ended after LINES_REVERSE_MAX_TICKS (Rust, 6.12.2026) */  /* units that joined their line past the nearest point (Rust, 6.12.2026) */
};

LineStats s_stats;
uint32_t s_lightLegs = 0;   /* legs started straight over open ground */
uint32_t s_plannedLegs = 0; /* legs the original planned */
uint32_t s_reportTick = 0;
uint32_t s_detailLogs = 0;

int SlotOf(const ArmyRuntimeSlot *army)
{
  if (army == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  const ptrdiff_t index = army - g_ArmyRuntimeSlots;
  return (index >= 0 && index < ARMY_RUNTIME_SLOT_COUNT) ? (int)index : -1;
}

LineUnit *UnitOf(const ArmyRuntimeSlot *army)
{
  const int slot = SlotOf(army);
  if (slot < 0) {
    return nullptr;
  }
  if (s_units.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_units.assign(ARMY_RUNTIME_SLOT_COUNT,LineUnit());
  }
  LineUnit *unit = &s_units[(size_t)slot];
  const void *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (unit->model != model) {
    *unit = LineUnit();
    unit->model = model;
  }
  return unit;
}

ArmyMovementRuntime *MovementOf(ArmyRuntimeSlot *army)
{
  return reinterpret_cast<ArmyMovementRuntime *>(army); /* the army slot as its movement view (evade.cpp) */
}

ModelDefinition *DefinitionOf(const ArmyRuntimeSlot *army)
{
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  return (model != nullptr) ? model->definitionOrSavedId.runtimeDefinition : nullptr;
}

/* A wheeled or tracked vehicle (the reverse gear and the holding live in drive_ground.cpp), optionally a walker. */
bool IsLineVehicle(const ArmyRuntimeSlot *army,bool walkersToo)
{
  if (army == nullptr || army->modelNodeRuntime == nullptr) {
    return false;
  }
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  if (model == nullptr || model->health == 0) {
    return false;
  }
  ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
  if (definition == nullptr || definition->accelerationPerTick == 0 || definition->footprintRadius == 0) {
    return false;
  }
  const ModelRuntimeClassId classId = definition->runtimeClassId;
  return classId == MODEL_RUNTIME_CLASS_01_GROUND || classId == MODEL_RUNTIME_CLASS_02_TRACKED ||
         (walkersToo && classId == MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER);
}

Q12 PosX(const ArmyRuntimeSlot *army)
{
  return (army->modelNodeRuntime->worldTransform).translation.x;
}

Q12 PosY(const ArmyRuntimeSlot *army)
{
  return (army->modelNodeRuntime->worldTransform).translation.y;
}

uint32_t FacingOf(const ArmyRuntimeSlot *army)
{
  return (uint32_t)(army->modelNodeRuntime->modelPayload).worldRotationAngle2 & FIXED_ANGLE16_MASK;
}

/* Unit vector of an engine heading (as ArmyEvade_StepAside steps: cos to x, sin to y). */
void HeadingVector(uint32_t heading,double *outX,double *outY)
{
  const FixedSinCos sc = FixedMath_SinCosScaled((AngleTurn32)heading,0x1000);
  *outX = sc.cosValue / Q;
  *outY = sc.sinValue / Q;
}

uint32_t HeadingDifference(uint32_t a,uint32_t b)
{
  uint32_t difference = (a - b) & FIXED_ANGLE16_MASK;
  if (difference > FIXED_ANGLE16_FULL_TURN / 2) difference = FIXED_ANGLE16_FULL_TURN - difference;
  return difference;
}

constexpr uint32_t DEGREES(int d)
{
  return (uint32_t)(FIXED_ANGLE16_FULL_TURN * d / 360);
}

bool SameOrAllied(int a,int b)
{
  if (a == b) {
    return a >= 1 && a <= 7;
  }
  if (a < 1 || a > 7 || b < 1 || b > 7) {
    return false;
  }
  const uint32_t state = g_GameFactionRuntimeImage.records[a].packedRelationStates >> ((uint32_t)b * 4 & 31u) & 0xfu;
  return state >= (uint32_t)FACTION_RELATION_STATE_FRIENDLY;
}

/* Is the point free for the unit (terrain, map edge and the rings of every other model)? The unit's own rings are
   lifted for the test, as ArmyEvade_StepAside does. */
bool CanStandAt(ArmyRuntimeSlot *army,Q12 x,Q12 y)
{
  ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
  ModelDefinition *definition = DefinitionOf(army);
  if (model == nullptr || definition == nullptr || g_GridScratchPrimary == nullptr) {
    return false;
  }
  GameEntityRuntime *entity = ModelView_Cast<GameEntityRuntime>(model);
  const ModelRuntimeClassId classId = definition->runtimeClassId;
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId](entity);
  const bool free = !GridScratch_TestProjectedCellMaskBands(y,x,(uint8_t)definition->footprintRadiusClass,
                                                           (uint8_t)definition->terrainTraversalClass);
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId](entity);
  return free;
}

/* The way the unit is heading now: to its route point, else to its route end, else its facing. */
void TravelDirection(ArmyRuntimeSlot *army,double *outX,double *outY)
{
  ArmyMovementRuntime *movement = MovementOf(army);
  const double px = PosX(army);
  const double py = PosY(army);
  double dx = (double)movement->movementWorldXQ12 - px;
  double dy = (double)movement->movementWorldYQ12 - py;
  double length = sqrt(dx * dx + dy * dy);
  if (length < 0.3 * Q) {
    dx = (double)(movement->fallbackPosition).worldXQ12 - px;
    dy = (double)(movement->fallbackPosition).worldYQ12 - py;
    length = sqrt(dx * dx + dy * dy);
  }
  if (length < 0.3 * Q) {
    HeadingVector(FacingOf(army),outX,outY);
    return;
  }
  *outX = dx / length;
  *outY = dy / length;
}

/* Is the straight way from the unit to the point open ground (terrain + static buildings)? Sampled every 0.4 fields. */
bool StraightOpen(double ax,double ay,double bx,double by,const ModelDefinition *definition)
{
  const double length = Distance(ax,ay,bx,by);
  const int samples = (int)(length / (0.4 * Q)) + 1;
  const bool checkBuildings = (definition != nullptr && (int)definition->footprintRadiusClass >= 0 &&
                               (int)definition->terrainTraversalClass >= 0 && g_GridScratchPrimary != nullptr);
  const uint8_t radClass = checkBuildings ? (uint8_t)definition->footprintRadiusClass : 0;
  const uint8_t travClass = checkBuildings ? (uint8_t)definition->terrainTraversalClass : 0;
  for (int i = 1; i <= samples; i++) {
    const double t = (double)i / samples;
    const double sx = ax + (bx - ax) * t;
    const double sy = ay + (by - ay) * t;
    if (TerrainClosed(sx,sy)) return false;
    if (checkBuildings && GridScratch_TestProjectedCellMaskBands((Q12)sy,(Q12)sx,radClass,travClass)) {
      return false;
    }
  }
  return true;
}

/* Starts a leg of the route: a move to the point that keeps the order and the final movement target (unlike
   ArmyRuntime_StartDirectMoveCommand it does not drop the order flags). Over open ground straight to the point without
   a plan: a plan of the original re-plans up to 64 units around (the units on the lines re-planned three times as
   many others as without lines in the test of 25.11.2026); a building or a unit in the way still makes the unit
   plan anew when it runs into it (ArmyRuntime_UpdateMovementAndWaypoints). Over closed ground the original plans. */
void StartLeg(ArmyMovementRuntime *movement,Q12 x,Q12 y)
{
  movement->movementStateFlags = movement->movementStateFlags | ARMY_MOVEMENT_ACTIVE;
  movement->movementStateFlags = movement->movementStateFlags & ~ARMY_MOVEMENT_ROUTE_POINT_REACHED;
  const Q12 unitX = (movement->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (movement->modelNodeRuntime->worldTransform).translation.y;
  ModelDefinition *def = (movement->entityRuntime != nullptr) ?
                         (movement->entityRuntime->common).ownership.modelDefinition() : nullptr;
  if (StraightOpen(unitX,unitY,x,y,def)) {
    (movement->fallbackPosition).worldXQ12 = x;
    (movement->fallbackPosition).worldYQ12 = y;
    movement->movementWorldXQ12 = x;
    movement->movementWorldYQ12 = y;
    movement->retryCountdown = ARMY_MOVEMENT_RETRY_TICKS;
    movement->lastCheckedWorldXQ12 = unitX;
    movement->lastCheckedWorldYQ12 = unitY;
    s_lightLegs++;
    return;
  }
  s_plannedLegs++;
  const PathingDestination resolved = EntityPathing_ResolveDestinationAndRebuildRoutes
                                          ((UQ12)y,(UQ12)x,movement->entityRuntime,&g_InGameRuntimeRoot->worldRuntime);
  (movement->fallbackPosition).worldXQ12 = resolved.fallbackWorldXQ12;
  (movement->fallbackPosition).worldYQ12 = resolved.fallbackWorldYQ12;
  movement->movementWorldXQ12 = resolved.primaryWorldXQ12;
  movement->movementWorldYQ12 = resolved.primaryWorldYQ12;
  movement->retryCountdown = ARMY_MOVEMENT_RETRY_TICKS;
  movement->lastCheckedWorldXQ12 = (movement->modelNodeRuntime->worldTransform).translation.x;
  movement->lastCheckedWorldYQ12 = (movement->modelNodeRuntime->worldTransform).translation.y;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Route search                                                                                                   */

/* Cheapest way through the network from any node near the start to any node near the target; an edge costs its
   length times (1 + 3 x its use by the routes found before). Fills the nodes; false when there is none. */
bool SearchRoute(double sx,double sy,double tx,double ty,const std::vector<uint16_t> &edgeUse,
                 std::vector<uint32_t> *outNodes,double *outLength,std::vector<uint32_t> *outEdges)
{
  static constexpr double END_REACH = 8.0 * Q;
  static std::vector<uint32_t> near;
  const size_t count = s_nodes.size();
  static std::vector<double> cost;
  static std::vector<uint32_t> previous;
  static std::vector<uint32_t> previousEdge;
  static std::vector<double> exitCost;
  cost.assign(count,1e30);
  previous.assign(count,UINT32_MAX);
  previousEdge.assign(count,UINT32_MAX);
  exitCost.assign(count,-1.0);
  NodesNear(tx,ty,END_REACH,&near);
  if (near.empty()) {
    return false;
  }
  for (uint32_t node : near) exitCost[node] = Distance(s_nodes[node].x,s_nodes[node].y,tx,ty);
  NodesNear(sx,sy,END_REACH,&near);
  if (near.empty()) {
    return false;
  }
  typedef std::pair<double,uint32_t> Entry;
  std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> open;
  for (uint32_t node : near) {
    cost[node] = Distance(s_nodes[node].x,s_nodes[node].y,sx,sy);
    open.push({cost[node],node});
  }
  double best = 1e30;
  uint32_t bestNode = UINT32_MAX;
  while (!open.empty()) {
    const Entry entry = open.top();
    open.pop();
    if (entry.first != cost[entry.second]) continue;
    if (entry.first >= best) break;
    if (exitCost[entry.second] >= 0.0 && entry.first + exitCost[entry.second] < best) {
      best = entry.first + exitCost[entry.second];
      bestNode = entry.second;
    }
    for (const LineEdge &edge : s_nodes[entry.second].adjacency) {
      /* a narrow section costs twice its length: where there is another way, the lines keep out of the narrow
         places, and only what must goes through them in single file */
      const double narrow = s_nodes[edge.to].section >= 0 ? 2.0 : 1.0;
      const double step = s_edgeLength[edge.edge] * narrow * (1.0 + 3.0 * edgeUse[edge.edge]);
      if (entry.first + step < cost[edge.to]) {
        cost[edge.to] = entry.first + step;
        previous[edge.to] = entry.second;
        previousEdge[edge.to] = edge.edge;
        open.push({cost[edge.to],edge.to});
      }
    }
  }
  if (bestNode == UINT32_MAX) {
    return false;
  }
  outNodes->clear();
  outEdges->clear();
  double length = exitCost[bestNode];
  for (uint32_t node = bestNode; node != UINT32_MAX; node = previous[node]) {
    outNodes->push_back(node);
    if (previousEdge[node] != UINT32_MAX) {
      outEdges->push_back(previousEdge[node]);
      length += s_edgeLength[previousEdge[node]];
    }
    else {
      length += Distance(s_nodes[node].x,s_nodes[node].y,sx,sy);
    }
  }
  std::reverse(outNodes->begin(),outNodes->end());
  *outLength = length;
  return true;
}

/* Up to LINES_MAX_ROUTES routes from the start to the target that leave each other: each one after the first must
   be at most 35 % (and 6 fields) longer than the first and share at most 70 % of its way with the ones before. */
int SearchRoutes(double sx,double sy,double tx,double ty,LineBatch *batch)
{
  std::vector<uint16_t> edgeUse(s_edgeLength.size(),0);
  std::vector<uint8_t> taken(s_edgeLength.size(),0);
  std::vector<uint32_t> nodes;
  std::vector<uint32_t> edges;
  double length = 0.0;
  batch->routeCount = 0;
  if (!SearchRoute(sx,sy,tx,ty,edgeUse,&nodes,&length,&edges)) {
    return 0;
  }
  /* the network must not make a long detour of a trip the plain ground allows straight: over open ground at most a
     quarter longer, around closed ground at most 2.5 times */
  const double straight = Distance(sx,sy,tx,ty);
  bool open = true;
  const int samples = (int)(straight / (0.5 * Q));
  for (int i = 1; i < samples && open; i++) {
    const double t = (double)i / samples;
    open = !TerrainClosed(sx + (tx - sx) * t,sy + (ty - sy) * t);
  }
  if (length > (open ? 1.25 * straight + 4.0 * Q : 2.5 * straight + 10.0 * Q)) {
    return 0;
  }
  batch->nodes[0] = nodes;
  batch->length[0] = length;
  batch->routeCount = 1;
  for (uint32_t edge : edges) {
    edgeUse[edge]++;
    taken[edge] = 1;
  }
  for (int attempt = 0; attempt < 3 * LINES_MAX_ROUTES && batch->routeCount < LINES_MAX_ROUTES; attempt++) {
    double alternativeLength = 0.0;
    if (!SearchRoute(sx,sy,tx,ty,edgeUse,&nodes,&alternativeLength,&edges)) {
      break;
    }
    double shared = 0.0;
    double total = 0.0;
    for (uint32_t edge : edges) {
      total += s_edgeLength[edge];
      if (taken[edge] != 0) shared += s_edgeLength[edge];
      edgeUse[edge]++;
    }
    if (alternativeLength > batch->length[0] * 1.35 + 6.0 * Q) {
      continue;
    }
    if (total <= 0.0 || shared > 0.7 * total) {
      continue;
    }
    for (uint32_t edge : edges) taken[edge] = 1;
    batch->nodes[batch->routeCount] = nodes;
    batch->length[batch->routeCount] = alternativeLength;
    batch->routeCount++;
  }
  return batch->routeCount;
}

/* The route points of a route from node index `from` on: one every LINES_POINT_SPACING_Q12 of way, at every turn of
   more than 60 degrees and where the route goes into or out of a narrow section, always the last node; nodes within
   1.5 fields of the unit are skipped. The points are far apart on purpose: the line gives the corridor, between the
   points the original planner spreads the units over the ground (route points every 2.5 and 4 fields strung them
   out on the line and jammed more units in the large battles: tests of 25.11.2026). */
void MakePoints(const std::vector<uint32_t> &nodes,size_t from,double ux,double uy,std::vector<int32_t> *outX,
                std::vector<int32_t> *outY)
{
  outX->clear();
  outY->clear();
  double since = 0.0;
  for (size_t i = from; i < nodes.size(); i++) {
    const LineNode &node = s_nodes[nodes[i]];
    if (i > from) {
      const LineNode &before = s_nodes[nodes[i - 1]];
      since += Distance(before.x,before.y,node.x,node.y);
    }
    const bool last = i + 1 == nodes.size();
    bool turn = false;
    if (!last && i > from) {
      const LineNode &before = s_nodes[nodes[i - 1]];
      const LineNode &after = s_nodes[nodes[i + 1]];
      const double a1 = atan2(node.y - before.y,node.x - before.x);
      const double a2 = atan2(after.y - node.y,after.x - node.x);
      double difference = fabs(a2 - a1);
      if (difference > M_PI) difference = 2.0 * M_PI - difference;
      turn = difference > 60.0 * M_PI / 180.0;
    }
    if (!last && i > from && s_nodes[nodes[i - 1]].section != node.section) {
      turn = true; /* into or out of a narrow section */
    }
    if (!last && since < (double)LINES_POINT_SPACING_Q12 && !turn) continue;
    if (!last && outX->empty() && Distance(node.x,node.y,ux,uy) < 1.5 * Q) continue;
    outX->push_back((int32_t)node.x);
    outY->push_back((int32_t)node.y);
    since = 0.0;
  }
}

/* The batch of units ordered at about the same time to about the same target, a new one when there is none. */
LineBatch *BatchFor(int faction,double sx,double sy,double tx,double ty,bool *outNew)
{
  *outNew = false;
  for (LineBatch &batch : s_batches) {
    if (!batch.used || batch.faction != faction || s_ticks - batch.tick > LINES_BATCH_TICKS) continue;
    if (Distance(batch.targetX,batch.targetY,tx,ty) > 8.0 * Q) continue;
    if (Distance(batch.startX,batch.startY,sx,sy) > 16.0 * Q) continue;
    return &batch;
  }
  LineBatch &batch = s_batches[s_batchNext];
  s_batchNext = (s_batchNext + 1) % BATCH_COUNT;
  batch = LineBatch();
  batch.used = true;
  batch.tick = s_ticks;
  batch.faction = faction;
  batch.startX = sx;
  batch.startY = sy;
  batch.targetX = tx;
  batch.targetY = ty;
  SearchRoutes(sx,sy,tx,ty,&batch);
  *outNew = true;
  return &batch;
}

void Report()
{
  if (s_ticks - s_reportTick < 5u * 60u * 20u) {
    return;
  }
  s_reportTick = s_ticks;
  if (!s_loaded) {
    return;
  }
  /* two lines: a log line holds about 330 characters */
  AiImproved_Log("Linien: %u Fahrten ueber das Wegenetz (%u versetzt aufgefahren, %u Gruppen auf zusammen %u Linien "
                 "verteilt, %u ohne Weg im Netz); Engstellen: %u eingelassen, %u-mal gewartet (laengste %u s, %u nach "
                 "Ablauf eingelassen)",
                 s_stats.trips,s_stats.staggeredJoins,s_stats.spreadGroups,s_stats.spreadLines,s_stats.noRoute,
                 s_stats.admitted,
                 s_stats.waits,s_stats.longestWait / 20u,s_stats.waitTimeouts);
  AiImproved_Log("Linien: nicht weggeschoben %u stehende; zurueckgesetzt: %u im Weg (%u rueckwaerts), %u selbst "
                 "(%u bei Gegenverkehr, %u nach 2 s beendet), %u zurueck auf den Platz; Linienabschnitte %u gerade, "
                 "%u geplant",
                 s_stats.pushStanding,s_stats.stepBack,s_stats.stepBackReverse,s_stats.selfReverse,
                 s_stats.selfReverseHeadOn,s_stats.reverseCut,s_stats.returns,s_lightLegs,s_plannedLegs);
  s_lightLegs = 0;
  s_plannedLegs = 0;
  s_stats = LineStats();
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Narrow sections                                                                                                */

int SectionAt(double x,double y)
{
  const int node = NearestNode(x,y,2.0 * Q);
  return node >= 0 ? s_nodes[(size_t)node].section : -1;
}

int SignOf(int section,double dx,double dy)
{
  const LineSection &s = s_sections[(size_t)section];
  return (dx * s.axisX + dy * s.axisY) >= 0.0 ? 0 : 1;
}

struct Occupant {
  int slot;
  int sign;
  int faction;
};

struct Approach {
  int slot;
  int section;
  int sign;
};

/* a damaged unit of the AI on its way home (ki.ini "reparatur_vorfahrt") */
bool GoesHomeForRepair(const ArmyRuntimeSlot *army)
{
  return AiImproved_IsActive() && AiImproved_IsAiFaction((int)army->factionIndex) && AiImproved_UnitRetreating(army);
}

void UpdateSections()
{
  if (s_sections.empty()) {
    return;
  }
  const bool repairFirst = AiImproved_RepairFirstActive();
  static std::vector<std::vector<Occupant>> occupants;
  static std::vector<Approach> approaching;
  /* Keep inner vector capacities across ticks so UpdateSections does zero heap allocations per tick! */
  occupants.resize(s_sections.size());
  for (auto &vec : occupants) {
    vec.clear();
  }
  approaching.clear();
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    if (!IsLineVehicle(army,true)) continue;
    LineUnit *unit = UnitOf(army);
    const Q12 x = PosX(army);
    const Q12 y = PosY(army);
    if (x != unit->lastX || y != unit->lastY) {
      unit->lastX = x;
      unit->lastY = y;
      unit->lastMoveTick = s_ticks;
    }
    if (s_ticks - unit->snapTick >= 40u) {
      unit->progressing = Distance(x,y,unit->snapX,unit->snapY) >= 0.5 * Q;
      unit->snapX = x;
      unit->snapY = y;
      unit->snapTick = s_ticks;
    }
    /* Fabriktor (from Open Thandor Rust, 13.12.2026): neither a unit that leaves its factory nor one that is
       leaving a door lane waits before a section */
    if (!Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED) ||
        (int32_t)(s_ticks - unit->doorStepUntil) < 0) {
      unit->admitted = false;
      unit->section = -1;
      unit->queued = false;
      continue;
    }
    double dx;
    double dy;
    TravelDirection(army,&dx,&dy);
    const int inside = SectionAt(x,y);
    if (inside >= 0) {
      if (!unit->admitted || unit->section != inside) {
        unit->admitted = true;
        unit->section = inside;
        unit->sign = SignOf(inside,dx,dy);
        unit->admitTick = s_ticks;
        unit->admitX = x;
        unit->admitY = y;
      }
      unit->queued = false;
      /* only a unit that gets on holds the other direction back (just let in, or half a field in the last 2 s);
         one that stands or shuffles about inside does not */
      if (s_ticks - unit->admitTick < 60u || unit->progressing) {
        occupants[(size_t)inside].push_back({slot,unit->sign,(int)army->factionIndex});
      }
      continue;
    }
    int ahead = -1;
    for (double distance : {1.2,2.2,3.2}) {
      ahead = SectionAt(x + dx * distance * Q,y + dy * distance * Q);
      if (ahead >= 0) break;
    }
    if (ahead < 0) {
      unit->admitted = false;
      unit->section = -1;
      unit->queued = false;
      continue;
    }
    approaching.push_back({slot,ahead,SignOf(ahead,dx,dy)});
  }
  /* how long the first unit of each section and direction has been waiting for the other direction to clear */
  static std::vector<uint32_t> waitingSince;
  waitingSince.assign(s_sections.size() * 2,UINT32_MAX);
  for (const Approach &approach : approaching) {
    const LineUnit &unit = s_units[(size_t)approach.slot];
    if (!unit.queued || !unit.queuedOpposite || unit.queueSection != approach.section) continue;
    uint32_t &since = waitingSince[(size_t)approach.section * 2 + (size_t)unit.queueSign];
    if (since == UINT32_MAX || (int32_t)(unit.queuedSince - since) < 0) since = unit.queuedSince;
  }
  /* per section and direction: the factions whose damaged units come home through it, and how many are inside */
  static std::vector<uint8_t> repairComing;
  static std::vector<uint8_t> repairInside;
  repairComing.assign(s_sections.size() * 2,0);
  repairInside.assign(s_sections.size() * 16,0);
  if (repairFirst) {
    for (const Approach &approach : approaching) {
      const ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[approach.slot];
      if (GoesHomeForRepair(army)) {
        repairComing[(size_t)approach.section * 2 + (size_t)approach.sign] |= (uint8_t)(1u << (army->factionIndex & 7));
      }
    }
    for (size_t section = 0; section < s_sections.size(); section++) {
      for (const Occupant &occupant : occupants[section]) {
        if (GoesHomeForRepair(&g_ArmyRuntimeSlots[occupant.slot])) {
          repairComing[section * 2 + (size_t)occupant.sign] |= (uint8_t)(1u << (occupant.faction & 7));
          repairInside[section * 16 + (size_t)occupant.sign * 8 + (size_t)(occupant.faction & 7)]++;
        }
      }
    }
  }
  for (const Approach &approach : approaching) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[approach.slot];
    LineUnit *unit = UnitOf(army);
    if (unit->admitted && unit->section == approach.section && unit->sign == approach.sign) {
      unit->queued = false;
      continue;
    }
    const int faction = (int)army->factionIndex;
    bool opposite = false;
    int oppositeSlot = -1;
    for (const Occupant &occupant : occupants[(size_t)approach.section]) {
      if (occupant.slot == approach.slot || !SameOrAllied(faction,occupant.faction)) continue;
      /* kolonne: a vehicle of the same march order is part of the column, never oncoming traffic */
      if (Lines_SameMarch(army,&g_ArmyRuntimeSlots[occupant.slot])) continue;
      if (occupant.sign != approach.sign) {
        opposite = true;
        oppositeSlot = occupant.slot;
        break;
      }
    }
    /* the other side has waited its turn: no more of this direction (one-lane bridge) */
    const uint32_t otherSince = waitingSince[(size_t)approach.section * 2 + (size_t)(1 - approach.sign)];
    const bool goesHome = repairFirst && GoesHomeForRepair(army);
    uint8_t &homeInside = repairInside[(size_t)approach.section * 16 + (size_t)approach.sign * 8 + (size_t)(faction & 7)];
    const bool computer = repairFirst && AiImproved_IsActive() && AiImproved_IsAiFaction(faction);
    /* damaged ones first; of them at most three at a time, unless the base is attacked */
    const bool repairTurn = computer && !goesHome &&
        (repairComing[(size_t)approach.section * 2 + (size_t)(1 - approach.sign)] >> (faction & 7) & 1u) != 0;
    const bool homeFull = goesHome && homeInside >= LINES_REPAIR_AT_ONCE &&
                          g_GameFactionRuntimeImage.records[faction].primaryAnchorCooldown == 0;
    const bool otherTurn = !opposite && !goesHome && otherSince != UINT32_MAX && s_ticks - otherSince >= LINES_TURN_TICKS;
    bool tooClose = false;
    LineSection &section = s_sections[(size_t)approach.section];
    const int lastSlot = section.lastEntrant[approach.sign];
    if (!opposite && !otherTurn && lastSlot >= 0 && lastSlot != approach.slot) {
      ArmyRuntimeSlot *last = &g_ArmyRuntimeSlots[lastSlot];
      if (IsLineVehicle(last,true) && Any(last->movementStateFlags & ARMY_MOVEMENT_ACTIVE) &&
          SameOrAllied(faction,(int)last->factionIndex)) {
        LineUnit *lastUnit = UnitOf(last);
        if (lastUnit->admitted && lastUnit->section == approach.section && lastUnit->sign == approach.sign &&
            (s_ticks - lastUnit->admitTick < 60u || lastUnit->progressing) &&
            Distance(PosX(last),PosY(last),lastUnit->admitX,lastUnit->admitY) < (double)LINES_ENTRY_GAP_Q12 &&
            s_ticks - section.lastEntrantTick[approach.sign] < 10u * 20u) {
          tooClose = true;
        }
      }
    }
    if (opposite || otherTurn || tooClose || repairTurn || homeFull) {
      if (!unit->queued || unit->queueSection != approach.section || unit->queueSign != approach.sign) {
        unit->queued = true;
        unit->queuedSince = s_ticks;
        unit->queueSection = approach.section;
        unit->queueSign = approach.sign;
        s_stats.waits++;
        if (s_detailLogs < 40) {
          s_detailLogs++;
          char why[96];
          if (opposite) {
            ArmyRuntimeSlot *other = &g_ArmyRuntimeSlots[oppositeSlot];
            snprintf(why,sizeof why,"Gegenverkehr drin: Einheit %d (ARM %u) der Partei %d bei %d/%d",oppositeSlot,
                     (unsigned)other->armyAssetId,(int)other->factionIndex,PosX(other) >> 12,PosY(other) >> 12);
          }
          else if (repairTurn) {
            snprintf(why,sizeof why,"beschaedigte Einheiten kommen heim");
          }
          else if (homeFull) {
            snprintf(why,sizeof why,"schon %d beschaedigte drin",(int)homeInside);
          }
          else if (otherTurn) {
            snprintf(why,sizeof why,"die Gegenseite ist dran");
          }
          else {
            snprintf(why,sizeof why,"Abstand zum Vordermann");
          }
          AiImproved_Log("Linien: Einheit %d (ARM %u) der Partei %d wartet vor Engstelle %d bei %d/%d (%s)",
                         approach.slot,(unsigned)army->armyAssetId,faction,approach.section,PosX(army) >> 12,
                         PosY(army) >> 12,why);
        }
      }
      unit->queuedOpposite = opposite;
      if (repairTurn) s_stats.repairWaits++;
      if (s_ticks - unit->queuedSince <
          (computer && (opposite || repairTurn || homeFull) ? LINES_MAX_WAIT_COMPUTER_TICKS : LINES_MAX_WAIT_TICKS)) {
        continue;
      }
      s_stats.waitTimeouts++;
    }
    if (goesHome) homeInside++;
    unit->queuedOpposite = false;
    if (unit->queued) {
      s_stats.longestWait = std::max(s_stats.longestWait,s_ticks - unit->queuedSince);
    }
    unit->queued = false;
    unit->admitted = true;
    unit->section = approach.section;
    unit->sign = approach.sign;
    unit->admitTick = s_ticks;
    unit->admitX = PosX(army);
    unit->admitY = PosY(army);
    section.lastEntrant[approach.sign] = approach.slot;
    section.lastEntrantTick[approach.sign] = s_ticks;
    occupants[(size_t)approach.section].push_back({approach.slot,approach.sign,faction});
    s_stats.admitted++;
  }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Backing off                                                                                                    */

/* Of two units of the same bloc that block each other, true when `self` may stay and `other` has to back off. */
bool HasPriority(const ArmyRuntimeSlot *self,const LineUnit *selfUnit,const ArmyRuntimeSlot *other,
                 const LineUnit *otherUnit)
{
  if (selfUnit->admitted && otherUnit->admitted && selfUnit->section == otherUnit->section &&
      selfUnit->sign != otherUnit->sign) {
    return selfUnit->admitTick <= otherUnit->admitTick; /* in a section: who came in first goes on */
  }
  const bool selfHuman = !AiImproved_ComputerPlaysFaction((int)self->factionIndex);
  const bool otherHuman = !AiImproved_ComputerPlaysFaction((int)other->factionIndex);
  if (selfHuman != otherHuman) {
    return selfHuman;
  }
  return SlotOf(self) < SlotOf(other);
}

void StartReverse(ArmyRuntimeSlot *army,LineUnit *unit,bool headOn)
{
  double fx;
  double fy;
  HeadingVector(FacingOf(army),&fx,&fy);
  const double x = PosX(army);
  const double y = PosY(army);
  const ModelDefinition *const definition = DefinitionOf(army);
  const int radius = (definition != nullptr) ? (int)definition->footprintRadius : 0;
  double distance = (double)LINES_REVERSE_Q12;
  /* inside a section against its direction: back out of it, behind its end */
  const int inside = SectionAt(x,y);
  if (inside >= 0) {
    double farthest = 0.0;
    for (uint32_t end : s_sections[(size_t)inside].ends) {
      const double along = -((s_nodes[end].x - x) * fx + (s_nodes[end].y - y) * fy);
      farthest = std::max(farthest,along);
    }
    if (farthest > 0.0) distance = std::min(10.0 * Q,std::max(distance,farthest + 1.5 * Q));
  }
  for (double share : {1.0,0.6,0.35}) {
    const Q12 rx = (Q12)(x - fx * distance * share);
    const Q12 ry = (Q12)(y - fy * distance * share);
    const Q12 mx = (Q12)(x - fx * distance * share * 0.5);
    const Q12 my = (Q12)(y - fy * distance * share * 0.5);
    if (!CanStandAt(army,rx,ry) || !CanStandAt(army,mx,my)) continue;
    /* Fabriktor (from Open Thandor Rust, 13.12.2026): nobody backs up into a factory's door lane */
    if (ArmyEvade_InFactoryDoor((int)army->factionIndex,rx,ry,radius) ||
        ArmyEvade_InFactoryDoor((int)army->factionIndex,mx,my,radius)) continue;
    ArmyMovementRuntime *movement = MovementOf(army);
    movement->movementWorldXQ12 = rx;
    movement->movementWorldYQ12 = ry;
    movement->movementStateFlags = movement->movementStateFlags & ~ARMY_MOVEMENT_ROUTE_POINT_REACHED;
    unit->reversing = true;
    unit->reverseX = rx;
    unit->reverseY = ry;
    unit->reverseUntil = s_ticks + 8u * 20u;
    unit->lastReverse = s_ticks;
    unit->reverseStart = s_ticks;
    unit->blockedSince = s_ticks;
    s_stats.selfReverse++;
    if (headOn) s_stats.selfReverseHeadOn++;
    if (s_detailLogs < 40) {
      s_detailLogs++;
      AiImproved_Log("Linien: Einheit %d (ARM %u) der Partei %d sitzt bei %d/%d fest%s und setzt %.1f Einheiten "
                     "zurueck",SlotOf(army),(unsigned)army->armyAssetId,(int)army->factionIndex,(int)(x / Q),
                     (int)(y / Q),headOn ? " (Gegenverkehr)" : "",distance * share / Q);
    }
    return;
  }
}

void UpdateReversing()
{
  const bool reverseOn = AiImproved_ReverseActive();
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    if (!IsLineVehicle(army,false)) continue;
    LineUnit *unit = UnitOf(army);
    ArmyMovementRuntime *movement = MovementOf(army);
    const bool active = Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
    if (unit->reversing) {
      const bool there = Distance(PosX(army),PosY(army),unit->reverseX,unit->reverseY) < 0.35 * Q;
      const bool pointGone = Distance(movement->movementWorldXQ12,movement->movementWorldYQ12,unit->reverseX,
                                      unit->reverseY) > 0.5 * Q;
      if (!active || there || pointGone || (int32_t)(s_ticks - unit->reverseUntil) >= 0) {
        unit->reversing = false;
        if (active) unit->holdUntil = s_ticks + 30u;
      }
      else if (s_ticks - unit->reverseStart >= LINES_REVERSE_MAX_TICKS) {
        /* from Open Thandor Rust (6.12.2026): rear first for 2 s at most (tanks backed up for up to 5.6 s there),
           then the way goes on forwards - the engine plans anew from here - and no backing up for 2 s */
        unit->reversing = false;
        unit->noReverseUntil = s_ticks + LINES_REVERSE_PAUSE_TICKS;
        if (unit->route && unit->next < unit->pointX.size()) {
          /* on a line: the leg to its current line point again (a reached route point would skip that point) */
          StartLeg(movement,unit->pointX[unit->next],unit->pointY[unit->next]);
        }
        else {
          /* the backing-off point replaced the route point: the engine plans anew towards the move target */
          movement->movementWorldXQ12 = PosX(army);
          movement->movementWorldYQ12 = PosY(army);
          movement->movementStateFlags = movement->movementStateFlags | ARMY_MOVEMENT_ROUTE_POINT_REACHED;
          movement->retryCountdown = 0;
        }
        s_stats.reverseCut++;
      }
      continue;
    }
    /* going back to its place after making way */
    if (unit->returnPending) {
      if (active) {
        continue; /* still on its step (a new order would have dropped the return) */
      }
      if (Any(army->commandModeFlags & (ARMY_COMMAND_MODE_TARGET_ARMY | ARMY_COMMAND_MODE_TARGET_POSITION)) ||
          (int32_t)(s_ticks - unit->returnGiveUp) >= 0 ||
          Distance(PosX(army),PosY(army),unit->stepX,unit->stepY) > 1.5 * Q) {
        unit->returnPending = false;
        continue;
      }
      {
        /* Fabriktor (from Open Thandor Rust, 13.12.2026): a place in a factory's door lane is not taken again */
        const ModelDefinition *const definition = DefinitionOf(army);
        if (definition != nullptr && ArmyEvade_InFactoryDoor((int)army->factionIndex,unit->returnX,unit->returnY,
                                                             (int)definition->footprintRadius)) {
          unit->returnPending = false;
          continue;
        }
      }
      if ((int32_t)(s_ticks - unit->returnAt) >= 0) {
        if (CanStandAt(army,unit->returnX,unit->returnY)) {
          const Q12 rx = unit->returnX;
          const Q12 ry = unit->returnY;
          unit->returnPending = false;
          ArmyRuntime_StartRoutedMoveCommand(ry,rx,movement);
          Lines_NoteStepMove(army,rx,ry,false,PosX(army),PosY(army));
          s_stats.returns++;
        }
        else {
          unit->returnAt = s_ticks + 40u;
        }
      }
      continue;
    }
    if (!reverseOn || !active || unit->queued || (int32_t)(s_ticks - unit->holdUntil) < 0) continue;
    if (!JustNow(unit->blockedLast)) continue;
    if (s_ticks - unit->blockedSince < LINES_STUCK_TICKS) {
      /* after a second: a unit waiting before a section in the way out of it backs off at once */
      if (s_ticks - unit->blockedSince >= 20u && unit->blocker >= 0) {
        ArmyRuntimeSlot *blocker = &g_ArmyRuntimeSlots[unit->blocker];
        if (blocker->modelNodeRuntime != nullptr && IsLineVehicle(blocker,false)) {
          LineUnit *blockerUnit = UnitOf(blocker);
          if (blockerUnit->queued && !blockerUnit->reversing && s_ticks - blockerUnit->lastReverse >= 8u * 20u &&
              HeadingDifference(FacingOf(army),FacingOf(blocker)) > DEGREES(120) &&
              SameOrAllied((int)army->factionIndex,(int)blocker->factionIndex)) {
            StartReverse(blocker,blockerUnit,true);
          }
        }
      }
      continue;
    }
    if (s_ticks - unit->lastReverse < 8u * 20u || (int32_t)(s_ticks - unit->noReverseUntil) < 0) continue;
    const uint32_t blockedFor = s_ticks - unit->blockedSince;
    bool headOn = false;
    if (unit->blocker >= 0) {
      ArmyRuntimeSlot *blocker = &g_ArmyRuntimeSlots[unit->blocker];
      if (blocker->modelNodeRuntime == nullptr) {
        unit->blockedSince = s_ticks;
        continue;
      }
      LineUnit *blockerUnit = UnitOf(blocker);
      if (blockerUnit->queued && IsLineVehicle(blocker,false) && s_ticks - blockerUnit->lastReverse >= 8u * 20u &&
          HeadingDifference(FacingOf(army),FacingOf(blocker)) > DEGREES(120) &&
          SameOrAllied((int)army->factionIndex,(int)blocker->factionIndex)) {
        /* it waits before the section this one is coming out of, right in its way: it backs off */
        StartReverse(blocker,blockerUnit,true);
        continue;
      }
      if (blockerUnit->queued || blockerUnit->reversing) continue; /* it waits or is backing off: wait too */
      const bool blockerActive = Any(blocker->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
      if (SameOrAllied((int)army->factionIndex,(int)blocker->factionIndex)) {
        const uint32_t difference = HeadingDifference(FacingOf(army),FacingOf(blocker));
        if (blockerActive && difference < DEGREES(60)) continue;   /* following it: a queue, not a jam */
        if (blockerActive && Lines_SameMarch(army,blocker)) continue; /* kolonne: the own column, a queue too */
        if (!blockerActive) {
          if (blockedFor < 2u * LINES_STUCK_TICKS) continue;        /* standing: its making way comes first */
        }
        else {
          headOn = difference > DEGREES(120);
          if (HasPriority(army,unit,blocker,blockerUnit)) continue; /* the other one backs off */
        }
      }
      else if (blockedFor < 3u * LINES_STUCK_TICKS) {
        continue; /* an enemy: give it a while, it may be fought */
      }
    }
    else if (blockedFor < 2u * LINES_STUCK_TICKS) {
      continue; /* a building or a wreck: once, to plan anew */
    }
    StartReverse(army,unit,headOn);
  }
}

} /* namespace */

/* ---------------------------------------------------------------------------------------------------------------- */
/* Public interface                                                                                                  */

int Lines_WayBeyondNarrow(Q12 homeX,Q12 homeY,Q12 foeX,Q12 foeY,Q12 *outX,Q12 *outY,int capacity)
{
  if (s_nodes.empty() || s_sections.empty()) {
    return 0;
  }
  const std::vector<uint16_t> edgeUse(s_edgeLength.size(),0);
  std::vector<uint32_t> nodes;
  std::vector<uint32_t> edges;
  double length = 0.0;
  if (!SearchRoute(homeX,homeY,foeX,foeY,edgeUse,&nodes,&length,&edges)) {
    return 0;
  }
  double along = 0.0;
  double leftAt = -1.0; /* way at the end of the last narrow section near the base */
  int count = 0;
  for (size_t i = 0; i < nodes.size(); i++) {
    const LineNode &node = s_nodes[nodes[i]];
    along += i == 0 ? Distance(homeX,homeY,node.x,node.y)
                    : Distance(s_nodes[nodes[i - 1]].x,s_nodes[nodes[i - 1]].y,node.x,node.y);
    if (along > std::min(0.6 * length,LINES_OUTSIDE_MAX_WAY)) break;
    if (node.section >= 0) {
      if (count >= 4) break; /* room enough before the next narrow place */
      leftAt = along;
      count = 0;
      continue;
    }
    if (leftAt < 0.0 || along < leftAt + 5.0 * Q) continue;
    if (count >= capacity || along > leftAt + 18.0 * Q) break;
    outX[count] = (Q12)node.x;
    outY[count] = (Q12)node.y;
    count++;
  }
  return count;
}

void Lines_OnSessionStart()
{
  ClearNetwork();
  s_gaveUp = false;
  s_loadTries = 0;
  s_nextLoadTry = 0;
  s_ticks = 0;
  s_reportTick = 0;
  s_detailLogs = 0;
  s_stats = LineStats();
  s_units.assign(ARMY_RUNTIME_SLOT_COUNT,LineUnit());
  for (LineBatch &batch : s_batches) batch = LineBatch();
  s_batchNext = 0;
}

void Lines_OnSimulationStep(uint32_t stepTicks,WorldRuntimeContext *worldRuntime)
{
  (void)worldRuntime;
  s_ticks += stepTicks;
  s_stepTicks = stepTicks != 0 ? stepTicks : 1;
  const bool linesOn = AiImproved_LinesActive();
  const bool singleFileOn = AiImproved_SingleFileActive();
  const bool reverseOn = AiImproved_ReverseActive();
  if (!linesOn && !singleFileOn && !reverseOn) {
    return;
  }
  if (g_ArmyRuntimeSlots == nullptr) {
    return;
  }
  if (s_units.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_units.assign(ARMY_RUNTIME_SLOT_COUNT,LineUnit());
  }
  /* the network: first try one second into the level (the scratch grid and the units are there), then every 20 s
     for 3 minutes (ki_plaetze.exe may be computing the file of a map editor map) */
  if (!s_loaded && !s_gaveUp && (linesOn || singleFileOn) && (int32_t)(s_ticks - s_nextLoadTry) >= 0 &&
      s_ticks >= 20u && g_GridScratchPrimary != nullptr) {
    s_loadTries++;
    if (!LoadNetwork() && !s_gaveUp) {
      s_nextLoadTry = s_ticks + 20u * 20u;
      if (s_loadTries >= 10) {
        s_gaveUp = true;
        char name[64] = "";
        AiMapSites_LevelFileNameOf(name,sizeof name);
        Thandor_Log("Linien: keine Datei ki-plaetze/%s.txt, die Einheiten fahren ohne Linien wie bisher",name);
      }
    }
  }
  if (s_loaded && singleFileOn && !s_sections.empty()) {
    UpdateSections();
  }
  else if (!singleFileOn) {
    for (LineUnit &unit : s_units) unit.queued = false;
  }
  UpdateReversing();
  Report();
}

void Lines_OnMoveStarted(ArmyMovementRuntime *movementRuntime,Q12 targetWorldXQ12,Q12 targetWorldYQ12)
{
  (void)targetWorldXQ12;
  (void)targetWorldYQ12;
  if (g_ArmyRuntimeSlots == nullptr || movementRuntime == nullptr) {
    return;
  }
  ArmyRuntimeSlot *army = reinterpret_cast<ArmyRuntimeSlot *>(movementRuntime);
  LineUnit *unit = UnitOf(army);
  if (unit == nullptr) {
    return;
  }
  /* a new order ends what the unit did for this module */
  unit->route = false;
  unit->reversing = false;
  unit->returnPending = false;
  unit->holdUntil = 0;
  if (!AiImproved_LinesActive() || !s_loaded || !IsLineVehicle(army,true)) {
    return;
  }
  if (!Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
      Any(army->movementStateFlags & (ARMY_MOVEMENT_LOCKED | ARMY_MOVEMENT_WAYPOINTS_QUEUED |
                                      ARMY_MOVEMENT_SPECIAL_BEHAVIOR))) {
    return;
  }
  const double sx = PosX(army);
  const double sy = PosY(army);
  const double tx = movementRuntime->movementTargetWorldXQ12;
  const double ty = movementRuntime->movementTargetWorldYQ12;
  if (Distance(sx,sy,tx,ty) < (double)LINES_MIN_TRIP_Q12) {
    return;
  }
  bool fresh = false;
  LineBatch *batch = BatchFor((int)army->factionIndex,sx,sy,tx,ty,&fresh);
  if (batch->routeCount == 0) {
    if (fresh) s_stats.noRoute++;
    return;
  }
  /* each unit once onto one of the batch's routes: the nearest entry plus the way from there, every unit already on
     that route counting LINES_LOAD_PENALTY_Q12 */
  int bestRoute = -1;
  size_t bestFrom = 0;
  double bestCost = 1e30;
  for (int r = 0; r < batch->routeCount; r++) {
    const std::vector<uint32_t> &nodes = batch->nodes[r];
    size_t from = 0;
    double entry = 1e30;
    const size_t reach = std::max<size_t>(1,nodes.size() / 2);
    for (size_t i = 0; i < reach; i++) {
      const double d = Distance(sx,sy,s_nodes[nodes[i]].x,s_nodes[nodes[i]].y);
      if (d < entry) {
        entry = d;
        from = i;
      }
    }
    double rest = 0.0;
    for (size_t i = from + 1; i < nodes.size(); i++) {
      rest += Distance(s_nodes[nodes[i - 1]].x,s_nodes[nodes[i - 1]].y,s_nodes[nodes[i]].x,s_nodes[nodes[i]].y);
    }
    const double cost = entry + rest + (double)LINES_LOAD_PENALTY_Q12 * batch->assigned[r];
    if (cost < bestCost) {
      bestCost = cost;
      bestRoute = r;
      bestFrom = from;
    }
  }
  if (bestRoute < 0) {
    return;
  }
  /* from Open Thandor Rust (6.12.2026): the unit joins its line two to four points (4.5 fields each) past its nearest
     point, by its place in the batch, so the first stretch is its own way and a packed group does not crowd onto one
     entry point (Asgard in Rust: 9 instead of 6 of 12 away after 30 s, oncoming groups 6 instead of 4 of 12) */
  const std::vector<uint32_t> &chosen = batch->nodes[bestRoute];
  const double ahead = (double)LINES_JOIN_STEP_Q12 *
                       (double)(LINES_JOIN_AHEAD + (uint32_t)batch->members % LINES_JOIN_STAGGER);
  size_t joinFrom = bestFrom;
  for (double along = 0.0; joinFrom + 1 < chosen.size() && along < ahead; joinFrom++) {
    along += Distance(s_nodes[chosen[joinFrom]].x,s_nodes[chosen[joinFrom]].y,s_nodes[chosen[joinFrom + 1]].x,
                      s_nodes[chosen[joinFrom + 1]].y);
  }
  MakePoints(chosen,joinFrom,sx,sy,&unit->pointX,&unit->pointY);
  if (unit->pointX.empty()) {
    return;
  }
  if (joinFrom != bestFrom) {
    s_stats.staggeredJoins++;
  }
  batch->assigned[bestRoute]++;
  batch->members++;
  if (batch->members == 2 && batch->routeCount > 1 && !batch->counted) {
    batch->counted = true;
    s_stats.spreadGroups++;
    s_stats.spreadLines += (uint32_t)batch->routeCount;
  }
  unit->route = true;
  unit->finalX = movementRuntime->movementTargetWorldXQ12;
  unit->finalY = movementRuntime->movementTargetWorldYQ12;
  unit->next = 0;
  s_stats.trips++;
  StartLeg(movementRuntime,unit->pointX[0],unit->pointY[0]);
}

void Lines_UpdateLeg(ArmyMovementRuntime *movementRuntime)
{
  if (s_units.empty() || movementRuntime == nullptr) {
    return;
  }
  ArmyRuntimeSlot *army = reinterpret_cast<ArmyRuntimeSlot *>(movementRuntime);
  const int slot = SlotOf(army);
  if (slot < 0 || !s_units[(size_t)slot].route) {
    return;
  }
  LineUnit *unit = UnitOf(army);
  if (!unit->route) {
    return;
  }
  const ArmyMovementStateFlags flags = army->movementStateFlags;
  if (!AiImproved_LinesActive() || !Any(flags & ARMY_MOVEMENT_ACTIVE) || Any(flags & ARMY_MOVEMENT_LOCKED) ||
      (Any(flags & ARMY_MOVEMENT_DIRECT) && Any(flags & ARMY_MOVEMENT_TARGET_FOLLOWING)) ||
      movementRuntime->movementTargetWorldXQ12 != unit->finalX ||
      movementRuntime->movementTargetWorldYQ12 != unit->finalY || army->modelNodeRuntime == nullptr) {
    unit->route = false; /* the move has ended or another order took over */
    return;
  }
  if (unit->reversing) {
    return;
  }
  const double x = PosX(army);
  const double y = PosY(army);
  const size_t count = unit->pointX.size();
  const double px = unit->pointX[unit->next];
  const double py = unit->pointY[unit->next];
  bool advance = Distance(x,y,px,py) < 1.6 * Q;
  if (!advance && unit->next + 1 < count) {
    const double nx = unit->pointX[unit->next + 1];
    const double ny = unit->pointY[unit->next + 1];
    advance = Distance(x,y,nx,ny) < Distance(px,py,nx,ny) - 0.4 * Q; /* already past it */
  }
  if (!advance) {
    return;
  }
  unit->next++;
  if (unit->next >= count) {
    unit->route = false;
    StartLeg(movementRuntime,unit->finalX,unit->finalY);
    return;
  }
  StartLeg(movementRuntime,unit->pointX[unit->next],unit->pointY[unit->next]);
}

bool Lines_ContinueRoute(ArmyMovementRuntime *movementRuntime)
{
  if (s_units.empty() || movementRuntime == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *army = reinterpret_cast<ArmyRuntimeSlot *>(movementRuntime);
  const int slot = SlotOf(army);
  if (slot < 0 || !s_units[(size_t)slot].route) {
    return false;
  }
  LineUnit *unit = UnitOf(army);
  if (!unit->route || !AiImproved_LinesActive() || !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
      movementRuntime->movementTargetWorldXQ12 != unit->finalX ||
      movementRuntime->movementTargetWorldYQ12 != unit->finalY) {
    unit->route = false;
    return false;
  }
  /* the route end of this leg is reached (or the nearest point the planner found to it): on to the next point */
  unit->next++;
  if (unit->next >= unit->pointX.size()) {
    unit->route = false;
    return false; /* the engine's own last leg to the final target */
  }
  StartLeg(movementRuntime,unit->pointX[unit->next],unit->pointY[unit->next]);
  return true;
}

bool Lines_HasRoute(const ArmyRuntimeSlot *armyRuntime)
{
  const int slot = SlotOf(armyRuntime);
  return slot >= 0 && !s_units.empty() && s_units[(size_t)slot].route &&
         s_units[(size_t)slot].model == (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime;
}

/* The goal of a unit's move: the final target of its trip along the lines, else the target of its move.
   ThJaNDoR fix: allow ARMY_MOVEMENT_TARGET_FOLLOWING for group attacks and player attack-clicks so
   Lines_SameMarch ("kolonne") stays active while an army marches out of base! */
static bool MarchGoal(const ArmyRuntimeSlot *army,Q12 *outX,Q12 *outY)
{
  if (army == nullptr || army->modelNodeRuntime == nullptr || !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
      Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
    return false;
  }
  if (Lines_HasRoute(army)) {
    const LineUnit &unit = s_units[(size_t)SlotOf(army)];
    *outX = unit.finalX;
    *outY = unit.finalY;
    return true;
  }
  if (Any(army->movementStateFlags & ARMY_MOVEMENT_TARGET_FOLLOWING) &&
      Any(army->movementStateFlags & ARMY_MOVEMENT_DIRECT)) {
    return false;
  }
  const ArmyMovementRuntime *movement = reinterpret_cast<const ArmyMovementRuntime *>(army);
  *outX = movement->movementTargetWorldXQ12;
  *outY = movement->movementTargetWorldYQ12;
  return true;
}

bool Lines_SameMarch(const ArmyRuntimeSlot *unitArmy,const ArmyRuntimeSlot *otherArmy)
{
  if (!AiImproved_ColumnActive() || unitArmy == nullptr || otherArmy == nullptr || unitArmy == otherArmy ||
      !SameOrAllied((int)unitArmy->factionIndex,(int)otherArmy->factionIndex)) {
    return false;
  }
  Q12 ax;
  Q12 ay;
  Q12 bx;
  Q12 by;
  if (!MarchGoal(unitArmy,&ax,&ay) || !MarchGoal(otherArmy,&bx,&by)) {
    return false;
  }
  /* one group order: goals close together (a formation spreads them over a few fields) */
  const int64_t apartX = (int64_t)ax - bx;
  const int64_t apartY = (int64_t)ay - by;
  const int64_t near = (int64_t)LINES_COLUMN_GOALS_Q12;
  if (apartX * apartX + apartY * apartY > near * near) {
    return false;
  }
  /* and both drive the same way to them */
  const int64_t oursX = (int64_t)ax - PosX(unitArmy);
  const int64_t oursY = (int64_t)ay - PosY(unitArmy);
  const int64_t theirsX = (int64_t)bx - PosX(otherArmy);
  const int64_t theirsY = (int64_t)by - PosY(otherArmy);
  return oursX * theirsX + oursY * theirsY > 0;
}

bool Lines_HoldThisTick(ModelRuntimeSlot *modelRuntime)
{
  if (s_units.empty() || modelRuntime == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *army = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  const int slot = SlotOf(army);
  if (slot < 0) {
    return false;
  }
  const LineUnit &unit = s_units[(size_t)slot];
  if (unit.model != (army->modelRuntimeOrSavedOffset).modelRuntime) {
    return false;
  }
  if (unit.reversing) {
    return false; /* backing off goes before waiting */
  }
  if ((int32_t)(s_ticks - unit.doorStepUntil) < 0) {
    return false; /* Fabriktor: it is leaving a factory's door lane */
  }
  return (unit.queued && AiImproved_SingleFileActive()) || (int32_t)(s_ticks - unit.holdUntil) < 0;
}

bool Lines_ReverseThisTick(ModelRuntimeSlot *modelRuntime)
{
  if (s_units.empty() || modelRuntime == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *army = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  const int slot = SlotOf(army);
  if (slot < 0) {
    return false;
  }
  const LineUnit &unit = s_units[(size_t)slot];
  if (!unit.reversing || unit.model != (army->modelRuntimeOrSavedOffset).modelRuntime) {
    return false;
  }
  ArmyMovementRuntime *movement = MovementOf(army);
  return Distance(movement->movementWorldXQ12,movement->movementWorldYQ12,unit.reverseX,unit.reverseY) <= 0.5 * Q;
}

void Lines_NoteBlocked(ModelRuntimeSlot *blockedModelRuntime,ModelRuntimeSlot *blockingModelRuntime)
{
  if (s_units.empty() || blockedModelRuntime == nullptr || !AiImproved_ReverseActive()) {
    return;
  }
  ArmyRuntimeSlot *army = blockedModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  LineUnit *unit = UnitOf(army);
  if (unit == nullptr) {
    return;
  }
  int blocker = -1;
  if (blockingModelRuntime != nullptr) {
    ArmyRuntimeSlot *blockerArmy = blockingModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    ModelDefinition *definition = blockingModelRuntime->definitionOrSavedId.runtimeDefinition;
    if (blockerArmy != nullptr && definition != nullptr && definition->accelerationPerTick != 0) {
      blocker = SlotOf(blockerArmy);
    }
  }
  if (!JustNow(unit->blockedLast) || unit->blocker != blocker) {
    unit->blockedSince = s_ticks;
    unit->blocker = blocker;
  }
  unit->blockedLast = s_ticks;
}

bool Lines_IsQueued(const ArmyRuntimeSlot *armyRuntime)
{
  const int slot = SlotOf(armyRuntime);
  if (slot < 0 || s_units.empty()) {
    return false;
  }
  const LineUnit &unit = s_units[(size_t)slot];
  return unit.model == (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime && (unit.queued || unit.reversing);
}

bool Lines_KeepInPlace(const ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_NoPushActive() || armyRuntime == nullptr ||
      Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
    return false;
  }
  /* a standing unit keeps its place; a driving one keeps the lane the original planning gives it around the
     planning unit (keeping its line instead made more units collide: test of 25.11.2026) */
  return !Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
}

void Lines_NotePushPrevented(bool standing)
{
  if (standing) s_stats.pushStanding++;
  else s_stats.pushMoving++;
}

void Lines_NoteStepMove(ArmyRuntimeSlot *armyRuntime,Q12 worldXQ12,Q12 worldYQ12,bool returnLater,Q12 fromWorldXQ12,
                        Q12 fromWorldYQ12)
{
  if (!AiImproved_ReverseActive() || !IsLineVehicle(armyRuntime,false)) {
    return;
  }
  LineUnit *unit = UnitOf(armyRuntime);
  const double dx = (double)worldXQ12 - PosX(armyRuntime);
  const double dy = (double)worldYQ12 - PosY(armyRuntime);
  if (returnLater || !unit->returnPending) {
    s_stats.stepBack++;
  }
  if (dx * dx + dy * dy > 0.04 * Q * Q) {
    const FixedLengthAngle toPoint = FixedMath_Vector2AngleAndLength((int)dy,(int)dx);
    if (HeadingDifference(FacingOf(armyRuntime),(uint32_t)toPoint.angle & FIXED_ANGLE16_MASK) > DEGREES(100) &&
        (int32_t)(s_ticks - unit->noReverseUntil) >= 0) {
      s_stats.stepBackReverse++;
      unit->reverseStart = s_ticks;
      unit->reversing = true;
      unit->reverseX = worldXQ12;
      unit->reverseY = worldYQ12;
      unit->reverseUntil = s_ticks + 6u * 20u;
    }
  }
  if (returnLater) {
    if (s_ticks - unit->returnWindowStart > 60u * 20u) {
      unit->returnWindowStart = s_ticks;
      unit->returnCount = 0;
    }
    if (unit->returnCount < 3) {
      unit->returnCount++;
      unit->returnPending = true;
      unit->returnX = fromWorldXQ12;
      unit->returnY = fromWorldYQ12;
      unit->stepX = worldXQ12;
      unit->stepY = worldYQ12;
      unit->returnAt = s_ticks + 8u * 20u;
      unit->returnGiveUp = s_ticks + 40u * 20u;
    }
  }
}

void Lines_NoteDoorStep(ArmyRuntimeSlot *armyRuntime)
{
  if (!IsLineVehicle(armyRuntime,false)) {
    return;
  }
  LineUnit *unit = UnitOf(armyRuntime);
  unit->doorStepUntil = s_ticks + 4u * 20u;
  unit->queued = false;
  unit->holdUntil = s_ticks;
  unit->returnPending = false; /* no way back into the door */
}

int Lines_StepBackHeadings(const ArmyRuntimeSlot *blockerArmy,AngleTurn32 blockedHeading,AngleTurn32 outHeadings[2],
                           bool outBackwards[2])
{
  if (!AiImproved_ReverseActive() || blockerArmy == nullptr || blockerArmy->modelNodeRuntime == nullptr) {
    return 0;
  }
  const uint32_t facing = FacingOf(blockerArmy);
  const uint32_t backwards = (facing + FIXED_ANGLE16_HALF_TURN) & FIXED_ANGLE16_MASK;
  const uint32_t difference = HeadingDifference(facing,(uint32_t)blockedHeading & FIXED_ANGLE16_MASK);
  if (difference <= DEGREES(45)) {
    /* it faces the way the other one wants to go: on ahead */
    outHeadings[0] = (AngleTurn32)facing;
    outBackwards[0] = false;
    return 1;
  }
  if (difference >= DEGREES(135)) {
    /* it faces the other one: back off */
    outHeadings[0] = (AngleTurn32)backwards;
    outBackwards[0] = true;
    return 1;
  }
  /* across the way: either way along its axis clears it, backwards first */
  outHeadings[0] = (AngleTurn32)backwards;
  outBackwards[0] = true;
  outHeadings[1] = (AngleTurn32)facing;
  outBackwards[1] = false;
  return 2;
}
