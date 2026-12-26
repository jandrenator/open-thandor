/*
 * Open Thandor
 * File: src/gameplay/army/wall_gate.cpp
 * Walls that let a whole group through (not part of the original game); see
 * include/thandor/gameplay/army/wall_gate.h.
 */

#include <thandor/gameplay/army/wall_gate.h>
#include <stdlib.h>
#include <algorithm>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/gameplay/ai/improved.h>

namespace {

constexpr int LEAD_SPARE_TICKS = 6;              /* down this much before the unit arrives */
constexpr int LEAD_MAX_Q12 = 0x1000 * 5 / 2;     /* never opened from further away than this */
constexpr int LEAD_SAMPLES = 4;                  /* points tested on the way ahead */

/* One ground unit of this step. */
struct Unit {
  int faction;
  Q12 x;
  Q12 y;
  int radius;
  int vx;          /* Q12 per tick; 0 for a unit that stands */
  int vy;
  int targetRange; /* the larger of |dx| and |dy| to the final target: no wall behind it is opened */
};

struct Memory {
  const void *model = nullptr;
  Q12 x = 0;
  Q12 y = 0;
};

std::vector<Unit> s_units;
std::vector<Memory> s_memory;

bool GroundClass(int classId)
{
  return classId == MODEL_RUNTIME_CLASS_01_GROUND || classId == MODEL_RUNTIME_CLASS_02_TRACKED ||
         classId == MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER || classId == MODEL_RUNTIME_CLASS_17_DEPLOYING_GLIDER ||
         classId == MODEL_RUNTIME_CLASS_18 || classId == MODEL_RUNTIME_CLASS_19_WATER_SURFACE;
}

bool Touches(int64_t deltaX,int64_t deltaY,int64_t reach)
{
  return deltaX * deltaX + deltaY * deltaY <= reach * reach;
}

} // namespace

void WallGate_OnSessionStart()
{
  s_units.clear();
  s_memory.clear();
}

void WallGate_OnSimulationStep(uint32_t stepTicks)
{
  s_units.clear();
  if (!AiImproved_WallPassageActive() || g_ArmyRuntimeSlots == nullptr) {
    s_memory.clear();
    return;
  }
  if (s_memory.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_memory.assign(ARMY_RUNTIME_SLOT_COUNT,Memory());
  }
  const int ticks = stepTicks != 0 ? (int)stepTicks : 1;
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    Memory &memory = s_memory[(size_t)slot];
    ModelRuntimeSlot *model = (army->modelRuntimeOrSavedOffset).modelRuntime;
    ModelDefinition *definition = model != nullptr ? model->definitionOrSavedId.runtimeDefinition.get() : nullptr;
    if (army->modelNodeRuntime == nullptr || definition == nullptr || model->health == 0 ||
        definition->accelerationPerTick == 0 || definition->footprintRadius == 0 ||
        !GroundClass((int)definition->runtimeClassId)) {
      memory.model = nullptr;
      continue;
    }
    Unit unit = {};
    unit.faction = (int)army->factionIndex;
    unit.x = (army->modelNodeRuntime->worldTransform).translation.x;
    unit.y = (army->modelNodeRuntime->worldTransform).translation.y;
    unit.radius = (int)definition->footprintRadius;
    if (memory.model == model && Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      const ArmyMovementRuntime *movement = reinterpret_cast<const ArmyMovementRuntime *>(army);
      unit.vx = (unit.x - memory.x) / ticks;
      unit.vy = (unit.y - memory.y) / ticks;
      unit.targetRange = std::max(abs(movement->movementTargetWorldXQ12 - unit.x),
                                  abs(movement->movementTargetWorldYQ12 - unit.y));
    }
    memory.model = model;
    memory.x = unit.x;
    memory.y = unit.y;
    s_units.push_back(unit);
  }
}

bool WallGate_Wanted(ModelRuntimeSlot *wallModel)
{
  if (s_units.empty() || !AiImproved_WallPassageActive()) {
    return false;
  }
  const ModelRuntimeVerticalDeploymentView *wall = ModelView_Cast<ModelRuntimeVerticalDeploymentView>(wallModel);
  const ModelDefinitionVerticalDeploymentView *definition = wall->modelDefinition;
  const ArmyRuntimeSlot *wallArmy = wall->ownerArmyRuntime;
  if (wallArmy == nullptr || wall->rootModelNode == nullptr || definition->footprintRadius == 0) {
    return false;
  }
  const Q12 wallX = (wall->rootModelNode->worldTransform).translation.x;
  const Q12 wallY = (wall->rootModelNode->worldTransform).translation.y;
  const int wallRadius = (int)definition->footprintRadius;
  const bool raised = (wall->deploymentState).deploymentTravelQ12 == 0;
  const int step = std::max(1,abs((int)definition->verticalDeploymentStepQ12PerTick));
  const int leadTicks = abs((int)definition->deploymentTravelLimitQ12) / step + LEAD_SPARE_TICKS;
  for (const Unit &unit : s_units) {
    const int reach = wallRadius + unit.radius;
    const int deltaX = wallX - unit.x;
    const int deltaY = wallY - unit.y;
    if (abs(deltaX) > reach + LEAD_MAX_Q12 || abs(deltaY) > reach + LEAD_MAX_Q12 ||
        AiImproved_WallClosedFor((int)wallArmy->factionIndex,unit.faction)) {
      continue;
    }
    /* on it: it must not rise under the unit, driving or not */
    if (!raised && Touches(deltaX,deltaY,reach)) {
      return true;
    }
    const int speed = std::max(abs(unit.vx),abs(unit.vy));
    if (speed == 0) {
      continue;
    }
    const int aheadTicks = std::min(leadTicks,std::min(LEAD_MAX_Q12,unit.targetRange) / speed);
    for (int sample = 1; sample <= LEAD_SAMPLES; sample++) {
      const int64_t aheadX = (int64_t)unit.vx * aheadTicks * sample / LEAD_SAMPLES;
      const int64_t aheadY = (int64_t)unit.vy * aheadTicks * sample / LEAD_SAMPLES;
      if (Touches(deltaX - aheadX,deltaY - aheadY,reach)) {
        return true;
      }
    }
  }
  return false;
}

bool WallGate_LetsThrough(ModelRuntimeSlot *candidateModel,ModelRuntimeSlot *moverModel)
{
  if (candidateModel->definitionOrSavedId.runtimeDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_23 ||
      !AiImproved_WallPassageActive()) {
    return false;
  }
  const ModelRuntimeVerticalDeploymentView *wall = ModelView_Cast<ModelRuntimeVerticalDeploymentView>(candidateModel);
  const ArmyRuntimeSlot *moverArmy = moverModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  return wall->ownerArmyRuntime != nullptr && moverArmy != nullptr &&
         (wall->deploymentState).deploymentTravelQ12 <= wall->modelDefinition->deploymentTravelLimitQ12 &&
         !AiImproved_WallClosedFor((int)wall->ownerArmyRuntime->factionIndex,(int)moverArmy->factionIndex);
}
