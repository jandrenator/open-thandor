/*
 * Open Thandor - KI-Patch (eigene Ausgabe)
 * File: include/thandor/world/pathing/own_search_core.h
 *
 * v17v: the search of the own pathing, free of the game's globals so it can be tested on its own
 * (tools/test/own_search_test.cpp). Two parts:
 *
 * 1. AStar: the cost field of a route plan with A* instead of the original's FIFO flood
 *    (GridPathCost_PropagateWeightedHexNeighbors). Same grid, same step costs (4, 3 on cells with the mover's
 *    faction presence bit, 12 on those with its high-cost band as well), same walls (bit 31 always, the blocking band
 *    only where the faction presence bit is set), same "visited cells are not expanded". The difference: the open list
 *    is ordered by cost + 3 * hex distance to the mover (3 is the cheapest step, so the estimate never overshoots and
 *    every cell taken from the list has its final cost), and the search ends as soon as the mover's cell or one of
 *    its six neighbours is taken. The original floods in every direction and checks for the mover only after each
 *    pass of 65 536 queue entries. The approach is the one of MicroPather by Lee Thomason (zlib licence); the code is
 *    written for Thandor's hex grid, no MicroPather code is used.
 *    Every cell on the cheapest way from the mover to the target is final when the search ends, and the cost of
 *    entering a cell does not depend on the side it is entered from, so the original's backtrack
 *    (GridPathCost_BacktrackBestHexRoute: downhill to the cheapest neighbour) walks exactly that way.
 *
 * 2. Regions: every cell gets the number of its connected area of ground for one traversal class, from the terrain
 *    bits alone (bit 31 and the class's terrain bit; buildings and units do not count). A target in another area than
 *    the mover can never be reached; the idea comes from Warzone 2100 and 0 A.D. (only the idea, no code of either).
 */

#ifndef THANDOR_WORLD_PATHING_OWN_SEARCH_CORE_H
#define THANDOR_WORLD_PATHING_OWN_SEARCH_CORE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace OwnSearchCore {

/* hex distance on the skewed scratch grid; the six neighbours are (row, column) (-1,0) (-1,+1) (0,+1) (0,-1) (+1,-1)
   (+1,0) */
inline int HexDistance(int rowDelta,int columnDelta)
{
  const int a = rowDelta < 0 ? -rowDelta : rowDelta;
  const int b = columnDelta < 0 ? -columnDelta : columnDelta;
  int s = rowDelta + columnDelta;
  if (s < 0) s = -s;
  int m = a > b ? a : b;
  return m > s ? m : s;
}

constexpr uint32_t COST_UNREACHED = 0x7fffffffu;
constexpr uint32_t STEP_COST = 4;
constexpr uint32_t STEP_COST_OWN = 3;
constexpr uint32_t STEP_COST_HIGH = 12;
constexpr uint32_t CHEAPEST_STEP = 3;
/* a cell in which the mover would touch a wall that does not open for it (closedWalls): so dear that every way round
   on the map is cheaper, but not blocked - with everything closed the mover still comes up to the wall */
constexpr uint32_t STEP_COST_CLOSED_WALL = 250;
/* what the map closedWalls says of a cell: in reach of a closed wall, or of one that lets the mover through without a
   stop. The high-cost bits a wall stamps would send the mover round its own walls; there they do not count. */
constexpr uint8_t WALL_CELL_CLOSED = 1;
constexpr uint8_t WALL_CELL_OPEN = 2;
constexpr uint32_t STEP_COST_OPEN_WALL = 4;

struct AStarResult {
  uint32_t taken = 0;      /* cells taken from the open list and expanded */
  uint32_t pushed = 0;     /* entries put on the open list */
  bool reachedMover = false;
  bool full = false;       /* the open list hit its capacity */
};

/* grid: width * height cells, each with stateMask (int) and pathCost (uint32), costs reset to COST_UNREACHED by the
   caller; targetIndex gets cost 0; moverIndex is the cell the search heads for. */
template <class Cell>
AStarResult AStar(Cell *grid,uint32_t width,uint32_t targetIndex,uint32_t moverIndex,uint32_t entityClassMask,
                  uint32_t blockingMask,uint32_t highCostMask,uint32_t visitedBit,size_t capacity,
                  std::vector<uint64_t> &heap,const uint8_t *closedWalls = nullptr,
                  std::vector<uint32_t> *touched = nullptr)
{
  AStarResult result;
  const int moverRow = (int)(moverIndex / width);
  const int moverColumn = (int)(moverIndex % width);
  auto estimate = [&](uint32_t index) -> uint32_t {
    return CHEAPEST_STEP * (uint32_t)HexDistance((int)(index / width) - moverRow,(int)(index % width) - moverColumn);
  };
  heap.clear();
  if (touched != nullptr && (uint32_t)grid[targetIndex].pathCost >= COST_UNREACHED) {
    touched->push_back(targetIndex);
  }
  grid[targetIndex].pathCost = 0;
  heap.push_back(((uint64_t)estimate(targetIndex) << 32) | targetIndex);
  result.pushed = 1;
  const int32_t offsets[6] = {-(int32_t)width,-(int32_t)width + 1,1,-1,(int32_t)width - 1,(int32_t)width};
  while (!heap.empty()) {
    std::pop_heap(heap.begin(),heap.end(),std::greater<uint64_t>());
    const uint64_t entry = heap.back();
    heap.pop_back();
    const uint32_t index = (uint32_t)entry;
    const uint32_t cost = (uint32_t)grid[index].pathCost;
    if ((entry >> 32) != (uint64_t)cost + estimate(index)) {
      continue; /* an older entry of a cell that has since become cheaper */
    }
    if (HexDistance((int)(index / width) - moverRow,(int)(index % width) - moverColumn) <= 1) {
      result.reachedMover = true;
      break;
    }
    if (((uint32_t)grid[index].stateMask & visitedBit) != 0) {
      continue;
    }
    result.taken++;
    for (int k = 0; k < 6; k++) {
      const uint32_t neighbourIndex = (uint32_t)((int32_t)index + offsets[k]);
      Cell &neighbour = grid[neighbourIndex];
      const uint32_t state = (uint32_t)neighbour.stateMask;
      if ((int32_t)state < 0) {
        continue;
      }
      uint32_t neighbourCost = cost + STEP_COST;
      if ((entityClassMask & state) != 0) {
        if ((blockingMask & state) != 0) {
          continue;
        }
        neighbourCost = cost + STEP_COST_OWN;
        if ((highCostMask & state) != 0) {
          neighbourCost = cost + STEP_COST_HIGH;
        }
        if (closedWalls != nullptr && closedWalls[neighbourIndex] != 0) {
          neighbourCost = cost + (closedWalls[neighbourIndex] == WALL_CELL_CLOSED ? STEP_COST_CLOSED_WALL
                                                                                  : STEP_COST_OPEN_WALL);
        }
      }
      if (neighbourCost >= (uint32_t)neighbour.pathCost) {
        continue;
      }
      if (result.pushed >= capacity) {
        result.full = true;
        continue;
      }
      if (touched != nullptr && (uint32_t)neighbour.pathCost >= COST_UNREACHED) {
        touched->push_back(neighbourIndex);
      }
      neighbour.pathCost = neighbourCost;
      heap.push_back(((uint64_t)(neighbourCost + estimate(neighbourIndex)) << 32) | neighbourIndex);
      std::push_heap(heap.begin(),heap.end(),std::greater<uint64_t>());
      result.pushed++;
    }
  }
  return result;
}

/* The straight way from the mover's cell to a cell of its route must not cut through a closed wall. leadingCells: how
   many cells of the route, from the mover on, lie in the wall's reach (it stands at the wall); so many (and two more)
   may the straight way have as well. */
inline bool ClosedWallOnLine(const uint8_t *closedWalls,uint32_t width,uint32_t fromIndex,uint32_t toIndex,
                             int leadingCells)
{
  const int fromRow = (int)(fromIndex / width);
  const int fromColumn = (int)(fromIndex % width);
  const int rowDelta = (int)(toIndex / width) - fromRow;
  const int columnDelta = (int)(toIndex % width) - fromColumn;
  const int steps = 2 * HexDistance(rowDelta,columnDelta);
  bool leading = leadingCells > 0;
  for (int step = 1; step <= steps; step++) {
    /* rounded to the nearest cell; all values are >= 0 */
    const int row = (2 * (fromRow * steps + rowDelta * step) + steps) / (2 * steps);
    const int column = (2 * (fromColumn * steps + columnDelta * step) + steps) / (2 * steps);
    if (closedWalls[(size_t)row * width + (size_t)column] != WALL_CELL_CLOSED) {
      leading = false;
    }
    else if (!leading || step > 2 * (leadingCells + 2)) {
      return true;
    }
  }
  return false;
}

constexpr uint16_t REGION_BLOCKED = 0;
constexpr uint16_t REGION_TOO_MANY = 0xffff;

/* labels: one entry per cell; 0 where blockBits are set, else the area number (1...); REGION_TOO_MANY for every area
   past the 65 534th (those are never compared). Returns the number of areas. */
template <class Cell>
uint32_t LabelRegions(const Cell *grid,uint32_t width,uint32_t height,uint32_t blockBits,std::vector<uint16_t> &labels,
                      std::vector<uint32_t> &queue)
{
  const size_t cells = (size_t)width * height;
  labels.assign(cells,REGION_BLOCKED);
  uint32_t areas = 0;
  for (size_t seed = 0; seed < cells; seed++) {
    if (labels[seed] != REGION_BLOCKED || ((uint32_t)grid[seed].stateMask & blockBits) != 0) {
      continue;
    }
    areas++;
    const uint16_t label = areas < REGION_TOO_MANY ? (uint16_t)areas : REGION_TOO_MANY;
    queue.clear();
    queue.push_back((uint32_t)seed);
    labels[seed] = label;
    for (size_t head = 0; head < queue.size(); head++) {
      const uint32_t index = queue[head];
      const int row = (int)(index / width);
      const int column = (int)(index % width);
      static const int dr[6] = {-1,-1,0,0,1,1};
      static const int dc[6] = {0,1,1,-1,-1,0};
      for (int k = 0; k < 6; k++) {
        const int r = row + dr[k];
        const int c = column + dc[k];
        if (r < 0 || c < 0 || r >= (int)height || c >= (int)width) {
          continue;
        }
        const uint32_t n = (uint32_t)r * width + (uint32_t)c;
        if (labels[n] != REGION_BLOCKED || ((uint32_t)grid[n].stateMask & blockBits) != 0) {
          continue;
        }
        labels[n] = label;
        queue.push_back(n);
      }
    }
  }
  return areas;
}

/* the area numbers of a cell and its six neighbours (blocked and REGION_TOO_MANY left out), at most 7 */
inline int RegionsAround(const std::vector<uint16_t> &labels,uint32_t width,uint32_t height,int row,int column,
                         uint16_t out[7])
{
  static const int dr[7] = {0,-1,-1,0,0,1,1};
  static const int dc[7] = {0,0,1,1,-1,-1,0};
  int count = 0;
  for (int k = 0; k < 7; k++) {
    const int r = row + dr[k];
    const int c = column + dc[k];
    if (r < 0 || c < 0 || r >= (int)height || c >= (int)width) continue;
    const uint16_t label = labels[(size_t)r * width + (size_t)c];
    if (label == REGION_BLOCKED || label == REGION_TOO_MANY) continue;
    bool seen = false;
    for (int i = 0; i < count; i++) seen = seen || out[i] == label;
    if (!seen) out[count++] = label;
  }
  return count;
}

/* true when the areas around the mover and around the target are known and share none: the target cannot be
   reached over the ground. */
inline bool Separated(const std::vector<uint16_t> &labels,uint32_t width,uint32_t height,int moverRow,int moverColumn,
                      int targetRow,int targetColumn)
{
  uint16_t moverAreas[7];
  uint16_t targetAreas[7];
  const int moverCount = RegionsAround(labels,width,height,moverRow,moverColumn,moverAreas);
  const int targetCount = RegionsAround(labels,width,height,targetRow,targetColumn,targetAreas);
  if (moverCount == 0 || targetCount == 0) {
    return false;
  }
  for (int i = 0; i < moverCount; i++) {
    for (int j = 0; j < targetCount; j++) {
      if (moverAreas[i] == targetAreas[j]) return false;
    }
  }
  return true;
}

/* the cell of the mover's areas nearest (hex distance) to the target; false when there is none.
   Searches outward in Chebyshev rings around the target so nearby cells return in O(r^2) instead of O(W*H). */
inline bool NearestInMoverArea(const std::vector<uint16_t> &labels,uint32_t width,uint32_t height,int moverRow,
                               int moverColumn,int targetRow,int targetColumn,int *outRow,int *outColumn)
{
  uint16_t moverAreas[7];
  const int moverCount = RegionsAround(labels,width,height,moverRow,moverColumn,moverAreas);
  if (moverCount == 0) {
    return false;
  }
  auto isMine = [&](uint16_t label) -> bool {
    if (label == REGION_BLOCKED) return false;
    for (int i = 0; i < moverCount; i++) {
      if (label == moverAreas[i]) return true;
    }
    return false;
  };
  int best = 0x7fffffff;
  bool found = false;
  const int maxRadius = (int)(width > height ? width : height);
  auto testCell = [&](int r, int c) {
    if (r < 0 || c < 0 || r >= (int)height || c >= (int)width) return;
    if (!isMine(labels[(size_t)r * width + (size_t)c])) return;
    const int distance = HexDistance(r - targetRow, c - targetColumn);
    if (distance < best) {
      best = distance;
      *outRow = r;
      *outColumn = c;
      found = true;
    }
  };
  testCell(targetRow, targetColumn);
  for (int rad = 1; rad < maxRadius && rad < best; rad++) {
    const int rTop = targetRow - rad;
    const int rBot = targetRow + rad;
    const int cLeft = targetColumn - rad;
    const int cRight = targetColumn + rad;
    const int cMin = cLeft < 0 ? 0 : cLeft;
    const int cMax = cRight >= (int)width ? (int)width - 1 : cRight;
    if (rTop >= 0 && rTop < (int)height) {
      for (int c = cMin; c <= cMax; c++) testCell(rTop, c);
    }
    if (rBot >= 0 && rBot < (int)height) {
      for (int c = cMin; c <= cMax; c++) testCell(rBot, c);
    }
    const int rMin = (rTop + 1) < 0 ? 0 : (rTop + 1);
    const int rMax = (rBot - 1) >= (int)height ? (int)height - 1 : (rBot - 1);
    if (cLeft >= 0 && cLeft < (int)width) {
      for (int r = rMin; r <= rMax; r++) testCell(r, cLeft);
    }
    if (cRight >= 0 && cRight < (int)width) {
      for (int r = rMin; r <= rMax; r++) testCell(r, cRight);
    }
  }
  return found;
}

} // namespace OwnSearchCore

#endif
