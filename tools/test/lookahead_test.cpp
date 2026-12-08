// v17w: tests the chain of the look-ahead (src/gameplay/army/lookahead.cpp) without the game.
// Build: g++ -O2 -std=c++17 -I include tools/test/lookahead_test.cpp -o lookahead_test
//
// On generated scratch grids (as tools/test/own_search_test.cpp) a plan is made with A* (own_search_core.h), the
// first route point with a copy of the original backtrack (path_cost.cpp) and line test (reachability.cpp), and
// the chain with the same backtrack again from every point, as Lookahead_RecordPlan does it. Checked:
//  - every point of a chain is cheaper (nearer the target) than the one before, and the line to it is free;
//  - on a grid that does not change, the chain gives the same points as a new plan at every point would (so the
//    look-ahead saves plans without changing the way);
//  - how many plans a drive from start to target needs with and without the chain.

#include <thandor/world/pathing/own_search_core.h>

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

struct Cell {
  int stateMask;
  uint32_t pathCost;
};

static const uint32_t BLOCKED = 0x80000000u;
static const uint32_t VISITED = 1;
static const uint32_t PRESENCE = 1u << 1;   // faction 1
static const uint32_t LOW_BAND = 0x100;     // blocking band of class 0
static const uint32_t HIGH_BAND = 0x10000;  // high-cost band of class 0
static const uint32_t TERRAIN = 1u << 24;   // terrain bit of traversal class 0
static const uint32_t ENTITY = PRESENCE;
static const uint32_t BLOCKING = LOW_BAND | TERRAIN;

static uint32_t g_W = 0;
static Cell *g_Grid = nullptr;

// copy of GridPathLine_CellBlocksSegment (reachability.cpp)
static bool CellBlocksSegment(uint32_t callerMask,Cell *cell)
{
  const uint32_t state = (uint32_t)cell->stateMask;
  return (int)state < 0 || (ENTITY & state) == 0 || (BLOCKING & state) != 0 || (callerMask & state) != 0;
}

static bool ColumnBlocksSegment(uint32_t callerMask,Cell *startCell,Cell *columnStartCell,Cell *columnEndCell)
{
  Cell *scan = columnStartCell;
  while (scan == startCell || !CellBlocksSegment(callerMask,scan)) {
    if (scan == columnEndCell) return false;
    scan = scan - g_W;
  }
  return true;
}

static Cell *AdvanceDownRows(Cell *lineCursor,Cell *endCell,int rowDelta,int columnDelta,int *rowError)
{
  while (*rowError < rowDelta) {
    lineCursor = lineCursor + g_W;
    *rowError = *rowError + columnDelta;
    if (lineCursor == endCell) break;
  }
  return lineCursor;
}

// copy of GridPathLine_TestHexSegmentBlocked (reachability.cpp)
static bool LineBlocked(uint32_t callerMask,int startRow,int startColumn,Cell *startCell,Cell *endCell)
{
  const uint32_t endIndex = (uint32_t)(endCell - g_Grid);
  int rowDelta = (int)(endIndex / g_W) - startRow;
  int columnDelta = (int)(endIndex % g_W) - startColumn;
  Cell *lineCursor = startCell;
  if (columnDelta < 0) {
    rowDelta = -rowDelta;
    columnDelta = -columnDelta;
    lineCursor = endCell;
    endCell = startCell;
  }
  if (rowDelta < 0) {
    int slopeError = 0;
    const int upwardStepThreshold = -rowDelta - columnDelta;
    while (lineCursor == startCell || !CellBlocksSegment(callerMask,lineCursor)) {
      if (lineCursor == endCell) return false;
      if (slopeError < upwardStepThreshold) {
        slopeError = slopeError + columnDelta * 2;
        lineCursor = lineCursor - g_W;
      }
      else {
        if (slopeError == upwardStepThreshold) {
          slopeError = slopeError + columnDelta * 2;
          lineCursor = lineCursor - g_W;
        }
        slopeError = slopeError + rowDelta * 2;
        lineCursor++;
      }
    }
    return true;
  }
  int rowError = 0;
  int slopeError = 0;
  int columnsLeft = columnDelta;
  Cell *columnEndCell = lineCursor;
  lineCursor = AdvanceDownRows(lineCursor,endCell,rowDelta,columnDelta,&rowError);
  rowError = rowError - rowDelta;
  while (!ColumnBlocksSegment(callerMask,startCell,lineCursor,columnEndCell)) {
    if (columnsLeft == 0) return false;
    columnsLeft--;
    lineCursor++;
    columnEndCell++;
    for (; slopeError <= -columnDelta; slopeError = slopeError + columnDelta) {
      columnEndCell = columnEndCell + g_W;
    }
    slopeError = slopeError - rowDelta;
    if (columnsLeft != 0) {
      lineCursor = AdvanceDownRows(lineCursor,endCell,rowDelta,columnDelta,&rowError);
    }
    rowError = rowError - rowDelta;
  }
  return true;
}

// copy of GridPathCost_FindCheaperHexNeighbor and GridPathCost_BacktrackBestHexRoute (path_cost.cpp)
static Cell *CheaperNeighbour(Cell *cell)
{
  Cell *above = cell - g_W;
  uint32_t bestCost = cell->pathCost;
  Cell *best = nullptr;
  Cell *candidates[6] = {above,above + 1,above + (g_W - 1),above + g_W + 1,above + g_W * 2 - 1,above + g_W * 2};
  for (Cell *candidate : candidates) {
    if (candidate->pathCost < bestCost) {
      bestCost = candidate->pathCost;
      best = candidate;
    }
  }
  return best;
}

static bool Backtrack(uint32_t callerMask,int startRow,int startColumn,Cell *startCell,int *outRow,int *outColumn)
{
  Cell *next = startCell;
  Cell *current;
  do {
    current = next;
    if ((current->stateMask & (int)HIGH_BAND) != 0) callerMask = 0;
    next = CheaperNeighbour(current);
  } while (next != nullptr && !LineBlocked(callerMask,startRow,startColumn,startCell,next));
  if (next != nullptr && current == startCell) current = next;
  if (current->pathCost != 0) {
    const uint32_t index = (uint32_t)(current - g_Grid);
    *outRow = (int)(index / g_W);
    *outColumn = (int)(index % g_W);
    return false;
  }
  return true;
}

static int HexDistance(int r0,int c0,int r1,int c1)
{
  return OwnSearchCore::HexDistance(r1 - r0,c1 - c0);
}

static void MakeGrid(std::vector<Cell> &g,uint32_t w,uint32_t h,std::mt19937 &rng,int kind)
{
  g.assign((size_t)w * h,Cell{0,0x7fffffffu});
  std::uniform_int_distribution<int> pct(0,99);
  for (uint32_t r = 0; r < h; r++) {
    for (uint32_t c = 0; c < w; c++) {
      uint32_t st = PRESENCE;
      if (r == 0 || c == 0 || r == h - 1 || c == w - 1) st |= BLOCKED;
      const int p = pct(rng);
      if (kind == 0 && p < 25) st |= LOW_BAND | TERRAIN;
      if (kind == 1 && p < 3) st |= HIGH_BAND;
      if (kind == 2 && p < 10) st &= ~PRESENCE;
      g[(size_t)r * w + c].stateMask = (int)st;
    }
  }
  if (kind == 1 || kind == 3) {
    for (uint32_t c = 40; c + 1 < w; c += 120) {
      for (uint32_t r = 1; r + 1 < h; r++) {
        if (r % 97 < 6) continue;
        g[(size_t)r * w + c].stateMask |= (int)(LOW_BAND | TERRAIN);
        g[(size_t)r * w + c + 1].stateMask |= (int)(LOW_BAND | TERRAIN);
      }
    }
  }
}

static void Reset(std::vector<Cell> &g)
{
  for (Cell &c : g) {
    c.pathCost = 0x7fffffffu;
    c.stateMask &= ~(int)VISITED;
  }
}

// one plan from (row, column) to target: the first route point, or false when the target is in sight / unreachable
struct Plan {
  bool ok = false;
  bool reached = false;
  int row = 0;
  int column = 0;
};

static Plan PlanFrom(std::vector<Cell> &g,std::vector<uint64_t> &heap,int row,int column,uint32_t target)
{
  Plan plan;
  Cell *start = &g[(size_t)row * g_W + column];
  if (!LineBlocked(HIGH_BAND,row,column,start,&g[target])) {
    plan.ok = true;
    plan.reached = true;
    return plan;
  }
  Reset(g);
  OwnSearchCore::AStar(g.data(),g_W,target,(uint32_t)(row * (int)g_W + column),ENTITY,BLOCKING,HIGH_BAND,VISITED,
                       (size_t)48 * 0x10000,heap);
  if (start->pathCost > 0x7ffffffeu) {
    bool any = false;
    Cell *above = start - g_W;
    Cell *around[6] = {above,above + 1,start - 1,start + 1,start + g_W - 1,start + g_W};
    for (Cell *n : around) any = any || n->pathCost <= 0x7ffffffeu;
    if (!any) return plan;
  }
  plan.ok = true;
  plan.reached = Backtrack(HIGH_BAND,row,column,start,&plan.row,&plan.column);
  return plan;
}

int main(int argc,char **argv)
{
  const uint32_t w = argc > 1 ? (uint32_t)atoi(argv[1]) : 524;
  const uint32_t h = w;
  const int runs = argc > 2 ? atoi(argv[2]) : 40;
  const int MAX_POINTS = 4;
  const int MIN_LEG = 6;        // 1.5 fields in scratch cells
  const int TARGET_GAP = 16;    // 4 fields
  g_W = w;
  std::mt19937 rng(777);
  std::vector<Cell> grid;
  std::vector<uint64_t> heap;
  const char *names[4] = {"Felsen 25 %","Einheiten + Mauern","unerkundet 10 %","Mauern mit Luecken"};
  int failures = 0;
  for (int kind = 0; kind < 4; kind++) {
    MakeGrid(grid,w,h,rng,kind);
    g_Grid = grid.data();
    long long plansWithout = 0;
    long long plansWith = 0;
    long long pointsTaken = 0;
    long long chainsChecked = 0;
    long long chainPoints = 0;
    long long sameAsReplan = 0;
    long long differs = 0;
    int drives = 0;
    std::uniform_int_distribution<uint32_t> rr(2,h - 3), rc(2,w - 3);
    for (int run = 0; run < runs; run++) {
      uint32_t s;
      uint32_t t;
      do { s = rr(rng) * w + rc(rng); } while (grid[s].stateMask & (int)(LOW_BAND | BLOCKED | HIGH_BAND));
      do { t = rr(rng) * w + rc(rng); } while (grid[t].stateMask & (int)(LOW_BAND | BLOCKED | HIGH_BAND));
      const int targetRow = (int)(t / w);
      const int targetColumn = (int)(t % w);
      // drive without the chain: a plan at every route point
      int row = (int)(s / w);
      int column = (int)(s % w);
      std::vector<std::pair<int,int>> replanPoints;
      bool okDrive = true;
      for (int guard = 0; guard < 4000; guard++) {
        Plan plan = PlanFrom(grid,heap,row,column,t);
        plansWithout++;
        if (!plan.ok) { okDrive = false; break; }
        if (plan.reached) break;
        replanPoints.push_back({plan.row,plan.column});
        row = plan.row;
        column = plan.column;
      }
      if (!okDrive) continue;
      drives++;
      // drive with the chain: after a plan, up to MAX_POINTS further points from the same field
      row = (int)(s / w);
      column = (int)(s % w);
      size_t compared = 0;
      for (int guard = 0; guard < 4000; guard++) {
        Plan plan = PlanFrom(grid,heap,row,column,t);
        plansWith++;
        if (!plan.ok || plan.reached) break;
        if (compared < replanPoints.size()) {
          if (replanPoints[compared] == std::make_pair(plan.row,plan.column)) sameAsReplan++; else differs++;
          compared++;
        }
        row = plan.row;
        column = plan.column;
        if (HexDistance(row,column,targetRow,targetColumn) < TARGET_GAP) continue;
        // the chain, as Lookahead_RecordPlan builds it
        chainsChecked++;
        int cr = row;
        int cc = column;
        for (int k = 0; k < MAX_POINTS; k++) {
          Cell *cell = &grid[(size_t)cr * w + cc];
          if (cell->pathCost == 0 || cell->pathCost > 0x7ffffffeu) break;
          int nr;
          int nc;
          if (Backtrack(HIGH_BAND,cr,cc,cell,&nr,&nc)) break;
          if (HexDistance(cr,cc,nr,nc) < MIN_LEG || HexDistance(nr,nc,targetRow,targetColumn) < TARGET_GAP) break;
          Cell *nextCell = &grid[(size_t)nr * w + nc];
          if (!(nextCell->pathCost < cell->pathCost)) {
            printf("  Fehler: Kettenpunkt nicht naeher am Ziel (Lauf %d)\n",run);
            failures++;
          }
          if (LineBlocked(HIGH_BAND,cr,cc,cell,nextCell) && HexDistance(cr,cc,nr,nc) > 1) {
            printf("  Fehler: Strecke zum Kettenpunkt nicht frei (Lauf %d)\n",run);
            failures++;
          }
          chainPoints++;
          pointsTaken++;
          if (compared < replanPoints.size()) {
            if (replanPoints[compared] == std::make_pair(nr,nc)) sameAsReplan++; else differs++;
            compared++;
          }
          cr = nr;
          cc = nc;
        }
        row = cr;
        column = cc;
      }
    }
    printf("%-22s %ux%u, %d Fahrten: Planungen ohne Kette %lld, mit Kette %lld (%.0f %% weniger); %lld Ketten mit "
           "%lld Punkten; Punkte wie bei Neuplanung %lld, anders %lld\n",
           names[kind],w,h,drives,plansWithout,plansWith,
           plansWithout > 0 ? 100.0 * (double)(plansWithout - plansWith) / (double)plansWithout : 0.0,chainsChecked,
           chainPoints,sameAsReplan,differs);
    (void)pointsTaken;
  }
  printf("%s\n",failures == 0 ? "ALLE PRUEFUNGEN BESTANDEN" : "FEHLER");
  return failures == 0 ? 0 : 1;
}
