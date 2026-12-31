/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/construction.h
 * Reverse engineering by idkFoxes 2026
 */

#ifndef THANDOR_GAMEPLAY_AI_CONSTRUCTION_H
#define THANDOR_GAMEPLAY_AI_CONSTRUCTION_H

#include <thandor/core/types.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/core/contracts.h>

void AiConstructionPlanner_PlaceSpecialAssetFromWorkspace
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime);

bool AiConstructionPlanner_ProcessPendingAssetRequests
          (FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

void AiConstructionPlanner_PlaceTritiumStorageNearResourceSite(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime);

void AiConstructionPlanner_PlaceExtendedAssetNearFactionAnchor
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime);

void AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
          WorldRuntimeContext *worldRuntime);

void AiConstructionPlanner_ConsumeFactionPendingArmyAsset
          (PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex);

/* Test aid (OPEN_THANDOR_AI_SITE_LOG): logs the deposits near the planning faction's buildings every two minutes. */
void AiConstructionPlanner_LogDeposits(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* Repairs: whether a pioneer at the deposit site siteX/siteY can found a base: a deposit cell within 3 world units
   takes the extractor (ground and buildings only, no support test) and a cell within 5 units of it takes the
   headquarters. */
/* v17h: an extractor of the cell's kind already stands on the deposit (connected resource cells) of this cell */
bool AiConstructionPlanner_DepositTaken(const FieldGridCell *cell,WorldRuntimeContext *worldRuntime);
bool AiConstructionPlanner_ExtractorGroundNear(PckArmyAssetIdCatalog extractorAssetId,Q12 siteX,Q12 siteY,
                                               WorldRuntimeContext *worldRuntime);
bool AiConstructionPlanner_CanFoundBaseAt(PckArmyAssetIdCatalog extractorAssetId,Q12 siteX,Q12 siteY,
                                          WorldRuntimeContext *worldRuntime);

void AiConstructionPlanner_DumpMapOnce(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* Repairs / improved AI: a base site exists now where the next storage building of the chain toward the deposit at
   bridgeX/bridgeY can go (see AiConstructionPlanner_PlaceTritiumStorageNearResourceSite). The purchase asks before
   it buys the building: without such a site the building would go where the original puts it and bring the chain
   no nearer. */
bool AiConstructionPlanner_BridgeStepPossible(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime,
                                              Q12 bridgeX,Q12 bridgeY);

/* Repairs: a deposit cell next to one of the faction's standing pioneer vehicles takes this extractor (ARM 330 /
   332) now. The purchase asks, so that the mine is bought for a pioneer whose deposit has no placeable workspace
   site (AiImproved_AddPioneerExtractorCandidate); the placement uses the same search. */
/* v18o tropfenform_ausfahren: the point lies in the drop shape in front of the door of one of the planning faction's
   factories (workspace 00); outExit is a point 2 fields beyond the shape's tip, straight out of that door. */
bool AiConstruction_PointInDropShape(Q12 worldX,Q12 worldY,Q12 *outExitX,Q12 *outExitY);
bool AiConstructionPlanner_ExtractorFitsNextToPioneer(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                                      WorldRuntimeContext *worldRuntime);

/* v17: a deposit cell within reach of the faction's buildings takes this extractor (ARM 330 / 332) now, wherever
   on the deposit that is. The workspace sites are one cell per deposit, and that cell moves toward the faction's
   nearest building - right beside the storage building that was put up to reach the deposit, where the extractor
   no longer fits (Massiver Angriff, 14.11.2026: "Bruecke erreicht sie nicht" although one tank was enough). The
   purchase and the placement both ask here. */
/* The pioneer waiting beside a deposit turns into a pioneer base where it stands. PlaceKeepsWayOut: that base there does
   not close the faction's way out; FindPioneerPlace: the nearest place beside the deposit where it does not. */
bool AiConstruction_PioneerPlaceKeepsWayOut(PckArmyAssetIdCatalog pioneerBaseAssetId,FactionRuntimeIndex factionIndex,
                                            Q12 worldX,Q12 worldY);
bool AiConstruction_FindPioneerPlace(PckArmyAssetIdCatalog pioneerBaseAssetId,FactionRuntimeIndex factionIndex,
                                     Q12 siteX,Q12 siteY,Q12 unitX,Q12 unitY,const FieldGridAsset *grid,Q12 *outX,Q12 *outY);
/* the site takes a mine or pump without closing the base's way out (improved AI; always true without it) */
bool AiConstructionPlanner_ExtractorSiteUsable(PckArmyAssetIdCatalog armyAssetId,const FieldGridCell *cell,
                                               FactionRuntimeIndex factionIndex);
bool AiConstructionPlanner_ExtractorFitsInZone(PckArmyAssetIdCatalog armyAssetId,FactionRuntimeIndex factionIndex,
                                               WorldRuntimeContext *worldRuntime);

extern ModelRuntimeSlot *g_AiWorkspaceOwnedAsset300Runtime;

#endif /* THANDOR_GAMEPLAY_AI_CONSTRUCTION_H */
