/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/gameplay/army/collision.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <thandor/gameplay/army/collision.h>
#include <thandor/world/runtime/spatial_grid.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/army/wall_gate.h>
#include <thandor/gameplay/army/jam_pass.h>
#include <thandor/platform/debug/hooks.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/gameplay/ai/improved.h>

#include <stdlib.h>

#include <limits>
#include <vector>

/* Tests whether a model of this definition, with its placement radius (footprintRadius), would overlap any
   army in the world's owner list: a cheap depth-bin mask overlap first, then the exact circle test
   ArmyCollision_TestPointWithinExpandedRuntimeRadius. Returns true when an army is in the way (a
   definition without radius never collides).
   Called directly by ArmyPlacement_CanPlaceMobileUnit.
*/

bool ArmyCollision_TestPointAgainstRuntimeList
          (Q12 worldXQ12,Q12 worldYQ12,ModelDefinition *modelDefinition,WorldRuntimeContext *worldRuntime)

{
  int placementRadiusQ12;
  DepthBinMask32 firstMaskHigh;
  DepthBinMask32 firstMaskLow;
  WorldOwnerListNode *ownerNode;
  bool hit;

  placementRadiusQ12 = modelDefinition->footprintRadius;
  ownerNode = worldRuntime->ownerListHead;
  if ((placementRadiusQ12 != 0) && (ownerNode != nullptr)) {
    firstMaskHigh = DepthInterval_BuildBinMask(placementRadiusQ12,worldYQ12);
    firstMaskLow = DepthInterval_BuildBinMask(placementRadiusQ12,worldXQ12);
    for (; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
      if (ownerNode->ownerClassId == WORLD_OWNER_RUNTIME_MODEL) {
        hit = DepthBinMasks_Overlap
                          (firstMaskLow,firstMaskHigh,ownerNode->modelDepthBinMaskFar,
                           ownerNode->modelDepthBinMaskNear);
        if (hit) {
          hit = ArmyCollision_TestPointWithinExpandedRuntimeRadius
                            (placementRadiusQ12,worldXQ12,worldYQ12,WorldOwnerNode_ModelRuntime(ownerNode));
          if (hit) {
            return true;
          }
        }
      }
    }
  }
  return false;
}

/* Finds the first model that a moving unit would run into at the given point: every model in the world's
   owner list whose depth bins overlap the unit's own, except the unit itself, the model it is linked to
   (classState.linkedArmyRuntimeOrSavedOffset) and models linked to it, and whose collision circle reaches the
   point within the unit's placement radius (its definition's footprintRadius). Returns that model runtime
   (never NULL), or NULL when nothing is in the way.
   Called directly by the movement code (gameplay/army/drive_ground.cpp, drive_banking.cpp, walker.cpp) and by
   ArmyPlacement_TestGridRuntimeAndFieldBlocking.
*/
ModelRuntimeSlot *ArmyCollision_FindBlockingRuntimeForCurrentUnit
          (Q12 worldXQ12,Q12 worldYQ12,RuntimeCollisionQueryView *currentRuntime,
          WorldRuntimeContext *worldRuntime)

{
  DebugHook_ProfileScope(DEBUG_PROFILE_FIND_BLOCKING);
  ModelRuntimeNode *currentModelNode;
  uint32_t clearanceRadiusQ12;
  ModelRuntimeSlot *candidateModelRuntime;
  bool hit;
  ModelRuntimeNode *candidateModelNode;
  
  currentModelNode = currentRuntime->modelNodeRuntime;
  clearanceRadiusQ12 = currentRuntime->modelDefinition->footprintRadius;
  if (clearanceRadiusQ12 == 0) {
    return nullptr;
  }
  /* Fast O(1) spatial-grid path during simulation steps (note: parameter worldYQ12 is world X, worldXQ12 is world Y).
     Returns the exact same first blocker in ownerListHead order via lowest orderIndex! */
  if (thandor::SpatialGrid_IsActiveFor(worldRuntime)) {
    static std::vector<thandor::SpatialModelCandidate> s_candidates;
    const Q12 reach = (Q12)clearanceRadiusQ12 + thandor::SpatialGrid_MaxFootprintRadiusQ12();
    const Q12 queryX = worldYQ12;
    const Q12 queryY = worldXQ12;
    thandor::SpatialGrid_QueryBox(queryX - reach, queryX + reach, queryY - reach, queryY + reach, s_candidates, false);
    int64_t bestOrder = std::numeric_limits<int64_t>::max();
    ModelRuntimeSlot *bestBlocker = nullptr;
    for (const thandor::SpatialModelCandidate &cand : s_candidates) {
      if (cand.orderIndex >= bestOrder) {
        continue;
      }
      candidateModelNode = ModelView_Cast<ModelRuntimeNode>(cand.node);
      if (currentModelNode == candidateModelNode) {
        continue;
      }
      if (!DepthBinMasks_Overlap(currentModelNode->depthBinMaskFar, currentModelNode->depthBinMaskNear,
                                 candidateModelNode->depthBinMaskFar, candidateModelNode->depthBinMaskNear)) {
        continue;
      }
      candidateModelRuntime = (candidateModelNode->runtimePayload).modelRuntime;
      if ((candidateModelRuntime == currentRuntime->linkedRuntime) ||
          (ModelView_Cast<ModelRuntimeSlot>(currentRuntime) ==
           (candidateModelRuntime->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime)) {
        continue;
      }
      if (ArmyCollision_TestPointWithinExpandedRuntimeRadius(clearanceRadiusQ12, worldXQ12, worldYQ12,
                                                             candidateModelRuntime)) {
        if (WallGate_LetsThrough(candidateModelRuntime, ModelView_Cast<ModelRuntimeSlot>(currentRuntime)) ||
            JamPass_LetsThrough(candidateModelRuntime, ModelView_Cast<ModelRuntimeSlot>(currentRuntime))) {
          continue;
        }
        bestOrder = cand.orderIndex;
        bestBlocker = candidateModelRuntime;
      }
    }
    return bestBlocker;
  }
  for (candidateModelNode = ModelView_Cast<ModelRuntimeNode>(worldRuntime->ownerListHead); candidateModelNode != nullptr;
      candidateModelNode = ModelView_Cast<ModelRuntimeNode>((candidateModelNode->common).nextNode)) {
    if (candidateModelNode->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    hit = DepthBinMasks_Overlap
                      (currentRuntime->modelNodeRuntime->depthBinMaskFar,
                       currentRuntime->modelNodeRuntime->depthBinMaskNear,
                       candidateModelNode->depthBinMaskFar,candidateModelNode->depthBinMaskNear);
    if (!hit) {
      continue;
    }
    candidateModelRuntime = (candidateModelNode->runtimePayload).modelRuntime;
    if (currentModelNode == candidateModelNode) {
      continue;
    }
    /* the unit's linked model and models linked to the unit never block it (the original also tests
       currentRuntime for NULL here, after it was already dereferenced, so that test never fired) */
    if ((candidateModelRuntime == currentRuntime->linkedRuntime) ||
        (ModelView_Cast<ModelRuntimeSlot>(currentRuntime) ==
         (candidateModelRuntime->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime)) {
      continue;
    }
    hit = ArmyCollision_TestPointWithinExpandedRuntimeRadius
                      (clearanceRadiusQ12,worldXQ12,worldYQ12,candidateModelRuntime);
    if (hit) {
      /* own edition ("mauern_durchfahrt"): a lowered wall blocks nobody it opens for */
      if (WallGate_LetsThrough(candidateModelRuntime,ModelView_Cast<ModelRuntimeSlot>(currentRuntime)) ||
          JamPass_LetsThrough(candidateModelRuntime,ModelView_Cast<ModelRuntimeSlot>(currentRuntime))) {
        continue;
      }
      /* never NULL here: the radius test and the link test above dereference it */
      return candidateModelRuntime;
    }
  }
  return nullptr;
}

/* Tests whether a circle of queryRadiusQ12 at a candidate point hits any army in the world's owner list:
   depth-bin overlap first, then the exact circle test; armies of runtime class 0 and 12 never block, class-13
   armies also block when the point comes near their (1,5) anchor point. With
   ARMY_PLACEMENT_MODE_STRUCTURES_ONLY in the mode only armies of depth-bin class 0x90 count. Returns true on
   a hit.
   Called directly by ArmyPlacement_CanPlaceBuilding and
   ArmyPlacement_CanPlaceAnchoredModel.
*/

bool ArmyPlacementCollision_TestPointAgainstRuntimeList
          (ArmyPlacementCollisionFilterFlags placementFilterFlags,Q12 queryRadiusQ12,Q12 worldXQ12,
          Q12 worldYQ12,WorldRuntimeContext *worldRuntime)

{
  int modelClassId;
  DepthBinMask32 firstMaskHigh;
  DepthBinMask32 firstMaskLow;
  WorldOwnerListNode *ownerNode;
  bool hit;

  ownerNode = worldRuntime->ownerListHead;
  if ((queryRadiusQ12 == 0) || (ownerNode == nullptr)) {
    return false;
  }
  firstMaskHigh = DepthInterval_BuildBinMask(queryRadiusQ12,worldYQ12);
  firstMaskLow = DepthInterval_BuildBinMask(queryRadiusQ12,worldXQ12);
  auto testNode = [&](WorldOwnerListNode *node) -> bool {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      return false;
    }
    modelClassId = WorldOwnerNode_ModelRuntime(node)->definitionOrSavedId.runtimeDefinition->runtimeClassId;
    hit = DepthBinMasks_Overlap
                      (firstMaskLow,firstMaskHigh,node->modelDepthBinMaskFar,
                       node->modelDepthBinMaskNear);
    if (!hit) {
      return false;
    }
    if (((placementFilterFlags & ARMY_PLACEMENT_MODE_STRUCTURES_ONLY) != 0) &&
        (g_ArmyRuntimeDepthBinClassByModelClass[modelClassId] != ARMY_DEPTH_BIN_CLASS_STRUCTURE)) {
      return false;
    }
    if ((modelClassId == MODEL_RUNTIME_CLASS_00) || (modelClassId == MODEL_RUNTIME_CLASS_12)) {
      return false;
    }
    hit = ArmyCollision_TestPointWithinExpandedRuntimeRadius
                      (queryRadiusQ12,worldXQ12,worldYQ12,WorldOwnerNode_ModelRuntime(node));
    if (hit) {
      return true;
    }
    if (modelClassId == MODEL_RUNTIME_CLASS_13) {
      hit = ArmyPlacementCandidate_TestModelAnchorDistance
                        (queryRadiusQ12,worldXQ12,worldYQ12,WorldOwnerNode_ModelRuntime(node));
      if (hit) {
        return true;
      }
    }
    return false;
  };
  if (thandor::SpatialGrid_IsActiveFor(worldRuntime)) {
    static std::vector<thandor::SpatialModelCandidate> s_placeCandidates;
    /* Extra +0x3000 pad covers class-13 factory (1,5) gate anchor offset as well as any footprint radius. */
    const Q12 reach = queryRadiusQ12 + thandor::SpatialGrid_MaxFootprintRadiusQ12() + 0x3000;
    /* As in ArmyCollision_FindBlockingRuntimeForCurrentUnit: parameter worldYQ12 is world X (translation.x),
       worldXQ12 is world Y. Queried the other way round the box lies mirrored somewhere else on the map, nothing is
       found, and the computer players put their buildings on top of each other (Jan, 31.12.2026). */
    const Q12 queryX = worldYQ12;
    const Q12 queryY = worldXQ12;
    thandor::SpatialGrid_QueryBox(queryX - reach, queryX + reach, queryY - reach, queryY + reach,
                                  s_placeCandidates, false);
    bool gridHit = false;
    for (const thandor::SpatialModelCandidate &cand : s_placeCandidates) {
      if (testNode(cand.node)) {
        gridHit = true;
        break;
      }
    }
#ifdef THANDOR_DEV_TOOLS
    /* Test aid OPEN_THANDOR_GRID_CHECK (developer tools): the whole list must give the same answer as the grid. */
    static const bool s_check = getenv("OPEN_THANDOR_GRID_CHECK") != nullptr;
    if (s_check) {
      static uint32_t s_tests = 0;
      static uint32_t s_wrong = 0;
      bool listHit = false;
      for (WorldOwnerListNode *node = ownerNode; node != nullptr && !listHit; node = node->nextNode) {
        listHit = testNode(node);
      }
      s_tests++;
      if (listHit != gridHit) s_wrong++;
      if (s_tests % 100000 == 0) {
        AiImproved_Log("Rasterpruefung: %u Bauplatzpruefungen, %u falsch",s_tests,s_wrong);
      }
    }
#endif
    return gridHit;
  }
  for (; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
    if (testNode(ownerNode)) {
      return true;
    }
  }
  return false;
}

/* open-thandor (not in the original): the building test of ArmyPlacement_CanPlaceBuilding with two placement
   rules of its own for the player, single player only (AiImproved_WallChainFor / AiImproved_TightBuildingFor;
   for the AI's buildings and always in a network game it is ArmyPlacementCollision_TestPointAgainstRuntimeList
   with the definition's footprint radius). The radii only change for this test: driving (ArmyCollision_FindBlockingRuntimeForCurrentUnit)
   and the path grids keep the full footprint, so a unit never drives into a building placed closer.
   - A wall (class 23) next to a wall counts both with at most ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12: the high wall
     (footprint 0.49, model 0.84 x 0.84) can be built piece to piece like the wall (0.27, 0.64 x 0.64) and the
     tank trap (0.13, 0.40 x 0.40), whose radii already allow that.
   - Otherwise a building of the player (walls and towers included) next to another building counts both with
     ki.ini "bau_abstand" per cent of their radii (default 75), so buildings can be placed touching.
   The test against a factory's (1,5) anchor (its gate, class 13) keeps the full query radius. worldXQ12 and
   worldYQ12 are passed as ArmyPlacementCollision_TestPointAgainstRuntimeList takes them. */
static constexpr int ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12 = 0x560; /* 0.34: two high walls 0.67 apart (model 0.84) */

bool ArmyPlacementCollision_TestBuildingAgainstRuntimeList
          (ArmyPlacementCollisionFilterFlags placementFilterFlags,ModelDefinition *modelDefinition,
          uint32_t ownerFactionIndex,Q12 worldXQ12,Q12 worldYQ12,WorldRuntimeContext *worldRuntime)

{
  const Q12 queryRadiusQ12 = modelDefinition->footprintRadius;
  const bool wallChain = AiImproved_WallChainFor(ownerFactionIndex);
  const bool tight = AiImproved_TightBuildingFor(ownerFactionIndex);
  if ((!wallChain && !tight) || queryRadiusQ12 == 0) {
    return ArmyPlacementCollision_TestPointAgainstRuntimeList(placementFilterFlags,queryRadiusQ12,worldXQ12,worldYQ12,
                                                              worldRuntime);
  }
  WorldOwnerListNode *ownerNode = worldRuntime->ownerListHead;
  if (ownerNode == nullptr) {
    return false;
  }
  const bool newIsWall = modelDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_23;
  const DepthBinMask32 firstMaskHigh = DepthInterval_BuildBinMask(queryRadiusQ12,worldYQ12);
  const DepthBinMask32 firstMaskLow = DepthInterval_BuildBinMask(queryRadiusQ12,worldXQ12);
  for (; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
    if (ownerNode->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *other = WorldOwnerNode_ModelRuntime(ownerNode);
    const ModelDefinition *otherDefinition = other->definitionOrSavedId.runtimeDefinition;
    const int modelClassId = otherDefinition->runtimeClassId;
    if (!DepthBinMasks_Overlap(firstMaskLow,firstMaskHigh,ownerNode->modelDepthBinMaskFar,ownerNode->modelDepthBinMaskNear)) {
      continue;
    }
    const bool otherIsStructure = g_ArmyRuntimeDepthBinClassByModelClass[modelClassId] == ARMY_DEPTH_BIN_CLASS_STRUCTURE;
    if (((placementFilterFlags & ARMY_PLACEMENT_MODE_STRUCTURES_ONLY) != 0) && !otherIsStructure) {
      continue;
    }
    if ((modelClassId == MODEL_RUNTIME_CLASS_00) || (modelClassId == MODEL_RUNTIME_CLASS_12)) {
      continue;
    }
    int ownRadiusQ12 = queryRadiusQ12;
    int otherRadiusQ12 = otherDefinition->footprintRadius;
    if (otherRadiusQ12 != 0) {
      const bool otherIsWall = modelClassId == MODEL_RUNTIME_CLASS_23;
      if (wallChain && newIsWall && otherIsWall) {
        if (ownRadiusQ12 > ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12) ownRadiusQ12 = ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12;
        if (otherRadiusQ12 > ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12) otherRadiusQ12 = ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12;
      }
      else if (tight && otherIsStructure) {
        /* ki.ini "bau_abstand": per cent of the original spacing (default 75) */
        const int tightPercent = (int)AiImproved_TightBuildingPercent();
        ownRadiusQ12 = ownRadiusQ12 * tightPercent / 100;
        otherRadiusQ12 = otherRadiusQ12 * tightPercent / 100;
      }
      /* the same circle test as ArmyCollision_TestPointWithinExpandedRuntimeRadius, with both radii */
      const int64_t deltaXQ12 = (int64_t)(other->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.x - worldYQ12;
      const int64_t deltaYQ12 = (int64_t)(other->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.y - worldXQ12;
      const int64_t reachQ12 = (int64_t)ownRadiusQ12 + otherRadiusQ12;
      if (deltaXQ12 * deltaXQ12 + deltaYQ12 * deltaYQ12 <= reachQ12 * reachQ12) {
        return true;
      }
    }
    if (modelClassId == MODEL_RUNTIME_CLASS_13 &&
        ArmyPlacementCandidate_TestModelAnchorDistance(queryRadiusQ12,worldXQ12,worldYQ12,other)) {
      return true;
    }
  }
  return false;
}

/* Tests whether a placed model collides with another army at a point. The candidate is either a model runtime
   (candidateRuntime != NULL: its placement radius footprintRadius is used, the depth bins of its node must
   overlap, and it, its linked model (classState.linkedArmyRuntimeOrSavedOffset) and models linked to it are
   skipped) or a bare radius (candidateRuntime == NULL: radiusQ12 + 1 is used, no depth-bin pre-test; radiusQ12
   is ignored for a runtime). excludedWorldObject is skipped as well; armies of class 0 and 12 never block,
   class-13 armies also block near their (1,5) anchor. Returns true on a collision.
   Called directly by ArmyPlacementCollision_TestCurrentRuntime (runtime) and
   ArmyPlacement_TestModelTerrainAndRuntimeClearance (radius ARMY_PLACEMENT_ANCHOR_CLEARANCE_Q12).
   The original (0x00529F30) passed both kinds in one dword and told them apart with `cmp esi,0x400000; jae`
   (the image base: a radius below it, a model runtime at or above it). Its only two callers pass a model runtime
   and the constant 0xC00, so the kind is known at the call site; it is passed explicitly here because an x64
   heap address is not guaranteed to lie at or above 0x400000. The decisions are the original's.
*/

bool ArmyPlacementCollision_TestCandidateAgainstRuntimeList
          (WorldOwnerListNode *excludedWorldObject,Q12 worldXQ12,Q12 worldYQ12,
          ModelRuntimeSlot *candidateRuntime,Q12 radiusQ12,WorldRuntimeContext *worldRuntime)

{
  ModelRuntimeSlot *ownerModelRuntime;
  uint32_t modelClassId;
  WorldOwnerListNode *candidateNode;
  intptr_t queryRadiusQ12;
  bool candidateIsRuntime;
  bool hit;
  WorldOwnerListNode *ownerNode;

  candidateIsRuntime = candidateRuntime != nullptr;
  if (!candidateIsRuntime) {
    queryRadiusQ12 = (intptr_t)(uint32_t)radiusQ12 + 1; /* the radius value plus one */
    candidateNode = nullptr;
  }
  else {
    /* the runtime's root node is also its world owner-list node */
    candidateNode = ModelView_Cast<WorldOwnerListNode>(candidateRuntime->rootModelNodeOrSavedOffset.modelNode);
    queryRadiusQ12 = (intptr_t)candidateRuntime->definitionOrSavedId.runtimeDefinition->footprintRadius;
  }
  if (queryRadiusQ12 == 0) {
    return false;
  }
  for (ownerNode = worldRuntime->ownerListHead; ownerNode != nullptr; ownerNode = ownerNode->nextNode) {
    if (ownerNode->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    if (candidateIsRuntime) {
      hit = DepthBinMasks_Overlap
                      (candidateRuntime->rootModelNodeOrSavedOffset.modelNode->depthBinMaskFar,
                       candidateRuntime->rootModelNodeOrSavedOffset.modelNode->depthBinMaskNear,
                       ownerNode->modelDepthBinMaskFar,ownerNode->modelDepthBinMaskNear);
      if (!hit) {
        continue;
      }
    }
    ownerModelRuntime = WorldOwnerNode_ModelRuntime(ownerNode);
    if ((candidateNode == ownerNode) || (ownerNode == excludedWorldObject)) {
      continue;
    }
    /* the candidate's linked model and models linked to the candidate never block it */
    if (candidateIsRuntime &&
        ((ownerModelRuntime == candidateRuntime->classState.linkedArmyRuntimeOrSavedOffset.modelRuntime) ||
         (candidateRuntime == ownerModelRuntime->classState.linkedArmyRuntimeOrSavedOffset.modelRuntime))) {
      continue;
    }
    modelClassId = ownerModelRuntime->definitionOrSavedId.runtimeDefinition->runtimeClassId;
    if ((modelClassId == MODEL_RUNTIME_CLASS_00) || (modelClassId == MODEL_RUNTIME_CLASS_12)) {
      continue;
    }
    hit = ArmyCollision_TestPointWithinExpandedRuntimeRadius
                    ((Q12)queryRadiusQ12,worldXQ12,worldYQ12,ownerModelRuntime);
    if (hit) {
      return true;
    }
    if (modelClassId == MODEL_RUNTIME_CLASS_13) {
      hit = ArmyPlacementCandidate_TestModelAnchorDistance
                      ((Q12)queryRadiusQ12,worldXQ12,worldYQ12,ownerModelRuntime);
      if (hit) {
        return true;
      }
    }
  }
  return false;
}

/* Validates a placed building (the live counterpart of ArmyPlacement_CanPlaceBuilding): no
   other army may overlap it, the terrain around it must suit its contact kind, and - unless
   UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE is set - its field-grid point must not be blocked for
   its faction and it must stand within the support radius (supportRadius) plus its own margin
   (placementFlags) of another model of the same faction. Returns true when rejected.
   Reached through g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.placementValidation[4, 10, 11, 15, 16,
   20, 22, 23], called by ArmyRuntimeNode_DispatchTypedCallback; also called directly by
   ArmyPlacement_TestModelTerrainAndRuntimeClearance and ArmyPlacement_TestGridOccupancyMask.
*/

bool ArmyPlacementCollision_TestCurrentRuntime
          (WorldRuntimeContext *worldRuntime,ModelRuntimePlacementValidationView *modelRuntime)

{
  ModelDefinition *placementDefinition;
  uint32_t ownClearanceQ12;
  ArmyRuntimeSlot *ownerArmy;
  uint32_t neighborSupportRadiusQ12;
  int64_t deltaYSquared;
  int64_t remainingSquared;
  int terrainHeightQ12;
  int reachQ12;
  int deltaXQ12;
  int deltaYQ12;
  ModelRuntimeNode *ownerNode;
  ModelRuntimeSlot *neighbor;
  bool blocked;
  bool (*terrainTest)(FieldGridRadiusUnits,Q12,Q12,Q12,FieldGridAsset *);
  ModelRuntimeNode *rootNode;

  rootNode = modelRuntime->rootModelNode;
  placementDefinition = modelRuntime->modelDefinition;
  ownClearanceQ12 = placementDefinition->placementFlags;
  /* reference height for the terrain test: the node's height without the definition's and the resource's
     height offsets */
  terrainHeightQ12 = ((rootNode->worldTransform).translation.z - placementDefinition->placementHeightOffsetQ12) -
          ((rootNode->modelPayload).modelResource)->placementHeightOffsetQ12;
  terrainTest = TerrainHeightBand_TestAroundWorldPoint;
  if (placementDefinition->placementContactKindIndex == ARMY_PLACEMENT_CONTACT_KIND_WATER_SURFACE) {
    terrainTest = TerrainAuxHeightThreshold_TestAroundWorldPoint;
  }
  blocked = ArmyPlacementCollision_TestCandidateAgainstRuntimeList
                    (ModelView_Cast<WorldOwnerListNode>(rootNode),(rootNode->worldTransform).translation.y,
                     (rootNode->worldTransform).translation.x,ModelView_Cast<ModelRuntimeSlot>(modelRuntime),0,
                     worldRuntime);
  if (blocked) {
    return true;
  }
  /* rejected on the terrain test's own result; v17o (ki.ini "boden_angleichen"): a structure whose ground the
     class command stamps may stand on twice as uneven ground */
  const bool leveled = AiImproved_GroundLevelingActive() && terrainTest == TerrainHeightBand_TestAroundWorldPoint &&
                       !Any(placementDefinition->modelFlags & MODEL_DEFINITION_FLAG_DRAW_BEFORE_TERRAIN);
  const int32_t previousTolerance = TerrainHeightBand_SetPlacementTolerance(leveled ? 2048 : 1024);
  blocked = terrainTest(placementDefinition->footprintRadius,terrainHeightQ12,
                        (rootNode->worldTransform).translation.y,
                        (rootNode->worldTransform).translation.x,worldRuntime->fieldGrid);
  TerrainHeightBand_SetPlacementTolerance(previousTolerance);
  if (blocked) {
    return true;
  }
  rootNode = modelRuntime->rootModelNode;
  ownerArmy = modelRuntime->ownerArmyRuntime;
  if (Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_INTERACTION_SUBSYSTEM_ACTIVE)) {
    return false;
  }
  blocked = FieldGrid_TestWorldPointBlocked
                    (ownerArmy->factionIndex,(rootNode->worldTransform).translation.y,
                     (rootNode->worldTransform).translation.x,worldRuntime->fieldGrid);
  if (blocked) {
    return true;
  }
  ownerNode = ModelView_Cast<ModelRuntimeNode>(worldRuntime->ownerListHead);
  if (ownerNode == nullptr) {
    return false;
  }
  /* support check: some same-faction model with a support radius (supportRadius of its definition) must lie
     within that radius plus our own margin */
  for (; ownerNode != nullptr; ownerNode = ModelView_Cast<ModelRuntimeNode>((ownerNode->common).nextNode)) {
    if ((ownerNode->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) || (ownerNode == rootNode)) {
      continue;
    }
    neighbor = (ownerNode->runtimePayload).modelRuntime;
    neighborSupportRadiusQ12 = neighbor->definitionOrSavedId.runtimeDefinition->supportRadius;
    if ((ownerArmy->factionIndex != neighbor->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex) ||
        (neighborSupportRadiusQ12 == 0)) {
      continue;
    }
    reachQ12 = neighborSupportRadiusQ12 + ownClearanceQ12;
    deltaXQ12 = (rootNode->worldTransform).translation.x - (ownerNode->worldTransform).translation.x;
    remainingSquared = (int64_t)reachQ12 * (int64_t)reachQ12 - (int64_t)deltaXQ12 * (int64_t)deltaXQ12;
    if (remainingSquared < 0) {
      continue;
    }
    deltaYQ12 = (rootNode->worldTransform).translation.y - (ownerNode->worldTransform).translation.y;
    deltaYSquared = (int64_t)deltaYQ12 * (int64_t)deltaYQ12;
    if (remainingSquared - deltaYSquared >= 0) {
      return false;
    }
  }
  return true;
}

/* Exact circle test between a point and a model: true when the point lies within the model's
   placement radius (definition footprintRadius) plus queryRadiusQ12 of the model's position, compared
   on the 64-bit squares. Models without radius and a zero query radius never hit.
   Called directly by the runtime-list collision scans in this file and by the movement code
   (gameplay/army/drive_ground.cpp, drive_banking.cpp, walker.cpp, class_updates.cpp).
*/
bool ArmyCollision_TestPointWithinExpandedRuntimeRadius
          (Q12 queryRadiusQ12,Q12 worldXQ12,Q12 worldYQ12,ModelRuntimeSlot *modelRuntime)

{
  int64_t radiusSquared;
  int64_t distanceSquared;
  int deltaXQ12;
  int deltaYQ12;
  int reachQ12;

  if ((modelRuntime->definitionOrSavedId.runtimeDefinition->footprintRadius == 0) ||
      (queryRadiusQ12 == 0)) {
    return false;
  }
  deltaXQ12 = (modelRuntime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.x - worldYQ12;
  deltaYQ12 = (modelRuntime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.y - worldXQ12;
  distanceSquared = (int64_t)deltaYQ12 * (int64_t)deltaYQ12 + (int64_t)deltaXQ12 * (int64_t)deltaXQ12;
  reachQ12 = modelRuntime->definitionOrSavedId.runtimeDefinition->footprintRadius + queryRadiusQ12;
  radiusSquared = (int64_t)reachQ12 * (int64_t)reachQ12;
  /* hit when the 64-bit difference radius^2 - distance^2 (wrapping) is not negative */
  return (int64_t)((uint64_t)radiusSquared - (uint64_t)distanceSquared) >= 0;
}
