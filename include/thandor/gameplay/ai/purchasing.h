/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/purchasing.h
 * Reverse engineering by idkFoxes 2026
 */

#ifndef THANDOR_GAMEPLAY_AI_PURCHASING_H
#define THANDOR_GAMEPLAY_AI_PURCHASING_H

#include <thandor/assets/army/types.h>
#include <thandor/core/types.h>
#include <thandor/gameplay/ai/types.h>
#include <thandor/gameplay/faction/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/core/contracts.h>

AiCandidateScore32 AiArmyCandidate_ComputeAverageCompatibleAssetScore (const AiArmyScoreWeights *scoreWeights,FactionRuntimeIndex factionIndex, ModelRuntimeClassId runtimeClassId);

bool AiPurchasePlanner_ExecuteAffordableCandidates(FactionRuntimeIndex factionIndex);

void AiArmyCandidate_AddBestDefenseAsset(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

void AiArmyCandidate_AddBestExplorationAsset(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

void AiArmyCandidate_AddBestAttackAsset(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

bool AiPurchaseCandidate_HasEligibleProducer
          (AiCandidateWorkspaceEntry *candidateEntry,FactionRuntimeIndex factionIndex);

void AiPurchaseCandidate_ApplyToFaction(AiCandidateWorkspaceEntry *candidateEntry,FactionRuntimeIndex factionIndex);

void AiStructureCandidate_AddResourceStorage
          (AiCandidateScore32 baseWeight,PckArmyAssetIdCatalog candidateArmyAssetId,
          FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

void AiResourceCandidate_AddPowerPlant(FactionRuntimeIndex factionIndex);

AiCandidateScore32 AiArmyCandidate_ComputeFactionWeightedScore
          (const AiArmyScoreWeights *scoreWeights,FactionRuntimeIndex factionIndex,
          ArmyAssetRecord *armyAssetRecord);

extern const AiArmyScoreWeights g_AiArmyCandidateScoreWeightsVariantC15;

/* From level 1 on: aircraft and laser coils up to the level's number (see AiImproved_ExtrasActive). */
void AiArmyCandidate_AddQuotaAssets(FactionRuntimeIndex factionIndex);
void AiArmyCandidate_AddIdleFactoryAssets(FactionRuntimeIndex factionIndex);
/* v17: a Jeep Wiesel or PSW Dingo to look for the resource the faction lacks, when it has none. */
void AiArmyCandidate_AddScoutAsset(FactionRuntimeIndex factionIndex);

/* v17: the next piece of the faction's wall rows (ARM 380..382) to the top of the list, one piece at a time and
   only with a reserve left; without a producible wall the cheapest wall technology on offer. */
void AiArmyCandidate_AddWallAsset(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* v17 (the user's wish of 14.11.2026): outdated gun towers are replaced. In peace, one at a time: when the faction
   can build a tower of a heavier kind than one that stands (light 370.., medium 360.., heavy 350..), the heavier one
   is bought; once it stands - at a wall row or a tower site, like every new tower - the old one is dismantled. */
void AiArmyCandidate_AddTowerReplacement(FactionRuntimeIndex factionIndex);
bool AiArmyCandidate_TowerReplacementPending(FactionRuntimeIndex factionIndex);
void AiArmyCandidate_OnDefencePlaced(FactionRuntimeIndex factionIndex,PckArmyAssetIdCatalog armyAssetId);

#endif /* THANDOR_GAMEPLAY_AI_PURCHASING_H */
