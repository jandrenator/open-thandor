/*
 * Open Thandor
 * File: src/gameplay/army/avoid.cpp
 * Mutual avoidance of moving units of the own edition (v17w, not part of the original game); see
 * include/thandor/gameplay/army/avoid.h.
 */

#include <thandor/gameplay/army/avoid.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/drive_own.h>
#include <thandor/gameplay/army/lines.h>

namespace {

constexpr int BUCKET_SHIFT = 14;                 /* buckets of 4 x 4 fields */
constexpr int BUCKET_COUNT = 4096;

uint32_t s_ticks = 0;
uint32_t s_stepTicks = 1;
uint32_t s_reportTick = 0;

/* One unit of this step's snapshot. */
struct Entry {
  ArmyRuntimeSlot *army = nullptr;
  ModelRuntimeSlot *model = nullptr;
  double vx = 0.0;                 /* Q12 per tick */
  double vy = 0.0;
  double speed = 0.0;              /* cached sqrt(vx^2 + vy^2) */
  int radius = 0;
  int bucketX = 0;
  int bucketY = 0;
  int next = -1;
  bool avoider = false;            /* it avoids as well (wheels, tracks, water) and drives */
};

/* What the module keeps of a unit from step to step. */
struct Memory {
  const void *model = nullptr;
  Q12 lastX = 0;
  Q12 lastY = 0;
  bool seen = false;
  int lastChoice = 0;              /* the candidate taken the last time it avoided (0: its wish) */
  uint32_t lastTick = 0;
};

std::vector<Entry> s_entries;
std::vector<Memory> s_memory;
int s_bucketHead[BUCKET_COUNT];
std::vector<int> s_dirtyBuckets;
bool s_bucketsInitialized = false;
bool s_snapshotValid = false;

struct Stats {
  uint32_t tested = 0;             /* ticks a driving unit had units near it */
  uint32_t conflicts = 0;          /* ... and its wish would have touched one within the horizon */
  uint32_t steered = 0;            /* it took another heading */
  uint32_t slowed = 0;             /* it drove slower */
  uint32_t stood = 0;              /* it crawled a tick (instead of a stop) */
  uint32_t probesBlocked = 0;      /* a heading was left out for blocked ground ahead */
};

Stats s_stats;

int SlotOf(const ArmyRuntimeSlot *army)
{
  if (army == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  const ptrdiff_t index = army - g_ArmyRuntimeSlots;
  return (index >= 0 && index < ARMY_RUNTIME_SLOT_COUNT) ? (int)index : -1;
}

int BucketIndex(int bucketX,int bucketY)
{
  const uint32_t hash = (uint32_t)bucketX * 92837111u ^ (uint32_t)bucketY * 689287499u;
  return (int)(hash & (BUCKET_COUNT - 1));
}

/* A runtime class that moves on the ground or the water (not an aircraft). */
bool GroundClass(int classId)
{
  return classId == MODEL_RUNTIME_CLASS_01_GROUND || classId == MODEL_RUNTIME_CLASS_02_TRACKED ||
         classId == MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER || classId == MODEL_RUNTIME_CLASS_17_DEPLOYING_GLIDER ||
         classId == MODEL_RUNTIME_CLASS_18 || classId == MODEL_RUNTIME_CLASS_19_WATER_SURFACE;
}

/* The classes that steer with ArmyGroundMovement_SteerAndDrive and so avoid as well. */
bool AvoiderClass(int classId)
{
  return classId == MODEL_RUNTIME_CLASS_01_GROUND || classId == MODEL_RUNTIME_CLASS_02_TRACKED ||
         classId == MODEL_RUNTIME_CLASS_18 || classId == MODEL_RUNTIME_CLASS_19_WATER_SURFACE;
}

void Direction(uint32_t angle,double *outX,double *outY)
{
  const FixedSinCos sinCos = FixedMath_SinCosScaled((AngleTurn32)(angle & FIXED_ANGLE16_MASK),0x1000);
  *outX = (double)sinCos.cosValue / 4096.0;
  *outY = (double)sinCos.sinValue / 4096.0;
}

void Report()
{
  if (s_ticks - s_reportTick < 5u * 60u * 20u) {
    return;
  }
  s_reportTick = s_ticks;
  if (!AiImproved_AvoidMovingActive()) {
    return;
  }
  AiImproved_Log("Ausweichen fahrend: %u Takte mit Einheiten in der Naehe, %u davon mit drohendem Zusammenstoss; "
                 "%u-mal anders gelenkt, %u-mal langsamer, %u-mal fast angehalten; %u Richtungen wegen Hindernis "
                 "verworfen",
                 s_stats.tested,s_stats.conflicts,s_stats.steered,s_stats.slowed,s_stats.stood,s_stats.probesBlocked);
  s_stats = Stats();
}

void BuildSnapshot()
{
  s_entries.clear();
  s_snapshotValid = false;
  if (!s_bucketsInitialized) {
    for (int bucket = 0; bucket < BUCKET_COUNT; bucket++) {
      s_bucketHead[bucket] = -1;
    }
    s_bucketsInitialized = true;
  }
  else {
    for (int b : s_dirtyBuckets) {
      s_bucketHead[b] = -1;
    }
    s_dirtyBuckets.clear();
  }
  if (g_ArmyRuntimeSlots == nullptr) {
    return;
  }
  if (s_memory.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_memory.assign(ARMY_RUNTIME_SLOT_COUNT,Memory());
  }
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    Memory &memory = s_memory[(size_t)slot];
    ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
    if (army->modelNodeRuntime == nullptr || model == nullptr || model->health == 0) {
      memory.seen = false;
      continue;
    }
    ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
    if (definition == nullptr || definition->accelerationPerTick == 0 || definition->footprintRadius == 0 ||
        !GroundClass((int)definition->runtimeClassId)) {
      memory.seen = false;
      continue;
    }
    const Q12 x = (army->modelNodeRuntime->worldTransform).translation.x;
    const Q12 y = (army->modelNodeRuntime->worldTransform).translation.y;
    Entry entry;
    entry.army = army;
    entry.model = model;
    entry.radius = (int)definition->footprintRadius;
    if (memory.seen && memory.model == model) {
      entry.vx = (double)(x - memory.lastX) / (double)s_stepTicks;
      entry.vy = (double)(y - memory.lastY) / (double)s_stepTicks;
      entry.speed = sqrt(entry.vx * entry.vx + entry.vy * entry.vy);
    }
    if (memory.model != model) {
      memory = Memory();
      memory.model = model;
    }
    memory.lastX = x;
    memory.lastY = y;
    memory.seen = true;
    const bool driving = Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) &&
                         !Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED);
    entry.avoider = driving && AvoiderClass((int)definition->runtimeClassId);
    entry.bucketX = x >> BUCKET_SHIFT;
    entry.bucketY = y >> BUCKET_SHIFT;
    const int bucket = BucketIndex(entry.bucketX,entry.bucketY);
    if (s_bucketHead[bucket] < 0) {
      s_dirtyBuckets.push_back(bucket);
    }
    entry.next = s_bucketHead[bucket];
    s_bucketHead[bucket] = (int)s_entries.size();
    s_entries.push_back(entry);
  }
  s_snapshotValid = true;
}

/* Lifts the unit's disc from the scratch grid for the ground tests and puts it back. */
struct LiftedDisc {
  ModelRuntimeSlot *model = nullptr;
  int classId = -1;
  bool lifted = false;

  bool Lift()
  {
    if (lifted) {
      return true;
    }
    if (model == nullptr || classId < 0 || classId >= 24 ||
        g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId] == nullptr ||
        g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId] == nullptr) {
      return false;
    }
    g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId](ModelView_Cast<GameEntityRuntime>(model));
    lifted = true;
    return true;
  }

  ~LiftedDisc()
  {
    if (lifted) {
      g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId](ModelView_Cast<GameEntityRuntime>(model));
    }
  }
};

} // namespace

void Avoid_OnSessionStart()
{
  s_ticks = 0;
  s_stepTicks = 1;
  s_reportTick = 0;
  s_entries.clear();
  s_memory.clear();
  s_snapshotValid = false;
  s_stats = Stats();
}

void Avoid_OnSimulationStep(uint32_t stepTicks)
{
  s_ticks += stepTicks;
  s_stepTicks = stepTicks != 0 ? stepTicks : 1;
  if (AiImproved_AvoidMovingActive()) {
    BuildSnapshot();
  }
  else if (s_snapshotValid) {
    s_entries.clear();
    s_snapshotValid = false;
  }
  Report();
}

bool Avoid_Steer(ModelRuntimeSlot *modelRuntime,int currentAdvanceQ12,uint32_t targetDistance,Q12 routePointXQ12,
                 Q12 routePointYQ12,uint32_t *ioDesiredHeading,int *outAdvanceCapQ12)
{
  *outAdvanceCapQ12 = -1;
  if (!s_snapshotValid || s_entries.empty() || modelRuntime == nullptr || g_GridScratchPrimary == nullptr ||
      (int)targetDistance < AVOID_MIN_POINT_DISTANCE_Q12 || !AiImproved_AvoidMovingActive()) {
    return false;
  }
  ArmyRuntimeSlot *army = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
  const int slot = SlotOf(army);
  if (slot < 0 || definition == nullptr || army->modelNodeRuntime == nullptr || definition->footprintRadius == 0 ||
      definition->movementSpeed <= 0 || s_memory.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT ||
      !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED)) {
    return false;
  }
  {
    /* the route point is the final target: the last fields are left to arriving */
    const ArmyMovementRuntime *movement = reinterpret_cast<const ArmyMovementRuntime *>(army);
    if ((int)targetDistance < AVOID_FINAL_TARGET_Q12 &&
        abs(routePointXQ12 - movement->movementTargetWorldXQ12) <= 0x40 &&
        abs(routePointYQ12 - movement->movementTargetWorldYQ12) <= 0x40) {
      return false;
    }
  }
  Memory &memory = s_memory[(size_t)slot];
  if (memory.model != modelRuntime) {
    return false; /* not in this step's snapshot (just built, or not a ground unit) */
  }
  ModelRuntimeNode *node = army->modelNodeRuntime;
  const Q12 x = (node->worldTransform).translation.x;
  const Q12 y = (node->worldTransform).translation.y;
  const uint32_t facing = (uint32_t)(node->modelPayload).worldRotationAngle2 & FIXED_ANGLE16_MASK;
  const uint32_t wish = *ioDesiredHeading & FIXED_ANGLE16_MASK;
  const double topSpeed = (double)definition->movementSpeed;
  const int radius = (int)definition->footprintRadius;

  /* the nearest units around it (keep the closest AVOID_MAX_NEIGHBOURS even in 40+ unit crowds!) */
  AvoidCore::Near nearUnits[AVOID_MAX_NEIGHBOURS];
  double nearDistSq[AVOID_MAX_NEIGHBOURS];
  int nearCount = 0;
  int farthestIndex = 0;
  double senseRange = radius + 2.0 * 0x1000 + (double)AVOID_HORIZON_TICKS * 3.0 * topSpeed;
  if (senseRange > AVOID_SENSE_MAX_Q12) {
    senseRange = AVOID_SENSE_MAX_Q12;
  }
  const int bucketRadius = ((int)senseRange >> BUCKET_SHIFT) + 1;
  const int ownBucketX = x >> BUCKET_SHIFT;
  const int ownBucketY = y >> BUCKET_SHIFT;
  ModelRuntimeSlot *ownLink = (modelRuntime->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime;
  for (int bucketY = ownBucketY - bucketRadius; bucketY <= ownBucketY + bucketRadius; bucketY++) {
    for (int bucketX = ownBucketX - bucketRadius; bucketX <= ownBucketX + bucketRadius; bucketX++) {
      for (int index = s_bucketHead[BucketIndex(bucketX,bucketY)]; index >= 0;
           index = s_entries[(size_t)index].next) {
        const Entry &entry = s_entries[(size_t)index];
        if (entry.bucketX != bucketX || entry.bucketY != bucketY || entry.army == army || entry.model == ownLink ||
            (entry.model->classState).linkedArmyRuntimeOrSavedOffset.modelRuntime == modelRuntime ||
            entry.army->modelNodeRuntime == nullptr || entry.model->health == 0) {
          continue;
        }
        /* where it stands now (it may have moved already this step), how it moved last step */
        const double dx = (double)((entry.army->modelNodeRuntime->worldTransform).translation.x - x);
        const double dy = (double)((entry.army->modelNodeRuntime->worldTransform).translation.y - y);
        const double distSq = dx * dx + dy * dy;
        const double reach = (double)(radius + entry.radius + AVOID_MARGIN_Q12);
        const double otherSpeed = entry.speed;
        const double relevant = reach + (double)AVOID_HORIZON_TICKS * (topSpeed + otherSpeed);
        if (distSq > relevant * relevant) {
          continue;
        }
        int dstIndex;
        if (nearCount < AVOID_MAX_NEIGHBOURS) {
          dstIndex = nearCount++;
          if (dstIndex == 0 || distSq > nearDistSq[farthestIndex]) {
            farthestIndex = dstIndex;
          }
        }
        else if (distSq < nearDistSq[farthestIndex]) {
          dstIndex = farthestIndex;
          nearDistSq[dstIndex] = distSq;
          farthestIndex = 0;
          for (int k = 1; k < AVOID_MAX_NEIGHBOURS; k++) {
            if (nearDistSq[k] > nearDistSq[farthestIndex]) {
              farthestIndex = k;
            }
          }
        }
        else {
          continue;
        }
        nearDistSq[dstIndex] = distSq;
        AvoidCore::Near &other = nearUnits[dstIndex];
        other.dx = dx;
        other.dy = dy;
        other.vx = entry.vx;
        other.vy = entry.vy;
        other.reach = reach;
        other.reciprocal = entry.avoider && otherSpeed > 0.0;
      }
    }
  }
  const bool recent = s_ticks - memory.lastTick <= 2u * s_stepTicks + 1u;
  if (nearCount == 0) {
    memory.lastChoice = 0;
    return false;
  }
  s_stats.tested++;
  /* GridScratch_TestProjectedCellMaskBands only tests BLOCKED, static building LOW_BANDS, and terrain bits
     (never mobile HIGH_DISTANCE_BANDS), so lifting/re-stamping the mover's own mobile disc is unnecessary! */
  const AvoidCore::Choice choice = AvoidCore::Choose(
      nearUnits,nearCount,wish,facing,(double)currentAdvanceQ12,topSpeed,recent,memory.lastChoice,Direction,
      [&](uint32_t heading) {
        const FixedSinCos ahead = FixedMath_SinCosScaled((AngleTurn32)heading,radius + 0x1000);
        return GridScratch_TestProjectedCellMaskBands(y + ahead.sinValue,x + ahead.cosValue,
                                                      (uint8_t)definition->footprintRadiusClass,
                                                      (uint8_t)definition->terrainTraversalClass);
      },
      &s_stats.probesBlocked);
  if (!choice.conflict) {
    memory.lastChoice = 0;
    return false; /* nothing within the horizon (or nothing usable): drive as before */
  }
  s_stats.conflicts++;
  memory.lastChoice = choice.code;
  memory.lastTick = s_ticks;
  if (choice.step == 0 && choice.speed == 0) {
    return false; /* the wish itself was still the best */
  }
  if (choice.step != 0) {
    *ioDesiredHeading = (wish + (uint32_t)(choice.step * (int)AVOID_STEP)) & FIXED_ANGLE16_MASK;
    s_stats.steered++;
  }
  if (choice.speed == 1) {
    *outAdvanceCapQ12 = definition->movementSpeed / 2;
    s_stats.slowed++;
  }
  else if (choice.speed == 2) {
    const int crawl = (int)((double)definition->movementSpeed * AVOID_CRAWL_SHARE);
    *outAdvanceCapQ12 = crawl > 0 ? crawl : 1;
    s_stats.stood++;
  }
  return true;
}
