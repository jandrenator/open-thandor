/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/gameplay/ai/construction.cpp
 * Reverse engineering by idkFoxes 2026
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include <thandor/gameplay/ai/construction.h>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/map_sites.h>
#include <thandor/gameplay/ai/base_reach.h>
#include <thandor/gameplay/army/placement.h>
#include <thandor/world/terrain/field_sampling.h>
#include <thandor/world/terrain/placement_tests.h>

/* Module data. */

ModelRuntimeSlot *g_AiWorkspaceOwnedAsset300Runtime = nullptr;

static uint32_t g_AiConstructionPendingAssetConsumedCount = 0;

static void AiConstructionPlanner_CreatePlacedAsset
          (FieldGridCell *cell,PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime,int64_t headingOverride = -1);

/* Repairs: the model definition of an army asset's root node (as ArmyPlacement_CanPlaceAssetAtFieldPoint takes it). */
static ModelDefinition *AiConstruction_AssetDefinition(PckArmyAssetIdCatalog armyAssetId)
{
  ArmyAssetRecordPrefix *armyAsset;
  if (ArmyAssetRegistry_FindById(armyAssetId,&armyAsset) != 0) {
    return nullptr;
  }
  return reinterpret_cast<ModelDefinition *>(ModelDefinitionRegistry_FindById(
       Thandor_U32ToPointer<AiLinkedDefinitionListView>(armyAsset->rootNodeOffsetOrPointer)->definitionIds[0])); /* 32-bit format field */
}

/* Repairs: the ground parts of the building placement test at a field cell, without the support test: no building
   in the way and the terrain test of the definition's contact kind. */
static bool AiConstruction_GroundAccepts(ModelDefinition *definition,FieldGridCell *cell,WorldRuntimeContext *worldRuntime)
{
  Q12 height = 0;
  (*g_FieldGridInterpolationCallbacks5.callbacks[definition->placementContactKindIndex])
       (cell->worldY,cell->worldX,worldRuntime->fieldGrid,&height);
  if (ArmyPlacementCollision_TestPointAgainstRuntimeList(ARMY_PLACEMENT_MODE_STRUCTURES_ONLY,definition->footprintRadius,
                                                         cell->worldY,cell->worldX,worldRuntime)) {
    return false;
  }
  return !g_TerrainClassPlacementAndOverlayCallbacks10.placementTests[definition->placementContactKindIndex]
            (definition->footprintRadius,height,cell->worldY,cell->worldX,worldRuntime->fieldGrid);
}

bool AiConstructionPlanner_CanFoundBaseAt(PckArmyAssetIdCatalog extractorAssetId,Q12 siteX,Q12 siteY,
                                          WorldRuntimeContext *worldRuntime)
{
  ModelDefinition *extractor = AiConstruction_AssetDefinition(extractorAssetId);
  ModelDefinition *headquarters = AiConstruction_AssetDefinition(ARM_0300_BUILDING_MDL0301);
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  if (extractor == nullptr || headquarters == nullptr || grid == nullptr) {
    return true; /* no verdict */
  }
  const int64_t depositReach = 3 * (int64_t)Q12_ONE;
  const int64_t headquartersReach = 5 * (int64_t)Q12_ONE;
  const int64_t headquartersGap = 2 * (int64_t)Q12_ONE + headquarters->footprintRadius;
  uint32_t resourceBit = (uint32_t)ToBits(FieldCell_ResourceSupportBit((uint8_t)extractor->classParameterC0 & 31));
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  FieldGridCell *deposit = grid->cells;
  for (uint32_t d = 0; d < cellCount; d++, deposit++) {
    if (((uint32_t)ToBits(deposit->flagsAndMaterial) & resourceBit) == 0) continue;
    int64_t dx = (int64_t)deposit->worldX - siteX;
    int64_t dy = (int64_t)deposit->worldY - siteY;
    if (dx * dx + dy * dy > depositReach * depositReach) continue;
    if (!AiConstruction_GroundAccepts(extractor,deposit,worldRuntime)) continue;
    /* a place for the headquarters near this mine */
    FieldGridCell *cell = grid->cells;
    for (uint32_t c = 0; c < cellCount; c++, cell++) {
      int64_t hx = (int64_t)cell->worldX - deposit->worldX;
      int64_t hy = (int64_t)cell->worldY - deposit->worldY;
      if (hx > headquartersReach || hx < -headquartersReach || hy > headquartersReach || hy < -headquartersReach) continue;
      int64_t distance = hx * hx + hy * hy;
      if (distance > headquartersReach * headquartersReach || distance < headquartersGap * headquartersGap) continue;
      if (Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
      if (AiConstruction_GroundAccepts(headquarters,cell,worldRuntime)) {
        return true;
      }
    }
  }
  return false;
}

/* v17h: whether the extractor finds ground on a deposit cell within 3 fields of the site (collision with structures
   and the terrain test; the support reach is left out: the pioneer brings it) */
bool AiConstructionPlanner_ExtractorGroundNear(PckArmyAssetIdCatalog extractorAssetId,Q12 siteX,Q12 siteY,
                                               WorldRuntimeContext *worldRuntime)
{
  ModelDefinition *extractor = AiConstruction_AssetDefinition(extractorAssetId);
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  if (extractor == nullptr || grid == nullptr) {
    return false;
  }
  const int64_t depositReach = 3 * (int64_t)Q12_ONE;
  uint32_t resourceBit = (uint32_t)ToBits(FieldCell_ResourceSupportBit((uint8_t)extractor->classParameterC0 & 31));
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  FieldGridCell *deposit = grid->cells;
  for (uint32_t d = 0; d < cellCount; d++, deposit++) {
    if (((uint32_t)ToBits(deposit->flagsAndMaterial) & resourceBit) == 0) continue;
    int64_t dx = (int64_t)deposit->worldX - siteX;
    int64_t dy = (int64_t)deposit->worldY - siteY;
    if (dx * dx + dy * dy > depositReach * depositReach) continue;
    if (AiConstruction_GroundAccepts(extractor,deposit,worldRuntime)) return true;
  }
  return false;
}

/* Test aid (OPEN_THANDOR_AI_MAPDUMP=1, protocol on): writes kartendump.txt once per session start, one line per field
   cell: column, row, world x, y, height, deposit bits, whether the headquarters' ground test passes, presence of
   faction 1..3. */
void AiConstructionPlanner_DumpMapOnce(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  static bool s_done = false;
  if (s_done || getenv("OPEN_THANDOR_AI_MAPDUMP") == nullptr || worldRuntime->fieldGrid == nullptr) {
    return;
  }
  s_done = true;
  ModelDefinition *headquarters = AiConstruction_AssetDefinition(ARM_0300_BUILDING_MDL0301);
  FILE *out = fopen("kartendump.txt","w");
  if (out == nullptr || headquarters == nullptr) {
    if (out != nullptr) fclose(out);
    return;
  }
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  for (uint32_t r = 0; r < grid->gridHeight; r++) {
    for (uint32_t c = 0; c < grid->gridWidth; c++) {
      FieldGridCell *cell = &grid->cells[r * grid->gridWidth + c];
      fprintf(out,"%u %u %d %d %d %u %d\n",c,r,cell->worldX,cell->worldY,cell->terrainHeight,
              (unsigned)(ToBits(cell->flagsAndMaterial) & ToBits(FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)),
              AiConstruction_GroundAccepts(headquarters,cell,worldRuntime) ? 1 : 0);
    }
  }
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (army == nullptr || army->modelNodeRuntime == nullptr || army->modelRuntimeOrSavedOffset.modelRuntime != model) continue;
    fprintf(out,"OBJ %d %u %d %d\n",army->factionIndex,(unsigned)army->armyAssetId,
            (army->modelNodeRuntime->worldTransform).translation.x,(army->modelNodeRuntime->worldTransform).translation.y);
  }
  fclose(out);
  (void)factionIndex;
}

/* Improved AI / repairs: the AI must not wall itself in. The user's pictures showed the base entrance built shut
   and a freshly built tank wedged between storages in front of the factory. A new building therefore keeps
   - a lane of AI_CONSTRUCTION_LANE_Q12 world units between its own footprint and the footprint of every building
     the faction already has, so its vehicles can drive between them, and
   - AI_CONSTRUCTION_DOOR_Q12 of room around the door (the (1,5) anchor point) of its factories and aircraft pads,
     where new units come out; the game itself only keeps ARMY_PLACEMENT_ANCHOR_CLEARANCE_Q12 (0.75) free there.
   Defence buildings (ARM 340 and up) are exempt: they are small, they belong at the edge and in a row, and the
   original places them where an attack is happening.
   The rule is a preference, not a law: the placement handlers first look for a cell that keeps the lanes free and
   fall back to their usual choice when no cell does, so the AI never stops building for lack of room. */
static constexpr int64_t AI_CONSTRUCTION_LANE_Q12 = 5 * (int64_t)Q12_ONE / 4;  /* 1.25: a tank's width and room */
static constexpr int64_t AI_CONSTRUCTION_DOOR_Q12 = 3 * (int64_t)Q12_ONE;

static bool AiConstruction_AssetKeepsLanes(PckArmyAssetIdCatalog armyAssetId)
{
  /* only the big buildings below ARM 340 (headquarters, factories, power plants, storages, labs): defence
     buildings are small and belong at the edge, walls and tank traps are meant to stand in the way */
  return (AiImproved_RepairsActive() || AiImproved_IsActive()) && (armyAssetId < ARM_0340_BUILDING_MDL0314);
}

/* The door (the (1,5) anchor) of a factory, class-11 structure or aircraft pad in world coordinates. False when
   the model has none. Note the swap the game's own anchor test uses: the point's y is the world x. */
static bool AiConstruction_StructureDoor(ModelRuntimeSlot *structure,Q12 *outWorldX,Q12 *outWorldY)
{
  ModelRuntimeClassId classId = structure->definitionOrSavedId.runtimeDefinition->runtimeClassId;
  if (classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_22) {
    return false;
  }
  ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
  ModelPackedPointRecord *anchorRecord;
  if (!ModelLookupTable_FindPackedPoint(1,5,(node->modelPayload).modelResource,&anchorRecord)) {
    return false;
  }
  ModelWorldPoint anchor = ModelNodeRuntime_TransformLocalPoint(anchorRecord,node);
  *outWorldX = (Q12)anchor.xQ12;
  *outWorldY = (Q12)anchor.yQ12;
  return true;
}

/* v17: which step of the route strip AiConstruction_KeepsBaseOpen applies (-1: the same as its lanePass) */
static int g_AiConstructionRoutePass = -1;
/* protocol: the step of the placement loop that found the cell (-1: another planner) */
static int g_AiConstructionPlacementStep = -1;

/* True when a building of armyAssetId at this cell leaves the lanes of the faction's base free (see above). */
/* The routes of the map file and the factory doors (the user's wish of 29.12.2026: "vielleicht kann ja noch Eds
   Wegenetz helfen, auch bei den Fabrikausfahrten"). The way from a door to the nearest route, up to 9 fields: kept
   free of buildings, and a door is turned toward it when it has the choice. */
static constexpr int64_t AI_CONSTRUCTION_DOOR_ROUTE_Q12 = 12 * (int64_t)Q12_ONE;
static constexpr int64_t AI_CONSTRUCTION_DOOR_LANE_Q12 = 9 * (int64_t)Q12_ONE;

struct AiConstructionDoorRoute {
  Q12 x;
  Q12 y;
  int faction;
  bool found;
  Q12 routeX;
  Q12 routeY;
};

/* the nearest route point, kept per position (the map file does not change during a level; asked for few places) */
static const AiConstructionDoorRoute &AiConstruction_RouteNear(Q12 x,Q12 y,int faction)
{
  static AiConstructionDoorRoute s_known[64];
  static uint32_t s_next = 0;
  static const void *s_grid = nullptr;
  const void *grid = g_InGameRuntimeRoot != nullptr ? (const void *)g_InGameRuntimeRoot->worldRuntime.fieldGrid : nullptr;
  if (grid != s_grid || AiImproved_GameTicks() == 0) {
    s_grid = grid;
    for (AiConstructionDoorRoute &known : s_known) known = AiConstructionDoorRoute();
  }
  for (const AiConstructionDoorRoute &known : s_known) {
    if (known.faction == faction && known.x == x && known.y == y) return known;
  }
  AiConstructionDoorRoute &entry = s_known[s_next++ % 64];
  entry = AiConstructionDoorRoute();
  entry.x = x;
  entry.y = y;
  entry.faction = faction;
  entry.found = AiMapSites_NearestRoutePoint(x,y,(FactionRuntimeIndex)faction,AI_CONSTRUCTION_DOOR_ROUTE_Q12,
                                             &entry.routeX,&entry.routeY);
  return entry;
}

/* 0..8: how well the door points to the nearest route; 0 also for a factory right on it */
static int AiConstruction_DoorTowardRoute(int faction,Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY)
{
  const AiConstructionDoorRoute &route = AiConstruction_RouteNear(worldX,worldY,faction);
  if (!route.found) return 0;
  const double wayX = (double)route.routeX - worldX;
  const double wayY = (double)route.routeY - worldY;
  const double outX = (double)doorX - worldX;
  const double outY = (double)doorY - worldY;
  const double way = sqrt(wayX * wayX + wayY * wayY);
  const double out = sqrt(outX * outX + outY * outY);
  if (way < 1.5 * Q12_ONE || out <= 0.0) return 0;
  const double along = (wayX * outX + wayY * outY) / (way * out);
  return along > 0.0 ? (int)(8.0 * along + 0.5) : 0;
}

/* a building of this radius here leaves the ways from the own factory doors to the routes free */
static bool AiConstruction_KeepsDoorLanes(Q12 worldX,Q12 worldY,int64_t radius,int64_t strip)
{
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || Any(structure->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) continue;
    const ModelDefinition *definition = structure->definitionOrSavedId.runtimeDefinition;
    Q12 doorX;
    Q12 doorY;
    if (definition == nullptr || definition->runtimeClassId != MODEL_RUNTIME_CLASS_13 ||
        structure->ownerArmyRuntimeOrSavedOffset.armyRuntime == nullptr ||
        !AiConstruction_StructureDoor(structure,&doorX,&doorY)) continue;
    if (llabs((int64_t)worldX - doorX) > AI_CONSTRUCTION_DOOR_ROUTE_Q12 ||
        llabs((int64_t)worldY - doorY) > AI_CONSTRUCTION_DOOR_ROUTE_Q12) continue;
    const AiConstructionDoorRoute &route = 
        AiConstruction_RouteNear(doorX,doorY,(int)structure->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex);
    if (!route.found) continue;
    const double wayX = (double)route.routeX - doorX;
    const double wayY = (double)route.routeY - doorY;
    const double way2 = wayX * wayX + wayY * wayY;
    if (way2 <= 0.0 || way2 > (double)AI_CONSTRUCTION_DOOR_LANE_Q12 * (double)AI_CONSTRUCTION_DOOR_LANE_Q12) continue;
    double t = (((double)worldX - doorX) * wayX + ((double)worldY - doorY) * wayY) / way2;
    t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    if (hypot((double)worldX - (doorX + t * wayX),(double)worldY - (doorY + t * wayY)) < (double)(radius + strip)) return false;
  }
  return true;
}

static bool AiConstruction_KeepsBaseOpen(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY,int lanePass)
{
  /* pass 0 wants the full lane, pass 1 half of it (a base that is already full would otherwise fall back to the
     old placement at once and the new building would again stand against its neighbour) */
  const int64_t lanePart = (lanePass == 0) ? AI_CONSTRUCTION_LANE_Q12 : AI_CONSTRUCTION_LANE_Q12 / 2;
  const int64_t doorPart = (lanePass == 0) ? AI_CONSTRUCTION_DOOR_Q12 : AI_CONSTRUCTION_DOOR_Q12 * 2 / 3;
  if (!AiImproved_RepairsActive() && !AiImproved_IsActive()) {
    return true;
  }
  /* v17: the map's routes stay free (a strip as wide as the widest vehicle on both sides, half of it in pass 1)
     and only towers stand at a wall row */
  if (!AiMapSites_BuildingAllowed(armyAssetId,worldX,worldY,
                                  g_AiConstructionRoutePass >= 0 ? g_AiConstructionRoutePass : lanePass)) {
    return false;
  }
  /* the lane only between the big buildings, the room in front of a door for every building */
  const bool keepsLane = AiConstruction_AssetKeepsLanes(armyAssetId);
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return true;
  }
  int64_t ownRadius = definition->footprintRadius;
  if (lanePass < 2 && AiImproved_IsActive() && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING &&
      !AiConstruction_KeepsDoorLanes(worldX,worldY,ownRadius,lanePart / 2)) {
    return false;
  }
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) {
      continue;
    }
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    Q12 structureX = (node->worldTransform).translation.x;
    Q12 structureY = (node->worldTransform).translation.y;
    ModelDefinition *structureDefinition = structure->definitionOrSavedId.runtimeDefinition;
    if (keepsLane && AiConstruction_AssetKeepsLanes(entry->armyAssetId)) {
      int64_t lane = ownRadius + (int64_t)structureDefinition->footprintRadius + lanePart;
      if (AiImproved_DistanceSquaredQ12(worldX,worldY,structureX,structureY) < lane * lane) {
        return false;
      }
    }
    Q12 doorX;
    Q12 doorY;
    if (AiConstruction_StructureDoor(structure,&doorX,&doorY)) {
      int64_t clearance = ownRadius + doorPart;
      if (AiImproved_DistanceSquaredQ12(worldX,worldY,doorX,doorY) < clearance * clearance) {
        return false;
      }
    }
  }
  return true;
}

/* Improved AI / repairs: a new building keeps the faction's free deposits free. In the long level-7 run of
   10.11.2026 a faction put its heavy factory one field beside the Tritium deposit its storage chain was growing
   toward. The original then drops the deposit from its site list (workspace 08: a building in the footprint of the
   site cell, or a factory door within 2.0 of it), so the faction never got a pump and stood without energy for the
   rest of the game.
   Every building except the extractors themselves therefore stays so far from each site of workspace 08 (the
   deposits in the faction's zone that carry no mine or pump yet) that the extractor still fits beside it: its own
   footprint plus the extractor's plus a lane - the full lane in pass 0, half of it in pass 1 and a quarter field
   in pass 2, the original's choice. Unlike the lanes between buildings this is a law, not a preference: a cell
   that would cover a deposit is never taken, the building waits for another cell (the deposit is worth more than
   any building, and the rule only blocks a few fields around it). */
static constexpr int64_t AI_CONSTRUCTION_DEPOSIT_MARGIN_Q12 = (int64_t)Q12_ONE / 4;
/* a factory door stays this far from a free deposit (the original gives the deposit up within 2.0) */
static constexpr int64_t AI_CONSTRUCTION_DEPOSIT_DOOR_Q12 = 5 * (int64_t)Q12_ONE / 2;

/* v17: the site cell that does not count in AiConstruction_KeepsDepositsFree (the storage chain's last step) */
static FieldGridCell *g_AiConstructionDepositExemptCell = nullptr;

/* The game's placement test of a building on a cell. The original asks for a factory only with the heading of the slope
   under the cell, and its door point must be free there, while the AI turns the factory to a free side when it builds
   it: in a full base nearly every cell failed for a door it would never have had (Lucas 03: factions 4 and 5 without a
   heavy factory all game). From level 5 on a factory passes with any of the headings the AI can give it. */
static bool AiConstruction_CanPlaceOnCell(const FieldGridCell *cell,PckArmyAssetIdCatalog armyAssetId,
                                          FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,(uint32_t)(uint16_t)cell->triangle0NormalAngles,cell->worldY,
                                              cell->worldX,armyAssetId,factionIndex,worldRuntime,nullptr)) {
    return true;
  }
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING) {
    return false;
  }
  const ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr || definition->runtimeClassId != MODEL_RUNTIME_CLASS_13) {
    return false;
  }
  static constexpr int HEADINGS = 8;
  for (int step = 0; step < HEADINGS; step++) {
    if (ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,(uint32_t)(step * FIXED_ANGLE16_FULL_TURN / HEADINGS) & FIXED_ANGLE16_MASK,
                                                cell->worldY,cell->worldX,armyAssetId,factionIndex,worldRuntime,nullptr)) {
      return true;
    }
  }
  return false;
}

/* Levels 5 and up: the place of a faction's first light (0) and first heavy factory (1) and of its next power plant (2, up
   to three plants), kept free from the start until the building stands. In Jan's own bases (his map images of the sandbox) the factories stand close around the
   headquarters; the AI filled that ground with tanks, silos and power plants first and had none left for them. */
struct AiConstructionVitalSite {
  Q12 worldX;
  Q12 worldY;
  int64_t radius;       /* 0: nothing kept */
  FieldGridCell *cell;
  uint32_t searchTick;  /* last search */
  uint32_t sendTick;    /* last units sent off it */
  uint32_t clearTick;   /* last building pulled down for it */
  int cleared;
  int breadth;          /* AiConstruction_DoorBreadth of its best door when it was chosen */
  uint32_t resume;      /* the search goes on with this cell of its list (0: from the start, after the pause) */
};
/* a factory's place with a narrower front than this is only kept until a broader one turns up */
static constexpr int AI_CONSTRUCTION_VITAL_BREADTH = 12;
static AiConstructionVitalSite s_AiConstructionVitalSite[8][3];

static int AiConstruction_VitalSlot(PckArmyAssetIdCatalog armyAssetId)
{
  if (armyAssetId == ARM_0301_BUILDING_MDL0318) return 0;
  if (armyAssetId >= ARM_0302_BUILDING_MDL0300 && armyAssetId <= ARM_0304_BUILDING_MDL0324) return 1;
  if (armyAssetId == ARM_0310_BUILDING_MDL0305) return 2;
  return -1;
}

static bool AiConstruction_StructureDoor(ModelRuntimeSlot *structure,Q12 *outDoorX,Q12 *outDoorY);

static bool AiConstruction_WaitedVeryLong(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId,
                                          uint32_t seconds = 240);

/* whether a building leaves the ground before the doors of the planning faction's own factories open: a strip of four
   fields straight out (two and a half for a building that has waited two minutes for a place), wide enough for a
   vehicle - walls and towers too (test of 29.12.2026 on Lucas 03: a silo two fields
   before the first light factory shut its door, and its units stood inside for good) */
static bool AiConstruction_KeepsDoorsFree(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY)
{
  int64_t reach = -1;
  int halves = 8;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr ||
        structure->definitionOrSavedId.runtimeDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_13) continue;
    Q12 doorX;
    Q12 doorY;
    if (!AiConstruction_StructureDoor(structure,&doorX,&doorY)) continue;
    if (reach < 0) {
      ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
      if (definition == nullptr) return true;
      reach = (int64_t)definition->footprintRadius + Q12_ONE * 3 / 4;
      const ArmyRuntimeSlot *owner = structure->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      if (owner != nullptr && AiConstruction_WaitedVeryLong((FactionRuntimeIndex)owner->factionIndex,armyAssetId,120)) {
        halves = 5;
      }
    }
    const auto &middle = structure->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
    const int64_t outX = (int64_t)doorX - middle.x;
    const int64_t outY = (int64_t)doorY - middle.y;
    const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
    /* three quarters of a field beside a vehicle's way are too little for two vehicles: one and a half, as long as the
       building has not waited */
    const int64_t clear = halves == 5 ? reach : reach + Q12_ONE * 3 / 4;
    for (int half = 0; half <= halves; half++) {
      const int64_t beyond = outLength > 0 ? half * (int64_t)Q12_ONE / 2 : 0;
      const Q12 x = outLength > 0 ? (Q12)(doorX + outX * beyond / outLength) : doorX;
      const Q12 y = outLength > 0 ? (Q12)(doorY + outY * beyond / outLength) : doorY;
      if (AiImproved_DistanceSquaredQ12(worldX,worldY,x,y) < clear * clear) return false;
    }
  }
  return true;
}

/* Whether a factory door opens onto a place its faction keeps for another building: the strip of two and a half fields
   before it runs into the place (Lucas 03, 29.12.2026: the first light factory of faction 5 turned to the place of the
   heavy one two fields away, which then never went up). */
static bool AiConstruction_DoorFacesVitalSite(FactionRuntimeIndex factionIndex,int ownSlot,Q12 worldX,Q12 worldY,
                                              Q12 doorX,Q12 doorY)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = std::max<int64_t>(1,FixedMath_Length2((int)outX,(int)outY));
  for (int slot = 0; slot < 3; slot++) {
    const AiConstructionVitalSite &site = s_AiConstructionVitalSite[factionIndex][slot];
    if (site.radius == 0 || slot == ownSlot) continue;
    const int64_t reach = site.radius + Q12_ONE * 3 / 4;
    for (int64_t ahead = 0; ahead <= 5 * (int64_t)Q12_ONE / 2; ahead += Q12_ONE / 2) {
      if (AiImproved_DistanceSquaredQ12((Q12)(doorX + outX * ahead / outLength),(Q12)(doorY + outY * ahead / outLength),
                                        site.worldX,site.worldY) < reach * reach) return true;
    }
  }
  return false;
}

/* whether a building stays clear of the places kept for the factories (of every faction) */
static bool AiConstruction_KeepsVitalSitesFree(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING) {
    return true;
  }
  if (!AiConstruction_KeepsDoorsFree(armyAssetId,worldX,worldY)) {
    return false;
  }
  const int ownSlot = AiConstruction_VitalSlot(armyAssetId);
  int64_t radius = -1;
  for (int faction = 1; faction < 8; faction++) {
    for (int slot = 0; slot < 3; slot++) {
      const AiConstructionVitalSite &site = s_AiConstructionVitalSite[faction][slot];
      if (site.radius == 0 || slot == ownSlot || (ownSlot >= 0 && slot > ownSlot)) continue; /* a factory comes before a power plant */
      if (radius < 0) {
        ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
        if (definition == nullptr) return true;
        radius = (int64_t)definition->footprintRadius;
      }
      const int64_t reach = radius + site.radius + Q12_ONE * 3 / 4;
      if (AiImproved_DistanceSquaredQ12(worldX,worldY,site.worldX,site.worldY) < reach * reach) return false;
    }
  }
  return true;
}

static bool AiConstruction_KeepsDepositsFree(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY,int lanePass)
{
  if (armyAssetId != ARM_0330_BUILDING_MDL0303 && armyAssetId != ARM_0332_BUILDING_MDL0302 &&
      !AiConstruction_KeepsVitalSitesFree(armyAssetId,worldX,worldY)) {
    return false;
  }
  if ((!AiImproved_RepairsActive() && !AiImproved_IsActive()) || g_AiWorkspace08Count == 0 ||
      armyAssetId == ARM_0330_BUILDING_MDL0303 || armyAssetId == ARM_0332_BUILDING_MDL0302) {
    return true;
  }
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return true;
  }
  const int64_t lanePart = (lanePass == 0) ? AI_CONSTRUCTION_LANE_Q12 :
                           (lanePass == 1) ? AI_CONSTRUCTION_LANE_Q12 / 2 : AI_CONSTRUCTION_DEPOSIT_MARGIN_Q12;
  int64_t extractorRadius[2] = {-1,-1}; /* mine, pump: looked up when the first site of its kind comes */
  AiTerrainFeatureWorkspaceEntry *site = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, site++) {
    if (site->cell == nullptr || site->cell == g_AiConstructionDepositExemptCell) {
      continue;
    }
    const int kind = (site->armyAssetId == ARM_0330_BUILDING_MDL0303) ? 0 : 1;
    if (extractorRadius[kind] < 0) {
      ModelDefinition *extractor = AiConstruction_AssetDefinition(site->armyAssetId);
      extractorRadius[kind] = (extractor != nullptr) ? (int64_t)extractor->footprintRadius : (int64_t)Q12_ONE;
    }
    const int64_t clearance = (int64_t)definition->footprintRadius + extractorRadius[kind] + lanePart;
    if (AiImproved_DistanceSquaredQ12(worldX,worldY,site->cell->worldX,site->cell->worldY) < clearance * clearance) {
      return false;
    }
  }
  return true;
}

/* Improved AI / repairs: a new building leaves the faction's standing ground units room to drive away. The game's
   own test only keeps the footprints apart, so a tower could go up a hand's breadth beside a parked tank and,
   with the buildings already there, shut it in (level-7 run of 10.11.2026: a tank stood between two buildings,
   the tower closed the gap and the tank tried to leave for the rest of the game). The defenders stand at the edge
   of the base toward the enemy - exactly where the towers go. A cell is therefore passed over while one of the
   faction's own ground units stands still within its footprint plus the unit's plus AI_CONSTRUCTION_UNIT_GAP_Q12.
   A preference like the lanes: units on the move do not count, and the big buildings fall back to the original's
   choice when no cell qualifies. */
static constexpr int64_t AI_CONSTRUCTION_UNIT_GAP_Q12 = (int64_t)Q12_ONE;

static bool AiConstruction_KeepsUnitsFree(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY)
{
  if ((!AiImproved_RepairsActive() && !AiImproved_IsActive()) || g_AiWorkspace01Count == 0) {
    return true;
  }
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return true;
  }
  AiRuntimeWorkspaceEntry *unitEntry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, unitEntry++) {
    ModelRuntimeSlot *unitModel = unitEntry->modelRuntime;
    if (unitModel == nullptr) {
      continue; /* on order or in production */
    }
    ModelDefinition *unitDefinition = unitModel->definitionOrSavedId.runtimeDefinition;
    ArmyRuntimeSlot *unit = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (unit == nullptr || unit->modelNodeRuntime == nullptr || unitDefinition->targetClassIndex == 5 ||
        Any(unit->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      continue; /* aircraft, or on its way */
    }
    const int64_t clearance = (int64_t)definition->footprintRadius + (int64_t)unitDefinition->footprintRadius +
                              AI_CONSTRUCTION_UNIT_GAP_Q12;
    if (AiImproved_DistanceSquaredQ12(worldX,worldY,(unit->modelNodeRuntime->worldTransform).translation.x,
                                      (unit->modelNodeRuntime->worldTransform).translation.y) < clearance * clearance) {
      return false;
    }
  }
  return true;
}

/* Improved AI / repairs: would this building close a passage? The original asks that only for the big buildings
   (GridReachability_RebuildConnectedRegionAroundWorldPoint in AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate)
   and with the bare footprint, so a gap narrower than a vehicle still counted as open; its towers are not asked
   at all. A dozen towers "toward the enemy" at the edge of the base so grew into a wall with gaps of half a field,
   and the army stood behind it (level-7 run of 10.11.2026: "the units would only get as far as 41/-31", their own
   parking place; 15 of 39 units stuck). The test here runs with the footprint plus one field, about a vehicle's
   width: true when an obstacle of that size at the point would split the open ground around it.
   It works on the scratch grid of the current planning pass (AiConstruction_RingFallsApart). */
/* GridReachability_RebuildConnectedRegionAroundWorldPoint without its lasting side effect. The test opens a disc in
   the primary scratch grid, and its footprint walkers take the blocked bit off every cell a walk starts on
   (GridFootprint_ClearTraversalFlagsDiagonalNegative): terrain cells and the blocked ring at the map edge stay
   open until the next terrain rebuild. The original lives with that for its few calls; the tests added here run
   for every tower and with a wider disc, so they put the blocked bits back. Path costs and visited marks stay
   changed, as after the original's call (every route planning resets them before use). */
static bool AiConstruction_RingFallsApart(uint32_t radiusMetric,Q12 worldX,Q12 worldY)
{
  static std::vector<uint8_t> s_blocked;
  GridScratchCell *cells = g_GridScratchPrimary;
  const uint32_t scratchWidth = g_GridScratchWidth;
  const uint32_t scratchHeight = g_GridScratchHeight;
  if (cells == nullptr || scratchWidth == 0 || scratchHeight == 0) {
    return false;
  }
  const uint32_t scaledRowTerm = (int)((uint64_t)((int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20) >> 32) << 11 |
          (uint32_t)((int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20) >> 21;
  const int cellColumn = (int)((((int)((uint64_t)((int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20) >> 32) << 12 |
                 (uint32_t)((int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20) >> 20) - scaledRowTerm) +
                 GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  const int cellRow = (int)(scaledRowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  if (cellColumn < 0 || cellRow < 0 || (int)scratchWidth <= cellColumn || (int)scratchHeight <= cellRow) {
    return true;
  }
  /* Save & restore GRID_SCRATCH_BLOCKED strictly inside the local bounding box touched by
     GridReachability_RebuildConnectedRegionAroundWorldPoint (~3,200 cells vs 262k..1M = 80..300x faster!). */
  const int outerRadiusQ12 = (int)radiusMetric * 3 + 2600 + GRID_FOOTPRINT_RADIUS_MARGIN;
  const int rSpan = outerRadiusQ12 / 400 + 12;
  const int cSpan = rSpan * 2 + 20;
  const int minRow = (cellRow - rSpan > 0) ? (cellRow - rSpan) : 0;
  const int maxRow = (cellRow + rSpan < (int)scratchHeight - 1) ? (cellRow + rSpan) : (int)scratchHeight - 1;
  const int minCol = (cellColumn - cSpan > 0) ? (cellColumn - cSpan) : 0;
  const int maxCol = (cellColumn + cSpan < (int)scratchWidth - 1) ? (cellColumn + cSpan) : (int)scratchWidth - 1;
  const size_t boxW = (size_t)(maxCol - minCol + 1);
  const size_t boxH = (size_t)(maxRow - minRow + 1);
  s_blocked.resize(boxW * boxH);
  size_t k = 0;
  for (int r = minRow; r <= maxRow; r++) {
    const GridScratchCell *rowPtr = cells + (size_t)r * scratchWidth;
    for (int c = minCol; c <= maxCol; c++) {
      s_blocked[k++] = (rowPtr[c].stateMask & GRID_SCRATCH_BLOCKED) != 0 ? 1u : 0u;
    }
  }
  const bool fallsApart = GridReachability_RebuildConnectedRegionAroundWorldPoint
                            ((FieldGridRadiusUnits)radiusMetric,worldY,worldX);
  k = 0;
  for (int r = minRow; r <= maxRow; r++) {
    GridScratchCell *rowPtr = cells + (size_t)r * scratchWidth;
    for (int c = minCol; c <= maxCol; c++) {
      if (s_blocked[k++] != 0) {
        rowPtr[c].stateMask = rowPtr[c].stateMask | GRID_SCRATCH_BLOCKED;
      }
    }
  }
  return fallsApart;
}

static bool AiConstruction_ClosesPassage(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY)
{
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return false;
  }
  return AiConstruction_RingFallsApart((uint32_t)(definition->footprintRadius + Q12_ONE),worldX,worldY);
}

/* True when this point (the door of a producer about to be placed) lies too near a free deposit of workspace 08. */
static bool AiConstruction_DoorNearFreeDeposit(Q12 doorX,Q12 doorY)
{
  AiTerrainFeatureWorkspaceEntry *site = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, site++) {
    if (site->cell != nullptr &&
        AiImproved_DistanceSquaredQ12(doorX,doorY,site->cell->worldX,site->cell->worldY) <
        AI_CONSTRUCTION_DEPOSIT_DOOR_Q12 * AI_CONSTRUCTION_DEPOSIT_DOOR_Q12) {
      return true;
    }
  }
  return false;
}

/* Improved AI / repairs: the heading a building is placed with. The AI used the cell's terrain normal angles,
   which point wherever the ground happens to tilt, so the door of its factories faced any direction, often into
   the base (a player turns the building before placing it: g_InGamePlacementHeading16).
   For the producers (factory class 13, class 11, aircraft pad class 22) the AI now tries 16 headings and takes
   the one that passes the placement test and puts the door (the (1,5) anchor, rotated as
   ArmyPlacement_CanPlaceAnchoredModel rotates it) farthest from the middle of its own base, so new units drive
   out of the base instead of into it. Without a usable heading the cell's own angles are kept. */
static constexpr int AI_CONSTRUCTION_HEADING_STEPS = 16;

/* The world position of the door of a model definition placed at worldX/worldY with this heading. */
static void AiConstruction_DoorForHeading(ModelDefinition *definition,uint32_t heading,Q12 worldX,Q12 worldY,
                                          Q12 *outDoorX,Q12 *outDoorY)
{
  ModelPackedPointRecord *anchorRecord = nullptr;
  *outDoorX = worldX;
  *outDoorY = worldY;
  MdlSerializedNodeHeader *rootNode = Thandor_U32ToPointer<MdlSerializedNodeHeader>(definition->rootNodeOffsetOrPointer); /* 32-bit format field */
  if (rootNode == nullptr ||
      !ModelLookupTable_FindPackedPoint(1,5,rootNode->spriteAssetReference.modelResource,&anchorRecord) ||
      anchorRecord == nullptr) {
    return;
  }
  /* the same rotation as the placement test: the local point as angle and length, turned by the heading */
  FixedLengthAngle offset = FixedMath_Vector2AngleAndLength((anchorRecord->localPosition).y,
                                                            (anchorRecord->localPosition).x);
  FixedSinCos rotated = FixedMath_SinCosScaled(offset.angle + heading & FIXED_ANGLE16_MASK,offset.length);
  *outDoorX = worldX + rotated.cosValue;
  *outDoorY = worldY + rotated.sinValue;
}

/* v17d (the user's game of 16.11.2026, Massiver Angriff: "das Einbauen ist noch nicht behoben"): the lanes, the
   door room and the passage test above all look at the new building's neighbourhood. Together with the slopes the
   buildings still closed whole courtyards, and a factory door could open onto a pocket beside the base: the units
   came out, gathered there and stayed. Before a building is placed, the ground of the base is therefore looked at
   as the route planning sees it (AiBaseReach: buildings, slopes and water block, units do not):
   - the building must not shut in a factory door or a ground unit of the faction that has the way out now, nor cut
     a large part of the base off it (radius class 2: PW Wolf, pioneer, Dachs, Panther, Orang). Small empty parts
     do not count: in a narrow base the building at the end of a corridor cuts off the ground behind it;
   - a factory needs a heading whose door has the way out: in the first two steps for its widest vehicle (light
     factory class 2, walker and glider factory 3, tank factory 5 for the Goliath), later for class 2. The headings
     that pass are kept for AiConstruction_PlacementHeading. The harbour: AiConstruction_HarbourHeadings; the airport has no door rule.
   The size of a cut-off part is a preference like the lanes (the last step, the original's choice, does not ask).
   The doors and the units are a law in every step: in the user's game and in the test runs the last step was the
   one that shut the factory door in (faction 5 of Massiver Angriff: a lab in front of the light factory, 30 units
   shut in after 50 minutes). A building that finds no such place waits for one. Walls, extractors and storages at a
   deposit have their own planners. */
static uint32_t g_AiConstructionDoorHeadingMask = 0; /* bit n: heading n of AI_CONSTRUCTION_HEADING_STEPS passes; 0: all */
/* protocol: places passed over by the rule since the last building ("Ausfahrt: n Plaetze verworfen") */
static uint32_t g_AiConstructionWayOutRejects = 0;

/* the radius class of the widest vehicle out of this factory's door, -1: no door rule */
static int AiConstruction_DoorClass(PckArmyAssetIdCatalog armyAssetId)
{
  switch (armyAssetId) {
  case ARM_0301_BUILDING_MDL0318: return 2; /* Wiesel 0, Dingo 1, Wolf and pioneer 2 */
  case ARM_0302_BUILDING_MDL0300: return 5; /* Dachs and Panther 2, Goliath 5 */
  case ARM_0303_BUILDING_MDL0316: return 3; /* Emu 0, Orang 2, Gorilla 3 */
  case ARM_0304_BUILDING_MDL0324: return 3; /* Moskito 1, Libelle and Hornisse 3 (they hover) */
  default: return -1;
  }
}

/* v17j (the user's wish of 19.11.2026: "noch mal irgendwie schwer machen, Fabriken nicht Richtung Hang zu bauen"):
   how open the ground straight out of a door is - the number of whole units (up to AI_CONSTRUCTION_DOOR_LOOK_UNITS)
   that have the way out and do not rise more than AI_CONSTRUCTION_DOOR_RISE_Q12 above the door. A slope that the
   vehicles can still climb counts as closed, so the door no longer faces the mountain side of the base. */
static constexpr int AI_CONSTRUCTION_DOOR_LOOK_UNITS = 6;
static constexpr Q12 AI_CONSTRUCTION_DOOR_RISE_Q12 = Q12_ONE; /* one unit of height over the whole look */
static constexpr Q12 AI_CONSTRUCTION_DOOR_STEP_Q12 = Q12_ONE * 45 / 100; /* v17v: 0.45 between two units */
/* v17v: set while the last step of the general placement runs strictly (bauplatz_streng): a door that finds no
   heading with the full run must still have two units of open ground, the door point alone is not enough */
static bool g_AiConstructionStrictLastStep = false;

/* Levels 5 and up: the ground before a door is looked at exactly. The way-out test accepts a point up to two fields inside
   a cliff, so doors faced the rock wall or a slit beside it and the vehicles jammed there (Jan, 29.12.2026: "wo es sich
   staut, weil zur Wand hin und nicht breitbeinig ist"). The last resort turns it off when nothing else is left. */
static bool g_AiConstructionDoorLenient = false;

static bool AiConstruction_DoorPointOpen(Q12 pointX,Q12 pointY)
{
  return !g_AiConstructionDoorLenient && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING ?
             AiBaseReach_PointIsOpen(pointX,pointY) : AiBaseReach_PointHasWayOut(pointX,pointY);
}

/* How broad the open ground before a door is: over the first four fields the half fields to the left and the right of the
   way out, up to two fields on each side, without a gap. 32: broad all the way, 0: a slit or a wall. */
static constexpr int AI_CONSTRUCTION_DOOR_BROAD = 32;

static int AiConstruction_DoorBreadth(Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY)
{
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
  int breadth = 0;
  for (int64_t ahead = Q12_ONE; ahead <= 4 * (int64_t)Q12_ONE && outLength > 0; ahead += Q12_ONE) {
    const auto open = [&](int64_t side) {
      return AiBaseReach_PointIsOpen((Q12)(doorX + (outX * ahead - outY * side) / outLength),
                                     (Q12)(doorY + (outY * ahead + outX * side) / outLength));
    };
    if (!open(0)) break;
    for (int hand = -1; hand <= 1; hand += 2) {
      for (int half = 1; half <= 4 && open(hand * half * (int64_t)Q12_ONE / 2); half++) breadth++;
    }
  }
  return breadth;
}

static int AiConstruction_DoorOpenness(Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY)
{
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
  if (outLength <= 0) {
    return 0;
  }
  FieldGridAsset *grid = g_InGameRuntimeRoot != nullptr ? g_InGameRuntimeRoot->worldRuntime.fieldGrid : nullptr;
  Q12 doorHeight = 0;
  const bool heights = grid != nullptr && FieldGrid_InterpolateTerrainHeight(doorY,doorX,grid,&doorHeight);
  int open = 0;
  /* v17v (ki.ini "bauplatz_streng", the user's 26.11.2026: "Fabriken Richtung Hang bauen" still annoys): a slope down
     counts as closed as well, and so does a single steep step (more than AI_CONSTRUCTION_DOOR_STEP_Q12 between two
     units, the steepness the hill chains use as a border) */
  const bool strict = AiImproved_StrictSitesActive();
  Q12 previousHeight = doorHeight;
  for (int64_t unit = 1; unit <= AI_CONSTRUCTION_DOOR_LOOK_UNITS; unit++) {
    const Q12 pointX = (Q12)(doorX + outX * unit * Q12_ONE / outLength);
    const Q12 pointY = (Q12)(doorY + outY * unit * Q12_ONE / outLength);
    if (!AiConstruction_DoorPointOpen(pointX,pointY)) break;
    Q12 height = 0;
    if (heights && FieldGrid_InterpolateTerrainHeight(pointY,pointX,grid,&height)) {
      if (height - doorHeight > AI_CONSTRUCTION_DOOR_RISE_Q12) break;
      if (strict) {
        const Q12 step = height - previousHeight;
        if (doorHeight - height > AI_CONSTRUCTION_DOOR_RISE_Q12 || step > AI_CONSTRUCTION_DOOR_STEP_Q12 ||
            -step > AI_CONSTRUCTION_DOOR_STEP_Q12) break;
      }
      previousHeight = height;
    }
    open++;
  }
  return open;
}


/* The harbour's headings with this many fields of water straight out of the door that a ship can use; none without
   enough water around (the last resort still takes any place). Until 29.12.2026 the harbour had no door rule and its door was turned to the most open LAND
   (Nimm 2 04 and Lucas 01: no ship ever came out). */
static uint32_t AiConstruction_HarbourHeadings(ModelDefinition *definition,FactionRuntimeIndex factionIndex,
                                               Q12 worldX,Q12 worldY,int fields)
{
  if (!AiBaseReach_PrepareWater(factionIndex,worldX,worldY)) {
    return 0;
  }
  uint32_t mask = 0;
  for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
    const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                             FIXED_ANGLE16_MASK;
    Q12 doorX;
    Q12 doorY;
    AiConstruction_DoorForHeading(definition,heading,worldX,worldY,&doorX,&doorY);
    if (AiBaseReach_WaterAhead(worldX,worldY,doorX,doorY) >= fields) mask |= 1u << step;
  }
  return mask;
}

/* v17v (bauplatz_streng): how long a building of the faction has looked for a strict place. The first call starts
   the clock; true once a factory waited three minutes, another building one minute. The clock stops when the
   building is placed (AiConstruction_StrictPlaceFound). */
struct AiConstructionStrictWait {
  uint32_t armyAssetId;
  uint32_t sinceTick; /* 0: free */
};
static AiConstructionStrictWait s_AiConstructionStrictWait[8][32];

/* Below level 5 as before: with more than eight kinds waiting the one that waited longest lost its clock and never
   reached the last resort (Schluchten der Titanen, faction 1). */
static int AiConstruction_StrictWaitSlots()
{
  return AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING ? 32 : 8;
}

static int AiConstruction_DoorClass(PckArmyAssetIdCatalog armyAssetId);

static bool AiConstruction_WaitedForStrictPlace(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId)
{
  AiConstructionStrictWait *slots = s_AiConstructionStrictWait[factionIndex & 7];
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  AiConstructionStrictWait *slot = nullptr;
  for (int k = 0; k < AiConstruction_StrictWaitSlots() && slot == nullptr; k++) {
    if (slots[k].sinceTick != 0 && slots[k].armyAssetId == (uint32_t)armyAssetId) slot = &slots[k];
  }
  if (slot == nullptr) {
    slot = &slots[0];
    for (int k = 0; k < AiConstruction_StrictWaitSlots(); k++) {
      if (slots[k].sinceTick == 0) { slot = &slots[k]; break; }
      if (slots[k].sinceTick < slot->sinceTick) slot = &slots[k];
    }
    slot->armyAssetId = (uint32_t)armyAssetId;
    slot->sinceTick = now;
    return false;
  }
  if (now < slot->sinceTick) {
    slot->sinceTick = now; /* a new session */
    return false;
  }
  const uint32_t wait = (AiConstruction_DoorClass(armyAssetId) >= 0 ? 180u : 60u) * 20u;
  return now - slot->sinceTick >= wait;
}

/* Levels 5 and up: for how many heavy factories a place is kept and, if need be, made. Beyond them a factory takes what
   the ordinary search finds. A bought factory without a place stops the purchase of the next one: on Lucas 03, level 8,
   every faction stood with one heavy factory and 8000 Xenite after twenty minutes. */
static int AiConstruction_HeavyFactoryPlaces()
{
  return AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE ? 6 : AiImproved_Level() >= AI_IMPROVED_LEVEL_INFERNO ? 4 : 2;
}

static int AiConstruction_HeavyFactoriesStanding()
{
  return AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0302_BUILDING_MDL0300) +
         AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0303_BUILDING_MDL0316) +
         AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0304_BUILDING_MDL0324);
}

/* Levels 5 and up: a building the faction cannot do without - its first light factory, its first heavy factory, its
   first power plants - that has waited four minutes is placed by the last resort below. Jan's game of 29.12.2026
   (Lucas 03, level 5): faction 4 had bought its light factory and stood with one unit and 4250 Xenite for sixty
   minutes, faction 5 never placed a heavy factory. */
static bool AiConstruction_VitalWaitedLong(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId)
{
  if (AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING) {
    return false;
  }
  if (armyAssetId >= ARM_0302_BUILDING_MDL0300 && armyAssetId <= ARM_0304_BUILDING_MDL0324) {
    if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0302_BUILDING_MDL0300) +
            AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0303_BUILDING_MDL0316) +
            AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0304_BUILDING_MDL0324) >= AiConstruction_HeavyFactoryPlaces()) {
      return false;
    }
  }
  else if (armyAssetId == ARM_0301_BUILDING_MDL0318) {
    if (AiPrimaryWorkspace_CountAssignedEntriesById(armyAssetId) != 0) return false;
  }
  else if (armyAssetId == ARM_0310_BUILDING_MDL0305) {
    /* also every later one while the plants are nearly used up: Schluchten der Titanen, faction 1 stood for half an
       hour with three plants, a full Xenite store and a bought fourth plant that found no place */
    const GameFactionRuntimeRecord &record = g_GameFactionRuntimeImage.records[factionIndex];
    if (AiPrimaryWorkspace_CountAssignedEntriesById(armyAssetId) >= 2 &&
        record.suppliedEnergyDemandQ4 + record.unpoweredEnergyDemandQ4 + 20 * 16 <= record.energyGenerationCapacityQ4) return false;
  }
  else {
    return false;
  }
  const AiConstructionStrictWait *slots = s_AiConstructionStrictWait[factionIndex & 7];
  const uint32_t now = AiImproved_GameTicks();
  for (int k = 0; k < AiConstruction_StrictWaitSlots(); k++) {
    if (slots[k].sinceTick != 0 && slots[k].armyAssetId == (uint32_t)armyAssetId) {
      return now >= slots[k].sinceTick && now - slots[k].sinceTick >= (armyAssetId == ARM_0310_BUILDING_MDL0305 ? 120u : 240u) * 20u;
    }
  }
  return false;
}

/* Levels 5 and up: every other factory, laboratory, airport or power plant that has waited four minutes. It takes the
   places of the last resort as well, but none that narrows the base, and no building is pulled down for it. The
   queue of bought buildings holds eight; without this they stood in it for the rest of the mission and nothing else
   was bought (Schluchten der Titanen and Auf dem Vormarsch, 29.12.2026). */
static bool AiConstruction_WaitedVeryLong(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId,
                                          uint32_t seconds)
{
  const uint32_t id = (uint32_t)armyAssetId;
  if (AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING ||
      !((id >= (uint32_t)ARM_0301_BUILDING_MDL0318 && id <= (uint32_t)ARM_0306_BUILDING_MDL0310) ||
        armyAssetId == ARM_0310_BUILDING_MDL0305 ||
        (id >= (uint32_t)ARM_0320_BUILDING_MDL0311 && id <= (uint32_t)ARM_0323_BUILDING_MDL0328))) {
    return false;
  }
  const uint32_t now = AiImproved_GameTicks();
  for (const AiConstructionStrictWait &slot : s_AiConstructionStrictWait[factionIndex & 7]) {
    if (slot.sinceTick != 0 && slot.armyAssetId == id) {
      return now >= slot.sinceTick && now - slot.sinceTick >= seconds * 20u;
    }
  }
  return false;
}

/* The last resort may also use land that counts to a neighbour across a ridge (ki.ini "huegelketten") as long as no
   enemy is near: in Schluchten der Titanen three quarters of the ground around faction 1 were such land. */
static bool AiConstruction_ResortLand(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  static constexpr int ENEMY_DISTANCE_Q12 = 15 * Q12_ONE;
  return AiImproved_InOwnLand(factionIndex,worldX,worldY) ||
         (AiHostileWorkspace_GetNearestVisibleHostileDistance(worldY,worldX) > ENEMY_DISTANCE_Q12 &&
          AiHostileWorkspace_GetNearestUnseenHostileDistance(worldY,worldX) > ENEMY_DISTANCE_Q12);
}

static void AiConstruction_StrictPlaceFound(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId)
{
  AiConstructionStrictWait *slots = s_AiConstructionStrictWait[factionIndex & 7];
  for (int k = 0; k < AiConstruction_StrictWaitSlots(); k++) {
    if (slots[k].armyAssetId == (uint32_t)armyAssetId) slots[k].sinceTick = 0;
  }
}

/* v18n (ki.ini "tropfenform", the user's plan of 01.12.2026): in front of a factory door a pentagon stays free - its
   back at the door, as wide as the factory and 2 fields more on each side, straight for 1 field, then narrowing to
   a tip 8 fields out. In it: no building, no water and nothing else the vehicles cannot pass (the way-out ground of
   AiBaseReach), and no step of more than 0.45 between two points a field apart along the way out. */
static constexpr int64_t AI_CONSTRUCTION_DROP_SIDE_Q12 = 2 * (int64_t)Q12_ONE;
static constexpr int64_t AI_CONSTRUCTION_DROP_STRAIGHT_Q12 = 1 * (int64_t)Q12_ONE;
static constexpr int64_t AI_CONSTRUCTION_DROP_TIP_Q12 = 8 * (int64_t)Q12_ONE;

/* sideQ12, tipQ12: how far the shape reaches beyond the factory's sides and how long it is (levels 5 and up: a smaller
   one for a factory that has waited three minutes) */
static bool AiConstruction_DropShapeClear(ModelDefinition *definition,Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY,
                                          int64_t sideQ12 = AI_CONSTRUCTION_DROP_SIDE_Q12,
                                          int64_t tipQ12 = AI_CONSTRUCTION_DROP_TIP_Q12)
{
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
  if (outLength <= 0) {
    return false;
  }
  FieldGridAsset *grid = g_InGameRuntimeRoot != nullptr ? g_InGameRuntimeRoot->worldRuntime.fieldGrid : nullptr;
  const int64_t halfWidth = (int64_t)definition->footprintRadius + sideQ12;
  const int64_t halfStep = Q12_ONE / 2;
  /* the side axis: the way out turned by a quarter */
  for (int64_t side = -halfWidth; side <= halfWidth; side += halfStep) {
    Q12 previousHeight = 0;
    bool havePrevious = false;
    for (int64_t ahead = halfStep; ahead <= tipQ12; ahead += halfStep) {
      const int64_t reach = ahead <= AI_CONSTRUCTION_DROP_STRAIGHT_Q12 ? halfWidth :
                            halfWidth * (tipQ12 - ahead) / (tipQ12 - AI_CONSTRUCTION_DROP_STRAIGHT_Q12);
      if (side > reach || -side > reach) break;
      const Q12 pointX = (Q12)(doorX + (outX * ahead - outY * side) / outLength);
      const Q12 pointY = (Q12)(doorY + (outY * ahead + outX * side) / outLength);
      if (!AiBaseReach_PointHasWayOut(pointX,pointY)) return false;
      Q12 height = 0;
      if (grid != nullptr && FieldGrid_InterpolateTerrainHeight(pointY,pointX,grid,&height)) {
        /* two samples half a field apart: 0.45 per field is 0.225 per half field */
        if (havePrevious && (height - previousHeight > AI_CONSTRUCTION_DOOR_STEP_Q12 / 2 ||
                             previousHeight - height > AI_CONSTRUCTION_DOOR_STEP_Q12 / 2)) {
          return false;
        }
        previousHeight = height;
        havePrevious = true;
      }
    }
  }
  return true;
}

/* v18o tropfenform_ausfahren: the drop shape of a standing factory, from its middle and its door (the same pentagon
   as AiConstruction_DropShapeClear); true when the point lies in it */
static bool AiConstruction_InDropShape(int64_t halfWidth,Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY,Q12 pointX,
                                       Q12 pointY)
{
  const int64_t outX = (int64_t)doorX - worldX;
  const int64_t outY = (int64_t)doorY - worldY;
  const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
  if (outLength <= 0) {
    return false;
  }
  const int64_t dx = (int64_t)pointX - doorX;
  const int64_t dy = (int64_t)pointY - doorY;
  const int64_t ahead = (dx * outX + dy * outY) / outLength;
  const int64_t side = (dy * outX - dx * outY) / outLength;
  if (ahead < 0 || ahead > AI_CONSTRUCTION_DROP_TIP_Q12) {
    return false;
  }
  const int64_t reach = ahead <= AI_CONSTRUCTION_DROP_STRAIGHT_Q12 ? halfWidth :
                        halfWidth * (AI_CONSTRUCTION_DROP_TIP_Q12 - ahead) /
                        (AI_CONSTRUCTION_DROP_TIP_Q12 - AI_CONSTRUCTION_DROP_STRAIGHT_Q12);
  return side <= reach && -side <= reach;
}

bool AiConstruction_PointInDropShape(Q12 worldX,Q12 worldY,Q12 *outExitX,Q12 *outExitY)
{
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || Any(structure->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) continue;
    ModelDefinition *definition = structure->definitionOrSavedId.runtimeDefinition;
    /* the factories only (class 13), as the drop shape of the placement */
    if (definition == nullptr || definition->runtimeClassId != MODEL_RUNTIME_CLASS_13) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    if (node == nullptr) continue;
    Q12 doorX;
    Q12 doorY;
    if (!AiConstruction_StructureDoor(structure,&doorX,&doorY)) continue;
    const Q12 middleX = (node->worldTransform).translation.x;
    const Q12 middleY = (node->worldTransform).translation.y;
    const int64_t halfWidth = (int64_t)definition->footprintRadius + AI_CONSTRUCTION_DROP_SIDE_Q12;
    if (!AiConstruction_InDropShape(halfWidth,middleX,middleY,doorX,doorY,worldX,worldY)) continue;
    const int64_t outX = (int64_t)doorX - middleX;
    const int64_t outY = (int64_t)doorY - middleY;
    const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
    const int64_t beyond = AI_CONSTRUCTION_DROP_TIP_Q12 + 2 * (int64_t)Q12_ONE;
    *outExitX = (Q12)(doorX + outX * beyond / outLength);
    *outExitY = (Q12)(doorY + outY * beyond / outLength);
    return true;
  }
  return false;
}

/* Levels 5 and up: the headings of the mask the game lets this building be placed with. When all of them failed only
   afterwards, the building was set down with the cell's own angles and its door could open into a cliff or a dead
   pocket (Luke 3, faction 2, 29.12.2026: the tank factory's first tank stood in the door for the whole mission). */
static uint32_t AiConstruction_PlaceableHeadings(uint32_t mask,PckArmyAssetIdCatalog armyAssetId,
                                                 FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING || g_InGameRuntimeRoot == nullptr) {
    return mask;
  }
  for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
    const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                             FIXED_ANGLE16_MASK;
    if ((mask & (1u << step)) != 0 &&
        !ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,heading,worldY,worldX,armyAssetId,factionIndex,
                                                 &g_InGameRuntimeRoot->worldRuntime,nullptr)) {
      mask &= ~(1u << step);
    }
  }
  return mask;
}

static bool AiConstruction_KeepsWayOut(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                       Q12 worldX,Q12 worldY,bool wideDoor,uint32_t *outDoorMask,
                                       bool countSize = true)
{
  *outDoorMask = 0;
  static const bool s_testWithoutRule = getenv("OPEN_THANDOR_AI_NO_WAYOUT") != nullptr; /* test aid: as before v17d */
  if (s_testWithoutRule || !AiImproved_IsActive() || !AiImproved_IsAiFaction(factionIndex) ||
      (armyAssetId >= ARM_0380_BUILDING_MDL0329 && armyAssetId <= ARM_0382_BUILDING_MDL0320)) {
    return true;
  }
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return true;
  }
  AiBaseReach_Prepare(factionIndex,AI_BASE_REACH_CLASS_CORE);
  if (!AiBaseReach_CandidateKeepsGround(worldX,worldY,definition->footprintRadius,AI_BASE_REACH_CLASS_CORE,
                                        countSize)) {
    g_AiConstructionWayOutRejects++;
    return false;
  }
  int doorClass = AiConstruction_DoorClass(armyAssetId);
  if (armyAssetId == ARM_0305_BUILDING_MDL0317 && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING) {
    const uint32_t waterMask = AiConstruction_PlaceableHeadings(
        AiConstruction_HarbourHeadings(definition,factionIndex,worldX,worldY,countSize ? 4 : 2),armyAssetId,factionIndex,
        worldX,worldY);
    if (waterMask == 0) {
      g_AiConstructionWayOutRejects++;
      return false;
    }
    *outDoorMask = waterMask;
    return true;
  }
  if (doorClass < 0) {
    return true;
  }
  if (!wideDoor && doorClass > AI_BASE_REACH_CLASS_CORE) {
    doorClass = AI_BASE_REACH_CLASS_CORE;
  }
  if (doorClass != AI_BASE_REACH_CLASS_CORE) {
    AiBaseReach_Prepare(factionIndex,doorClass);
    AiBaseReach_CandidateKeepsGround(worldX,worldY,definition->footprintRadius,doorClass,false);
  }
  /* v17h (the user's games of 16.11.2026 on the AI maps: "die Fahrzeugausfahrten immer noch zu einer Bergwand hin"):
     the ground must stay open straight out of the door, not only at the door - three units of it, two in the last
     step; a heading whose door opens onto a slope a field or two ahead does not count. Only when no heading has that
     in the last step does the door point alone decide, as before. */
  /* v17j: five units of open, not rising ground (three in the last step); before, three units of way out */
  static const bool s_oldDoor = getenv("OPEN_THANDOR_AI_OLD_DOOR") != nullptr; /* test aid: the rule of v17h */
  const int runUnits = s_oldDoor ? (countSize ? 3 : 2) : (countSize ? 5 : 3);
  uint32_t mask = 0;
  uint32_t doorOnlyMask = 0;
  for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
    const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                             FIXED_ANGLE16_MASK;
    Q12 doorX;
    Q12 doorY;
    AiConstruction_DoorForHeading(definition,heading,worldX,worldY,&doorX,&doorY);
    if (!AiBaseReach_PointHasWayOut(doorX,doorY)) {
      continue;
    }
    doorOnlyMask |= 1u << step;
    int openness = AiConstruction_DoorOpenness(worldX,worldY,doorX,doorY);
    if (s_oldDoor) {
      /* v17h: only the way out, no height, three units */
      const int64_t outX = (int64_t)doorX - worldX;
      const int64_t outY = (int64_t)doorY - worldY;
      const int64_t outLength = (int64_t)FixedMath_Length2((int32_t)outX,(int32_t)outY);
      openness = 0;
      for (int64_t unit = 1; unit <= runUnits && outLength > 0; unit++) {
        if (!AiBaseReach_PointHasWayOut((Q12)(doorX + outX * unit * Q12_ONE / outLength),
                                        (Q12)(doorY + outY * unit * Q12_ONE / outLength))) break;
        openness++;
      }
    }
    if (openness >= runUnits) {
      mask |= 1u << step;
    }
  }
  if (mask == 0 && !countSize) {
    if (g_AiConstructionStrictLastStep) {
      for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
        if ((doorOnlyMask & (1u << step)) == 0) continue;
        const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                                 FIXED_ANGLE16_MASK;
        Q12 doorX;
        Q12 doorY;
        AiConstruction_DoorForHeading(definition,heading,worldX,worldY,&doorX,&doorY);
        if (AiConstruction_DoorOpenness(worldX,worldY,doorX,doorY) >= 2) mask |= 1u << step;
      }
    }
    else {
      mask = doorOnlyMask;
    }
  }
  /* v18n tropfenform: only headings with the free drop shape, until the factory has waited three minutes; from level 5
     on then a smaller one, half a field beside the factory and five fields long, until six minutes */
  const bool dropShape = mask != 0 && AiImproved_DropShapeActive();
  const bool wholeShape = dropShape && !AiConstruction_WaitedForStrictPlace(factionIndex,armyAssetId);
  if (dropShape &&
      (wholeShape || (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING &&
                      !AiConstruction_WaitedVeryLong(factionIndex,armyAssetId,360)))) {
    uint32_t dropMask = 0;
    for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
      if ((mask & (1u << step)) == 0) continue;
      const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                               FIXED_ANGLE16_MASK;
      Q12 doorX;
      Q12 doorY;
      AiConstruction_DoorForHeading(definition,heading,worldX,worldY,&doorX,&doorY);
      if (wholeShape ? AiConstruction_DropShapeClear(definition,worldX,worldY,doorX,doorY) :
                       AiConstruction_DropShapeClear(definition,worldX,worldY,doorX,doorY,Q12_ONE / 2,
                                                     5 * (int64_t)Q12_ONE)) dropMask |= 1u << step;
    }
    mask = dropMask;
  }
  if (mask == 0) {
    g_AiConstructionWayOutRejects++;
    return false;
  }
  if (mask != 0) {
    mask = AiConstruction_PlaceableHeadings(mask,armyAssetId,factionIndex,worldX,worldY);
    if (mask == 0) {
      g_AiConstructionWayOutRejects++;
      return false;
    }
  }
  *outDoorMask = mask;
  return true;
}

/* The last resort's door test: the headings whose door point has a way out and at least one open unit before it. */
static uint32_t AiConstruction_LastResortDoorMask(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                                  Q12 worldX,Q12 worldY,bool *outKeepsGround,bool needsWayOut = true,
                                                  int *outBreadth = nullptr)
{
  if (outBreadth != nullptr) *outBreadth = AI_CONSTRUCTION_DOOR_BROAD;
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return 0;
  }
  AiBaseReach_Prepare(factionIndex,AI_BASE_REACH_CLASS_CORE);
  *outKeepsGround = AiBaseReach_CandidateKeepsGround(worldX,worldY,definition->footprintRadius,
                                                     AI_BASE_REACH_CLASS_CORE,false);
  if (armyAssetId == ARM_0305_BUILDING_MDL0317 && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING) {
    return AiConstruction_PlaceableHeadings(AiConstruction_HarbourHeadings(definition,factionIndex,worldX,worldY,2),
                                            armyAssetId,factionIndex,worldX,worldY);
  }
  if (AiConstruction_DoorClass(armyAssetId) < 0) {
    return UINT32_MAX;
  }
  uint32_t mask = 0;
  int bestOpenness = 1;
  /* the broadest front first; only when no door has a single open field before it, the old test */
  for (int pass = 0; pass < 2 && mask == 0; pass++) {
  g_AiConstructionDoorLenient = pass == 1;
  for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
    const uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                             FIXED_ANGLE16_MASK;
    Q12 doorX;
    Q12 doorY;
    AiConstruction_DoorForHeading(definition,heading,worldX,worldY,&doorX,&doorY);
    if (needsWayOut && !AiBaseReach_PointHasWayOut(doorX,doorY)) continue;
    /* a door onto another kept place only when there is no other */
    const int open = AiConstruction_DoorOpenness(worldX,worldY,doorX,doorY);
    if (open < 1) continue;
    if (AiConstruction_PlaceableHeadings(1u << step,armyAssetId,factionIndex,worldX,worldY) == 0) continue;
    const int breadth = AiConstruction_DoorBreadth(worldX,worldY,doorX,doorY);
    const int openness = open + 2 * breadth +
        (AiConstruction_DoorFacesVitalSite(factionIndex,AiConstruction_VitalSlot(armyAssetId),worldX,worldY,doorX,doorY) ? 0 : 100);
    if (openness < bestOpenness) continue;
    if (openness > bestOpenness) mask = 0;
    bestOpenness = openness;
    mask |= 1u << step;
    if (outBreadth != nullptr) *outBreadth = breadth;
  }
  }
  g_AiConstructionDoorLenient = false;
  return mask;
}

/* a place whose door has a narrow front counts as up to twelve fields farther away */
static int64_t AiConstruction_NarrowDoorDetour(int breadth)
{
  static constexpr int ENOUGH = 24;
  return breadth >= ENOUGH ? 0 : (int64_t)(ENOUGH - breadth) * Q12_ONE / 2;
}

/* What an own building costs when it is pulled down for a factory; 0: it stays. */
static int AiConstruction_ClearCost(uint32_t armyAssetId)
{
  if (armyAssetId >= 380 && armyAssetId <= 382) return 1;  /* walls */
  if (armyAssetId >= 340 && armyAssetId < 380) return 3;   /* towers */
  if (armyAssetId == 331 || armyAssetId == 333) return 3;  /* silo, tank */
  if (armyAssetId >= 320 && armyAssetId <= 323) return 6;  /* laboratories */
  if (armyAssetId == 310 && AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305) >= 2) {
    return 10; /* a power plant that is not the only one: it finds another place more easily than a factory */
  }
  return 0;
}

/* The own buildings that keep the asset from standing on a cell the ground and the supply reach would allow. Returns
   the cost of pulling them down, 0 when nothing stands there but units, -1 when the cell is out of the question. */
static int AiConstruction_ClearingCost(ModelDefinition *definition,FactionRuntimeIndex factionIndex,
                                       const FieldGridCell *cell,WorldRuntimeContext *worldRuntime,
                                       std::vector<ModelRuntimeSlot *> *outInTheWay)
{
  const int contactKind = definition->placementContactKindIndex;
  Q12 height;
  (*g_FieldGridInterpolationCallbacks5.callbacks[contactKind])(cell->worldY,cell->worldX,worldRuntime->fieldGrid,&height);
  bool supported = false;
  int cost = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    const ModelDefinition *own = structure->definitionOrSavedId.runtimeDefinition;
    const auto &place = structure->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
    const int64_t distance = AiImproved_DistanceSquaredQ12(cell->worldX,cell->worldY,place.x,place.y);
    const bool going = Any((structure->classState).stateFlags &
                           (ARMY_MODEL_STATE_DISMANTLING | ARMY_MODEL_STATE_DISMANTLED | ARMY_RUNTIME_FLAG_DESTROYED));
    if (own->supportRadius != 0 && !going) {
      const int64_t reach = (int64_t)own->supportRadius + definition->placementFlags;
      if (distance <= reach * reach) supported = true;
    }
    const int64_t touch = (int64_t)own->footprintRadius + definition->footprintRadius;
    if (own->footprintRadius != 0 && distance <= touch * touch) {
      const int one = AiConstruction_ClearCost((uint32_t)g_AiWorkspace00Structures[i].armyAssetId);
      if (one == 0) return -1;
      if (!going) {
        cost += one;
        if (outInTheWay != nullptr) outInTheWay->push_back(structure);
      }
    }
    else if (own->runtimeClassId == MODEL_RUNTIME_CLASS_13 &&
             ArmyPlacementCandidate_TestModelAnchorDistance(definition->footprintRadius,cell->worldY,cell->worldX,structure)) {
      return -1;
    }
  }
  if (!supported ||
      FieldGrid_TestWorldPointBlocked(factionIndex,cell->worldY,cell->worldX,worldRuntime->fieldGrid) ||
      g_TerrainClassPlacementAndOverlayCallbacks10.placementTests[contactKind]
          (definition->footprintRadius,height,cell->worldY,cell->worldX,worldRuntime->fieldGrid)) {
    return -1;
  }
  if (definition->runtimeClassId != MODEL_RUNTIME_CLASS_13) {
    return cost;
  }
  /* the door point of a factory, with the heading that costs the least */
  static constexpr int HEADINGS = 8;
  int bestDoorCost = -1;
  Q12 bestDoorX = 0;
  Q12 bestDoorY = 0;
  const auto doorCost = [&](Q12 doorX,Q12 doorY,bool collect) {
    int sum = 0;
    for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
      ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
      if (structure == nullptr || structure->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
      const ModelDefinition *own = structure->definitionOrSavedId.runtimeDefinition;
      const auto &place = structure->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
      const int64_t touch = (int64_t)own->footprintRadius + ARMY_PLACEMENT_ANCHOR_CLEARANCE_Q12;
      if (own->footprintRadius == 0 ||
          AiImproved_DistanceSquaredQ12(doorX,doorY,place.x,place.y) > touch * touch) continue;
      const int one = AiConstruction_ClearCost((uint32_t)g_AiWorkspace00Structures[i].armyAssetId);
      if (one == 0) return -1;
      sum += one;
      if (collect && std::find(outInTheWay->begin(),outInTheWay->end(),structure) == outInTheWay->end()) {
        outInTheWay->push_back(structure);
      }
    }
    return sum;
  };
  for (int step = 0; step < HEADINGS; step++) {
    Q12 doorX;
    Q12 doorY;
    AiConstruction_DoorForHeading(definition,(uint32_t)(step * FIXED_ANGLE16_FULL_TURN / HEADINGS) & FIXED_ANGLE16_MASK,
                                  cell->worldX,cell->worldY,&doorX,&doorY);
    if (g_TerrainClassPlacementAndOverlayCallbacks10.placementTests[contactKind]
            (ARMY_PLACEMENT_ANCHOR_CLEARANCE_Q12,height,doorY,doorX,worldRuntime->fieldGrid)) continue;
    const int one = doorCost(doorX,doorY,false);
    if (one < 0 || (bestDoorCost >= 0 && one >= bestDoorCost)) continue;
    bestDoorCost = one;
    bestDoorX = doorX;
    bestDoorY = doorY;
  }
  if (bestDoorCost < 0) {
    return -1;
  }
  if (outInTheWay != nullptr) {
    doorCost(bestDoorX,bestDoorY,true);
  }
  return cost + bestDoorCost;
}

/* Keeps the places of the first light and the first heavy factory free (s_AiConstructionVitalSite): the cell nearest
   to the headquarters where the factory can stand with a way out. Looked for again every 30 seconds while there is
   none. */
/* A search over the whole field looks at the nearest cells first and tests at most this many of them closely in one
   planning step; the next one goes on where it stopped. Testing them all took up to two seconds in one step late in a
   mission of level 8 (Nimm 2, 3, 29.12.2026). */
static constexpr int AI_CONSTRUCTION_CLOSE_TESTS = 40;

static void AiConstruction_KeepVitalSites(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_PLACING ||
      !AiImproved_IsAiFaction(factionIndex) || factionIndex < 1 || factionIndex > 7 ||
      worldRuntime->fieldGrid == nullptr) {
    return;
  }
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  const auto count = [](PckArmyAssetIdCatalog id) { return AiPrimaryWorkspace_CountAssignedEntriesById(id); };
  for (int slot = 0; slot < 3; slot++) {
    AiConstructionVitalSite &site = s_AiConstructionVitalSite[factionIndex][slot];
    if (now < site.searchTick || now < site.clearTick) site = AiConstructionVitalSite{}; /* a new session */
    const bool stands = slot == 2 ? count(ARM_0310_BUILDING_MDL0305) >= 3 : slot == 0 ? count(ARM_0301_BUILDING_MDL0318) != 0 :
        count(ARM_0302_BUILDING_MDL0300) + count(ARM_0303_BUILDING_MDL0316) + count(ARM_0304_BUILDING_MDL0324) >= AiConstruction_HeavyFactoryPlaces();
    if (stands || g_AiWorkspaceOwnedAsset300Runtime == nullptr) {
      site.radius = 0;
      site.resume = 0;
      continue;
    }
    /* the first power plant finds no place: it comes before the heavy factory, which gives its place up (Massiver Angriff,
       faction 5, levels 3 and 4: the light factory stood without energy all game beside the free place) */
    if (slot == 1 && count(ARM_0310_BUILDING_MDL0305) == 0 && AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0310_BUILDING_MDL0305) &&
        AiConstruction_WaitedVeryLong(factionIndex,ARM_0310_BUILDING_MDL0305,30)) {
      if (site.radius != 0) {
        AiImproved_Log("Partei %d: das erste Kraftwerk findet keinen Platz, der Platz %d/%d der schweren Fabrik wird frei",
                       (int)factionIndex,site.worldX / Q12_ONE,site.worldY / Q12_ONE);
      }
      site.radius = 0;
      site.resume = 0;
      continue;
    }
    const PckArmyAssetIdCatalog asset = slot == 0 ? ARM_0301_BUILDING_MDL0318 :
                                        slot == 1 ? ARM_0302_BUILDING_MDL0300 : ARM_0310_BUILDING_MDL0305;
    ModelDefinition *definition = AiConstruction_AssetDefinition(asset);
    if (slot == 2 && definition != nullptr && site.radius != 0 && now - site.searchTick >= 30u * 20u &&
        AiConstruction_ClearingCost(definition,factionIndex,site.cell,worldRuntime,nullptr) != 0) {
      site.radius = 0; /* a building stands there meanwhile */
    }
    const bool narrow = slot < 2 && site.radius != 0 && site.cleared == 0 && site.breadth < AI_CONSTRUCTION_VITAL_BREADTH;
    if (definition == nullptr || (site.radius != 0 && !narrow) || (site.resume == 0 && site.searchTick != 0 && now - site.searchTick < 30u * 20u)) {
      continue;
    }
    site.searchTick = now;
    const auto &base = g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
    FieldGridAsset *grid = worldRuntime->fieldGrid;
    FieldGridCell *cell = grid->cells;
    int64_t bestDistance = INT64_MAX;
    FieldGridCell *best = nullptr;
    int bestBreadth = 0;
    static std::vector<std::pair<int64_t,uint32_t>> byDistance;
    byDistance.clear();
    for (uint32_t c = 0; c < grid->gridWidth * grid->gridHeight; c++, cell++) {
      const int64_t distance = FixedMath_Length2(cell->worldX - (int32_t)base.x,cell->worldY - (int32_t)base.y);
      if (distance <= 20 * (int64_t)Q12_ONE) byDistance.emplace_back(distance,c);
    }
    std::sort(byDistance.begin(),byDistance.end());
    int closeTests = 0;
    uint32_t at = site.resume < byDistance.size() ? site.resume : 0;
    site.resume = 0;
    for (; at < byDistance.size(); at++) {
      const int64_t distance = byDistance[at].first;
      if (distance >= bestDistance) break;
      if (closeTests >= AI_CONSTRUCTION_CLOSE_TESTS) {
        if (best == nullptr) site.resume = at;
        break;
      }
      cell = grid->cells + byDistance[at].second;
      if (Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK) ||
          !AiImproved_InOwnLand(factionIndex,cell->worldX,cell->worldY) ||
          !AiConstruction_KeepsDepositsFree(asset,cell->worldX,cell->worldY,1) ||
          !AiConstruction_CanPlaceOnCell(cell,asset,factionIndex,worldRuntime)) continue;
      bool keepsGround = true;
      int breadth = AI_CONSTRUCTION_DOOR_BROAD;
      closeTests++;
      if (AiConstruction_LastResortDoorMask(asset,factionIndex,cell->worldX,cell->worldY,&keepsGround,true,&breadth) == 0 ||
          !keepsGround) continue;
      const int64_t whole = distance + AiConstruction_NarrowDoorDetour(breadth);
      if (whole >= bestDistance) continue;
      bestDistance = whole;
      best = cell;
      bestBreadth = breadth;
    }
    if (best != nullptr && (!narrow || bestBreadth > site.breadth)) {
      site.cell = best;
      site.breadth = bestBreadth;
      site.worldX = site.cell->worldX;
      site.worldY = site.cell->worldY;
      site.radius = definition->footprintRadius;
      AiImproved_Log("Partei %d: haelt den Platz %d/%d fuer %s frei",(int)factionIndex,
                     site.worldX / Q12_ONE,site.worldY / Q12_ONE,slot == 0 ? "die erste leichte Fabrik" :
                     slot == 1 ? "die naechste schwere Fabrik" : "das naechste Kraftwerk");
    }
    else if (slot == 0 && site.radius == 0 && site.resume == 0) {
      /* nothing left for the first light factory: the places kept for the others go first */
      for (int other = 1; other < 3; other++) {
        AiConstructionVitalSite &later = s_AiConstructionVitalSite[factionIndex][other];
        if (later.radius == 0) continue;
        AiImproved_Log("Partei %d: die erste leichte Fabrik findet keinen Platz, der freigehaltene Platz %d/%d wird frei",
                       (int)factionIndex,later.worldX / Q12_ONE,later.worldY / Q12_ONE);
        later.radius = 0;
        later.resume = 0;
        later.searchTick = now;
        site.searchTick = 0; /* again in the next step */
        break;
      }
    }
  }
}

/* Own units parked on the place drive off, away from its middle. */
static void AiConstruction_SendUnitsOffSite(AiConstructionVitalSite &site,FactionRuntimeIndex factionIndex)
{
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  if (site.sendTick != 0 && now >= site.sendTick && now - site.sendTick < 10u * 20u) {
    return;
  }
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *model = g_AiWorkspace01Units[i].modelRuntime;
    if (model == nullptr || model->rootModelNodeOrSavedOffset.modelNode == nullptr) continue;
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    const ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
    if (army == nullptr || definition->accelerationPerTick == 0 || definition->targetClassIndex == 5 ||
        Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED)) continue;
    const auto &place = model->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
    const int64_t reach = site.radius + definition->footprintRadius + Q12_ONE / 4;
    if (AiImproved_DistanceSquaredQ12(place.x,place.y,site.worldX,site.worldY) > reach * reach) continue;
    int64_t dx = (int64_t)place.x - site.worldX;
    int64_t dy = (int64_t)place.y - site.worldY;
    if (dx == 0 && dy == 0) dx = 1;
    const int64_t length = std::max<int64_t>(1,(dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy));
    const int64_t away = 2 * reach + 2 * (int64_t)Q12_ONE;
    army->aiUnitState = AI_UNIT_COMMANDED_STATE;
    ArmyRuntime_StartRoutedMoveCommand((Q12)(site.worldY + dy * away / length),(Q12)(site.worldX + dx * away / length),
                                       reinterpret_cast<ArmyMovementRuntime *>(army)); /* the army slot as its movement view, as in units.cpp */
    site.sendTick = now;
  }
}

/* The first light or heavy factory goes to the place kept for it. */
static bool AiConstruction_PlaceOnVitalSite(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                            WorldRuntimeContext *worldRuntime)
{
  const int slot = AiConstruction_VitalSlot(armyAssetId);
  if (slot < 0 || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  AiConstructionVitalSite &site = s_AiConstructionVitalSite[factionIndex][slot];
  if (site.radius != 0 && site.cell != nullptr) {
    AiConstruction_SendUnitsOffSite(site,factionIndex);
  }
  if (site.radius == 0 || site.cell == nullptr ||
      !AiConstruction_CanPlaceOnCell(site.cell,armyAssetId,factionIndex,worldRuntime)) {
    return false;
  }
  bool keepsGround = true;
  int breadth = AI_CONSTRUCTION_DOOR_BROAD;
  uint32_t mask = AiConstruction_LastResortDoorMask(armyAssetId,factionIndex,site.worldX,site.worldY,&keepsGround,true,
                                                    &breadth);
  if (slot < 2 && mask != 0 && site.cleared == 0 && breadth < AI_CONSTRUCTION_VITAL_BREADTH &&
      !AiConstruction_WaitedVeryLong(factionIndex,armyAssetId,90)) {
    site.breadth = breadth; /* its door would open into a slit: a minute and a half for a better place */
    return false;
  }
  if (mask == 0 && site.cleared != 0 && (slot != 1 || AiConstruction_HeavyFactoriesStanding() == 0)) {
    /* room was made here: the factory goes up in any case, and AiBaseReach_FreeShutIn opens its door */
    mask = AiConstruction_LastResortDoorMask(armyAssetId,factionIndex,site.worldX,site.worldY,&keepsGround,false);
  }
  if (mask == 0 || (mask == UINT32_MAX && !keepsGround)) {
    AiImproved_Log("Partei %d: der freigehaltene Platz %d/%d fuer ARM %u hat keine Ausfahrt mehr, sucht neu",(int)factionIndex,
                   site.worldX / Q12_ONE,site.worldY / Q12_ONE,(unsigned)armyAssetId);
    site.radius = 0; /* built up: looked for again, at once, before another building takes what is left (Massiver
                        Angriff, faction 5, level 7: two power plants stood where the light factory still fitted) */
    if (slot == 0) {
      site.searchTick = 0;
      site.resume = 0;
    }
    return false;
  }
  AiConstruction_StrictPlaceFound(factionIndex,armyAssetId);
  g_AiConstructionDoorHeadingMask = mask == UINT32_MAX ? 0 : mask;
  AiConstructionPlanner_CreatePlacedAsset(site.cell,armyAssetId,factionIndex,worldRuntime);
  g_AiConstructionDoorHeadingMask = 0;
  site.radius = 0;
  return true;
}

/* A first factory that waited four minutes and finds no place at all: the walls, towers, stores or laboratories that
   are the cheapest to give up make room for it (dismantled, Xenite refunded), and the place is kept for the factory.
   At most every two minutes and three times. */
/* A heavy factory is not worth the way out of the factory that stands: with the light one shut in, the faction had one
   working factory as before and its vehicles in a pocket (Massiver Angriff, level 10, faction 5; 31.12.2026). */
static bool AiConstruction_MayShutInOthers(PckArmyAssetIdCatalog armyAssetId)
{
  return !(armyAssetId >= ARM_0302_BUILDING_MDL0300 && armyAssetId <= ARM_0304_BUILDING_MDL0324 &&
           AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0301_BUILDING_MDL0318) != 0);
}

static void AiConstruction_MakeRoomForVital(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                            WorldRuntimeContext *worldRuntime)
{
  const int slot = AiConstruction_VitalSlot(armyAssetId);
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (slot < 0 || definition == nullptr || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiConstructionVitalSite &site = s_AiConstructionVitalSite[factionIndex][slot];
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  if (slot == 1 && AiImproved_Level() < AI_IMPROVED_LEVEL_INFERNO && AiConstruction_HeavyFactoriesStanding() != 0) {
    return; /* below level 8 only the first heavy factory is worth other buildings */
  }
  if (site.cleared >= 3 || (site.clearTick != 0 && now - site.clearTick < 120u * 20u)) {
    return;
  }
  const auto &base = g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform.translation;
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  FieldGridCell *cell = grid->cells;
  FieldGridCell *best = nullptr;
  int64_t bestScore = INT64_MAX;
  for (uint32_t c = 0; c < grid->gridWidth * grid->gridHeight; c++, cell++) {
    const int64_t dx = (int64_t)cell->worldX - base.x;
    const int64_t dy = (int64_t)cell->worldY - base.y;
    const int64_t distance = ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)) / Q12_ONE;
    if (distance > 30 || distance >= bestScore ||
        Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK) ||
        !AiImproved_InOwnLand(factionIndex,cell->worldX,cell->worldY) ||
        !AiConstruction_KeepsDepositsFree(armyAssetId,cell->worldX,cell->worldY,2)) continue;
    const int cost = AiConstruction_ClearingCost(definition,factionIndex,cell,worldRuntime,nullptr);
    /* one point per field from the headquarters, eight per point of cost */
    /* 0: nothing of its own stands there, and still the search above did not take it */
    if (cost <= 0 || cost > 12 || distance + 8 * cost >= bestScore) continue;
    if (!AiConstruction_MayShutInOthers(armyAssetId)) {
      AiBaseReach_Prepare(factionIndex,AI_BASE_REACH_CLASS_CORE);
      if (!AiBaseReach_CandidateKeepsGround(cell->worldX,cell->worldY,(uint32_t)definition->footprintRadius,
                                            AI_BASE_REACH_CLASS_CORE,false)) continue;
    }
    best = cell;
    bestScore = distance + 8 * cost;
  }
  site.clearTick = now;
  if (best == nullptr) {
    AiImproved_Log("Partei %d: ARM %u findet keinen Platz, auch nicht durch Abreissen",(int)factionIndex,
                   (unsigned)armyAssetId);
    return;
  }
  std::vector<ModelRuntimeSlot *> inTheWay;
  AiConstruction_ClearingCost(definition,factionIndex,best,worldRuntime,&inTheWay);
  for (ModelRuntimeSlot *structure : inTheWay) {
    (structure->classState).stateFlags = (structure->classState).stateFlags | ARMY_MODEL_STATE_DISMANTLING;
  }
  if (!inTheWay.empty()) AiBaseReach_Invalidate();
  site.cleared++;
  site.cell = best;
  site.worldX = best->worldX;
  site.worldY = best->worldY;
  site.radius = definition->footprintRadius;
  AiImproved_Log("Partei %d: ARM %u findet keinen Platz, %d kleinere Gebaeude bei %d/%d werden dafuer abgerissen",
                 (int)factionIndex,(unsigned)armyAssetId,(int)inTheWay.size(),best->worldX / Q12_ONE,
                 best->worldY / Q12_ONE);
}

/* The middle of the faction's base: the average position of its buildings (false without any). */
static bool AiConstruction_BaseCentre(Q12 *outWorldX,Q12 *outWorldY)
{
  int64_t sumX = 0;
  int64_t sumY = 0;
  uint32_t counted = 0;
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) {
      continue;
    }
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    sumX += (node->worldTransform).translation.x;
    sumY += (node->worldTransform).translation.y;
    counted++;
  }
  if (counted == 0) {
    return false;
  }
  *outWorldX = (Q12)(sumX / (int64_t)counted);
  *outWorldY = (Q12)(sumY / (int64_t)counted);
  return true;
}

/* The heading a building is placed with (see above): the cell's own angles for everything but the producers. */
static uint32_t AiConstruction_PlacementHeading(FieldGridCell *cell,PckArmyAssetIdCatalog armyAssetId,
                                                FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  uint32_t cellHeading = (uint32_t)(uint16_t)cell->triangle0NormalAngles;
  if (!AiImproved_RepairsActive() && !AiImproved_IsActive()) {
    return cellHeading;
  }
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr) {
    return cellHeading;
  }
  ModelRuntimeClassId classId = definition->runtimeClassId;
  if (classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_22) {
    return cellHeading;
  }
  Q12 centreX;
  Q12 centreY;
  if (!AiConstruction_BaseCentre(&centreX,&centreY)) {
    return cellHeading;
  }
  uint32_t bestHeading = cellHeading;
  int64_t bestDistance = -1;
  if (AiImproved_IsActive() && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING && AiImproved_IsAiFaction(factionIndex)) {
    /* the ground with the factory on this cell: until now the doors were judged with the last cell the search had
       looked at */
    AiBaseReach_Prepare(factionIndex,AI_BASE_REACH_CLASS_CORE);
    AiBaseReach_CandidateKeepsGround(cell->worldX,cell->worldY,definition->footprintRadius,AI_BASE_REACH_CLASS_CORE,false);
  }
  const bool harbour = armyAssetId == ARM_0305_BUILDING_MDL0317 && AiImproved_IsActive() &&
                       AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING && AiImproved_IsAiFaction(factionIndex) &&
                       AiBaseReach_PrepareWater(factionIndex,cell->worldX,cell->worldY);
  /* first only headings whose door keeps away from the free deposits (the original gives up a deposit with a
     factory door within 2.0 of it), then, when none passes, any heading */
  for (int depositPass = 0; depositPass < 2 && bestDistance < 0; depositPass++) {
    for (int step = 0; step < AI_CONSTRUCTION_HEADING_STEPS; step++) {
      uint32_t heading = (uint32_t)((step * FIXED_ANGLE16_FULL_TURN) / AI_CONSTRUCTION_HEADING_STEPS) &
                         FIXED_ANGLE16_MASK;
      Q12 doorX;
      Q12 doorY;
      if (g_AiConstructionDoorHeadingMask != 0 && (g_AiConstructionDoorHeadingMask & (1u << step)) == 0) {
        continue; /* v17d: this door would not have the way out */
      }
      AiConstruction_DoorForHeading(definition,heading,cell->worldX,cell->worldY,&doorX,&doorY);
      int64_t distance = AiImproved_DistanceSquaredQ12(doorX,doorY,centreX,centreY);
      /* v17j: the most open ground ahead of the door first (AiConstruction_DoorOpenness), then the farthest from the
         middle of the base: before, "farthest from the middle" alone turned the doors to the edge of the base, where
         the slopes are */
      static const bool s_oldDoorChoice = getenv("OPEN_THANDOR_AI_OLD_DOOR") != nullptr;
      if (AiImproved_IsActive() && !s_oldDoorChoice) {
        int openness = AiConstruction_DoorOpenness(cell->worldX,cell->worldY,doorX,doorY);
        if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING) {
          openness += 2 * AiConstruction_DoorBreadth(cell->worldX,cell->worldY,doorX,doorY) +
                      AiConstruction_DoorTowardRoute((int)factionIndex,cell->worldX,cell->worldY,doorX,doorY);
        }
        if (harbour) openness = AiBaseReach_WaterAhead(cell->worldX,cell->worldY,doorX,doorY);
        distance = (int64_t)openness * ((int64_t)1 << 50) + (distance >> 8);
      }
      if (distance <= bestDistance) {
        continue;
      }
      if (depositPass == 0 &&
          (AiConstruction_DoorNearFreeDeposit(doorX,doorY) ||
           AiConstruction_DoorFacesVitalSite(factionIndex,AiConstruction_VitalSlot(armyAssetId),cell->worldX,cell->worldY,
                                             doorX,doorY))) {
        continue;
      }
      if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,heading,cell->worldY,cell->worldX,armyAssetId,factionIndex,
                                                   worldRuntime,nullptr)) {
        continue;
      }
      bestDistance = distance;
      bestHeading = heading;
    }
  }
  if (AiImproved_IsActive() && bestDistance >= 0) {
    Q12 doorX;
    Q12 doorY;
    AiConstruction_DoorForHeading(definition,bestHeading,cell->worldX,cell->worldY,&doorX,&doorY);
    if (harbour) {
      AiImproved_Log("Partei %d: Hafentor zeigt nach %d/%d, davor %d von 6 Feldern Wasser",factionIndex,doorX / Q12_ONE,
                     doorY / Q12_ONE,AiBaseReach_WaterAhead(cell->worldX,cell->worldY,doorX,doorY));
      return bestHeading;
    }
    AiImproved_Log("Partei %d: Tor von ARM %u zeigt nach %d/%d, davor %d von %d Feldern frei und eben, Breite %d von %d",factionIndex,
                   (uint32_t)armyAssetId,doorX / Q12_ONE,doorY / Q12_ONE,
                   AiConstruction_DoorOpenness(cell->worldX,cell->worldY,doorX,doorY),AI_CONSTRUCTION_DOOR_LOOK_UNITS,
                   AiConstruction_DoorBreadth(cell->worldX,cell->worldY,doorX,doorY),AI_CONSTRUCTION_DOOR_BROAD);
  }
  return bestHeading;
}

/* Repairs: the headquarters of a faction that has none yet (Paradis: placed after the pioneer founded the base).
   The original only tries the large base sites with the class-18 support left out, so the pioneer base that
   carries the new base did not count and the headquarters never came. Here every field cell within 6 world units
   of one of the faction's buildings counts, with the ordinary placement test (the pioneer base supports it), the
   nearest one to the faction's buildings first, as long as the region around it is reachable. */
static bool AiConstructionPlanner_PlaceFirstHeadquarters(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                                         WorldRuntimeContext *worldRuntime,uint32_t radiusMetric)
{
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  if (grid == nullptr) {
    return false;
  }
  const int64_t reach = 6 * (int64_t)Q12_ONE;
  FieldGridCell *bestCell = nullptr;
  int64_t bestDistance = INT64_MAX;
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  /* first only cells that leave the free deposits their extractor (a base founded on Xenite keeps its Tritium
     deposit), then, when the spot is too narrow for that, every cell as before */
  for (int depositPass = 0; depositPass < 2 && bestCell == nullptr; depositPass++) {
  FieldGridCell *cell = grid->cells;
  for (uint32_t c = 0; c < cellCount; c++, cell++) {
    int64_t nearest = INT64_MAX;
    AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
    for (uint32_t k = 0; k < g_AiWorkspace00Count; k++, entry++) {
      ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
      if (structure == nullptr) continue;
      ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
      int64_t dx = (int64_t)cell->worldX - (node->worldTransform).translation.x;
      int64_t dy = (int64_t)cell->worldY - (node->worldTransform).translation.y;
      if (dx > reach || dx < -reach || dy > reach || dy < -reach) continue;
      int64_t distance = dx * dx + dy * dy;
      if (distance < nearest) nearest = distance;
    }
    if (nearest > reach * reach || nearest >= bestDistance) continue;
    if (Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
    if (depositPass == 0 && !AiConstruction_KeepsDepositsFree(armyAssetId,cell->worldX,cell->worldY,1)) continue;
    if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(0,0,(uint32_t)(uint16_t)cell->triangle0NormalAngles,cell->worldY,
                                                 cell->worldX,armyAssetId,factionIndex,worldRuntime,nullptr)) continue;
    if (AiConstruction_RingFallsApart(radiusMetric,cell->worldX,cell->worldY)) continue;
    bestDistance = nearest;
    bestCell = cell;
  }
  }
  if (bestCell == nullptr) {
    return false;
  }
  AiImproved_Log("Partei %d: setzt das Hauptquartier bei %d/%d",factionIndex,bestCell->worldX / Q12_ONE,
                 bestCell->worldY / Q12_ONE);
  AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
  return true;
}

static void AiConstruction_RebuildDepositTaken(WorldRuntimeContext *worldRuntime);
static bool AiConstruction_DepositCellTaken(const FieldGridCell *cell,WorldRuntimeContext *worldRuntime);

/* The deposit cell for a resource extractor (ARM 330 / 332) next to one of the faction's pioneer vehicles that
   stands still: the cell nearest to the pioneer, within its support radius, where the ordinary placement test
   passes. nullptr when there is none. */
/* A mine or pump must not close the base's way out either. Nothing asked that until 31.12.2026: on Massiver Angriff,
   level 10, the first pump of faction 5 went onto the deposit in the only pass out of its base (46/-4), and 15 vehicles
   and the factory's door were shut in for the rest of the game (Jan: "schachtelt der sich zu ... blockieren grosse
   Fahrzeuge"). */
static bool AiConstruction_ExtractorKeepsWayOut(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                                const FieldGridCell *cell)
{
  uint32_t doorMask = 0;
  /* a pioneer that waits beside the deposit turns into a pioneer base where it stands, which then closes ground too */
  for (uint32_t u = 0; u < g_AiWorkspace01Count; u++) {
    ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[u].modelRuntime;
    if (unitModel == nullptr) continue;
    ModelDefinition *unitDefinition = unitModel->definitionOrSavedId.runtimeDefinition;
    if (unitDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_18 || unitDefinition->supportRadius <= 0) continue;
    ArmyRuntimeSlot *pioneer = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    ModelDefinition *baseDefinition = AiConstruction_AssetDefinition((PckArmyAssetIdCatalog)unitDefinition->classParameterC0);
    if (pioneer == nullptr || pioneer->modelNodeRuntime == nullptr || baseDefinition == nullptr) continue;
    const auto &place = pioneer->modelNodeRuntime->worldTransform.translation;
    const int64_t dx = (int64_t)cell->worldX - place.x;
    const int64_t dy = (int64_t)cell->worldY - place.y;
    const int64_t reach = (int64_t)unitDefinition->supportRadius + Q12_ONE;
    if (dx * dx + dy * dy > reach * reach) continue;
    AiBaseReach_SetCompanion(place.x,place.y,(uint32_t)baseDefinition->footprintRadius);
    break;
  }
  const bool keeps = AiConstruction_KeepsWayOut(armyAssetId,factionIndex,cell->worldX,cell->worldY,false,&doorMask,false);
  AiBaseReach_SetCompanion(0,0,0);
  return keeps;
}

bool AiConstruction_PioneerPlaceKeepsWayOut(PckArmyAssetIdCatalog pioneerBaseAssetId,FactionRuntimeIndex factionIndex,
                                            Q12 worldX,Q12 worldY)
{
  uint32_t doorMask = 0;
  return !AiImproved_IsActive() ||
         AiConstruction_KeepsWayOut(pioneerBaseAssetId,factionIndex,worldX,worldY,false,&doorMask,false);
}

bool AiConstruction_FindPioneerPlace(PckArmyAssetIdCatalog pioneerBaseAssetId,FactionRuntimeIndex factionIndex,
                                     Q12 siteX,Q12 siteY,Q12 unitX,Q12 unitY,const FieldGridAsset *grid,Q12 *outX,Q12 *outY)
{
  if (grid == nullptr) return false;
  const int64_t nearSquared = (int64_t)AI_IMPROVED_PIONEER_TOO_CLOSE_Q12 * AI_IMPROVED_PIONEER_TOO_CLOSE_Q12;
  const int64_t farSquared = 3 * (int64_t)Q12_ONE * 3 * (int64_t)Q12_ONE;
  std::vector<std::pair<int64_t,uint32_t>> cells;
  const uint32_t count = grid->gridWidth * grid->gridHeight;
  for (uint32_t c = 0; c < count; c++) {
    const FieldGridCell &cell = grid->cells[c];
    const int64_t dx = (int64_t)cell.worldX - siteX;
    const int64_t dy = (int64_t)cell.worldY - siteY;
    const int64_t distance = dx * dx + dy * dy;
    if (distance < nearSquared || distance > farSquared) continue;
    const int64_t ux = (int64_t)cell.worldX - unitX;
    const int64_t uy = (int64_t)cell.worldY - unitY;
    cells.emplace_back(ux * ux + uy * uy,c);
  }
  std::sort(cells.begin(),cells.end());
  for (const auto &entry : cells) {
    const FieldGridCell &cell = grid->cells[entry.second];
    if (!AiConstruction_PioneerPlaceKeepsWayOut(pioneerBaseAssetId,factionIndex,cell.worldX,cell.worldY)) continue;
    /* the pioneer must get there: the point itself is open ground with the way out (without the candidate) */
    if (!AiBaseReach_Prepare(factionIndex,AI_BASE_REACH_CLASS_CORE) ||
        !AiBaseReach_PointIsOpen(cell.worldX,cell.worldY)) continue;
    *outX = cell.worldX;
    *outY = cell.worldY;
    return true;
  }
  return false;
}

/* The faction's first source is worth a narrow base, any further one is not; with endless resources (level 10) no pump
   is worth it. */
static bool AiConstruction_ExtractorMayCloseWayOut(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex)
{
  return AiPrimaryWorkspace_CountAssignedEntriesById(armyAssetId) == 0 &&
         !(armyAssetId == ARM_0332_BUILDING_MDL0302 && AiImproved_EndlessResources((int)factionIndex));
}

static FieldGridCell *AiConstructionPlanner_FindExtractorCellNextToPioneer
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_BaseRepairsActive() || !AiImproved_IsAiFaction(factionIndex) || worldRuntime->fieldGrid == nullptr) {
    return nullptr;
  }
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  if (AiImproved_IsActive()) AiConstruction_RebuildDepositTaken(worldRuntime);
  AiRuntimeWorkspaceEntry *unitEntry = g_AiWorkspace01Units;
  for (uint32_t u = 0; u < g_AiWorkspace01Count; u++, unitEntry++) {
    ModelRuntimeSlot *unitModel = unitEntry->modelRuntime;
    if (unitModel == nullptr) continue;
    ModelDefinition *unitDefinition = unitModel->definitionOrSavedId.runtimeDefinition;
    if (unitDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_18 || unitDefinition->supportRadius <= 0) continue;
    ArmyRuntimeSlot *pioneer = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (pioneer == nullptr || pioneer->modelNodeRuntime == nullptr ||
        Any(pioneer->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) continue;
    Q12 pioneerX = (pioneer->modelNodeRuntime->worldTransform).translation.x;
    Q12 pioneerY = (pioneer->modelNodeRuntime->worldTransform).translation.y;
    int64_t reach = unitDefinition->supportRadius;
    FieldGridCell *bestCell = nullptr;
    int64_t bestDistance = INT64_MAX;
    FieldGridCell *cell = grid->cells;
    uint32_t cellCount = grid->gridWidth * grid->gridHeight;
    for (uint32_t c = 0; c < cellCount; c++, cell++) {
      if (!Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
      if (AiImproved_IsActive() && AiConstruction_DepositCellTaken(cell,worldRuntime)) continue; /* v17h */
      int64_t dx = (int64_t)cell->worldX - pioneerX;
      int64_t dy = (int64_t)cell->worldY - pioneerY;
      if (dx > reach || dx < -reach || dy > reach || dy < -reach) continue;
      int64_t distance = dx * dx + dy * dy;
      if (distance > reach * reach || distance >= bestDistance) continue;
      if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(0,0,(uint32_t)(uint16_t)cell->triangle0NormalAngles,cell->worldY,
                                                   cell->worldX,armyAssetId,factionIndex,worldRuntime,nullptr)) continue;
      if (!AiConstruction_ExtractorKeepsWayOut(armyAssetId,factionIndex,cell)) continue;
      bestDistance = distance;
      bestCell = cell;
    }
    if (bestCell != nullptr) {
      return bestCell;
    }
  }
  return nullptr;
}

bool AiConstructionPlanner_ExtractorFitsNextToPioneer(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                                      WorldRuntimeContext *worldRuntime)
{
  return AiConstructionPlanner_FindExtractorCellNextToPioneer(armyAssetId,factionIndex,worldRuntime) != nullptr;
}

/* Repairs: a pending resource extractor (ARM 330 / 332) for which no workspace-08 site passes the placement test
   goes onto a deposit cell next to one of the faction's pioneer vehicles that stands still
   (AiConstructionPlanner_FindExtractorCellNextToPioneer). The workspace sites are one cell per deposit, picked
   without the terrain test, so on a slope the pioneer waited beside a deposit whose site the mine could not take
   while the cells around it could (a player puts the mine there). This is what founds the base of a faction that
   starts with nothing but a pioneer (Paradis). */
static bool AiConstructionPlanner_PlaceExtractorNextToPioneer
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  FieldGridCell *bestCell = AiConstructionPlanner_FindExtractorCellNextToPioneer(armyAssetId,factionIndex,worldRuntime);
  if (bestCell != nullptr) {
    AiImproved_Log("Partei %d: setzt %s (ARM %u) neben den Pionier bei %d/%d",factionIndex,
                   armyAssetId == ARM_0330_BUILDING_MDL0303 ? "Bergwerk" : "Pumpe",(unsigned)armyAssetId,
                   bestCell->worldX / Q12_ONE,bestCell->worldY / Q12_ONE);
    AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
    return true;
  }
  return false;
}

/* v17h: one extractor per deposit. A deposit is a connected group of resource cells of one kind (six neighbours on
   the skewed field grid); it counts as taken when an extractor of that kind - of any faction - stands within 1.6
   units of one of its cells. Until 17g the improved AI took two extractors as being on different deposits from 4
   units apart (v17f, so that two touching fields of Massiver Angriff both got one), and on bigger fields two mines
   stood on one deposit (the user's games of 16.11.2026 on the AI maps; Mittelpunkt: the pioneer of faction 1 went to
   a "second deposit" at 80/-33, two units from 80/-31). Computed afresh for every query: a few thousand cells. */
static std::vector<uint8_t> s_AiDepositTaken;
static std::vector<int32_t> s_AiDepositQueue;

/* Marks the deposit (connected cells of the kind) within 1.6 units of ex/ey as taken. */
static void AiConstruction_MarkDepositAround(FieldGridAsset *grid,Q12 ex,Q12 ey,FieldCellPackedFlagsAndMaterial kindBit)
{
  const int width = (int)grid->gridWidth;
  const int height = (int)grid->gridHeight;
  const uint32_t cellCount = (uint32_t)(width * height);
  const int64_t near = 8 * (int64_t)Q12_ONE / 5;
  s_AiDepositQueue.clear();
  for (uint32_t c = 0; c < cellCount; c++) {
    const FieldGridCell *cell = &grid->cells[c];
    if (!Any(cell->flagsAndMaterial & kindBit) || s_AiDepositTaken[c] != 0) continue;
    const int64_t dx = (int64_t)cell->worldX - ex;
    const int64_t dy = (int64_t)cell->worldY - ey;
    if (dx * dx + dy * dy > near * near) continue;
    s_AiDepositTaken[c] = 1;
    s_AiDepositQueue.push_back((int32_t)c);
  }
  for (size_t q = 0; q < s_AiDepositQueue.size(); q++) {
    const int c = s_AiDepositQueue[q];
    const int col = c % width;
    const int row = c / width;
    static const int8_t step[6][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,-1},{-1,1}};
    for (const auto &d : step) {
      const int nc = col + d[0];
      const int nr = row + d[1];
      if (nc < 0 || nr < 0 || nc >= width || nr >= height) continue;
      const uint32_t n = (uint32_t)(nr * width + nc);
      if (s_AiDepositTaken[n] != 0 || !Any(grid->cells[n].flagsAndMaterial & kindBit)) continue;
      s_AiDepositTaken[n] = 1;
      s_AiDepositQueue.push_back((int32_t)n);
    }
  }
}

static void AiConstruction_RebuildDepositTaken(WorldRuntimeContext *worldRuntime)
{
  FieldGridAsset *grid = worldRuntime != nullptr ? worldRuntime->fieldGrid : nullptr;
  s_AiDepositTaken.clear();
  if (grid == nullptr) return;
  const uint32_t cellCount = (uint32_t)(grid->gridWidth * grid->gridHeight);
  s_AiDepositTaken.assign(cellCount,0);
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (army == nullptr || model != army->modelRuntimeOrSavedOffset.modelRuntime) continue;
    const uint32_t id = (uint32_t)army->armyAssetId;
    if (id != (uint32_t)ARM_0330_BUILDING_MDL0303 && id != (uint32_t)ARM_0332_BUILDING_MDL0302) continue;
    if (Any(model->classState.stateFlags & (ARMY_RUNTIME_FLAG_DESTROYED | ARMY_MODEL_STATE_DISMANTLED))) continue;
    ModelRuntimeNode *root = model->rootModelNodeOrSavedOffset.modelNode;
    if (root == nullptr) continue;
    const Q12 ex = (root->worldTransform).translation.x;
    const Q12 ey = (root->worldTransform).translation.y;
    const auto kindBit = id == (uint32_t)ARM_0330_BUILDING_MDL0303 ? FIELD_CELL_XENITE_SUPPORT : FIELD_CELL_TRITIUM_SUPPORT;
    AiConstruction_MarkDepositAround(grid,ex,ey,kindBit);
  }
}

static bool AiConstruction_DepositCellTaken(const FieldGridCell *cell,WorldRuntimeContext *worldRuntime)
{
  FieldGridAsset *grid = worldRuntime != nullptr ? worldRuntime->fieldGrid : nullptr;
  if (grid == nullptr || cell == nullptr || s_AiDepositTaken.size() != (size_t)(grid->gridWidth * grid->gridHeight)) {
    return false;
  }
  const ptrdiff_t index = cell - grid->cells;
  return index >= 0 && (size_t)index < s_AiDepositTaken.size() && s_AiDepositTaken[(size_t)index] != 0;
}

bool AiConstructionPlanner_DepositTaken(const FieldGridCell *cell,WorldRuntimeContext *worldRuntime)
{
  AiConstruction_RebuildDepositTaken(worldRuntime);
  return AiConstruction_DepositCellTaken(cell,worldRuntime);
}

/* v17f: a smaller "same deposit" distance than the original's (see AiConstructionPlanner_FindExtractorCellInZone) */
static constexpr int64_t AI_CONSTRUCTION_EXTRACTOR_SEPARATION_Q12 = 4 * (int64_t)Q12_ONE;
/* test aid: why the last zone search found no cell (deposit cells, unseen, taken, too far, foreign, not placeable) */
static uint32_t g_AiConstructionExtractorReasons[6];

/* v17: the deposit cell for an extractor within reach of the faction's buildings (see
   AiConstructionPlanner_ExtractorFitsInZone): a resource cell of the extractor's kind on ground the faction has
   explored, outside foreign territory, within 8 world units of one of its buildings, not on a deposit that already
   carries an extractor of this kind, where the ordinary placement test passes - the one nearest to the faction's
   buildings. nullptr when there is none. */
static FieldGridCell *AiConstructionPlanner_FindExtractorCellInZone
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if ((!AiImproved_RepairsActive() && !AiImproved_IsActive()) || !AiImproved_IsAiFaction(factionIndex) ||
      worldRuntime->fieldGrid == nullptr || g_AiKnowledgeData == nullptr) {
    return nullptr;
  }
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  const bool xenite = armyAssetId == ARM_0330_BUILDING_MDL0303;
  const int64_t reach = 8 * (int64_t)Q12_ONE;
  int64_t separation = (int64_t)(g_AiKnowledgeData->parameters).terrainFeatureMinimumAxisSeparationQ12;
  /* v17f: the original counts every deposit cell within 8 fields on both axes of an own extractor as the same
     deposit (KI.DAT p50). On Massiver Angriff two fields often touch (faction 3: Xenite at 16..20/-13..-15 and
     14..18/-17..-20), and the second one never got its mine. The improved AI counts 4 fields: a field of the map
     is about five cells wide, so another extractor on the same field is still excluded. */
  if (AiImproved_IsActive() && separation > AI_CONSTRUCTION_EXTRACTOR_SEPARATION_Q12) {
    separation = AI_CONSTRUCTION_EXTRACTOR_SEPARATION_Q12;
  }
  for (int r = 0; r < 6; r++) g_AiConstructionExtractorReasons[r] = 0;
  const bool oneExtractorPerDeposit = AiImproved_IsActive();
  if (oneExtractorPerDeposit) AiConstruction_RebuildDepositTaken(worldRuntime);
  FieldGridCell *bestCell = nullptr;
  int64_t bestDistance = INT64_MAX;
  FieldGridCell *closingCell = nullptr; /* the nearest one that would close the base's way out */
  int64_t closingDistance = INT64_MAX;
  FieldGridCell *cell = grid->cells;
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  for (uint32_t c = 0; c < cellCount; c++, cell++) {
    if (!Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK) ||
        Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_SUPPORT) != xenite) continue;
    g_AiConstructionExtractorReasons[0]++;
    if ((FieldGridCell_OccupancyByte(cell,factionIndex) & FIELD_CELL_OCCUPANCY_PRESENCE_BITS) == 0) {
      g_AiConstructionExtractorReasons[1]++;
      continue;
    }
    int64_t nearest = INT64_MAX;
    bool taken = oneExtractorPerDeposit && AiConstruction_DepositCellTaken(cell,worldRuntime);
    AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
    for (uint32_t k = 0; k < g_AiWorkspace00Count && !taken; k++, entry++) {
      ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
      if (structure == nullptr) continue;
      ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
      int64_t dx = (int64_t)cell->worldX - (node->worldTransform).translation.x;
      int64_t dy = (int64_t)cell->worldY - (node->worldTransform).translation.y;
      if (dx < 0) dx = -dx;
      if (dy < 0) dy = -dy;
      if (entry->armyAssetId == armyAssetId && dx < separation && dy < separation) {
        taken = true; /* this deposit has its extractor */
        break;
      }
      if (dx > reach || dy > reach) continue;
      int64_t distance = dx * dx + dy * dy;
      if (distance < nearest) nearest = distance;
    }
    if (taken) {
      g_AiConstructionExtractorReasons[2]++;
      continue;
    }
    if (nearest > reach * reach) {
      g_AiConstructionExtractorReasons[3]++;
      continue;
    }
    if (nearest >= bestDistance) continue;
    if (AiImproved_InForeignTerritory(cell->worldX,cell->worldY)) {
      g_AiConstructionExtractorReasons[4]++;
      continue;
    }
    if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(0,0,(uint32_t)(uint16_t)cell->triangle0NormalAngles,cell->worldY,
                                                 cell->worldX,armyAssetId,factionIndex,worldRuntime,nullptr)) {
      g_AiConstructionExtractorReasons[5]++;
      continue;
    }
    if (!AiConstruction_ExtractorKeepsWayOut(armyAssetId,factionIndex,cell)) {
      if (nearest < closingDistance) {
        closingDistance = nearest;
        closingCell = cell;
      }
      continue;
    }
    bestDistance = nearest;
    bestCell = cell;
  }
  if (bestCell == nullptr && closingCell != nullptr &&
      AiConstruction_ExtractorMayCloseWayOut(armyAssetId,factionIndex)) {
    bestCell = closingCell;
  }
  return bestCell;
}

/* Test aid (OPEN_THANDOR_AI_SITE_LOG): every two minutes the deposits of the map as the planning faction sees them -
   seen or not, in another faction's territory or not, and how far from its nearest building. */
void AiConstructionPlanner_LogDeposits(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  static uint32_t s_lastMinute[8];
  static const bool s_enabled = getenv("OPEN_THANDOR_AI_SITE_LOG") != nullptr;
  if (!s_enabled || worldRuntime->fieldGrid == nullptr || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  const uint32_t minute = AiImproved_GameTicks() / (20 * 60);
  if (minute % 2 != 1 || s_lastMinute[factionIndex] == minute + 1) {
    return;
  }
  s_lastMinute[factionIndex] = minute + 1;
  for (int kind = 0; kind < 2; kind++) {
    const PckArmyAssetIdCatalog asset = kind == 0 ? ARM_0330_BUILDING_MDL0303 : ARM_0332_BUILDING_MDL0302;
    FieldGridCell *found = AiConstructionPlanner_FindExtractorCellInZone(asset,factionIndex,worldRuntime);
    AiImproved_Log("Partei %d: Platz fuer %s im Bereich: %s (Quellzellen %u, nicht gesehen %u, eigene Anlage nah %u, "
                   "zu weit %u, fremd %u, nicht bebaubar %u)",factionIndex,kind == 0 ? "Mine" : "Pumpe",
                   found != nullptr ? "ja" : "nein",g_AiConstructionExtractorReasons[0],g_AiConstructionExtractorReasons[1],
                   g_AiConstructionExtractorReasons[2],g_AiConstructionExtractorReasons[3],
                   g_AiConstructionExtractorReasons[4],g_AiConstructionExtractorReasons[5]);
  }
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  FieldGridCell *cell = grid->cells;
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  int lastX = INT32_MAX;
  int lastY = INT32_MAX;
  for (uint32_t c = 0; c < cellCount; c++, cell++) {
    if (!Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
    const int x = cell->worldX / Q12_ONE;
    const int y = cell->worldY / Q12_ONE;
    if (x == lastX && y == lastY) continue;
    lastX = x;
    lastY = y;
    const int64_t nearest = AiImproved_NearestOwnStructureManhattanQ12(cell->worldX,cell->worldY);
    if (nearest == INT64_MAX || nearest > 20 * (int64_t)Q12_ONE) continue;
    AiImproved_Log("Partei %d: Quelle %s bei %d/%d: %s, %s, %d Felder vom naechsten eigenen Gebaeude",factionIndex,
                   Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_SUPPORT) ? "Xenit" : "Tritium",x,y,
                   (FieldGridCell_OccupancyByte(cell,factionIndex) & FIELD_CELL_OCCUPANCY_PRESENCE_BITS) != 0 ?
                     "gesehen" : "nicht gesehen",
                   AiImproved_InForeignTerritory(cell->worldX,cell->worldY) ? "fremdes Gebiet" : "frei",
                   (int)(nearest / Q12_ONE));
  }
}

bool AiConstructionPlanner_ExtractorFitsInZone(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                               WorldRuntimeContext *worldRuntime)
{
  return AiConstructionPlanner_FindExtractorCellInZone(armyAssetId,factionIndex,worldRuntime) != nullptr;
}

bool AiConstructionPlanner_ExtractorSiteUsable(PckArmyAssetIdCatalog armyAssetId,const FieldGridCell *cell,
                                               FactionRuntimeIndex factionIndex)
{
  return !AiImproved_IsActive() || AiConstruction_ExtractorKeepsWayOut(armyAssetId,factionIndex,cell);
}

static bool AiConstructionPlanner_PlaceExtractorInZone
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  FieldGridCell *bestCell = AiConstructionPlanner_FindExtractorCellInZone(armyAssetId,factionIndex,worldRuntime);
  if (bestCell == nullptr) {
    return false;
  }
  AiImproved_Log("Partei %d: setzt %s (ARM %u) auf die Quelle bei %d/%d",factionIndex,
                 armyAssetId == ARM_0330_BUILDING_MDL0303 ? "Bergwerk" : "Pumpe",(unsigned)armyAssetId,
                 bestCell->worldX / Q12_ONE,bestCell->worldY / Q12_ONE);
  AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
  return true;
}

/* v17: a faction without any building does not found its base on Tritium while its Xenite mine is still to place
   and its pioneer has not looked everywhere yet. The pioneer chooses its deposit by that rule, but the pending pump
   went onto the first Tritium cell the pioneer happened to stand beside while it explored: the base was founded
   there, the 700 Xenit went into the power plant and the faction never had a mine (Kreuzgang faction 1 and Erster
   Kontakt faction 1 on 14.11.2026). */
static bool AiConstruction_PumpWouldFoundBaseTooEarly(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex)
{
  return armyAssetId == ARM_0332_BUILDING_MDL0302 && AiImproved_BaseRepairsActive() && AiImproved_IsAiFaction(factionIndex) &&
         g_AiWorkspace00Count == g_AiWorkspace04Count &&
         AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0330_BUILDING_MDL0303) &&
         !AiImproved_ExploreExhausted(factionIndex);
}

/* Builds a pending resource structure (ARM_0330/ARM_0332) of the AI faction: at the first workspace-08 site of
   this asset where the mode-0 placement test passes it creates the structure with the site's heading, rebuilds
   its model transforms, dispatches its class command, starts the removal effect of its model definition and
   removes the asset from the faction's pending list. Nothing happens when no site passes.
*/
void AiConstructionPlanner_PlaceSpecialAssetFromWorkspace
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime)

{
  FieldGridCell *workspaceRecord;
  ModelRuntimeNode *modelNodeRuntime;
  ModelRuntimeSlot *createdModelRuntime;
  ModelDefinition *createdModelDefinition;
  ArmyRuntimeSlot *createdArmy;
  int recordsRemaining;
  AiTerrainFeatureWorkspaceEntry *terrainFeatureEntry;

  if (AiConstruction_PumpWouldFoundBaseTooEarly(armyAssetId,factionIndex)) {
    return;
  }
  terrainFeatureEntry = g_AiWorkspace08TerrainFeatureSites;
  for (recordsRemaining = g_AiWorkspace08Count; recordsRemaining != 0; recordsRemaining--, terrainFeatureEntry++) {
    if (armyAssetId != terrainFeatureEntry->armyAssetId) {
      continue;
    }
    workspaceRecord = terrainFeatureEntry->cell;
    if (AiPlacement_TestWorkspaceRecordAtPoint(armyAssetId,workspaceRecord,factionIndex,worldRuntime)) {
      continue; /* placement rejected */
    }
    if (AiImproved_IsActive() && AiConstructionPlanner_DepositTaken(workspaceRecord,worldRuntime)) {
      continue; /* v17h: this deposit has its extractor */
    }
    if (AiImproved_IsActive() && !AiConstruction_ExtractorKeepsWayOut(armyAssetId,factionIndex,workspaceRecord)) {
      continue; /* the searches below find the deposit's other cells and decide about the last resort */
    }
    createdArmy = ArmyRuntime_CreateInstanceFromAsset
                      (ARMY_CREATE_UNLOCK_TECHNOLOGY,(uint32_t)(uint16_t)workspaceRecord->triangle0NormalAngles,
                       workspaceRecord->worldY,workspaceRecord->worldX,factionIndex,armyAssetId,
                       worldRuntime,nullptr);
    if (createdArmy == nullptr) {
      return;
    }
    modelNodeRuntime = createdArmy->modelNodeRuntime;
    createdModelRuntime = createdArmy->modelRuntimeOrSavedOffset.modelRuntime;
    modelNodeRuntime->tintArgb = 0;
    createdModelDefinition = createdModelRuntime->definitionOrSavedId.runtimeDefinition;
    ModelNodeRuntime_RebuildTransformsFromRoot(modelNodeRuntime);
    ArmyRuntime_DispatchClassCommand(createdArmy,worldRuntime);
    EffectRuntimePool_CreateInstanceFromDefinition
              (EFFECT_RUNTIME_COMPLETION_NONE,THANDOR_COMPOUND(EffectRuntimeOwnerReference){nullptr},
               modelNodeRuntime->modelPayload.worldRotationAngle2,
               modelNodeRuntime->modelPayload.worldRotationAngle1,
               modelNodeRuntime->modelPayload.worldRotationAngle0,
               modelNodeRuntime->worldTransform.translation.z,
               modelNodeRuntime->worldTransform.translation.y,
               modelNodeRuntime->worldTransform.translation.x,
               createdModelDefinition->removalEffectDefinitionReference.definition,
               worldRuntime);
    AiConstructionPlanner_ConsumeFactionPendingArmyAsset(armyAssetId,factionIndex);
    AiBaseReach_NotePlaced(factionIndex,workspaceRecord->worldX,workspaceRecord->worldY,
                           (uint32_t)createdModelDefinition->footprintRadius);
    return;
  }
  /* Repairs: no workspace site took it */
  if (AiConstructionPlanner_PlaceExtractorNextToPioneer(armyAssetId,factionIndex,worldRuntime)) {
    return;
  }
  /* v17: nor a pioneer - any cell of a deposit in the faction's reach */
  AiConstructionPlanner_PlaceExtractorInZone(armyAssetId,factionIndex,worldRuntime);
}

/* Works through the faction's pending asset requests (workspace 04) in order and hands each to its placement
   handler by ARM id: 300 only while no unassigned 330 exists, 330/332 at a workspace site, 333 derived from a
   330/332 site, other ids below 340 at a reachable candidate, ids from 340 on near the faction anchor.
   Returns true as soon as a handler has placed an asset (g_AiConstructionPendingAssetConsumedCount).
*/
/* v17: places a bought wall piece on the next free place of the faction's wall rows (AiMapSites). A piece that finds
   no place for a minute and a half (the row was closed otherwise, or lost) is given up so the next can be bought. */
static uint32_t g_AiConstructionWallWaitTick[8];

static void AiConstructionPlanner_PlaceWall(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                            WorldRuntimeContext *worldRuntime)
{
  FieldGridCell *cell = nullptr;
  uint32_t assetId = 0;
  uint32_t heading = 0;
  uint32_t &waitSince = g_AiConstructionWallWaitTick[factionIndex & 7];
  const uint32_t now = AiImproved_GameTicks();
  if (!AiMapSites_NextWallPiece(factionIndex,worldRuntime,nullptr,0,(uint32_t)armyAssetId,&cell,&assetId,&heading)) {
    if (waitSince == 0 || now < waitSince) {
      waitSince = now == 0 ? 1 : now;
    }
    else if (now - waitSince > 90 * 20) {
      waitSince = 0;
      AiImproved_Log("Partei %d: fuer das Mauerstueck (ARM %u) ist kein Platz frei, es wird aufgegeben",factionIndex,
                     (unsigned)armyAssetId);
      AiConstructionPlanner_ConsumeFactionPendingArmyAsset(armyAssetId,factionIndex);
    }
    return;
  }
  if (!AiConstruction_KeepsVitalSitesFree(armyAssetId,cell->worldX,cell->worldY)) {
    return; /* the place of the first factory */
  }
  waitSince = 0;
  AiConstructionPlanner_CreatePlacedAsset(cell,armyAssetId,factionIndex,worldRuntime,(int64_t)heading);
}

bool AiConstructionPlanner_ProcessPendingAssetRequests
          (FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)

{
  PckArmyAssetIdCatalog armyAssetId;
  int remainingRequests;
  AiRuntimeWorkspaceEntry *requestEntry;
  ArmyAssetRecordPrefix *armyAsset;
  
  g_AiConstructionPendingAssetConsumedCount = 0;
  AiConstruction_KeepVitalSites(factionIndex,worldRuntime);
  requestEntry = g_AiWorkspace04RequestedAssets;
  for (remainingRequests = g_AiWorkspace04Count; remainingRequests != 0; remainingRequests--, requestEntry++) {
    armyAssetId = requestEntry->armyAssetId;
    if (armyAssetId == ARM_0300_BUILDING_MDL0301) {
      /* Repairs: a faction without a headquarters (Paradis) places it as soon as it can; only the headquarters
         builds, so waiting for a mine that has no deposit in reach left it without one for the whole game */
      if (!AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0330_BUILDING_MDL0303) ||
          ((g_AiWorkspaceOwnedAsset300Runtime == nullptr) && AiImproved_BaseRepairsActive() &&
           AiImproved_IsAiFaction(factionIndex))) {
        AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate
                  (armyAssetId,factionIndex,worldRuntime);
      }
    }
    else if ((armyAssetId == ARM_0330_BUILDING_MDL0303) ||
            (armyAssetId == ARM_0332_BUILDING_MDL0302)) {
      AiConstructionPlanner_PlaceSpecialAssetFromWorkspace(armyAssetId,factionIndex,worldRuntime);
    }
    else if (armyAssetId == ARM_0331_BUILDING_MDL0308) {
      AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate
                (armyAssetId,factionIndex,worldRuntime);
    }
    else if (armyAssetId == ARM_0333_BUILDING_MDL0307) {
      AiConstructionPlanner_PlaceTritiumStorageNearResourceSite
                (ARM_0333_BUILDING_MDL0307,factionIndex,worldRuntime);
    }
    else if (armyAssetId < ARM_0340_BUILDING_MDL0314) {
      if (ArmyAssetRegistry_FindById(armyAssetId,&armyAsset) == 0) {
        /* The original then compares the selected definition's placementContactKindIndex with 1 (ignoring the
           selector's status), but both outcomes call the same placement handler. */
        (void)ModelDefinition_SelectFactionUnlockedLinkedDefinition
                          (factionIndex,armyAsset->rootNodeOffsetOrPointer); /* 32-bit format field: ArmyAssetRecord.rootNodeOffsetOrPointer */
        AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate
                  (armyAssetId,factionIndex,worldRuntime);
      }
    }
    else if ((armyAssetId == ARM_0395_BUILDING_MDL0323) && AiImproved_IsActive()) {
      /* v17h: the AR-R silo goes onto an ordinary place in the base. Its rocket finds a radar out of sight, so it
         need not stand toward a threat; PlaceExtendedAssetNearFactionAnchor only places during an alarm and near a
         hostile, and in the full bases of 16.11.2026 the silo waited 19 and 35 minutes. */
      AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate(armyAssetId,factionIndex,worldRuntime);
    }
    else if ((armyAssetId >= ARM_0380_BUILDING_MDL0329) && (armyAssetId < ARM_0390_BUILDING_MDL0321) &&
             AiImproved_IsActive() && AiMapSites_Loaded()) {
      /* v17: a wall piece goes onto the next free place of the faction's wall rows */
      AiConstructionPlanner_PlaceWall(armyAssetId,factionIndex,worldRuntime);
    }
    else {
      AiConstructionPlanner_PlaceExtendedAssetNearFactionAnchor
                (armyAssetId,factionIndex,worldRuntime);
    }
    if (g_AiConstructionPendingAssetConsumedCount != 0) {
      return true;
    }
  }
  return false;
}

/* Tries to build armyAssetId next to the workspace-08 resource site siteEntry: when
   AiPlacement_ReserveAdditionalSpecialSite accepts the site and a placeable base cell is found near it, the asset
   is created there (technology unlocked), its model node's tint cleared, its transforms rebuilt, its
   class command dispatched, the removal effect of its model definition started at the node and the asset
   removed from the faction's pending list. Returns true when the attempt is over (asset created, or its creation
   failed), false when the site is not usable. */
static bool AiConstructionPlanner_TryPlaceStorageAtResourceSite
          (AiTerrainFeatureWorkspaceEntry *siteEntry,PckArmyAssetIdCatalog armyAssetId,
          FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  FieldGridCell *sourceCell;
  ModelRuntimeNode *createdModelNode;
  ModelRuntimeSlot *createdModelRuntime;
  ModelDefinition *createdModelDefinition;
  ArmyRuntimeSlot *createdArmy;
  Q12 anchorXQ12;
  Q12 anchorYQ12;

  sourceCell = siteEntry->cell;
  if (AiPlacement_ReserveAdditionalSpecialSite(siteEntry->armyAssetId,sourceCell,factionIndex,worldRuntime)) {
    return false;
  }
  if (!AiPlacement_FindNearestPlaceableBaseSite
         (sourceCell->worldY,sourceCell->worldX,armyAssetId,factionIndex,worldRuntime,&anchorYQ12,&anchorXQ12)) {
    return false;
  }
  uint32_t doorMask = 0;
  if (!AiConstruction_KeepsWayOut(armyAssetId,factionIndex,anchorXQ12,anchorYQ12,false,&doorMask,false)) {
    return false; /* v17d: would shut in a door or units; the next site or the general placement */
  }
  /* v17h: not at a narrow place or beside the walls (AiMapSites_BuildingAllowed) */
  if (!AiMapSites_BuildingAllowed(armyAssetId,anchorXQ12,anchorYQ12,2)) {
    return false;
  }
  createdArmy = ArmyRuntime_CreateInstanceFromAsset
                    (ARMY_CREATE_UNLOCK_TECHNOLOGY,0,anchorYQ12,anchorXQ12,factionIndex,armyAssetId,worldRuntime,
                     nullptr);
  if (createdArmy == nullptr) {
    return true;
  }
  createdModelNode = createdArmy->modelNodeRuntime;
  createdModelRuntime = createdArmy->modelRuntimeOrSavedOffset.modelRuntime;
  createdModelNode->tintArgb = 0;
  createdModelDefinition = createdModelRuntime->definitionOrSavedId.runtimeDefinition;
  ModelNodeRuntime_RebuildTransformsFromRoot(createdModelNode);
  ArmyRuntime_DispatchClassCommand(createdArmy,worldRuntime);
  EffectRuntimePool_CreateInstanceFromDefinition
            (EFFECT_RUNTIME_COMPLETION_NONE,THANDOR_COMPOUND(EffectRuntimeOwnerReference){nullptr},
             createdModelNode->modelPayload.worldRotationAngle2,
             createdModelNode->modelPayload.worldRotationAngle1,
             createdModelNode->modelPayload.worldRotationAngle0,
             createdModelNode->worldTransform.translation.z,
             createdModelNode->worldTransform.translation.y,
             createdModelNode->worldTransform.translation.x,
             createdModelDefinition->removalEffectDefinitionReference.definition,
             worldRuntime);
  AiConstructionPlanner_ConsumeFactionPendingArmyAsset(armyAssetId,factionIndex);
  AiBaseReach_NotePlaced(factionIndex,anchorXQ12,anchorYQ12,(uint32_t)createdModelDefinition->footprintRadius);
  return true;
}

/* Runs AiConstructionPlanner_TryPlaceStorageAtResourceSite for every workspace-08 site of siteAssetId in order;
   returns true as soon as one attempt is over. */
static bool AiConstructionPlanner_TryPlaceStorageAtResourceSitesOf
          (PckArmyAssetIdCatalog siteAssetId,PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime)
{
  AiTerrainFeatureWorkspaceEntry *siteEntry;
  int remainingEntries;

  siteEntry = g_AiWorkspace08TerrainFeatureSites;
  for (remainingEntries = g_AiWorkspace08Count; remainingEntries != 0; remainingEntries--, siteEntry++) {
    if ((siteEntry->armyAssetId == siteAssetId) &&
        AiConstructionPlanner_TryPlaceStorageAtResourceSite(siteEntry,armyAssetId,factionIndex,worldRuntime)) {
      return true;
    }
  }
  return false;
}

static void AiConstructionPlanner_CreatePlacedAsset
          (FieldGridCell *cell,PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime,int64_t headingOverride);

/* The place for the next storage building of the chain toward the deposit at bridgeX/bridgeY: the field cell
   nearest to the deposit that is at least 1.0 nearer than every building of the faction so far (so each step makes
   progress), is no resource cell itself, keeps every free deposit free - the one it grows toward as well: its own
   footprint plus the extractor's plus a quarter field from the deposit's site (AiConstruction_KeepsDepositsFree) -
   and passes the placement test. nullptr when no cell qualifies. Distances are Manhattan.
   v17: every field cell counts. Until 16b only the base sites of workspace 09 did, a thin selection, and only
   those at least 3.0 from the deposit; a player puts the tank right beside the deposit and the pump next to it
   (the user's games on Massiver Angriff, 14.11.2026: one tank each for factions 2, 4 and 5, where the AI built
   two in the wrong place or none and gave the deposit up). */
static FieldGridCell *AiConstructionPlanner_FindBridgeCell
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
           Q12 bridgeX,Q12 bridgeY)
{
  FieldGridCell *bestCell = nullptr;
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  if (grid == nullptr) {
    return nullptr;
  }
  int64_t frontier = AiImproved_NearestOwnStructureManhattanQ12(bridgeX,bridgeY);
  if (frontier == INT64_MAX) {
    return nullptr;
  }
  /* v17: the last step counts even without progress. Where a building of the faction already stands close to the
     deposit but its zone does not reach it (Massiver Angriff, faction 2: its towers two fields from the Tritium at
     55/-27, "Bruecke aufgegeben (0 Gebaeude)" in every run), no cell is a whole field nearer than that building.
     A cell from which the storage building's own zone covers the deposit ends the chain all the same - the one
     tank the user set at 55/-28 on 14.11.2026. */
  ModelDefinition *bridgeDefinition = AiConstruction_AssetDefinition(armyAssetId);
  const int64_t finalReach = (bridgeDefinition != nullptr && bridgeDefinition->supportRadius > Q12_ONE / 2) ?
                             (int64_t)bridgeDefinition->supportRadius - Q12_ONE / 4 : 0;
  const int64_t progressLimit = frontier - Q12_ONE;
  int64_t bestDistance = INT64_MAX;
  uint32_t cellCount = grid->gridWidth * grid->gridHeight;
  /* the cells of the deposit around the target (its kind is that of the resource cell nearest to the target) and the
     site entry of workspace 08 that stands for it */
  static std::vector<FieldGridCell *> depositCells;
  depositCells.clear();
  FieldGridCell *targetSite = nullptr;
  int64_t extractorRadius = Q12_ONE;
  {
    FieldGridCell *nearestDeposit = nullptr;
    int64_t nearestDistance = INT64_MAX;
    FieldGridCell *cell = grid->cells;
    for (uint32_t c = 0; c < cellCount; c++, cell++) {
      if (!Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
      const int64_t dx = (int64_t)cell->worldX - bridgeX;
      const int64_t dy = (int64_t)cell->worldY - bridgeY;
      if (dx > 5 * Q12_ONE || dx < -5 * Q12_ONE || dy > 5 * Q12_ONE || dy < -5 * Q12_ONE) continue;
      depositCells.push_back(cell);
      if (dx * dx + dy * dy < nearestDistance) {
        nearestDistance = dx * dx + dy * dy;
        nearestDeposit = cell;
      }
    }
    if (nearestDeposit != nullptr) {
      const bool xenite = Any(nearestDeposit->flagsAndMaterial & FIELD_CELL_XENITE_SUPPORT);
      size_t kept = 0;
      for (FieldGridCell *cell : depositCells) {
        if (Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_SUPPORT) == xenite) depositCells[kept++] = cell;
      }
      depositCells.resize(kept);
      ModelDefinition *extractor = AiConstruction_AssetDefinition(xenite ? ARM_0330_BUILDING_MDL0303 :
                                                                           ARM_0332_BUILDING_MDL0302);
      if (extractor != nullptr) extractorRadius = (int64_t)extractor->footprintRadius;
    }
    else {
      depositCells.clear();
    }
    AiTerrainFeatureWorkspaceEntry *site = g_AiWorkspace08TerrainFeatureSites;
    for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, site++) {
      if (site->cell == nullptr) continue;
      const int64_t dx = (int64_t)site->cell->worldX - bridgeX;
      const int64_t dy = (int64_t)site->cell->worldY - bridgeY;
      if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) < (int64_t)Q12_ONE) {
        targetSite = site->cell;
      }
    }
  }
  const int64_t bridgeRadius = (bridgeDefinition != nullptr) ? (int64_t)bridgeDefinition->footprintRadius : Q12_ONE;
  const int64_t coverNear = bridgeRadius + extractorRadius + Q12_ONE / 10;
  bool bestFinal = false;
  uint32_t seenCells = 0, onRoute = 0, atDeposit = 0, unplaceable = 0;
  /* v17: first beside the route to the deposit (the strip stays free), then, when the way is too narrow, on it */
  for (int routePass = AiMapSites_Loaded() ? 0 : 2; routePass <= 2 && bestCell == nullptr; routePass += 2) {
  FieldGridCell *candidateCell = grid->cells;
  for (uint32_t c = 0; c < cellCount; c++, candidateCell++) {
    int64_t deltaX = (int64_t)candidateCell->worldX - bridgeX;
    int64_t deltaY = (int64_t)candidateCell->worldY - bridgeY;
    int64_t distance = (deltaX < 0 ? -deltaX : deltaX) + (deltaY < 0 ? -deltaY : deltaY);
    if (distance > 9 * (int64_t)Q12_ONE && distance >= progressLimit) continue;
    if (Any(candidateCell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
    /* the last step: from here the building's zone covers a cell of the deposit on which the extractor stands
       clear of it. Such a cell beats every cell that only comes nearer. */
    bool finalStep = false;
    if (finalReach > 0) {
      for (FieldGridCell *deposit : depositCells) {
        const int64_t dx = (int64_t)deposit->worldX - candidateCell->worldX;
        const int64_t dy = (int64_t)deposit->worldY - candidateCell->worldY;
        const int64_t squared = dx * dx + dy * dy;
        if (squared >= coverNear * coverNear && squared <= finalReach * finalReach) {
          finalStep = true;
          break;
        }
      }
    }
    if (!finalStep && (bestFinal || distance >= progressLimit)) continue;
    if (finalStep == bestFinal && distance >= bestDistance) continue;
    seenCells++;
    if (!AiMapSites_BuildingAllowed(armyAssetId,candidateCell->worldX,candidateCell->worldY,routePass)) {
      onRoute++;
      continue;
    }
    /* nor onto a free deposit, the one it grows toward or another on the way. In the last step the site cell of the
       deposit itself does not count: the extractor goes onto the deposit cell found above. */
    g_AiConstructionDepositExemptCell = finalStep ? targetSite : nullptr;
    const bool keepsDeposits = AiConstruction_KeepsDepositsFree(armyAssetId,candidateCell->worldX,
                                                                candidateCell->worldY,2);
    g_AiConstructionDepositExemptCell = nullptr;
    if (!keepsDeposits) {
      atDeposit++;
      continue;
    }
    if (!ArmyPlacement_CanPlaceAssetAtFieldPoint
           (1,0,(uint32_t)(uint16_t)candidateCell->triangle0NormalAngles,candidateCell->worldY,candidateCell->worldX,
            armyAssetId,factionIndex,worldRuntime,nullptr)) {
      unplaceable++;
      continue;
    }
    uint32_t doorMask = 0;
    if (!AiConstruction_KeepsWayOut(armyAssetId,factionIndex,candidateCell->worldX,candidateCell->worldY,false,
                                    &doorMask,false)) {
      unplaceable++; /* v17d: would shut in a door or units */
      continue;
    }
    bestDistance = distance;
    bestCell = candidateCell;
    bestFinal = finalStep;
  }
  }
  if (bestCell == nullptr && getenv("OPEN_THANDOR_AI_SITE_LOG") != nullptr) {
    AiImproved_Log("Partei %d: kein Platz fuer das Brueckengebaeude Richtung %d/%d: %u Zellen geprueft, %u im "
                   "Wegstreifen, %u zu nah an einer Quelle, %u nicht bebaubar, %u Quellzellen, Rand %d Felder",
                   factionIndex,bridgeX / Q12_ONE,bridgeY / Q12_ONE,seenCells,onRoute,atDeposit,unplaceable,
                   (unsigned)depositCells.size(),(int)(frontier / Q12_ONE));
  }
  return bestCell;
}

bool AiConstructionPlanner_BridgeStepPossible(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
                                              Q12 bridgeX,Q12 bridgeY)
{
  AiMapSites_SetStorageBridge(true);
  const bool possible = AiConstructionPlanner_FindBridgeCell(ARM_0333_BUILDING_MDL0307,factionIndex,worldRuntime,
                                                             bridgeX,bridgeY) != nullptr;
  AiMapSites_SetStorageBridge(false);
  return possible;
}

/* Builds a pending ARM_0333 (the caller's only asset here, 0x14D) next to a resource site: first for each
   ARM_0330 site of workspace 08, then for each ARM_0332 site, where AiPlacement_ReserveAdditionalSpecialSite
   accepts the site it creates the structure at the nearest valid workspace-09 cell, initialises it like the other
   planners, starts its effect and removes it from the pending list (a failed creation ends the attempt). Without
   such a site it falls back to AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate.
*/
void AiConstructionPlanner_PlaceTritiumStorageNearResourceSite(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime)

{
  /* Repairs / improved AI: the bridge rule puts the storage building at the base site nearest to the deposit it
     grows toward (at least 3.0 from it, so the mine keeps its place, and at least 1.0 nearer than every building so
     far, so each step makes progress; without such a site the deposit is given up and the storage building goes
     where the original puts it) */
  Q12 bridgeX;
  Q12 bridgeY;
  if (AiImproved_BridgeTarget(factionIndex,&bridgeX,&bridgeY)) {
    AiMapSites_SetStorageBridge(true);
    FieldGridCell *bestCell = AiConstructionPlanner_FindBridgeCell(armyAssetId,factionIndex,worldRuntime,bridgeX,bridgeY);
    AiMapSites_SetStorageBridge(false);
    if (bestCell != nullptr) {
      AiImproved_OnBridgeStoragePlaced(factionIndex,bestCell->worldX,bestCell->worldY);
      AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
      return;
    }
    AiImproved_BridgeNoProgress(factionIndex);
  }
  if (AiConstructionPlanner_TryPlaceStorageAtResourceSitesOf
        (ARM_0330_BUILDING_MDL0303,armyAssetId,factionIndex,worldRuntime)) {
    return;
  }
  if (AiConstructionPlanner_TryPlaceStorageAtResourceSitesOf
        (ARM_0332_BUILDING_MDL0302,armyAssetId,factionIndex,worldRuntime)) {
    return;
  }
  AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate(armyAssetId,factionIndex,worldRuntime);
}

/* Creates armyAssetId for the faction at the chosen field cell (technology unlocked), clears the new model
   node's tint, rebuilds its transforms, dispatches the army's class command, spawns the removal effect
   of its model definition at the node and removes the asset from the faction's pending list. Shared tail of the
   placement planners; nothing happens when the creation fails. */
static void AiConstructionPlanner_CreatePlacedAsset
          (FieldGridCell *cell,PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime,int64_t headingOverride)
{
  ArmyRuntimeSlot *createdArmy;
  ModelRuntimeNode *modelNodeRuntime;
  ModelRuntimeSlot *createdModelRuntime;
  ModelDefinition *createdModelDefinition;

  /* v17: walls stand along their row and towers at a wall look toward the way out (headingOverride) */
  const uint32_t placementHeading = (headingOverride >= 0) ? (uint32_t)headingOverride :
      AiConstruction_PlacementHeading(cell,armyAssetId,factionIndex,worldRuntime);
  createdArmy = ArmyRuntime_CreateInstanceFromAsset
                    (ARMY_CREATE_UNLOCK_TECHNOLOGY,placementHeading,
                     cell->worldY,cell->worldX,factionIndex,armyAssetId,worldRuntime,nullptr);
  if (createdArmy == nullptr) {
    return;
  }
  modelNodeRuntime = createdArmy->modelNodeRuntime;
  createdModelRuntime = createdArmy->modelRuntimeOrSavedOffset.modelRuntime;
  modelNodeRuntime->tintArgb = 0;
  createdModelDefinition = createdModelRuntime->definitionOrSavedId.runtimeDefinition;
  ModelNodeRuntime_RebuildTransformsFromRoot(modelNodeRuntime);
  ArmyRuntime_DispatchClassCommand(createdArmy,worldRuntime);
  EffectRuntimePool_CreateInstanceFromDefinition
            (EFFECT_RUNTIME_COMPLETION_NONE,THANDOR_COMPOUND(EffectRuntimeOwnerReference){nullptr},
             modelNodeRuntime->modelPayload.worldRotationAngle2,
             modelNodeRuntime->modelPayload.worldRotationAngle1,
             modelNodeRuntime->modelPayload.worldRotationAngle0,
             modelNodeRuntime->worldTransform.translation.z,
             modelNodeRuntime->worldTransform.translation.y,
             modelNodeRuntime->worldTransform.translation.x,
             createdModelDefinition->removalEffectDefinitionReference.definition,
             worldRuntime);
  AiConstructionPlanner_ConsumeFactionPendingArmyAsset(armyAssetId,factionIndex);
  /* v17d: the ground has changed. v17s: the scratch grid holds the new building only after its next refresh, the
     window closes its ring until then (AiBaseReach_NotePlaced) */
  if (createdModelDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_23) {
    AiBaseReach_Invalidate(); /* the own walls lower for the own vehicles */
  }
  else {
    AiBaseReach_NotePlaced(factionIndex,cell->worldX,cell->worldY,(uint32_t)createdModelDefinition->footprintRadius);
  }
  const uint32_t wayOutRejects = g_AiConstructionWayOutRejects;
  g_AiConstructionWayOutRejects = 0;
  /* v17: the tower that replaces an outdated one stands, the old one goes */
  AiArmyCandidate_OnDefencePlaced(factionIndex,armyAssetId);
  if (AiImproved_LogEnabled()) {
    /* protocol: where the building went and how much room is left to the nearest other building of the faction
       (the lane the vehicles drive through) */
    int64_t nearest = INT64_MAX;
    AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
    for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
      ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
      if (structure == nullptr || structure == createdModelRuntime) {
        continue;
      }
      ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
      int64_t gap = AiImproved_DistanceSquaredQ12(cell->worldX,cell->worldY,(node->worldTransform).translation.x,
                                                  (node->worldTransform).translation.y);
      int64_t radii = (int64_t)createdModelDefinition->footprintRadius +
                      structure->definitionOrSavedId.runtimeDefinition->footprintRadius;
      gap = FixedMath_UInt64Sqrt((UInt64Half32)((uint64_t)gap >> 32),(UInt64Half32)gap) - radii;
      if (gap < nearest) nearest = gap;
    }
    Q12 doorX = 0;
    Q12 doorY = 0;
    bool hasDoor = AiConstruction_StructureDoor(createdModelRuntime,&doorX,&doorY);
    char door[48];
    door[0] = 0;
    if (hasDoor) {
      snprintf(door,sizeof door,", Tor bei %d/%d",doorX / Q12_ONE,doorY / Q12_ONE);
    }
    char step[64] = "";
    if (g_AiConstructionPlacementStep >= 0) {
      snprintf(step,sizeof step,", Schritt %d",g_AiConstructionPlacementStep);
    }
    if (wayOutRejects != 0) {
      const size_t used = strlen(step);
      snprintf(step + used,sizeof step - used,", Ausfahrt: %u Plaetze verworfen",wayOutRejects);
    }
    AiImproved_Log("Partei %d: baut ARM %u bei %d/%d, Luecke zum naechsten Gebaeude %d.%02d Felder%s%s",
                   factionIndex,(unsigned)armyAssetId,cell->worldX / Q12_ONE,cell->worldY / Q12_ONE,
                   nearest == INT64_MAX ? 0 : (int)(nearest / Q12_ONE),
                   nearest == INT64_MAX ? 0 : (int)((nearest % Q12_ONE) * 100 / Q12_ONE),door,step);
    /* test aid (OPEN_THANDOR_AI_REACH_DUMP): what the base's way out looks like right after this building */
    static const bool s_reachTest = getenv("OPEN_THANDOR_AI_REACH_DUMP") != nullptr;
    if (s_reachTest) {
      uint32_t shutInUnits = 0;
      uint32_t shutInDoors = 0;
      AiBaseReach_CountEnclosed(factionIndex,&shutInUnits,&shutInDoors);
      AiBaseReach_DumpPicture(factionIndex);
      AiBaseReach_Invalidate();
      AiImproved_Log("Partei %d: (Testhilfe) nach ARM %u bei %d/%d: eingeschlossen %u, Tore %u",factionIndex,
                     (unsigned)armyAssetId,cell->worldX / Q12_ONE,cell->worldY / Q12_ONE,shutInUnits,shutInDoors);
    }
  }
}

/* Improved AI: places a pending defence building without an attack. Among the workspace-09 cells (inside the base)
   at least 2.0 from every active structure, at least 5.0 from every own defence building and at least 10.0 from
   the threat (AiImproved_NearestThreat from the base centre: the nearest hostile building the faction has seen, else
   the map centre) it takes the one nearest to the threat where the mode-1 placement test passes, i.e. the edge of
   the base facing the enemy. Distances are Manhattan. */
/* The building cell for a defence building scored by its distance to the target point: at the remote source
   (within AI_IMPROVED_SOURCE_TOWER_Q12 of it) or, toward the enemy, the nearest cell that keeps ten units away
   from him. nullptr when none passes the placement tests. */
static FieldGridCell *AiConstructionPlanner_FindDefenceCell
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
           Q12 targetX,Q12 targetY,bool atSource)
{
  int64_t bestScore = INT64_MAX;
  FieldGridCell *bestCell = nullptr;
  FieldGridCell **gridCellCursor = g_AiWorkspace09Cells;
  for (uint32_t remainingCells = g_AiWorkspace09Count; remainingCells != 0; remainingCells--, gridCellCursor++) {
    FieldGridCell *candidateCell = *gridCellCursor;
    int64_t deltaX = (int64_t)candidateCell->worldX - targetX;
    int64_t deltaY = (int64_t)candidateCell->worldY - targetY;
    int64_t targetDistance = (deltaX < 0 ? -deltaX : deltaX) + (deltaY < 0 ? -deltaY : deltaY);
    if (atSource) {
      /* at the source, not ten units away from it */
      if ((targetDistance >= bestScore) || (targetDistance > AI_IMPROVED_SOURCE_TOWER_Q12)) continue;
    }
    else if ((targetDistance >= bestScore) || (targetDistance < 10 * (int64_t)Q12_ONE)) continue;
    if (AiPrimaryWorkspace_GetMinimumActiveManhattanDistanceToPoint(candidateCell->worldY,candidateCell->worldX) <
        2 * Q12_ONE) continue;
    if (AiImproved_DefenceBuildingNear(candidateCell->worldX,candidateCell->worldY,5 * (int64_t)Q12_ONE)) continue;
    if (!AiConstruction_KeepsBaseOpen(armyAssetId,candidateCell->worldX,candidateCell->worldY,0)) continue;
    if (!AiConstruction_KeepsDepositsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY,2)) continue;
    if (!AiConstruction_KeepsUnitsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY)) continue;
    if (!ArmyPlacement_CanPlaceAssetAtFieldPoint
           (1,0,(uint32_t)(uint16_t)candidateCell->triangle0NormalAngles,candidateCell->worldY,candidateCell->worldX,
            armyAssetId,factionIndex,worldRuntime,nullptr)) continue;
    /* last, because it is the costly test: the tower must not close a passage */
    if (AiConstruction_ClosesPassage(armyAssetId,candidateCell->worldX,candidateCell->worldY)) continue;
    uint32_t doorMask = 0;
    if (!AiConstruction_KeepsWayOut(armyAssetId,factionIndex,candidateCell->worldX,candidateCell->worldY,false,
                                    &doorMask)) continue;
    bestScore = targetDistance;
    bestCell = candidateCell;
  }
  return bestCell;
}

/* v17: a place for a gun tower from the map's sites (AiMapSites): beside one of the faction's wall rows - one tower
   on each side of the route, the middle stays free for the vehicles - or on one of the map's tower sites in reach of
   the base. At a wall the passage test is left out (the own wall lowers for the own vehicles, and the route strip
   is kept free anyway) and the towers may stand nearer to each other. At most 80 places are tried per pass. */
static FieldGridCell *AiConstructionPlanner_FindMapTowerCell
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
           uint32_t *outHeading,bool *outAtWall)
{
  static std::vector<AiMapTowerCandidate> candidates;
  ModelDefinition *definition = AiConstruction_AssetDefinition(armyAssetId);
  if (definition == nullptr || !AiMapSites_Loaded()) {
    return nullptr;
  }
  AiMapSites_CollectTowerCandidates(factionIndex,(int)definition->footprintRadius,&candidates);
  int tried = 0;
  for (const AiMapTowerCandidate &candidate : candidates) {
    FieldGridCell *cell = candidate.cell;
    if (AiImproved_DefenceBuildingNear(cell->worldX,cell->worldY,(candidate.atWall ? 3 : 5) * (int64_t)Q12_ONE)) continue;
    if (!candidate.atWall) {
      if (AiPrimaryWorkspace_GetMinimumActiveManhattanDistanceToPoint(cell->worldY,cell->worldX) < 2 * Q12_ONE) continue;
      if (!AiConstruction_KeepsBaseOpen(armyAssetId,cell->worldX,cell->worldY,0)) continue;
    }
    if (!AiConstruction_KeepsDepositsFree(armyAssetId,cell->worldX,cell->worldY,2)) continue;
    if (!AiConstruction_KeepsUnitsFree(armyAssetId,cell->worldX,cell->worldY)) continue;
    if (++tried > 80) break;
    if (!ArmyPlacement_CanPlaceAssetAtFieldPoint(1,0,candidate.heading,cell->worldY,cell->worldX,armyAssetId,
                                                 factionIndex,worldRuntime,nullptr)) continue;
    if (!candidate.atWall && AiConstruction_ClosesPassage(armyAssetId,cell->worldX,cell->worldY)) continue;
    uint32_t doorMask = 0;
    if (!AiConstruction_KeepsWayOut(armyAssetId,factionIndex,cell->worldX,cell->worldY,false,&doorMask)) continue;
    *outHeading = candidate.heading;
    *outAtWall = candidate.atWall;
    return cell;
  }
  return nullptr;
}

static void AiConstructionPlanner_PlaceDefenceTowardThreat
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  Q12 baseX;
  Q12 baseY;
  Q12 threatX;
  Q12 threatY;
  if ((g_AiWorkspace09Count == 0) || !AiImproved_FactionBaseCentre(&baseX,&baseY) ||
      !AiImproved_NearestThreat(baseX,baseY,&threatX,&threatY)) {
    return;
  }
  /* Improved AI: a remote mine or pump without a defence building of its own gets this tower, as soon as the base
     itself has two (the user's wish of 09.11.2026). When no building cell near the source takes it, the source is
     set aside for a while and the tower goes to the base edge as before, so it never stays unplaced. */
  Q12 sourceX = 0;
  Q12 sourceY = 0;
  FieldGridCell *bestCell = nullptr;
  bool guardSource = (AiImproved_CountPlacedDefenceBuildings() >= 2) &&
                     AiImproved_UnprotectedRemoteSource(factionIndex,&sourceX,&sourceY);
  if (guardSource) {
    bestCell = AiConstructionPlanner_FindDefenceCell(armyAssetId,factionIndex,worldRuntime,sourceX,sourceY,true);
    if (bestCell == nullptr) {
      AiImproved_NoteSourceGuardFailed(factionIndex,sourceX,sourceY);
      guardSource = false;
    }
  }
  /* v17: the gun towers (ARM 350 and up) first to the wall rows and the map's tower sites */
  if (bestCell == nullptr && (uint32_t)armyAssetId >= 350) {
    uint32_t mapHeading = 0;
    bool atWall = false;
    bestCell = AiConstructionPlanner_FindMapTowerCell(armyAssetId,factionIndex,worldRuntime,&mapHeading,&atWall);
    if (bestCell != nullptr) {
      AiImproved_Log("Partei %d: baut Verteidigung (ARM %u) bei %d/%d, %s, Blick Richtung Ausfahrt",factionIndex,
                     (unsigned)armyAssetId,bestCell->worldX / Q12_ONE,bestCell->worldY / Q12_ONE,
                     atWall ? "am Rand einer Mauerreihe" : "auf einem Turmplatz der Karte");
      AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime,(int64_t)mapHeading);
      return;
    }
  }
  if (bestCell == nullptr) {
    bestCell = AiConstructionPlanner_FindDefenceCell(armyAssetId,factionIndex,worldRuntime,threatX,threatY,false);
  }
  if (bestCell == nullptr) {
    /* v18n wachen_statt_tuerme: a unit guards that side until a tower finds its place */
    AiImproved_NoteTowerNoPlace(factionIndex,threatX,threatY);
    return;
  }
  AiImproved_Log("Partei %d: baut Verteidigung (ARM %u) bei %d/%d, %s %d/%d",factionIndex,
                 (unsigned)armyAssetId,bestCell->worldX / Q12_ONE,bestCell->worldY / Q12_ONE,
                 guardSource ? "schuetzt die ferne Quelle" : "Richtung Gegner",
                 (guardSource ? sourceX : threatX) / Q12_ONE,(guardSource ? sourceY : threatY) / Q12_ONE);
  AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
}

/* Default placement of a pending building (every asset the request dispatcher does not handle specially), only
   while the faction's primary anchor cooldown is nonzero: among the workspace-09 cells at least 0x2000 from every
   active primary-workspace structure it takes the one with the lowest Manhattan distance to the primary anchor
   plus 4x the distance to the nearest workspace-02 site (at most 0x5000) or, without such a site, 2x the
   distance to the nearest workspace-03 site (at most 0x8000), where the mode-1 placement test passes. The
   building is created there, initialised like the other planners and removed from the pending list.
*/
void AiConstructionPlanner_PlaceExtendedAssetNearFactionAnchor
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime)

{
  int anchorDistanceY;
  int structureDistance;
  int siteDistance;
  int candidateScore;
  int remainingCells;
  int anchorDistanceX;
  FieldGridCell **gridCellCursor;
  FieldGridCell *bestCell;
  int bestScore;
  FieldGridCell *candidateCell;
  bool siteDistanceInRange;

  if ((g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown == 0) ||
     (g_AiWorkspace09Count == 0)) {
    /* Improved AI: a few defence buildings also without an attack */
    if ((g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown == 0) &&
        (armyAssetId >= ARM_0340_BUILDING_MDL0314) && (armyAssetId < ARM_0380_BUILDING_MDL0329) &&
        ((AiImproved_IsActive() && (AiImproved_CountPlacedDefenceBuildings() < AiImproved_ProactiveTowerLimit(factionIndex))) ||
         (AiImproved_IsActive() && AiArmyCandidate_TowerReplacementPending(factionIndex)) ||
         AiImproved_LaserCoilPlacementWanted(armyAssetId) || AiImproved_RadarTowerPlacementWanted(armyAssetId))) {
      AiConstructionPlanner_PlaceDefenceTowardThreat(armyAssetId,factionIndex,worldRuntime);
    }
    return;
  }
  bestScore = INT32_MAX;
  /* as in AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate: first only cells that leave the doors of the
     own factories and the parked units free, then, when none does, any cell - but with the repairs never one where
     the building would close a passage (AiConstruction_ClosesPassage): a base short of one tower defends itself
     better than one whose army stands walled in. The original's choice without any of this only runs with the
     repairs and the improved AI both off. */
  const bool guardedPlacement = AiImproved_RepairsActive() || AiImproved_IsActive();
  /* v17: as there, the route strip gives way before the doors and lanes do (Massiver Angriff, faction 2, run of
     15.11.2026: five towers in pass 2 around the door of its light factory, its units stood walled in) */
  static const int8_t laneOfStep[5] = {0,1,0,1,2};
  static const int8_t routeOfStep[5] = {0,1,2,2,2};
  const bool routeSteps = AiMapSites_Loaded();
  int foundStep = -1;
  for (int step = guardedPlacement ? 0 : 4; step < 5; step++) {
  if (!routeSteps && (step == 2 || step == 3)) continue;
  foundStep = step;
  const int lanePass = laneOfStep[step];
  g_AiConstructionRoutePass = routeOfStep[step];
  gridCellCursor = g_AiWorkspace09Cells;
  for (remainingCells = g_AiWorkspace09Count; remainingCells != 0; remainingCells--, gridCellCursor++) {
    candidateCell = *gridCellCursor;
    if ((lanePass < 2) &&
        (!AiConstruction_KeepsBaseOpen(armyAssetId,candidateCell->worldX,candidateCell->worldY,lanePass) ||
         !AiConstruction_KeepsUnitsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY))) {
      continue;
    }
    /* the free deposits stay free in every pass; a defence building only has to leave the extractor its place */
    if (!AiConstruction_KeepsDepositsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY,2)) {
      continue;
    }
    anchorDistanceY = g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorYQ12 - candidateCell->worldX;
    if (anchorDistanceY < 0) {
      anchorDistanceY = -anchorDistanceY;
    }
    anchorDistanceX = g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorXQ12 - candidateCell->worldY;
    if (anchorDistanceX < 0) {
      anchorDistanceX = -anchorDistanceX;
    }
    if (anchorDistanceX + anchorDistanceY >= bestScore) continue;
    structureDistance = AiPrimaryWorkspace_GetMinimumActiveManhattanDistanceToPoint
                          (candidateCell->worldY,candidateCell->worldX);
    if (structureDistance <= 2 * Q12_ONE - 1) continue;
    /* Distance to the nearest workspace-02 site (x4, at most 5.0), or without any such site to the
       nearest workspace-03 site (x2, at most 8.0). */
    siteDistance = AiHostileWorkspace_GetNearestVisibleHostileDistance(candidateCell->worldY,candidateCell->worldX);
    if (siteDistance < INT32_MAX) {
      siteDistanceInRange = siteDistance < 5 * Q12_ONE + 1;
      if (siteDistanceInRange) {
        siteDistance = siteDistance * 4;
      }
    }
    else if (AiImproved_Module(AI_MODULE_SEEN_ONLY)) {
      /* v17s (ki.ini "nur_gesehenes"): no hostile in sight - the tower goes to the building under fire (the
         anchor), not toward an attacker the faction does not see */
      siteDistance = 0;
      siteDistanceInRange = true;
    }
    else {
      siteDistance = AiHostileWorkspace_GetNearestUnseenHostileDistance(candidateCell->worldY,candidateCell->worldX);
      siteDistanceInRange = siteDistance < 8 * Q12_ONE + 1;
      if (siteDistanceInRange) {
        siteDistance = siteDistance * 2;
      }
    }
    if (!siteDistanceInRange) continue;
    candidateScore = anchorDistanceX + anchorDistanceY + siteDistance;
    if ((candidateScore < bestScore) &&
       (ArmyPlacement_CanPlaceAssetAtFieldPoint
                          (1,0,(uint32_t)(uint16_t)candidateCell->triangle0NormalAngles,
                           candidateCell->worldY,candidateCell->worldX,armyAssetId,factionIndex,
                           worldRuntime,nullptr))) {
      if (guardedPlacement && AiConstruction_ClosesPassage(armyAssetId,candidateCell->worldX,candidateCell->worldY)) {
        continue;
      }
      uint32_t doorMask = 0;
      if (guardedPlacement && !AiConstruction_KeepsWayOut(armyAssetId,factionIndex,candidateCell->worldX,
                                                          candidateCell->worldY,false,&doorMask,step < 4)) {
        continue; /* v17d */
      }
      bestCell = candidateCell;
      bestScore = candidateScore;
    }
  }
  if (bestScore < INT32_MAX) {
    break;
  }
  }
  g_AiConstructionRoutePass = -1;
  if (bestScore < INT32_MAX) {
    g_AiConstructionPlacementStep = 10 + foundStep;
    AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
    g_AiConstructionPlacementStep = -1;
  }
}

/* Places a pending asset at a workspace-10 cell, only while the faction's primary anchor cooldown is 0. Each cell
   is scored by its Manhattan distance to the faction's ARM_0300 structure (g_AiWorkspaceOwnedAsset300Runtime;
   the raw cell coordinates without one) plus 16 random bits; the lowest-scoring cell where the mode-1
   placement test passes and GridReachability_RebuildConnectedRegionAroundWorldPoint (with the radius of the
   asset's model definition) finds a connected region wins. The asset is created there, initialised like the
   other planners and removed from the pending list.
*/
void AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime)

{
  uint32_t radiusMetric;
  FieldGridCell *candidateCell;
  int distanceX;
  int candidateScore;
  uint32_t randomBits;
  int remainingCells;
  int distanceY;
  FieldGridCell **gridCellCursor;
  bool regionUnreachable;
  ArmyAssetRecordPrefix *armyAsset;
  ModelDefinitionRecordPrefix *modelDefinition;
  FieldGridCell *bestCell;
  int bestScore;

  /* Repairs: under an alarm of 90 s and more the building still goes up, away from the hits */
  const bool buildDuringAlarm = (g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0) &&
                                AiImproved_BuildDuringAlarm(factionIndex);
  if ((ArmyAssetRegistry_FindById(armyAssetId,&armyAsset) != 0) ||
     ((g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0) && !buildDuringAlarm)) {
    return;
  }
  modelDefinition = ModelDefinitionRegistry_FindById
                     (Thandor_U32ToPointer<AiLinkedDefinitionListView>(armyAsset->rootNodeOffsetOrPointer)->definitionIds[0]); /* 32-bit format field: ArmyAssetRecord.rootNodeOffsetOrPointer */
  if (modelDefinition == nullptr) {
    return;
  }
  radiusMetric = reinterpret_cast<ModelDefinition *>(modelDefinition)->footprintRadius; /* prefix view -> full definition */
  /* Repairs: a faction without a headquarters places it with the pioneer base counting as support */
  if ((armyAssetId == ARM_0300_BUILDING_MDL0301) && (g_AiWorkspaceOwnedAsset300Runtime == nullptr) &&
      AiImproved_BaseRepairsActive() && AiImproved_IsAiFaction(factionIndex) &&
      AiConstructionPlanner_PlaceFirstHeadquarters(armyAssetId,factionIndex,worldRuntime,radiusMetric)) {
    return;
  }
  if (AiConstruction_PlaceOnVitalSite(armyAssetId,factionIndex,worldRuntime)) {
    return;
  }
  /* v17p: with ki.ini "huegelketten" the list may be empty because the large sites lie in a neighbour's land; the
     wide search below then looks for a place in the own land */
  if (g_AiWorkspace10Count == 0 && !AiImproved_TerritoryRuleActive()) {
    return;
  }
  bestScore = INT32_MAX;
  uint32_t bestDoorMask = 0;
  /* Four passes: first only cells that keep the base's lanes free (AiConstruction_KeepsBaseOpen: full lanes, then
     half), then cells without lanes that at least leave a vehicle's width of passage (the reachability test below
     with the footprint plus one field), and when none of that works the original choice (pass 3), so a cramped base
     still gets its building. */
  /* v17: the route strip of the map's site file gives way before the base's own lanes do. Without this order a
     base crossed by many route lines found no cell in the two lane passes and fell through to pass 2 and 3, which
     keep no lanes - the bases of Massiver Angriff closed themselves in again (the user's game of 15.11.2026). Steps:
     lanes + full strip, half lanes + half strip, lanes without strip, half lanes without strip, then 2 and 3. */
  /* v17v (ki.ini "bauplatz_streng"): steps 2 to 5 also leave the parked units their room and the last of them wants
     two units of open ground before a door; only a building that waited (AiConstruction_WaitedForStrictPlace) gets
     the old last step as step 6 */
  static const int8_t laneOfStep[7] = {0,1,0,1,2,3,3};
  static const int8_t routeOfStep[7] = {0,1,2,2,2,2,2};
  const bool routeSteps = AiMapSites_Loaded();
  const bool strictSites = AiImproved_StrictSitesActive() && AiImproved_IsAiFaction(factionIndex);
  int foundStep = -1;
  for (int step = (AiImproved_RepairsActive() || AiImproved_IsActive()) ? 0 : 5; step < 7; step++) {
  if (!routeSteps && (step == 2 || step == 3)) continue;
  if (step == 6 && (!strictSites || !AiConstruction_WaitedForStrictPlace(factionIndex,armyAssetId))) continue;
  g_AiConstructionStrictLastStep = strictSites && step == 5;
  foundStep = step;
  const int lanePass = laneOfStep[step];
  g_AiConstructionRoutePass = routeOfStep[step];
  gridCellCursor = g_AiWorkspace10Cells;
  for (remainingCells = g_AiWorkspace10Count; remainingCells != 0; remainingCells--, gridCellCursor++) {
    candidateCell = *gridCellCursor;
    if ((lanePass < 2) &&
        (!AiConstruction_KeepsBaseOpen(armyAssetId,candidateCell->worldX,candidateCell->worldY,lanePass) ||
         !AiConstruction_KeepsUnitsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY))) {
      continue;
    }
    if (strictSites && lanePass >= 2 && step < 6 &&
        !AiConstruction_KeepsUnitsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY)) {
      continue;
    }
    /* the free deposits stay free in every pass, also in the original's choice */
    if (!AiConstruction_KeepsDepositsFree(armyAssetId,candidateCell->worldX,candidateCell->worldY,
                                          lanePass < 2 ? lanePass : 2)) {
      continue;
    }
    /* v17h: a silo or tank keeps clear of the narrow places and the walls also in the last two steps (test run of
       16.11.2026: silos of full bases came in step 5 between finished walls, P4 31/-31 and P2 59/-16); it rather
       waits */
    if (lanePass >= 2 && (armyAssetId == ARM_0331_BUILDING_MDL0308 || armyAssetId == ARM_0333_BUILDING_MDL0307) &&
        !AiMapSites_BuildingAllowed(armyAssetId,candidateCell->worldX,candidateCell->worldY,2)) {
      continue;
    }
    /* v18o zweite_basis: a headquarters wanted for the second base goes there and nowhere else; there the land
       rules of the main base do not apply */
    const int secondBaseCell = armyAssetId == ARM_0300_BUILDING_MDL0301 ?
        AiImproved_SecondBaseHeadquartersCell(factionIndex,candidateCell->worldX,candidateCell->worldY) : 0;
    if (secondBaseCell == 2) {
      continue;
    }
    /* v17p: a second headquarters not into the land of a pioneer base (ki.ini "huegelketten") */
    if (armyAssetId == ARM_0300_BUILDING_MDL0301 && secondBaseCell == 0 &&
        !AiImproved_InOwnHeadquartersLand(factionIndex,candidateCell->worldX,candidateCell->worldY)) {
      continue;
    }
    /* v17q: factories, laboratories, airport and headquarters keep to the core land; the gathering place stays free */
    if ((AiImproved_NeedsCoreLand(armyAssetId) && secondBaseCell == 0 &&
         !AiImproved_InCoreLand(factionIndex,candidateCell->worldX,candidateCell->worldY)) ||
        AiImproved_InGatheringPlace(factionIndex,candidateCell->worldX,candidateCell->worldY,0)) {
      continue;
    }
    distanceX = candidateCell->worldX;
    distanceY = candidateCell->worldY;
    if (g_AiWorkspaceOwnedAsset300Runtime != nullptr) {
      distanceX = distanceX -
                  (g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.x;
      if (distanceX < 0) {
        distanceX = -distanceX;
      }
      distanceY = distanceY -
                  (g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.y;
      if (distanceY < 0) {
        distanceY = -distanceY;
      }
    }
    randomBits = g_RandomGeneratorState.next();
    candidateScore = distanceY + distanceX + (randomBits & 0xffff);
    /* Improved AI: the second headquarters goes far from the first and from the enemy */
    int reserveScore;
    if ((armyAssetId == ARM_0300_BUILDING_MDL0301) &&
        AiImproved_ReserveHeadquartersCellScore(factionIndex,candidateCell->worldX,candidateCell->worldY,randomBits,
                                                &reserveScore)) {
      candidateScore = reserveScore;
    }
    if (buildDuringAlarm && AiImproved_AlarmKeepsCellFree(factionIndex,candidateCell->worldX,candidateCell->worldY)) {
      continue;
    }
    if ((candidateScore < bestScore) &&
       (AiConstruction_CanPlaceOnCell(candidateCell,armyAssetId,factionIndex,worldRuntime))) {
      /* Original quirk: the reachability test edits g_GridScratchPrimary itself (no copy and swap as in
         EntityPathing_RebuildOverlappingGroupRoutes); its footprint walkers can clear GRID_SCRATCH_BLOCKED on
         the blocked map-edge ring until the next terrain rebuild (see
         GridFootprint_ClearTraversalFlagsDiagonalNegative). */
      regionUnreachable = (lanePass < 3) ?
           AiConstruction_RingFallsApart((uint32_t)(radiusMetric + Q12_ONE),candidateCell->worldX,candidateCell->worldY) :
           GridReachability_RebuildConnectedRegionAroundWorldPoint(radiusMetric,candidateCell->worldY,
                                                                   candidateCell->worldX);
      uint32_t doorMask = 0;
      if (!regionUnreachable &&
          !AiConstruction_KeepsWayOut(armyAssetId,factionIndex,candidateCell->worldX,candidateCell->worldY,
                                      step < 2,&doorMask,step < 5)) {
        regionUnreachable = true; /* v17d: would cut off ground or put the door into a pocket */
      }
      if (!regionUnreachable) {
        bestCell = candidateCell;
        bestScore = candidateScore;
        bestDoorMask = doorMask;
      }
    }
  }
  if (bestScore < INT32_MAX) {
    break; /* a cell that keeps the lanes free, or at least a passage */
  }
  }
  g_AiConstructionRoutePass = -1;
  g_AiConstructionStrictLastStep = false;
  if (bestScore < INT32_MAX) {
    AiConstruction_StrictPlaceFound(factionIndex,armyAssetId);
    g_AiConstructionPlacementStep = foundStep;
    g_AiConstructionDoorHeadingMask = bestDoorMask;
    AiConstructionPlanner_CreatePlacedAsset(bestCell,armyAssetId,factionIndex,worldRuntime);
    g_AiConstructionDoorHeadingMask = 0;
    g_AiConstructionPlacementStep = -1;
    return;
  }
  /* v17 (the user's remark of 13.11.2026: faction 4 of Massiver Angriff has room for a factory, but the AI looked
     at some forty cells of workspace 10 and found none): the bought building fits on none of the listed cells, so
     every field cell within six fields of one of the faction's buildings is tried, at most every ten seconds -
     with the half lanes, the units' room, the deposits' room and the passage test. The nearest to the
     headquarters wins. */
  /* v17q: the ten seconds count per building kind. With one timer per faction a building that never finds a place
     (17p test: the reserve headquarters, first in the queue for an hour) used up every search, and the power plant
     behind it never got one (faction 2 of Massiver Angriff: three power plants and too little Energy for 70
     minutes). */
  static uint32_t s_wideSearchAsset[8][6];
  static uint32_t s_wideSearchTick[8][6];
  static uint32_t s_wideSearchResume[8][6]; /* levels 5 and up, as AiConstructionVitalSite.resume */
  const uint32_t now = AiImproved_GameTicks();
  int wideSlot = -1;
  for (int k = 0; k < 6 && wideSlot < 0; k++) {
    if (s_wideSearchAsset[factionIndex & 7][k] == (uint32_t)armyAssetId) wideSlot = k;
  }
  if (wideSlot < 0) {
    wideSlot = 0; /* the slot searched longest ago */
    for (int k = 1; k < 6; k++) {
      if (s_wideSearchTick[factionIndex & 7][k] < s_wideSearchTick[factionIndex & 7][wideSlot]) wideSlot = k;
    }
    s_wideSearchAsset[factionIndex & 7][wideSlot] = (uint32_t)armyAssetId;
    s_wideSearchTick[factionIndex & 7][wideSlot] = 0;
    s_wideSearchResume[factionIndex & 7][wideSlot] = 0;
  }
  uint32_t &lastSearch = s_wideSearchTick[factionIndex & 7][wideSlot];
  uint32_t &resume = s_wideSearchResume[factionIndex & 7][wideSlot];
  if (!AiImproved_IsActive() || !AiImproved_IsAiFaction(factionIndex) || worldRuntime->fieldGrid == nullptr ||
      g_AiWorkspaceOwnedAsset300Runtime == nullptr || (lastSearch != 0 && now >= lastSearch && now - lastSearch < (resume != 0 ? 20u : 10u * 20u))) {
    return;
  }
  lastSearch = now == 0 ? 1 : now;
  const Q12 baseX = (g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.x;
  const Q12 baseY = (g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode->worldTransform).translation.y;
  FieldGridAsset *grid = worldRuntime->fieldGrid;
  FieldGridCell *wideCell = grid->cells;
  FieldGridCell *wideBest = nullptr;
  int64_t wideBestDistance = INT64_MAX;
  uint32_t wideBestDoorMask = 0;
  const bool vital = AiConstruction_VitalWaitedLong(factionIndex,armyAssetId);
  /* after six minutes it may narrow a lane as well, but not shut in a unit or a door */
  const bool mayNarrow = vital || AiConstruction_WaitedVeryLong(factionIndex,armyAssetId,360);
  const bool lastResort = vital || AiConstruction_WaitedVeryLong(factionIndex,armyAssetId);
  const uint32_t wideCount = grid->gridWidth * grid->gridHeight;
  /* from level 5 on the nearest cells first and only some of them in one step (AI_CONSTRUCTION_CLOSE_TESTS) */
  const bool inSteps = AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING;
  static std::vector<std::pair<int64_t,uint32_t>> wideByDistance;
  wideByDistance.clear();
  if (inSteps) {
    for (uint32_t c = 0; c < wideCount; c++) {
      const int64_t dx = (int64_t)grid->cells[c].worldX - baseX;
      const int64_t dy = (int64_t)grid->cells[c].worldY - baseY;
      const int64_t distance = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
      if (distance <= 30 * (int64_t)Q12_ONE) wideByDistance.emplace_back(distance,c);
    }
    std::sort(wideByDistance.begin(),wideByDistance.end());
  }
  int closeTests = 0;
  uint32_t c = inSteps && resume < wideByDistance.size() ? resume : 0;
  resume = 0;
  for (; c < (inSteps ? (uint32_t)wideByDistance.size() : wideCount); c++) {
    if (inSteps && closeTests >= AI_CONSTRUCTION_CLOSE_TESTS) {
      if (wideBest == nullptr) resume = c;
      break;
    }
    wideCell = grid->cells + (inSteps ? wideByDistance[c].second : c);
    const int64_t dx = (int64_t)wideCell->worldX - baseX;
    const int64_t dy = (int64_t)wideCell->worldY - baseY;
    const int64_t distance = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    if (distance >= wideBestDistance || distance > 30 * (int64_t)Q12_ONE) continue;
    if (Any(wideCell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
    if (AiImproved_NearestOwnStructureManhattanQ12(wideCell->worldX,wideCell->worldY) >
        (lastResort ? 12 : 6) * (int64_t)Q12_ONE) continue;
    /* v17p: not in a neighbour's land (ki.ini "huegelketten") */
    if (lastResort ? !AiConstruction_ResortLand(factionIndex,wideCell->worldX,wideCell->worldY) :
                     !AiImproved_InOwnLand(factionIndex,wideCell->worldX,wideCell->worldY)) continue;
    if (armyAssetId == ARM_0300_BUILDING_MDL0301 &&
        AiImproved_SecondBaseHeadquartersCell(factionIndex,wideCell->worldX,wideCell->worldY) != 0) continue;
    if (armyAssetId == ARM_0300_BUILDING_MDL0301 &&
        !AiImproved_InOwnHeadquartersLand(factionIndex,wideCell->worldX,wideCell->worldY)) continue;
    if (lastResort) {
      /* only the game's own placement test, the deposits' room and a door that leads out; a place that narrows the
         base counts as thirty fields farther away */
      if (!AiConstruction_KeepsDepositsFree(armyAssetId,wideCell->worldX,wideCell->worldY,2)) continue;
      if (!AiConstruction_CanPlaceOnCell(wideCell,armyAssetId,factionIndex,worldRuntime)) continue;
      closeTests++;
      bool keepsGround = true;
      int breadth = AI_CONSTRUCTION_DOOR_BROAD;
      const uint32_t resortMask = AiConstruction_LastResortDoorMask(armyAssetId,factionIndex,wideCell->worldX,
                                                                    wideCell->worldY,&keepsGround,true,&breadth);
      if (resortMask == 0 || (resortMask == UINT32_MAX && !keepsGround)) continue;
      if (!keepsGround && !AiConstruction_MayShutInOthers(armyAssetId)) continue;
      const bool narrows = !keepsGround ||
          AiConstruction_RingFallsApart((uint32_t)radiusMetric,wideCell->worldX,wideCell->worldY);
      if (narrows && !vital && !(mayNarrow && keepsGround)) continue;
      const int64_t resortDistance = distance + (narrows ? 30 * (int64_t)Q12_ONE : 0) +
                                     AiConstruction_NarrowDoorDetour(breadth);
      if (resortDistance >= wideBestDistance) continue;
      wideBest = wideCell;
      wideBestDistance = resortDistance;
      wideBestDoorMask = resortMask == UINT32_MAX ? 0 : resortMask;
      continue;
    }
    if (AiImproved_NeedsCoreLand(armyAssetId) &&
        !AiImproved_InCoreLand(factionIndex,wideCell->worldX,wideCell->worldY)) continue;
    if (AiImproved_InGatheringPlace(factionIndex,wideCell->worldX,wideCell->worldY,0)) continue;
    if (!AiConstruction_KeepsBaseOpen(armyAssetId,wideCell->worldX,wideCell->worldY,1) ||
        !AiConstruction_KeepsUnitsFree(armyAssetId,wideCell->worldX,wideCell->worldY) ||
        !AiConstruction_KeepsDepositsFree(armyAssetId,wideCell->worldX,wideCell->worldY,1)) continue;
    if (buildDuringAlarm && AiImproved_AlarmKeepsCellFree(factionIndex,wideCell->worldX,wideCell->worldY)) continue;
    if (!AiConstruction_CanPlaceOnCell(wideCell,armyAssetId,factionIndex,worldRuntime)) continue;
    closeTests++;
    if (AiConstruction_RingFallsApart((uint32_t)(radiusMetric + Q12_ONE),wideCell->worldX,wideCell->worldY)) continue;
    uint32_t doorMask = 0;
    if (!AiConstruction_KeepsWayOut(armyAssetId,factionIndex,wideCell->worldX,wideCell->worldY,false,&doorMask)) continue;
    wideBest = wideCell;
    wideBestDistance = distance;
    wideBestDoorMask = doorMask;
  }
  if (wideBest != nullptr) {
    AiImproved_Log(lastResort ? "Partei %d: ARM %u wartet seit Minuten auf einen Platz und wird dringend gebraucht, "
                                "Notplatz %d/%d" :
                                "Partei %d: ARM %u passt auf keinen Platz der Liste, weitere Suche findet %d/%d",
                   factionIndex,(unsigned)armyAssetId,wideBest->worldX / Q12_ONE,wideBest->worldY / Q12_ONE);
    g_AiConstructionDoorHeadingMask = wideBestDoorMask;
    AiConstruction_StrictPlaceFound(factionIndex,armyAssetId);
    AiConstructionPlanner_CreatePlacedAsset(wideBest,armyAssetId,factionIndex,worldRuntime);
    g_AiConstructionDoorHeadingMask = 0;
  }
  else if (vital && resume == 0) {
    AiConstruction_MakeRoomForVital(armyAssetId,factionIndex,worldRuntime);
  }
}

/* Called after the AI has placed an army asset: counts the placement (global counter and the faction's
   relationCounterB) and removes the first entry for that asset's registry record from the faction's pending
   primary army asset list, shifting the rest down. The registry lookup's result is not checked; an unknown id simply
   matches no entry.
*/
void AiConstructionPlanner_ConsumeFactionPendingArmyAsset
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex)

{
  FactionRelationCounter *relationCounter;
  FactionArmyAssetCount *pendingAssetCount;
  FactionArmyAssetCount remainingAssets;
  uint32_t *assetPointerCursor;
  ArmyAssetRecordPrefix *armyAsset;
  
  g_AiConstructionPendingAssetConsumedCount++;
  remainingAssets = g_GameFactionRuntimeImage.records[factionIndex].primaryArmyAssetCount;
  /* Original quirk: the lookup status is not checked (an unknown id leaves the error code in armyAsset,
     which then matches no list entry) */
  ArmyAssetRegistry_FindById(armyAssetId,&armyAsset);
  assetPointerCursor = g_GameFactionRuntimeImage.records[factionIndex].primaryArmyAssetPointersOrIds;
  relationCounter = &g_GameFactionRuntimeImage.records[factionIndex].relationCounterB;
  (*relationCounter)++;
  for (; remainingAssets != 0; remainingAssets--) {
    if (armyAsset == Thandor_U32ToPointer<ArmyAssetRecordPrefix>(*assetPointerCursor)) break; /* 32-bit format field: GameFactionRuntimeRecord.primaryArmyAssetPointersOrIds */
    assetPointerCursor++;
  }
  if (remainingAssets == 0) {
    return;
  }
  pendingAssetCount = &g_GameFactionRuntimeImage.records[factionIndex].primaryArmyAssetCount;
  (*pendingAssetCount)--;
  /* Shift the entries after the match down by one. */
  for (remainingAssets--; remainingAssets != 0; remainingAssets--) {
    *assetPointerCursor = assetPointerCursor[1];
    assetPointerCursor++;
  }
}
