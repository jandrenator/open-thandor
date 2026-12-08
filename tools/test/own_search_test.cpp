// v17v: tests the own search (include/thandor/world/pathing/own_search_core.h) without the game.
// Build: g++ -O2 -std=c++17 -I include tools/test/own_search_test.cpp -o own_search_test
// Compares A* with a copy of the original's FIFO flood (path_cost.cpp) on generated scratch grids:
// the cost of the way the backtrack walks, the cells touched and the time per plan.

#include <thandor/world/pathing/own_search_core.h>

#include <chrono>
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

// copy of GridPathCost_PropagateWeightedHexNeighbors (path_cost.cpp), with the queue as a vector
static uint32_t OriginalFlood(std::vector<Cell> &g,uint32_t w,uint32_t origin,uint32_t target,uint32_t entity,
                              uint32_t block,uint32_t high,uint32_t passes,std::vector<uint32_t> &queue)
{
  const uint32_t passEntries = 0x10000;
  queue.assign((size_t)passes * passEntries,0);
  size_t read = 0, write = 1, boundary = passEntries;
  queue[0] = target;
  g[target].pathCost = 0;
  uint32_t taken = 0;
  auto reached = [&](uint32_t o) {
    const uint32_t n[7] = {o,o - w,o - w + 1,o - 1,o + 1,o + w - 1,o + w};
    for (uint32_t i : n) if (g[i].pathCost < 0x7fffffffu) return true;
    return false;
  };
  for (;;) {
    uint32_t cell;
    do {
      while (read != write && read >= boundary) {
        boundary += passEntries;
        if (reached(origin)) return taken;
        if (--passes == 0) return taken;
      }
      if (read == write) return taken;
      cell = queue[read++];
    } while (((uint32_t)g[cell].stateMask & VISITED) != 0);
    taken++;
    const uint32_t cost = g[cell].pathCost;
    const int32_t off[6] = {-(int32_t)w,-(int32_t)w + 1,1,-1,(int32_t)w - 1,(int32_t)w};
    for (int k = 0; k < 6; k++) {
      Cell &n = g[(uint32_t)((int32_t)cell + off[k])];
      const uint32_t st = (uint32_t)n.stateMask;
      if ((int32_t)st < 0) continue;
      uint32_t nc = cost + 4;
      if (entity & st) {
        if (block & st) continue;
        nc = cost + 3;
        if (high & st) nc = cost + 12;
      }
      if (write < queue.size() && nc < n.pathCost) {
        queue[write++] = (uint32_t)((int32_t)cell + off[k]);
        n.pathCost = nc;
      }
    }
  }
}

// the backtrack of path_cost.cpp without the line-of-sight test: the cost of the walked way (-1: none)
static long long WalkCost(const std::vector<Cell> &g,uint32_t w,uint32_t start,int *steps)
{
  uint32_t cur = start;
  long long total = 0;
  *steps = 0;
  for (int guard = 0; guard < 2000000; guard++) {
    uint32_t best = cur;
    uint32_t bestCost = g[cur].pathCost;
    const int32_t off[6] = {-(int32_t)w,-(int32_t)w + 1,-1,1,(int32_t)w - 1,(int32_t)w};
    for (int k = 0; k < 6; k++) {
      const uint32_t n = (uint32_t)((int32_t)cur + off[k]);
      if (g[n].pathCost < bestCost) { bestCost = g[n].pathCost; best = n; }
    }
    if (best == cur) return g[cur].pathCost == 0 ? total : -1;
    if (cur != start) total += (long long)g[cur].pathCost - (long long)g[best].pathCost;
    cur = best;
    (*steps)++;
    if (g[cur].pathCost == 0) {
      // cost of the walk = cost of the first cell reached from the start
      return total;
    }
  }
  return -1;
}

static long long FirstCost(const std::vector<Cell> &g,uint32_t w,uint32_t start)
{
  uint32_t best = 0x7fffffffu;
  const int32_t off[7] = {0,-(int32_t)w,-(int32_t)w + 1,-1,1,(int32_t)w - 1,(int32_t)w};
  for (int k = 0; k < 7; k++) {
    const uint32_t n = (uint32_t)((int32_t)start + off[k]);
    if (g[n].pathCost < best) best = g[n].pathCost;
  }
  return best == 0x7fffffffu ? -1 : (long long)best;
}

static void MakeGrid(std::vector<Cell> &g,uint32_t w,uint32_t h,std::mt19937 &rng,int kind)
{
  g.assign((size_t)w * h,Cell{0,0x7fffffffu});
  std::uniform_int_distribution<int> pct(0,99);
  for (uint32_t r = 0; r < h; r++) {
    for (uint32_t c = 0; c < w; c++) {
      uint32_t st = PRESENCE;
      if (r == 0 || c == 0 || r == h - 1 || c == w - 1) st |= BLOCKED;
      int p = pct(rng);
      if (kind == 0 && p < 25) st |= LOW_BAND | TERRAIN;            // scattered rocks
      if (kind == 1 && p < 3) st |= HIGH_BAND;                       // units here and there
      if (kind == 2 && p < 10) st &= ~PRESENCE;                      // unexplored patches
      g[(size_t)r * w + c].stateMask = (int)st;
    }
  }
  if (kind == 1 || kind == 3) {
    // walls with gaps (a choke every 120 columns)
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
  for (Cell &c : g) { c.pathCost = 0x7fffffffu; c.stateMask &= ~(int)VISITED; }
}

int main(int argc,char **argv)
{
  const uint32_t w = argc > 1 ? (uint32_t)atoi(argv[1]) : 524;
  const uint32_t h = w;
  const int runs = argc > 2 ? atoi(argv[2]) : 40;
  std::mt19937 rng(12345);
  std::vector<Cell> grid;
  std::vector<uint32_t> queue;
  std::vector<uint64_t> heap;
  const char *names[4] = {"Felsen 25 %","Einheiten + Mauern","unerkundet 10 %","Mauern mit Luecken"};
  int failures = 0;
  for (int kind = 0; kind < 4; kind++) {
    MakeGrid(grid,w,h,rng,kind);
    double tOrig = 0, tA = 0;
    unsigned long long takenOrig = 0, takenA = 0;
    int same = 0, better = 0, worse = 0, bothNone = 0, onlyA = 0, onlyOrig = 0;
    std::uniform_int_distribution<uint32_t> rr(2,h - 3), rc(2,w - 3);
    for (int run = 0; run < runs; run++) {
      uint32_t s, t;
      do { s = rr(rng) * w + rc(rng); } while (grid[s].stateMask & (int)(LOW_BAND | BLOCKED));
      do { t = rr(rng) * w + rc(rng); } while (grid[t].stateMask & (int)(LOW_BAND | BLOCKED));
      Reset(grid);
      auto t0 = std::chrono::steady_clock::now();
      takenOrig += OriginalFlood(grid,w,s,t,PRESENCE,LOW_BAND | TERRAIN,HIGH_BAND,48,queue);
      auto t1 = std::chrono::steady_clock::now();
      const long long costOrig = FirstCost(grid,w,s);
      int steps;
      const long long walkOrig = WalkCost(grid,w,s,&steps);
      Reset(grid);
      auto t2 = std::chrono::steady_clock::now();
      OwnSearchCore::AStarResult r = OwnSearchCore::AStar(grid.data(),w,t,s,PRESENCE,LOW_BAND | TERRAIN,HIGH_BAND,
                                                          VISITED,(size_t)48 * 0x10000,heap);
      auto t3 = std::chrono::steady_clock::now();
      takenA += r.taken;
      const long long costA = FirstCost(grid,w,s);
      const long long walkA = WalkCost(grid,w,s,&steps);
      tOrig += std::chrono::duration<double,std::milli>(t1 - t0).count();
      tA += std::chrono::duration<double,std::milli>(t3 - t2).count();
      if (costOrig < 0 && costA < 0) bothNone++;
      else if (costOrig < 0) onlyA++;
      else if (costA < 0) { onlyOrig++; failures++; }
      else if (costA == costOrig) same++;
      else if (costA < costOrig) better++;
      else { worse++; failures++; }
      if (costA >= 0 && walkA < 0) { failures++; printf("  Fehler: A*-Weg endet nicht am Ziel (Lauf %d)\n",run); }
      (void)walkOrig;
    }
    printf("%-22s %ux%u, %d Plaene: Original %.2f ms, %llu Zellen | A* %.2f ms, %llu Zellen | Kosten gleich %d, "
           "A* billiger %d, A* teurer %d, beide kein Weg %d, nur A* Weg %d, nur Original Weg %d\n",
           names[kind],w,h,runs,tOrig / runs,takenOrig / runs,tA / runs,takenA / runs,same,better,worse,bothNone,
           onlyA,onlyOrig);
  }
  // regions: two islands
  {
    const uint32_t W = 60, H = 40;
    std::vector<Cell> g((size_t)W * H,Cell{(int)PRESENCE,0x7fffffffu});
    for (uint32_t r = 0; r < H; r++) {
      for (uint32_t c = 0; c < W; c++) {
        if (r == 0 || c == 0 || r == H - 1 || c == W - 1 || c == 30 || c == 31) g[(size_t)r * W + c].stateMask |= (int)(BLOCKED);
      }
    }
    for (uint32_t r = 1; r + 1 < H; r++) g[(size_t)r * W + 30].stateMask = (int)(PRESENCE | TERRAIN);
    for (uint32_t r = 1; r + 1 < H; r++) g[(size_t)r * W + 31].stateMask = (int)(PRESENCE | TERRAIN);
    std::vector<uint16_t> labels;
    std::vector<uint32_t> q;
    const uint32_t areas = OwnSearchCore::LabelRegions(g.data(),W,H,BLOCKED | TERRAIN,labels,q);
    const bool sep = OwnSearchCore::Separated(labels,W,H,20,10,20,50);
    const bool notSep = !OwnSearchCore::Separated(labels,W,H,20,10,5,20);
    int nr = 0, nc = 0;
    const bool found = OwnSearchCore::NearestInMoverArea(labels,W,H,20,10,20,50,&nr,&nc);
    printf("Regionen: %u Gebiete (erwartet 2), getrennt erkannt %s, gleiches Gebiet %s, Ersatzziel %d/%d %s\n",
           areas,sep ? "ja" : "NEIN",notSep ? "ja" : "NEIN",nr,nc,(found && nc == 29) ? "(richtig, am Graben)" : "(FALSCH)");
    if (areas != 2 || !sep || !notSep || !found || nc != 29) failures++;
  }
  printf("%s\n",failures == 0 ? "ALLE PRUEFUNGEN BESTANDEN" : "FEHLER");
  return failures == 0 ? 0 : 1;
}
