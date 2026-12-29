/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/map_sites.h
 *
 * Improved AI (version 17): the sites of a map, read from ki-plaetze/<level>.txt in the game directory. The file is
 * made beforehand with Ed's Terrain Overlay Reference (tools: ki_plaetze) and holds what his map editor shows as
 * overlays: the routes between the bases, the routes to the deposits, the wall rows across the narrow places of the
 * routes and the tower sites. Without a file the AI builds as before.
 *
 * The AI must not learn from the file where anyone is: only the route cells are kept (no end points, no base
 * positions), and everything is only used inside the faction's own building zone.
 */

#ifndef THANDOR_GAMEPLAY_AI_MAP_SITES_H
#define THANDOR_GAMEPLAY_AI_MAP_SITES_H

#include <vector>
#include <thandor/core/types.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/core/contracts.h>

/* Forgets the last level's sites; the file of the new level is read with the first planning pass. */
void AiMapSites_OnSessionStart();

/* Start of a faction's planning pass: reads the file when that is still due and notes the faction's walls, towers
   and buildings. */
void AiMapSites_BeginFaction(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

bool AiMapSites_Loaded();
/* v17j: the point lies in a narrow place of the map file (within 2.5 units of one of its wall rows); false without
   a file. Used for the spacing of the units (ArmyEvade_HoldForUnitAhead). */
bool AiMapSites_InNarrowPlace(Q12 worldX,Q12 worldY);
/* v17h: a storage building of the bridge rule is being placed (it is not kept away from the narrow places) */
void AiMapSites_SetStorageBridge(bool active);

/* The cells of the faction's routes to its deposits (the detours as well), for the scout: it drives along them
   instead of into the unknown at large. nullptr without a file or for another field grid. */
const std::vector<uint32_t> *AiMapSites_DepositRouteCells(FactionRuntimeIndex factionIndex,const FieldGridAsset *grid);

/* A building of the planning faction at this field cell leaves the routes and the wall rows alone. pass 0: a strip
   as wide as the widest vehicle (1.3 fields) stays free on both sides of every route line, pass 1: half of it,
   pass 2 and up: no rule (v17g: silos and tanks still keep off the wall rows). Extractors and walls are exempt;
   towers may stand at a wall row, other buildings keep away from it. Always true without a file. */
bool AiMapSites_BuildingAllowed(PckArmyAssetIdCatalog armyAssetId,Q12 worldX,Q12 worldY,int pass);

/* The faction has chosen wall rows (so walls and their research are worth something to it). */
bool AiMapSites_HasWallPlan(FactionRuntimeIndex factionIndex);
/* v17q: distance (Q12) from the field at the point to the nearest route of the map file (the faction's own routes
   and the shared ones); INT64_MAX without a map file or for a point off the grid. */
/* The point of the faction's routes (and the shared ones) nearest to a point, at most reachQ12 away; false when there
   is none. Scans the whole map: keep the answer. */
bool AiMapSites_NearestRoutePoint(Q12 worldX,Q12 worldY,FactionRuntimeIndex factionIndex,int64_t reachQ12,Q12 *outX,
                                  Q12 *outY);
int64_t AiMapSites_RouteDistanceAt(Q12 worldX,Q12 worldY,FactionRuntimeIndex factionIndex);

/* The next wall piece of the faction's chosen rows that can be placed now. types lists the wall assets the faction
   can produce (the row's own type is taken from them); forcedType != 0 asks for a place for exactly this asset
   (a wall that is already bought). False when no piece fits now. */
bool AiMapSites_NextWallPiece(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
                              const uint32_t *types,int typeCount,uint32_t forcedType,
                              FieldGridCell **outCell,uint32_t *outAssetId,uint32_t *outHeading);

struct AiMapTowerCandidate {
  FieldGridCell *cell;
  uint32_t heading; /* toward the way out of the base */
  int64_t score;    /* lower is better, within the same kind */
  bool atWall;      /* beside one of the faction's wall rows (else one of the map's tower sites) */
};

/* Places for a defence building of this footprint radius, best first: beside the faction's wall rows (one tower
   on each side of the route, the middle stays free), then the map's tower sites in reach of the base. The caller
   still runs the placement tests. */
void AiMapSites_CollectTowerCandidates(FactionRuntimeIndex factionIndex,int towerRadiusQ12,
                                       std::vector<AiMapTowerCandidate> *outCandidates);

/* v17n: split routes. Up to maxRoutes detours from (fromX,fromY) to (toX,toY) through the map file's route network
   ("weg" and "wegalt" lines), each of them leaving the direct route and the detours found before for at least
   5 fields (3 fields apart) and at most 60 % (plus 12 fields) longer. For each detour one or two points along the
   stretch it runs apart (outRoutes[i]) and how much longer it is in percent (outDetourPercent[i]). Returns the
   number found; 0 without a file, without a network near both ends (18 fields) or without a usable detour, with a
   short German reason in *outReason for the AI log. */
struct AiMapRouteVia {
  Q12 x[2];
  Q12 y[2];
  int count;
};
int AiMapSites_AlternativeRoutes(Q12 fromX,Q12 fromY,Q12 toX,Q12 toY,int maxRoutes,AiMapRouteVia *outRoutes,
                                 int *outDetourPercent,const char **outReason);

/* v17t: the plain name of the running level as in ki-plaetze/<name>.txt (gameplay/army/lines.cpp reads the route
   network of that file for the own pathing, at every level). False when the level has no name. */
bool AiMapSites_LevelFileNameOf(char *out,size_t size);

#endif
