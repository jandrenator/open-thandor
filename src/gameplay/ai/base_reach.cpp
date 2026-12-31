/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/gameplay/ai/base_reach.cpp
 *
 * Improved AI (version 17d): the way out of a faction's base on the pathing scratch grid (see base_reach.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <utility>
#include <vector>
#include <thandor/gameplay/ai/base_reach.h>
#include <thandor/gameplay/army/evade.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>

#include <cstring>

namespace {

/* a cut-off part of the base counts when a factory door or one of the faction's ground units is in it, or when it is
   larger than this many scratch cells (about 20 square fields; one square field is about 58 cells). Smaller empty
   parts do not: in a narrow base every building at the end of a corridor cuts off the empty ground behind it, and
   nothing has to drive there. */
constexpr uint32_t AI_BASE_REACH_POCKET_CELLS = 1200;
/* a part of the open ground at least this large has the way out even without touching the rim (about 50 square
   fields) - v17s: only when the terrain alone shuts it off (see FillOutside) */
constexpr size_t AI_BASE_REACH_LARGE_CELLS = 3000;
/* the window: the disc around the headquarters reaching this far beyond the farthest own building ... */
constexpr int64_t AI_BASE_REACH_MARGIN_Q12 = 6 * (int64_t)Q12_ONE;
/* ... at least and at most this far */
constexpr int64_t AI_BASE_REACH_MIN_RADIUS_Q12 = 12 * (int64_t)Q12_ONE;
constexpr int64_t AI_BASE_REACH_MAX_RADIUS_Q12 = 32 * (int64_t)Q12_ONE;
/* a building placed closer to the rim than this gets a wider window: beyond the rim nothing is known, so a building in a
   pass 24 fields from the headquarters shut in the whole base unseen (Massiver Angriff, level 10, faction 2; 31.12.2026) */
constexpr int64_t AI_BASE_REACH_CANDIDATE_MARGIN_Q12 = 5 * (int64_t)Q12_ONE;
/* the rim (the way out) is the outermost field of the window */
constexpr int64_t AI_BASE_REACH_RIM_Q12 = (int64_t)Q12_ONE;
/* fewer cells than this with the way out: no way out over land (an island), the ground around the headquarters
   counts instead */
constexpr uint32_t AI_BASE_REACH_MIN_OUTSIDE_CELLS = 400;
/* units coming out of a blocked cell drive to the nearest open one; searched this far */
constexpr int64_t AI_BASE_REACH_NEAREST_Q12 = 2 * (int64_t)Q12_ONE;
constexpr int AI_BASE_REACH_TRAVERSAL_CLASS = 6;

struct Door {
  Q12 x;
  Q12 y;
  bool hadWayOut;
};

struct ReachState {
  bool usable = false;
  int faction = -1;
  uint32_t tick = 0;
  int radiusClass = -1;
  int traversalClass = -1;
  int row0 = 0;
  int col0 = 0;
  int rows = 0;
  int cols = 0;
  Q12 centreX = 0;
  Q12 centreY = 0;
  int64_t radius = 0;
  std::vector<int32_t> wx;
  std::vector<int32_t> wy;
  std::vector<uint8_t> open;     /* 1: in the window and open for the class */
  std::vector<uint8_t> natural;  /* v17s: reaches the rim when the faction's own buildings are taken away */
  std::vector<uint8_t> before;   /* has the way out without a candidate */
  std::vector<uint8_t> after;    /* has the way out with the candidate */
  std::vector<int> seeds;
  std::vector<int> queue;
  std::vector<Door> doors;
  std::vector<int> unitCells;    /* the nearest open cell of each own ground unit that has the way out */
  bool hasCandidate = false;
  Q12 candidateX = 0;
  Q12 candidateY = 0;
  int64_t candidateRadiusSquared = 0;
  bool hasCompanion = false;     /* the pioneer base that comes with an extractor (AiBaseReach_SetCompanion) */
  Q12 companionX = 0;
  Q12 companionY = 0;
  int64_t companionRadiusSquared = 0;
  int64_t wantedRadius = 0;      /* the window must reach this far for the candidates of this tick */
  uint32_t beforeCount = 0;
};

ReachState s_states[8];      /* the placement tests, one per footprint radius class */
ReachState s_scratchState;   /* the protocol's units of other classes */
ReachState *s_last = nullptr; /* the state of the last candidate test */

/* v17s: the scratch grid takes up a new building only at its next refresh (every 16th tick,
   GridInfluence_ClearDistanceBandsAndRefreshEntities), and the workspace of the buildings only in the faction's next
   pass. A building the faction has just placed is kept here for that long and closes its ring in the window, so a
   second building of the same pass is tested against the first. */
struct Placed {
  int faction;
  Q12 x;
  Q12 y;
  uint32_t footprintRadius;
  uint32_t tick;
};
constexpr uint32_t AI_BASE_REACH_PLACED_TICKS = 2 * 16 + 4;
Placed s_placed[8];
uint32_t s_placedNext = 0;

/* v17s: a place the rescue (AiBaseReach_FreeShutIn) has cleared stays free of the faction's buildings for the rest
   of the game. Before, the faction put the next tower on the same place while the old one was still coming down:
   the units behind it counted as shut in already, so the rule had nothing to protect, and a minute later the rescue
   pulled the new tower down again (faction 1 of Massiver Angriff, 24.11.2026: three towers on 79/-40 in four
   minutes). */
struct Cleared {
  int faction;
  Q12 x;
  Q12 y;
  uint32_t footprintRadius;
};
constexpr int64_t AI_BASE_REACH_CLEARED_MARGIN_Q12 = (int64_t)Q12_ONE;
int64_t DistanceSquared(int64_t ax,int64_t ay,int64_t bx,int64_t by);
Cleared s_cleared[32];
uint32_t s_clearedNext = 0;

bool OnClearedPlace(int factionIndex,Q12 worldX,Q12 worldY,uint32_t footprintRadius,int64_t margin)
{
  for (const Cleared &cleared : s_cleared) {
    if (cleared.faction != factionIndex || cleared.footprintRadius == 0) continue;
    const int64_t reach = (int64_t)footprintRadius + cleared.footprintRadius + margin;
    if (DistanceSquared(worldX,worldY,cleared.x,cleared.y) <= reach * reach) return true;
  }
  return false;
}

bool PlacedCounts(const Placed &placed,int factionIndex)
{
  return placed.faction == factionIndex && placed.footprintRadius != 0 &&
         (uint32_t)(AiImproved_GameTicks() - placed.tick) < AI_BASE_REACH_PLACED_TICKS;
}

void WorldToScratch(Q12 worldX,Q12 worldY,int *outRow,int *outColumn)
{
  const int64_t productX = (int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20;
  const int64_t productY = (int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20;
  const int32_t rowTerm = (int32_t)(productY >> 21);
  const int32_t columnTerm = (int32_t)(productX >> 20);
  *outColumn = (columnTerm - rowTerm + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  *outRow = (rowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
}

void ScratchCellCentre(int row,int column,int32_t *outWorldX,int32_t *outWorldY)
{
  const int rowCentre = row * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12;
  const int64_t productX = (int64_t)(rowCentre + (column * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12) * 2) *
                           FIELD_GRID_WORLD_COLUMN_STEP_X;
  const int64_t productY = (int64_t)rowCentre * FIELD_GRID_WORLD_ROW_STEP_Y;
  *outWorldX = (int32_t)(productX >> 13);
  *outWorldY = (int32_t)(productY >> 12);
}

int64_t DistanceSquared(int64_t ax,int64_t ay,int64_t bx,int64_t by)
{
  return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

/* the door (the (1,5) anchor) of a factory, class-11 structure or aircraft pad, as AiConstruction_StructureDoor */
bool StructureDoor(ModelRuntimeSlot *structure,Q12 *outWorldX,Q12 *outWorldY)
{
  ModelRuntimeClassId classId = structure->definitionOrSavedId.runtimeDefinition->runtimeClassId;
  if (classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_22) {
    return false;
  }
  ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
  ModelPackedPointRecord *anchorRecord;
  if (node == nullptr || !ModelLookupTable_FindPackedPoint(1,5,(node->modelPayload).modelResource,&anchorRecord)) {
    return false;
  }
  ModelWorldPoint anchor = ModelNodeRuntime_TransformLocalPoint(anchorRecord,node);
  *outWorldX = (Q12)anchor.xQ12;
  *outWorldY = (Q12)anchor.yQ12;
  return true;
}

/* open[] values: 0 blocked or outside, 1 open, 2 open but under the candidate's disc */
bool InCandidate(const ReachState &s,int index)
{
  return s.open[index] == 2;
}

/* the building that appears together with the next candidates, radius 0 for none */
Q12 s_companionX = 0;
Q12 s_companionY = 0;
uint32_t s_companionFootprintRadius = 0;

/* marks (open 1 -> 2) or clears (2 -> 1) the open cells under the disc */
void StampDisc(ReachState &s,Q12 discX,Q12 discY,int64_t discRadiusSquared,bool on)
{
  int row;
  int column;
  WorldToScratch(discX,discY,&row,&column);
  row -= s.row0;
  column -= s.col0;
  /* the disc is at most a few fields wide: 1 field is about 8 scratch rows and 7 columns, the skew adds half a
     column per row */
  int reach = 1;
  while ((int64_t)reach * reach * (int64_t)Q12_ONE * Q12_ONE / 64 <= discRadiusSquared) reach++;
  const int rowReach = reach + 2;
  const int columnReach = reach * 2 + 4;
  for (int r = row - rowReach; r <= row + rowReach; r++) {
    if (r < 0 || r >= s.rows) continue;
    for (int c = column - columnReach; c <= column + columnReach; c++) {
      if (c < 0 || c >= s.cols) continue;
      const int index = r * s.cols + c;
      if (on) {
        if (s.open[index] == 1 &&
            DistanceSquared(s.wx[index],s.wy[index],discX,discY) <= discRadiusSquared) {
          s.open[index] = 2;
        }
      } else if (s.open[index] == 2) {
        s.open[index] = 1;
      }
    }
  }
}

/* the candidate's disc and its companion's */
void StampCandidate(ReachState &s,bool on)
{
  StampDisc(s,s.candidateX,s.candidateY,s.candidateRadiusSquared,on);
  if (s.hasCompanion) {
    StampDisc(s,s.companionX,s.companionY,s.companionRadiusSquared,on);
  }
}

/* flood fill over the open cells (without the candidate's disc when there is one) from the seeds */
uint32_t Fill(ReachState &s,std::vector<uint8_t> &mark)
{
  const size_t count = (size_t)s.rows * s.cols;
  mark.assign(count,0);
  s.queue.clear();
  for (int seed : s.seeds) {
    if (mark[seed] == 0 && (s.open[seed] & 1) != 0) {
      mark[seed] = 1;
      s.queue.push_back(seed);
    }
  }
  const int offsets[6] = {-s.cols,-s.cols + 1,-1,1,s.cols - 1,s.cols};
  for (size_t head = 0; head < s.queue.size(); head++) {
    const int index = s.queue[head];
    for (int n = 0; n < 6; n++) {
      const int next = index + offsets[n];
      if ((s.open[next] & 1) == 0 || mark[next] != 0) { /* 1 open, 3 opened by a building taken away */
        continue;
      }
      mark[next] = 1;
      s.queue.push_back(next);
    }
  }
  return (uint32_t)s.queue.size();
}

/* Fill from the rim, then every other connected part of the open ground with at least AI_BASE_REACH_LARGE_CELLS
   counts as having the way out too: the disc around the headquarters is only a window, and where it cuts through a
   slope a large part of the base can lose its touch with the rim without being shut in (the user's faction 2 with a
   second headquarters in the test run of 16.11.2026: the window moved, the whole base looked shut in). A courtyard
   between buildings is far smaller.
   v17s: that holds only for a part the terrain alone shuts off. A part that would reach the rim without the faction's
   own buildings (s.natural) is shut in by them, however large it is. Before, faction 5 of Massiver Angriff closed the
   one way out of its base with a tank on the way to a deposit two minutes into the game (test run of 24.11.2026): 3800
   cells stayed inside, so nothing counted as shut in, the candidate passed, and the rescue first pulled down a tower
   whose ground only made the closed part "large" again. */
uint32_t FillOutside(ReachState &s,std::vector<uint8_t> &mark)
{
  uint32_t count = Fill(s,mark);
  static std::vector<int> part;
  const size_t cells = (size_t)s.rows * s.cols;
  const bool knowsNatural = s.natural.size() == cells;
  const int offsets[6] = {-s.cols,-s.cols + 1,-1,1,s.cols - 1,s.cols};
  for (size_t start = 0; start < cells; start++) {
    if ((s.open[start] & 1) == 0 || mark[start] != 0) continue;
    part.clear();
    mark[start] = 2;
    part.push_back((int)start);
    for (size_t head = 0; head < part.size(); head++) {
      const int index = part[head];
      for (int n = 0; n < 6; n++) {
        const int next = index + offsets[n];
        if ((s.open[next] & 1) == 0 || mark[next] != 0) continue;
        mark[next] = 2;
        part.push_back(next);
      }
    }
    if (part.size() >= AI_BASE_REACH_LARGE_CELLS && !(knowsNatural && s.natural[start] != 0)) {
      for (int index : part) mark[index] = 1;
      count += (uint32_t)part.size();
    }
  }
  for (size_t i = 0; i < cells; i++) {
    if (mark[i] == 2) mark[i] = 0;
  }
  return count;
}

/* v17s: s.natural - the fill from the seeds over the open ground plus every cell that only the faction's own
   buildings close (their rings; the terrain under them stays closed). */
void FillNatural(ReachState &s)
{
  static std::vector<int> opened;
  opened.clear();
  const uint32_t terrainMask = GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << s.traversalClass);
  const int64_t windowSquared = s.radius * s.radius;
  auto openRing = [&](Q12 bx,Q12 by,uint32_t footprintRadius) {
    const int64_t ring = (int64_t)footprintRadius + g_GridInfluenceRadiusOffset[s.radiusClass] +
                         GRID_FOOTPRINT_RADIUS_MARGIN;
    int row;
    int column;
    WorldToScratch(bx,by,&row,&column);
    row -= s.row0;
    column -= s.col0;
    int reach = 1;
    while ((int64_t)reach * reach * (int64_t)Q12_ONE * Q12_ONE / 64 <= ring * ring) reach++;
    for (int r = row - reach - 2; r <= row + reach + 2; r++) {
      if (r < 1 || r >= s.rows - 1) continue;
      for (int c = column - 2 * reach - 4; c <= column + 2 * reach + 4; c++) {
        if (c < 1 || c >= s.cols - 1) continue;
        const int index = r * s.cols + c;
        if (s.open[index] != 0) continue;
        if (DistanceSquared(s.wx[index],s.wy[index],bx,by) > ring * ring) continue;
        if (DistanceSquared(s.wx[index],s.wy[index],s.centreX,s.centreY) > windowSquared) continue;
        const uint32_t state =
            (uint32_t)g_GridScratchPrimary[(s.row0 + r) * (int)g_GridScratchWidth + s.col0 + c].stateMask;
        if ((state & terrainMask) != 0) continue;
        s.open[index] = 3;
        opened.push_back(index);
      }
    }
  };
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    openRing((node->worldTransform).translation.x,(node->worldTransform).translation.y,
             (uint32_t)structure->definitionOrSavedId.runtimeDefinition->footprintRadius);
  }
  for (const Placed &placed : s_placed) {
    if (PlacedCounts(placed,s.faction)) openRing(placed.x,placed.y,placed.footprintRadius);
  }
  Fill(s,s.natural);
  for (int index : opened) {
    s.open[index] = 0;
  }
}

/* the open cell nearest to the point within AI_BASE_REACH_NEAREST_Q12 (outside the candidate), -1 when none.
   Expanding-ring search with exact lower-bound cutoff: 50-200x faster than scanning all 37x61 = 2,257 cells! */
int NearestOpen(const ReachState &s,Q12 worldX,Q12 worldY)
{
  int row;
  int column;
  WorldToScratch(worldX,worldY,&row,&column);
  row -= s.row0;
  column -= s.col0;
  int best = -1;
  int64_t bestDistance = AI_BASE_REACH_NEAREST_Q12 * AI_BASE_REACH_NEAREST_Q12;
  auto testCell = [&](int r, int c) {
    if (r < 0 || r >= s.rows || c < 0 || c >= s.cols) return;
    const int index = r * s.cols + c;
    if (s.open[index] == 0 || InCandidate(s,index)) return;
    const int64_t distance = DistanceSquared(s.wx[index],s.wy[index],worldX,worldY);
    if (distance < bestDistance || (distance == bestDistance && index > best)) {
      bestDistance = distance;
      best = index;
    }
  };
  /* Check core 3x5 first, then expand rings until minimum possible world distance exceeds bestDistance.
     Each row is ~500 Q12 in Y; each col pair is ~576 Q12 in X (skewed by row/2). Conservative min step = 420 Q12. */
  for (int r = row - 1; r <= row + 1; r++) {
    for (int c = column - 2; c <= column + 2; c++) {
      testCell(r, c);
    }
  }
  if (best >= 0 && bestDistance <= 420LL * 420LL) {
    return best;
  }
  for (int ring = 2; ring <= 18; ring++) {
    if (best >= 0) {
      const int64_t minWorldDist = (int64_t)(ring - 1) * 420LL;
      if (minWorldDist * minWorldDist > bestDistance) {
        break;
      }
    }
    const int cSpan = std::min(30, ring * 2);
    const int rTop = row - ring;
    const int rBot = row + ring;
    for (int c = column - cSpan; c <= column + cSpan; c++) {
      testCell(rTop, c);
      testCell(rBot, c);
    }
    const int prevCSpan = std::min(30, (ring - 1) * 2);
    for (int r = rTop + 1; r <= rBot - 1; r++) {
      for (int c = column - cSpan; c < column - prevCSpan; c++) testCell(r, c);
      for (int c = column + prevCSpan + 1; c <= column + cSpan; c++) testCell(r, c);
    }
  }
  return best;
}

/* Levels 5 and up: a stretch of the window's rim is a way out only when the ground goes on behind it. In Kampf um die
   Kristallfelder the rim ran through a dead end behind the base; it counted as the way out, and a laboratory closed the
   real one (test of 29.12.2026: a factory and five units shut in for good). Followed outward from the rim over the open
   ground until it has AI_BASE_REACH_LARGE_CELLS cells. Keeps all seeds when none passes (a very small map). */
void KeepSeedsLeadingOn(ReachState &s,uint32_t blockingMask,int64_t innerRim)
{
  static std::vector<uint32_t> visited; /* the number of the search that came by; odd: it led on */
  static uint32_t generation = 0;
  static std::vector<int> found;
  const int width = (int)g_GridScratchWidth;
  const int height = (int)g_GridScratchHeight;
  const size_t cells = (size_t)width * height;
  if (visited.size() != cells || generation > UINT32_MAX - 100000) {
    visited.assign(cells,0);
    generation = 0;
  }
  const uint32_t first = generation + 2; /* the marks of this call start here */
  generation = first;
  const int offsets[6] = {-width,-width + 1,-1,1,width - 1,width};
  std::vector<int> kept;
  for (int seed : s.seeds) {
    const int start = (s.row0 + seed / s.cols) * width + s.col0 + seed % s.cols;
    if (visited[start] < first) {
      generation += 2;
      bool leadsOn = false;
      found.clear();
      found.push_back(start);
      visited[start] = generation;
      for (size_t head = 0; head < found.size() && !leadsOn; head++) {
        for (int n = 0; n < 6 && !leadsOn; n++) {
          const int next = found[head] + offsets[n];
          const int row = next / width;
          const int column = next % width;
          if (next < 0 || row < 1 || column < 1 || row >= height - 1 || column >= width - 1) continue;
          if (visited[next] >= first) {
            if ((visited[next] & 1) != 0) leadsOn = true;
            continue;
          }
          if (((uint32_t)g_GridScratchPrimary[next].stateMask & blockingMask) != 0) continue;
          int32_t x;
          int32_t y;
          ScratchCellCentre(row,column,&x,&y);
          if (DistanceSquared(x,y,s.centreX,s.centreY) < innerRim) continue;
          visited[next] = generation;
          found.push_back(next);
        }
        if (found.size() >= AI_BASE_REACH_LARGE_CELLS) leadsOn = true;
      }
      if (leadsOn) {
        for (int cell : found) visited[cell] |= 1u;
      }
    }
    if ((visited[start] & 1) != 0) kept.push_back(seed);
  }
  if (!kept.empty()) s.seeds.swap(kept);
}

/* around: the middle of the window when it is not the headquarters (with the smallest window) */
struct WindowMiddle {
  Q12 x;
  Q12 y;
};

bool Build(ReachState &s,FactionRuntimeIndex factionIndex,int radiusClass,int traversalClass,
           const WindowMiddle *around = nullptr)
{
  s.usable = false;
  s.hasCandidate = false;
  s.hasCompanion = false;
  if (s.faction != factionIndex || s.tick != AiImproved_GameTicks()) s.wantedRadius = 0;
  s.faction = factionIndex;
  s.tick = AiImproved_GameTicks();
  s.radiusClass = radiusClass;
  s.traversalClass = traversalClass;
  s.doors.clear();
  if (g_GridScratchPrimary == nullptr || g_GridScratchWidth < 8 || g_GridScratchHeight < 8 || radiusClass < 0 ||
      radiusClass > 7 || traversalClass < 0 || traversalClass > 6) {
    return false;
  }
  /* the middle: the headquarters, else the average of the buildings */
  int64_t sumX = 0;
  int64_t sumY = 0;
  uint32_t counted = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    sumX += (structure->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.x;
    sumY += (structure->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.y;
    counted++;
  }
  if (counted == 0) {
    return false;
  }
  ModelRuntimeNode *headquarters = g_AiWorkspaceOwnedAsset300Runtime != nullptr ?
                                   g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode : nullptr;
  if (headquarters != nullptr) {
    s.centreX = (headquarters->worldTransform).translation.x;
    s.centreY = (headquarters->worldTransform).translation.y;
  } else {
    s.centreX = (Q12)(sumX / (int64_t)counted);
    s.centreY = (Q12)(sumY / (int64_t)counted);
  }
  int64_t farthest = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    const int64_t distance = DistanceSquared((node->worldTransform).translation.x,(node->worldTransform).translation.y,
                                             s.centreX,s.centreY);
    if (distance > farthest) farthest = distance;
  }
  int64_t radius = 0;
  while ((radius + Q12_ONE) * (radius + Q12_ONE) <= farthest) radius += Q12_ONE;
  radius += AI_BASE_REACH_MARGIN_Q12;
  if (radius < AI_BASE_REACH_MIN_RADIUS_Q12) radius = AI_BASE_REACH_MIN_RADIUS_Q12;
  if (radius < s.wantedRadius) radius = s.wantedRadius;
  if (radius > AI_BASE_REACH_MAX_RADIUS_Q12) radius = AI_BASE_REACH_MAX_RADIUS_Q12;
  if (around != nullptr) {
    s.centreX = around->x;
    s.centreY = around->y;
    radius = AI_BASE_REACH_MIN_RADIUS_Q12;
  }
  s.radius = radius;
  /* the rectangle of scratch cells around the disc (the projection is affine: the corners bound it) */
  int rowMin = INT32_MAX;
  int rowMax = INT32_MIN;
  int columnMin = INT32_MAX;
  int columnMax = INT32_MIN;
  for (int corner = 0; corner < 4; corner++) {
    int row;
    int column;
    WorldToScratch((Q12)(s.centreX + ((corner & 1) ? radius : -radius)),
                   (Q12)(s.centreY + ((corner & 2) ? radius : -radius)),&row,&column);
    if (row < rowMin) rowMin = row;
    if (row > rowMax) rowMax = row;
    if (column < columnMin) columnMin = column;
    if (column > columnMax) columnMax = column;
  }
  rowMin -= 2;
  columnMin -= 2;
  rowMax += 2;
  columnMax += 2;
  if (rowMin < 0) rowMin = 0;
  if (columnMin < 0) columnMin = 0;
  if (rowMax > (int)g_GridScratchHeight - 1) rowMax = (int)g_GridScratchHeight - 1;
  if (columnMax > (int)g_GridScratchWidth - 1) columnMax = (int)g_GridScratchWidth - 1;
  if (rowMax - rowMin < 4 || columnMax - columnMin < 4) {
    return false;
  }
  s.row0 = rowMin;
  s.col0 = columnMin;
  s.rows = rowMax - rowMin + 1;
  s.cols = columnMax - columnMin + 1;
  const size_t count = (size_t)s.rows * s.cols;
  s.wx.resize(count);
  s.wy.resize(count);
  s.open.assign(count,0);
  s.seeds.clear();
  const uint32_t blockingMask = GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_LOW_BAND0 << radiusClass) |
                                ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << traversalClass);
  const int64_t radiusSquared = radius * radius;
  const int64_t innerRim = (radius - AI_BASE_REACH_RIM_Q12) * (radius - AI_BASE_REACH_RIM_Q12);
  const Placed *placed[8];
  int64_t placedRing[8];
  int placedCount = 0;
  for (const Placed &entry : s_placed) {
    if (!PlacedCounts(entry,factionIndex)) continue;
    placed[placedCount] = &entry;
    placedRing[placedCount] = (int64_t)entry.footprintRadius + g_GridInfluenceRadiusOffset[radiusClass] +
                              GRID_FOOTPRINT_RADIUS_MARGIN;
    placedCount++;
  }
  /* The faction's own walls lower for its vehicles, so ground that only they close is open. Counted as closed, a wall row
     across the base's way out made the whole base look shut in already: the way-out rule then had nothing left to protect,
     and the next pump or tower really closed the pass behind the wall (Massiver Angriff, level 10, faction 5: walls at
     48/-5, then the pump at 46/-4; 31.12.2026). */
  struct Ring {
    Q12 x;
    Q12 y;
    int64_t squared;
  };
  static std::vector<Ring> wallRings;
  static std::vector<Ring> buildingRings;
  wallRings.clear();
  buildingRings.clear();
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    const ModelDefinition *definition = structure->definitionOrSavedId.runtimeDefinition;
    if (definition->footprintRadius == 0) continue;
    const auto &place = structure->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
    const int64_t ring = (int64_t)definition->footprintRadius + g_GridInfluenceRadiusOffset[radiusClass] +
                         GRID_FOOTPRINT_RADIUS_MARGIN;
    (definition->runtimeClassId == MODEL_RUNTIME_CLASS_23 ? wallRings : buildingRings).push_back(
        Ring{place.x,place.y,ring * ring});
  }
  const uint32_t terrainMask = GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << traversalClass);
  auto inRing = [](const std::vector<Ring> &rings,int64_t x,int64_t y) {
    for (const Ring &ring : rings) {
      if (DistanceSquared(x,y,ring.x,ring.y) <= ring.squared) return true;
    }
    return false;
  };
  for (int r = 0; r < s.rows; r++) {
    for (int c = 0; c < s.cols; c++) {
      const int index = r * s.cols + c;
      ScratchCellCentre(s.row0 + r,s.col0 + c,&s.wx[index],&s.wy[index]);
      if (r == 0 || c == 0 || r == s.rows - 1 || c == s.cols - 1) continue; /* keeps the fill inside */
      const int64_t distance = DistanceSquared(s.wx[index],s.wy[index],s.centreX,s.centreY);
      if (distance > radiusSquared) continue;
      const uint32_t state = (uint32_t)g_GridScratchPrimary[(s.row0 + r) * (int)g_GridScratchWidth + s.col0 + c].stateMask;
      if ((state & blockingMask) != 0 &&
          ((state & terrainMask) != 0 || !inRing(wallRings,s.wx[index],s.wy[index]) ||
           inRing(buildingRings,s.wx[index],s.wy[index]))) continue;
      bool underPlaced = false;
      for (int n = 0; n < placedCount && !underPlaced; n++) {
        underPlaced = DistanceSquared(s.wx[index],s.wy[index],placed[n]->x,placed[n]->y) <= placedRing[n] * placedRing[n];
      }
      if (underPlaced) continue; /* v17s: a building of this pass that the grid does not hold yet */
      s.open[index] = 1;
      if (distance >= innerRim) s.seeds.push_back(index);
    }
  }
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING && !s.seeds.empty()) {
    KeepSeedsLeadingOn(s,blockingMask,innerRim);
  }
  s.natural.clear();
  FillNatural(s);
  s.beforeCount = FillOutside(s,s.before);
  if (s.beforeCount < AI_BASE_REACH_MIN_OUTSIDE_CELLS) {
    /* no way out over land: the ground around the headquarters (or the middle) is the base's own ground */
    s.seeds.clear();
    const int64_t hqRadius = headquarters != nullptr ?
        (int64_t)g_AiWorkspaceOwnedAsset300Runtime->definitionOrSavedId.runtimeDefinition->footprintRadius : 0;
    const int64_t reach = hqRadius + g_GridInfluenceRadiusOffset[radiusClass] + GRID_FOOTPRINT_RADIUS_MARGIN +
                          3 * (int64_t)Q12_ONE / 2;
    for (size_t i = 0; i < count; i++) {
      if (s.open[i] != 0 && DistanceSquared(s.wx[i],s.wy[i],s.centreX,s.centreY) <= reach * reach) {
        s.seeds.push_back((int)i);
      }
    }
    FillNatural(s);
    s.beforeCount = FillOutside(s,s.before);
    if (s.beforeCount < AI_BASE_REACH_MIN_OUTSIDE_CELLS / 4) {
      return false;
    }
  }
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    Door door;
    if (structure == nullptr || !StructureDoor(structure,&door.x,&door.y)) continue;
    const int nearest = NearestOpen(s,door.x,door.y);
    door.hadWayOut = nearest >= 0 && s.before[nearest] != 0;
    s.doors.push_back(door);
  }
  s.unitCells.clear();
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
    if (unitModel == nullptr) continue;
    ArmyRuntimeSlot *unit = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (unit == nullptr || unit->modelNodeRuntime == nullptr ||
        unitModel->definitionOrSavedId.runtimeDefinition->targetClassIndex == 5) continue;
    const Q12 x = (unit->modelNodeRuntime->worldTransform).translation.x;
    const Q12 y = (unit->modelNodeRuntime->worldTransform).translation.y;
    if (DistanceSquared(x,y,s.centreX,s.centreY) > radiusSquared) continue;
    const int nearest = NearestOpen(s,x,y);
    if (nearest >= 0 && s.before[nearest] != 0) s.unitCells.push_back(nearest);
  }
  s.usable = true;
  return true;
}

ReachState *StateFor(int radiusClass)
{
  return &s_states[radiusClass & 7];
}

} // namespace

void AiBaseReach_Invalidate()
{
  for (ReachState &state : s_states) {
    state.faction = -1;
  }
  s_last = nullptr;
}

void AiBaseReach_OnSessionStart()
{
  memset(s_placed,0,sizeof s_placed);
  memset(s_cleared,0,sizeof s_cleared);
  s_placedNext = 0;
  s_clearedNext = 0;
  AiBaseReach_Invalidate();
}

void AiBaseReach_NotePlaced(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY,uint32_t footprintRadius)
{
  Placed &placed = s_placed[s_placedNext++ & 7];
  placed.faction = factionIndex;
  placed.x = worldX;
  placed.y = worldY;
  placed.footprintRadius = footprintRadius;
  placed.tick = AiImproved_GameTicks();
  AiBaseReach_Invalidate();
}

void AiBaseReach_SetCompanion(Q12 worldX,Q12 worldY,uint32_t footprintRadius)
{
  s_companionX = worldX;
  s_companionY = worldY;
  s_companionFootprintRadius = footprintRadius;
}

bool AiBaseReach_Prepare(FactionRuntimeIndex factionIndex,int radiusClass)
{
  ReachState *s = StateFor(radiusClass);
  if (s->faction == factionIndex && s->radiusClass == radiusClass && s->tick == AiImproved_GameTicks()) {
    if (s->hasCandidate) {
      StampCandidate(*s,false);
      s->hasCandidate = false;
    }
    return s->usable;
  }
  return Build(*s,factionIndex,radiusClass,AI_BASE_REACH_TRAVERSAL_CLASS);
}

bool AiBaseReach_CandidateKeepsGround(Q12 worldX,Q12 worldY,uint32_t footprintRadius,int radiusClass,bool countSize)
{
  ReachState &s = *StateFor(radiusClass);
  s_last = &s;
  /* a field of margin around it; an extractor or a storage on the way to a deposit (!countSize) only keeps off the
     cleared footprint itself */
  if (OnClearedPlace(s.faction,worldX,worldY,footprintRadius,countSize ? AI_BASE_REACH_CLEARED_MARGIN_Q12 : 0)) {
    if (s.usable && s.hasCandidate) {
      StampCandidate(s,false);
    }
    s.hasCandidate = false;
    return false; /* v17s: the rescue has cleared this place */
  }
  if (!s.usable) {
    s.hasCandidate = false;
    return true;
  }
  if (s.hasCandidate) {
    StampCandidate(s,false);
    s.hasCandidate = false;
  }
  const int64_t innerRadius = s.radius - AI_BASE_REACH_CANDIDATE_MARGIN_Q12;
  if (s.radius < AI_BASE_REACH_MAX_RADIUS_Q12 &&
      DistanceSquared(worldX,worldY,s.centreX,s.centreY) > innerRadius * innerRadius) {
    int64_t wanted = s.radius;
    while (wanted < AI_BASE_REACH_MAX_RADIUS_Q12 &&
           DistanceSquared(worldX,worldY,s.centreX,s.centreY) >
               (wanted - AI_BASE_REACH_CANDIDATE_MARGIN_Q12) * (wanted - AI_BASE_REACH_CANDIDATE_MARGIN_Q12)) {
      wanted += 4 * (int64_t)Q12_ONE; /* in steps, so a row of candidates outward does not build it each time */
    }
    s.wantedRadius = wanted;
    if (!Build(s,s.faction,s.radiusClass,s.traversalClass)) return true;
  }
  const int64_t reach = (int64_t)footprintRadius + g_GridInfluenceRadiusOffset[s.radiusClass] + GRID_FOOTPRINT_RADIUS_MARGIN;
  s.hasCandidate = true;
  s.candidateX = worldX;
  s.candidateY = worldY;
  s.candidateRadiusSquared = reach * reach;
  s.hasCompanion = s_companionFootprintRadius != 0;
  if (s.hasCompanion) {
    const int64_t companionReach = (int64_t)s_companionFootprintRadius + g_GridInfluenceRadiusOffset[s.radiusClass] +
                                   GRID_FOOTPRINT_RADIUS_MARGIN;
    s.companionX = s_companionX;
    s.companionY = s_companionY;
    s.companionRadiusSquared = companionReach * companionReach;
  }
  StampCandidate(s,true);
  FillOutside(s,s.after);
  uint32_t cut = 0;
  const size_t count = (size_t)s.rows * s.cols;
  for (size_t i = 0; i < count; i++) {
    if (s.before[i] != 0 && s.after[i] == 0 && !InCandidate(s,(int)i)) cut++;
  }
  if (countSize && cut > AI_BASE_REACH_POCKET_CELLS) {
    return false;
  }
  for (int cell : s.unitCells) {
    if (s.after[cell] == 0 && !InCandidate(s,cell)) {
      return false; /* a unit would be shut in (one under the building itself is kept off by KeepsUnitsFree) */
    }
  }
  for (const Door &door : s.doors) {
    if (!door.hadWayOut) continue;
    const int nearest = NearestOpen(s,door.x,door.y);
    if (nearest < 0 || s.after[nearest] == 0) {
      return false;
    }
  }
  return true;
}

bool AiBaseReach_PointHasWayOut(Q12 worldX,Q12 worldY)
{
  if (s_last == nullptr || !s_last->usable) {
    return true;
  }
  const int nearest = NearestOpen(*s_last,worldX,worldY);
  if (nearest < 0) {
    return false;
  }
  return (s_last->hasCandidate ? s_last->after[nearest] : s_last->before[nearest]) != 0;
}

bool AiBaseReach_PointIsOpen(Q12 worldX,Q12 worldY)
{
  if (s_last == nullptr || !s_last->usable) {
    return true;
  }
  const ReachState &s = *s_last;
  int row;
  int column;
  WorldToScratch(worldX,worldY,&row,&column);
  row -= s.row0;
  column -= s.col0;
  if (row < 0 || column < 0 || row >= s.rows || column >= s.cols) {
    return DistanceSquared(worldX,worldY,s.centreX,s.centreY) > s.radius * s.radius;
  }
  const int index = row * s.cols + column;
  if (DistanceSquared(worldX,worldY,s.centreX,s.centreY) > s.radius * s.radius) {
    return true; /* beyond the window nothing is known */
  }
  return s.open[index] != 0 && !InCandidate(s,index) && (s.hasCandidate ? s.after[index] : s.before[index]) != 0;
}

/* the widest ship's footprint radius class (ARM 280 to 285; the smaller ones have 4 and 6) */
static constexpr int AI_BASE_REACH_SHIP_RADIUS_CLASS = 7;
static ReachState s_waterState;

bool AiBaseReach_PrepareWater(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  const WindowMiddle middle = {worldX,worldY};
  return Build(s_waterState,factionIndex,AI_BASE_REACH_SHIP_RADIUS_CLASS,0,&middle);
}

bool AiBaseReach_BaseHasWater(FactionRuntimeIndex factionIndex)
{
  static uint32_t s_lookedAt[8];
  static bool s_water[8];
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  uint32_t &looked = s_lookedAt[factionIndex & 7];
  if (looked == 0 || now < looked || now - looked >= 60 * 20) {
    looked = now;
    s_water[factionIndex & 7] = Build(s_waterState,factionIndex,AI_BASE_REACH_SHIP_RADIUS_CLASS,0) &&
                                s_waterState.beforeCount >= AI_BASE_REACH_MIN_OUTSIDE_CELLS;
  }
  return s_water[factionIndex & 7];
}

int AiBaseReach_WaterAhead(Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY)
{
  const ReachState &s = s_waterState;
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
  int free = 0;
  if (!s.usable || outLength <= 0) return 0;
  for (int64_t unit = 0; unit <= 5; unit++) {
    int row;
    int column;
    WorldToScratch((Q12)(doorX + outX * unit * Q12_ONE / outLength),(Q12)(doorY + outY * unit * Q12_ONE / outLength),
                   &row,&column);
    row -= s.row0;
    column -= s.col0;
    if (row < 0 || column < 0 || row >= s.rows || column >= s.cols || s.before[row * s.cols + column] == 0) break;
    free++;
  }
  return free;
}

void AiBaseReach_CountEnclosed(FactionRuntimeIndex factionIndex,uint32_t *outUnits,uint32_t *outDoors)
{
  *outUnits = 0;
  *outDoors = 0;
  if (Build(s_scratchState,factionIndex,AI_BASE_REACH_CLASS_CORE,AI_BASE_REACH_TRAVERSAL_CLASS)) {
    for (const Door &door : s_scratchState.doors) {
      if (!door.hadWayOut) (*outDoors)++;
    }
  }
  /* every class of the faction's ground units once */
  bool done[8][8] = {};
  for (;;) {
    int radiusClass = -1;
    int traversalClass = -1;
    for (uint32_t i = 0; i < g_AiWorkspace01Count && radiusClass < 0; i++) {
      ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
      if (unitModel == nullptr) continue;
      ModelDefinition *definition = unitModel->definitionOrSavedId.runtimeDefinition;
      const int rc = (int)definition->footprintRadiusClass;
      const int tc = (int)definition->terrainTraversalClass;
      if (definition->targetClassIndex == 5 || rc < 0 || rc > 7 || tc < 1 || tc > 6 || done[rc][tc]) continue;
      radiusClass = rc;
      traversalClass = tc;
    }
    if (radiusClass < 0) {
      break;
    }
    done[radiusClass][traversalClass] = true;
    if (!Build(s_scratchState,factionIndex,radiusClass,traversalClass)) {
      continue;
    }
    for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
      ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
      if (unitModel == nullptr) continue;
      ModelDefinition *definition = unitModel->definitionOrSavedId.runtimeDefinition;
      ArmyRuntimeSlot *unit = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      if ((int)definition->footprintRadiusClass != radiusClass ||
          (int)definition->terrainTraversalClass != traversalClass || unit == nullptr ||
          unit->modelNodeRuntime == nullptr) continue;
      const Q12 x = (unit->modelNodeRuntime->worldTransform).translation.x;
      const Q12 y = (unit->modelNodeRuntime->worldTransform).translation.y;
      if (DistanceSquared(x,y,s_scratchState.centreX,s_scratchState.centreY) >
          (s_scratchState.radius - AI_BASE_REACH_RIM_Q12) * (s_scratchState.radius - AI_BASE_REACH_RIM_Q12)) continue;
      const int nearest = NearestOpen(s_scratchState,x,y);
      if (nearest < 0 || s_scratchState.before[nearest] == 0) (*outUnits)++;
    }
  }
}

void AiBaseReach_DumpPicture(FactionRuntimeIndex factionIndex)
{
  if (getenv("OPEN_THANDOR_AI_REACH_DUMP") == nullptr) {
    return;
  }
  ReachState &s = s_scratchState;
  if (!Build(s,factionIndex,AI_BASE_REACH_CLASS_CORE,AI_BASE_REACH_TRAVERSAL_CLASS)) {
    return;
  }
  const int64_t step = (int64_t)Q12_ONE / 8;
  const int size = (int)(2 * s.radius / step) + 1;
  std::vector<uint8_t> image((size_t)size * size * 3,0);
  const uint32_t terrainMask = GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << s.traversalClass);
  auto put = [&](int px,int py,uint8_t r,uint8_t g,uint8_t b) {
    if (px < 0 || py < 0 || px >= size || py >= size) return;
    uint8_t *p = &image[((size_t)py * size + px) * 3];
    p[0] = r;
    p[1] = g;
    p[2] = b;
  };
  for (int py = 0; py < size; py++) {
    for (int px = 0; px < size; px++) {
      const Q12 x = (Q12)(s.centreX - s.radius + px * step);
      const Q12 y = (Q12)(s.centreY + s.radius - py * step);
      if (DistanceSquared(x,y,s.centreX,s.centreY) > s.radius * s.radius) continue;
      int row;
      int column;
      WorldToScratch(x,y,&row,&column);
      if (row < s.row0 || column < s.col0 || row >= s.row0 + s.rows || column >= s.col0 + s.cols) continue;
      const int index = (row - s.row0) * s.cols + (column - s.col0);
      const uint32_t state = (uint32_t)g_GridScratchPrimary[row * (int)g_GridScratchWidth + column].stateMask;
      if (s.open[index] != 0) {
        if (s.before[index] != 0) put(px,py,60,150,60); else put(px,py,200,40,40);
      } else if ((state & terrainMask) != 0) {
        put(px,py,45,40,35);
      } else {
        put(px,py,150,150,150);
      }
    }
  }
  auto mark = [&](Q12 x,Q12 y,uint8_t r,uint8_t g,uint8_t b) {
    const int px = (int)((x - (s.centreX - s.radius)) / step);
    const int py = (int)((s.centreY + s.radius - y) / step);
    for (int dy = -1; dy <= 1; dy++) {
      for (int dx = -1; dx <= 1; dx++) put(px + dx,py + dy,r,g,b);
    }
  };
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
    if (unitModel == nullptr) continue;
    ArmyRuntimeSlot *unit = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (unit == nullptr || unit->modelNodeRuntime == nullptr ||
        unitModel->definitionOrSavedId.runtimeDefinition->targetClassIndex == 5) continue;
    const Q12 x = (unit->modelNodeRuntime->worldTransform).translation.x;
    const Q12 y = (unit->modelNodeRuntime->worldTransform).translation.y;
    const int nearest = NearestOpen(s,x,y);
    const bool shutIn = nearest < 0 || s.before[nearest] == 0;
    mark(x,y,shutIn ? 255 : 40,shutIn ? 230 : 90,shutIn ? 0 : 255);
  }
  for (const Door &door : s.doors) {
    mark(door.x,door.y,230,0,230);
  }
  char name[64];
  static const bool s_bySecond = getenv("OPEN_THANDOR_AI_REACH_DUMP") != nullptr &&
                                 getenv("OPEN_THANDOR_AI_REACH_DUMP")[0] == '2';
  if (s_bySecond) {
    snprintf(name,sizeof(name),"basis_%d_s%05u.ppm",(int)factionIndex,AiImproved_GameTicks() / 20);
  }
  else {
    snprintf(name,sizeof(name),"basis_%d_%03u.ppm",(int)factionIndex,AiImproved_GameTicks() / (60 * 20));
  }
  FILE *out = fopen(name,"wb");
  if (out == nullptr) {
    return;
  }
  fprintf(out,"P6\n%d %d\n255\n",size,size);
  fwrite(image.data(),1,image.size(),out);
  fclose(out);
  AiImproved_Log("Partei %d: Bild %s, Mitte %d/%d, Radius %d",(int)factionIndex,name,s.centreX / Q12_ONE,
                 s.centreY / Q12_ONE,(int)(s.radius / Q12_ONE));
}

/* v17d: units or a factory door shut in anyway (a pocket the start left, a savegame, a building of a planner
   without the rule): the faction pulls down the building whose removal gives them the way out. Every 20 seconds
   the base is looked at; after three looks in a row with a shut-in door or at least two shut-in units the building is
   chosen among the towers, labs, storages and power plants within 8 fields of them: taken away (its cells open
   unless another own building covers them), which one frees the most (a door counts five units), on a tie the
   cheaper kind, then the nearer one. It is dismantled like a replaced tower (Xenite refunded). Nothing happens when
   no such building helps (a pocket of the terrain alone). One building per minute at most. */
namespace {

constexpr uint32_t AI_BASE_REACH_RESCUE_TICKS = 20 * 20;
constexpr uint32_t AI_BASE_REACH_RESCUE_PAUSE_TICKS = 60 * 20;
uint32_t s_rescueLastTick[8];
uint32_t s_rescueStreak[8];
uint32_t s_rescuePauseUntil[8];

int RemovableRank(uint32_t armyAssetId)
{
  if (armyAssetId >= 340 && armyAssetId < 380) return 1; /* towers */
  if (armyAssetId >= 320 && armyAssetId <= 323) return 2; /* labs */
  if (armyAssetId == 331 || armyAssetId == 333) return 3; /* silo, tank */
  if (armyAssetId == 310) return 4;                       /* power plant */
  return 0;
}

struct Target {
  Q12 x;
  Q12 y;
  int weight;
};

/* how much the targets gain when this structure is taken away (sum of the weights of those that get the way out) */
int Freed(ReachState &s,ModelRuntimeSlot *removed,const std::vector<Target> &targets,std::vector<int> &opened)
{
  ModelRuntimeNode *node = removed->rootModelNodeOrSavedOffset.modelNode;
  const Q12 bx = (node->worldTransform).translation.x;
  const Q12 by = (node->worldTransform).translation.y;
  const int64_t ring = (int64_t)removed->definitionOrSavedId.runtimeDefinition->footprintRadius +
                       g_GridInfluenceRadiusOffset[s.radiusClass] + GRID_FOOTPRINT_RADIUS_MARGIN;
  const uint32_t terrainMask = GRID_SCRATCH_BLOCKED | ((uint32_t)GRID_SCRATCH_TERRAIN_CLASS_BIT24 << s.traversalClass);
  int row;
  int column;
  WorldToScratch(bx,by,&row,&column);
  row -= s.row0;
  column -= s.col0;
  int reach = 1;
  while ((int64_t)reach * reach * (int64_t)Q12_ONE * Q12_ONE / 64 <= ring * ring) reach++;
  opened.clear();
  const int64_t windowSquared = s.radius * s.radius;
  for (int r = row - reach - 2; r <= row + reach + 2; r++) {
    if (r < 1 || r >= s.rows - 1) continue;
    for (int c = column - 2 * reach - 4; c <= column + 2 * reach + 4; c++) {
      if (c < 1 || c >= s.cols - 1) continue;
      const int index = r * s.cols + c;
      if (s.open[index] != 0) continue;
      if (DistanceSquared(s.wx[index],s.wy[index],bx,by) > ring * ring) continue;
      if (DistanceSquared(s.wx[index],s.wy[index],s.centreX,s.centreY) > windowSquared) continue;
      const uint32_t state = (uint32_t)g_GridScratchPrimary[(s.row0 + r) * (int)g_GridScratchWidth + s.col0 + c].stateMask;
      if ((state & terrainMask) != 0) continue;
      bool covered = false;
      for (uint32_t i = 0; i < g_AiWorkspace00Count && !covered; i++) {
        ModelRuntimeSlot *other = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
        if (other == nullptr || other == removed || other->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
        ModelRuntimeNode *otherNode = other->rootModelNodeOrSavedOffset.modelNode;
        const int64_t otherRing = (int64_t)other->definitionOrSavedId.runtimeDefinition->footprintRadius +
                                  g_GridInfluenceRadiusOffset[s.radiusClass] + GRID_FOOTPRINT_RADIUS_MARGIN;
        covered = DistanceSquared(s.wx[index],s.wy[index],(otherNode->worldTransform).translation.x,
                                  (otherNode->worldTransform).translation.y) <= otherRing * otherRing;
      }
      if (covered) continue;
      s.open[index] = 3;
      opened.push_back(index);
    }
  }
  int freed = 0;
  if (!opened.empty()) {
    FillOutside(s,s.after);
    for (const Target &target : targets) {
      const int nearest = NearestOpen(s,target.x,target.y);
      if (nearest >= 0 && s.after[nearest] != 0) freed += target.weight;
    }
  }
  for (int index : opened) {
    s.open[index] = 0;
  }
  return freed;
}

/* A new unit that stands in its factory's door for good: the ground before the door is as narrow as another building
   or a cliff left it, and the circles of the two overlap, so no way out is ever found (factories the mission puts side
   by side; test of 29.12.2026: hansolo 23, Lucas 02 and 03 - the factory then built nothing more all game). After
   eight tries (about half a minute) the unit is set on the nearest free ground with a way out, at most eleven fields from
   its place. */
constexpr uint32_t AI_BASE_REACH_DOOR_TRIES = 8;
/* at a door that has held a unit before */
constexpr uint32_t AI_BASE_REACH_DOOR_TRIES_AGAIN = 2;
constexpr uint32_t AI_BASE_REACH_DOOR_LOOK_TICKS = 5 * 20;
constexpr int64_t AI_BASE_REACH_DOOR_LIFT_Q12 = 11 * (int64_t)Q12_ONE;

struct HeldDoor {
  Q12 x;
  Q12 y;
};
HeldDoor s_heldDoors[8][4];
int s_heldDoorNext[8];
uint32_t s_heldDoorLook[8];

bool HeldBefore(FactionRuntimeIndex factionIndex,Q12 x,Q12 y)
{
  for (const HeldDoor &door : s_heldDoors[factionIndex]) {
    if (door.x != 0 && DistanceSquared(door.x,door.y,x,y) <= (int64_t)Q12_ONE * Q12_ONE) return true;
  }
  return false;
}

/* Sets a unit of the faction on the nearest free ground with a way out, at most this far from its place. False when there
   is none (or the unit's kind has no way grid). */
bool SetOnFreeGround(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *unit,int64_t mostQ12,Q12 *outX,Q12 *outY,
                     uint32_t *outLooked)
{
  WorldRuntimeContext *worldRuntime = &g_InGameRuntimeRoot->worldRuntime;
  ModelRuntimeSlot *unitModel = unit->modelRuntimeOrSavedOffset.modelRuntime;
  ModelDefinition *definition = unitModel->definitionOrSavedId.runtimeDefinition;
  ModelRuntimeNode *node = unit->modelNodeRuntime;
  const Q12 fromX = (node->worldTransform).translation.x;
  const Q12 fromY = (node->worldTransform).translation.y;
  const WindowMiddle middle = {fromX,fromY};
  const int radiusClass = (int)definition->footprintRadiusClass;
  const int traversalClass = (int)definition->terrainTraversalClass;
  *outLooked = 0;
  /* class 0: ships - the harbours of Nimm 2 04 and Lucas 01 were shut all game (level 10, 29.12.2026) */
  if (radiusClass < 0 || radiusClass > 7 || traversalClass < 0 || traversalClass > 6 ||
      !Build(s_scratchState,factionIndex,radiusClass,traversalClass,&middle)) {
    return false;
  }
  const ReachState &s = s_scratchState;
  std::vector<std::pair<int64_t,int>> cells;
  for (int index = 0; index < s.rows * s.cols; index++) {
    if (s.open[index] == 0 || s.before[index] == 0) continue;
    const int64_t distance = DistanceSquared(s.wx[index],s.wy[index],fromX,fromY);
    if (distance <= mostQ12 * mostQ12) cells.emplace_back(distance,index);
  }
  std::sort(cells.begin(),cells.end());
  *outLooked = (uint32_t)cells.size();
  for (const auto &cell : cells) {
    const Q12 x = s.wx[cell.second];
    const Q12 y = s.wy[cell.second];
    uint32_t unused = 0;
    /* the placement tests take the world y first */
    if (!ArmyPlacement_CanPlaceMobileUnit(0,0,0,0,y,x,definition,factionIndex,worldRuntime,&unused)) continue;
    GameEntityRuntime *entity = ModelView_Cast<GameEntityRuntime>(unitModel);
    const uint32_t classId = (uint32_t)definition->runtimeClassId;
    (*g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId])(entity);
    g_ArmyPlacementContactKindDispatchTable.callbacks[definition->placementContactKindIndex]
              (definition->placementHeightOffsetQ12,y,x,node,worldRuntime);
    (*g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId])(entity);
    (unitModel->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime = nullptr;
    unit->movementStateFlags = unit->movementStateFlags & ~ARMY_MOVEMENT_LOCKED;
    ArmyRuntime_SetPendingMoveTarget(y,x,ModelView_Cast<ArmyMovementRuntime>(unit));
    *outX = x;
    *outY = y;
    return true;
  }
  return false;
}

/* The pioneer between its own mine and storage buildings, with no way out: it gave up every deposit at once, and as one
   pioneer at a time is enough, no other was ever bought (Massiver Angriff, faction 4, 29.12.2026: one mine and one pump
   all game). After half a minute it is set on free ground and may try every deposit again. */
constexpr uint32_t AI_BASE_REACH_PIONEER_LOOKS = 6; /* of five seconds */
uint32_t s_pioneerShutLooks[8];

void LiftShutInPioneer(FactionRuntimeIndex factionIndex)
{
  bool shutIn = false;
  for (int i = 0; i < ARMY_RUNTIME_SLOT_COUNT; i++) {
    ArmyRuntimeSlot *unit = &g_ArmyRuntimeSlots[i];
    if (unit->modelNodeRuntime == nullptr || unit->factionIndex != factionIndex ||
        unit->armyAssetId != ARM_0050_UNIT_MDL0103 ||
        Any(unit->movementStateFlags & (ARMY_MOVEMENT_ACTIVE | ARMY_MOVEMENT_LOCKED))) continue;
    ModelRuntimeSlot *unitModel = unit->modelRuntimeOrSavedOffset.modelRuntime;
    AiImprovedPioneerMemory *memory = AiImproved_PioneerMemory(unit);
    if (unitModel == nullptr || memory == nullptr || memory->hasSite) continue; /* it drives or waits for its mine */
    ModelDefinition *definition = unitModel->definitionOrSavedId.runtimeDefinition;
    if (definition == nullptr) continue;
    const Q12 fromX = (unit->modelNodeRuntime->worldTransform).translation.x;
    const Q12 fromY = (unit->modelNodeRuntime->worldTransform).translation.y;
    const WindowMiddle middle = {fromX,fromY};
    const int radiusClass = (int)definition->footprintRadiusClass;
    const int traversalClass = (int)definition->terrainTraversalClass;
    if (radiusClass < 0 || radiusClass > 7 || traversalClass < 1 || traversalClass > 6 ||
        !Build(s_scratchState,factionIndex,radiusClass,traversalClass,&middle)) continue;
    const int nearest = NearestOpen(s_scratchState,fromX,fromY);
    if (nearest >= 0 && s_scratchState.before[nearest] != 0) continue;
    shutIn = true;
    if (s_pioneerShutLooks[factionIndex] + 1 < AI_BASE_REACH_PIONEER_LOOKS) break;
    Q12 x = 0;
    Q12 y = 0;
    uint32_t looked = 0;
    if (SetOnFreeGround(factionIndex,unit,AI_BASE_REACH_DOOR_LIFT_Q12,&x,&y,&looked)) {
      memset(memory->failedUntilTick,0,sizeof memory->failedUntilTick);
      AiImproved_Log("Partei %d: Pionier war bei %d/%d eingeschlossen, er wird auf den freien Platz bei %d/%d gestellt",
                     (int)factionIndex,fromX / Q12_ONE,fromY / Q12_ONE,x / Q12_ONE,y / Q12_ONE);
    }
    else {
      AiImproved_Log("Partei %d: Pionier ist bei %d/%d eingeschlossen, kein freier Platz in der Naehe (%u geprueft)",
                     (int)factionIndex,fromX / Q12_ONE,fromY / Q12_ONE,(unsigned)looked);
    }
    shutIn = false; /* half a minute until the next try */
    break;
  }
  s_pioneerShutLooks[factionIndex] = shutIn ? s_pioneerShutLooks[factionIndex] + 1 : 0;
}

void LiftOutOfDoors(FactionRuntimeIndex factionIndex)
{
  const uint32_t now = AiImproved_GameTicks();
  uint32_t &look = s_heldDoorLook[factionIndex];
  if (now < look) { /* a new session */
    look = 0;
    memset(s_heldDoors[factionIndex],0,sizeof s_heldDoors[factionIndex]);
  }
  if (look != 0 && now - look < AI_BASE_REACH_DOOR_LOOK_TICKS) {
    return;
  }
  look = now == 0 ? 1 : now;
  if (g_InGameRuntimeRoot == nullptr) {
    return;
  }
  LiftShutInPioneer(factionIndex);
  for (int i = 0; i < ARMY_RUNTIME_SLOT_COUNT; i++) {
    ArmyRuntimeSlot *unit = &g_ArmyRuntimeSlots[i];
    if (unit->modelNodeRuntime == nullptr || unit->factionIndex != factionIndex) continue;
    ModelRuntimeSlot *unitModel = unit->modelRuntimeOrSavedOffset.modelRuntime;
    if (unitModel == nullptr) continue;
    ModelDefinition *definition = unitModel->definitionOrSavedId.runtimeDefinition;
    if (definition == nullptr || definition->targetClassIndex == 5 ||
        ArmyEvade_FactoryExitRetries(unit) < AI_BASE_REACH_DOOR_TRIES_AGAIN) continue;
    const ModelRuntimeNode *node = unit->modelNodeRuntime;
    const Q12 fromX = (node->worldTransform).translation.x;
    const Q12 fromY = (node->worldTransform).translation.y;
    const bool heldBefore = HeldBefore(factionIndex,fromX,fromY);
    if (!heldBefore && ArmyEvade_FactoryExitRetries(unit) < AI_BASE_REACH_DOOR_TRIES) continue;
    Q12 x = 0;
    Q12 y = 0;
    uint32_t looked = 0;
    /* the factory may stand far from the headquarters: the window around its door */
    const bool lifted = SetOnFreeGround(factionIndex,unit,AI_BASE_REACH_DOOR_LIFT_Q12,&x,&y,&looked);
    if (lifted) {
      AiImproved_Log("Partei %d: Einheit ARM %u kam nicht aus dem Fabriktor bei %d/%d, sie wird auf den freien Platz "
                     "bei %d/%d gestellt",(int)factionIndex,(unsigned)unit->armyAssetId,fromX / Q12_ONE,fromY / Q12_ONE,
                     x / Q12_ONE,y / Q12_ONE);
      if (!heldBefore) {
        s_heldDoors[factionIndex][s_heldDoorNext[factionIndex]++ & 3] = HeldDoor{fromX,fromY};
      }
    }
    if (!lifted) {
      AiImproved_Log("Partei %d: Einheit ARM %u steckt im Fabriktor bei %d/%d, kein freier Platz in der Naehe (%u geprueft)",
                     (int)factionIndex,(unsigned)unit->armyAssetId,fromX / Q12_ONE,fromY / Q12_ONE,(unsigned)looked);
    }
  }
}

} // namespace

void AiBaseReach_FreeShutIn(FactionRuntimeIndex factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  LiftOutOfDoors(factionIndex);
  const uint32_t now = AiImproved_GameTicks();
  uint32_t &last = s_rescueLastTick[factionIndex];
  if (now < last) {
    last = 0; /* a new session */
    s_rescueStreak[factionIndex] = 0;
    s_rescuePauseUntil[factionIndex] = 0;
  }
  if (last != 0 && now - last < AI_BASE_REACH_RESCUE_TICKS) {
    return;
  }
  last = now == 0 ? 1 : now;
  ReachState &s = s_scratchState;
  if (!Build(s,factionIndex,AI_BASE_REACH_CLASS_CORE,AI_BASE_REACH_TRAVERSAL_CLASS)) {
    s_rescueStreak[factionIndex] = 0;
    return;
  }
  std::vector<Target> targets;
  int doors = 0;
  int units = 0;
  for (const Door &door : s.doors) {
    if (!door.hadWayOut) {
      targets.push_back(Target{door.x,door.y,5});
      doors++;
    }
  }
  const int64_t innerSquared = (s.radius - AI_BASE_REACH_RIM_Q12) * (s.radius - AI_BASE_REACH_RIM_Q12);
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
    if (unitModel == nullptr) continue;
    ArmyRuntimeSlot *unit = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (unit == nullptr || unit->modelNodeRuntime == nullptr ||
        unitModel->definitionOrSavedId.runtimeDefinition->targetClassIndex == 5) continue;
    const Q12 x = (unit->modelNodeRuntime->worldTransform).translation.x;
    const Q12 y = (unit->modelNodeRuntime->worldTransform).translation.y;
    if (DistanceSquared(x,y,s.centreX,s.centreY) > innerSquared) continue;
    const int nearest = NearestOpen(s,x,y);
    if (nearest >= 0 && s.before[nearest] == 0) {
      targets.push_back(Target{x,y,1});
      units++;
    }
  }
  if (doors == 0 && units < 2) {
    s_rescueStreak[factionIndex] = 0;
    return;
  }
  if (++s_rescueStreak[factionIndex] < 3 || now < s_rescuePauseUntil[factionIndex]) {
    return;
  }
  static std::vector<int> opened;
  ModelRuntimeSlot *best = nullptr;
  uint32_t bestAsset = 0;
  int bestFreed = 0;
  int bestRank = 0;
  int64_t bestDistance = 0;
  const int64_t near = 8 * (int64_t)Q12_ONE;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    const uint32_t asset = (uint32_t)g_AiWorkspace00Structures[i].armyAssetId;
    const int rank = RemovableRank(asset);
    if (structure == nullptr || rank == 0 || structure->rootModelNodeOrSavedOffset.modelNode == nullptr ||
        Any((structure->classState).stateFlags &
            (ARMY_MODEL_STATE_DISMANTLING | ARMY_MODEL_STATE_DISMANTLED | ARMY_RUNTIME_FLAG_DESTROYED))) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    int64_t distance = INT64_MAX;
    for (const Target &target : targets) {
      const int64_t d = DistanceSquared((node->worldTransform).translation.x,(node->worldTransform).translation.y,
                                        target.x,target.y);
      if (d < distance) distance = d;
    }
    if (distance > near * near) continue;
    const int freed = Freed(s,structure,targets,opened);
    if (freed == 0) continue;
    if (rank == 4 && doors == 0 && freed < 3) continue; /* a power plant only for a door or three units */
    if (best == nullptr || freed > bestFreed || (freed == bestFreed && (rank < bestRank ||
        (rank == bestRank && distance < bestDistance)))) {
      best = structure;
      bestAsset = asset;
      bestFreed = freed;
      bestRank = rank;
      bestDistance = distance;
    }
  }
  if (best == nullptr) {
    return;
  }
  ModelRuntimeNode *node = best->rootModelNodeOrSavedOffset.modelNode;
  (best->classState).stateFlags = (best->classState).stateFlags | ARMY_MODEL_STATE_DISMANTLING;
  Cleared &cleared = s_cleared[s_clearedNext++ & 31];
  cleared.faction = factionIndex;
  cleared.x = (node->worldTransform).translation.x;
  cleared.y = (node->worldTransform).translation.y;
  cleared.footprintRadius = (uint32_t)best->definitionOrSavedId.runtimeDefinition->footprintRadius;
  s_rescuePauseUntil[factionIndex] = now + AI_BASE_REACH_RESCUE_PAUSE_TICKS;
  s_rescueStreak[factionIndex] = 0;
  AiBaseReach_Invalidate();
  AiImproved_Log("Partei %d: %d Einheiten und %d Fabriktore ohne Ausfahrt, ARM %u bei %d/%d wird abgerissen, damit sie "
                 "herauskommen",(int)factionIndex,units,doors,bestAsset,(node->worldTransform).translation.x / Q12_ONE,
                 (node->worldTransform).translation.y / Q12_ONE);
}
