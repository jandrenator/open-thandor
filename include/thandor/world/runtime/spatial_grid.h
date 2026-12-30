/*
 * Open Thandor Jdnr - Live O(1) Spatial Hash Grid for WORLD_OWNER_RUNTIME_MODEL Queries
 * Accelerates collision, yield, combat target selection, and raycast candidate lookup from O(N) to O(1)
 * while preserving 100% bit-exact ownerListHead ordering and tie-breaks.
 */

#ifndef THANDOR_WORLD_RUNTIME_SPATIAL_GRID_H
#define THANDOR_WORLD_RUNTIME_SPATIAL_GRID_H

#include <thandor/core/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/world/model/types.h>

#include <cstdint>
#include <vector>

namespace thandor {

struct SpatialModelCandidate {
  WorldOwnerListNode *node;
  int64_t orderIndex;
};

/* Begins a simulation-step spatial index snapshot for worldRuntime (rebuilt in ~15 us from ownerListHead). */
void SpatialGrid_BeginStep(WorldRuntimeContext *worldRuntime) noexcept;

/* Ends the active simulation-step snapshot (queries outside a step fall back cleanly to ownerListHead). */
void SpatialGrid_EndStep() noexcept;

/* Hooks called from WorldRuntime_LinkOwnerListNode / WorldRuntime_UnlinkOwnerListNode and after primaryUpdate. */
void SpatialGrid_OnLink(WorldOwnerListNode *node) noexcept;
void SpatialGrid_OnUnlink(WorldOwnerListNode *node) noexcept;
void SpatialGrid_SyncNode(WorldOwnerListNode *node) noexcept;

/* Returns true if the spatial index is live for worldRuntime right now. */
bool SpatialGrid_IsActiveFor(const WorldRuntimeContext *worldRuntime) noexcept;

/* Maximum model footprint / subtree bounding radius seen in the current active step (Q12). */
Q12 SpatialGrid_MaxFootprintRadiusQ12() noexcept;
Q12 SpatialGrid_MaxBoundingRadiusQ12() noexcept;

/* Collects all active WORLD_OWNER_RUNTIME_MODEL nodes whose cell overlaps [minX..maxX] x [minY..maxY]
   (automatically padded by 1 world unit for mid-tick child motion). If sortByOrder is true, results are
   sorted in exact ownerListHead order (ascending orderIndex). */
void SpatialGrid_QueryBox(Q12 minXQ12, Q12 maxXQ12, Q12 minYQ12, Q12 maxYQ12,
                          std::vector<SpatialModelCandidate> &outCandidates, bool sortByOrder) noexcept;

} // namespace thandor

#endif /* THANDOR_WORLD_RUNTIME_SPATIAL_GRID_H */
