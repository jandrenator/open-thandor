/*
 * Open Thandor
 * File: src/gameplay/army/jam_pass.cpp
 * Driving through a jam of the own side; see include/thandor/gameplay/army/jam_pass.h.
 */

#include <thandor/gameplay/army/jam_pass.h>
#include <vector>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/army/lines.h>

namespace {

constexpr uint32_t LOOK_TICKS = 20;            /* every second */
constexpr uint32_t STAND_TICKS = 15 * 20;      /* so long on one spot with an order */
constexpr uint32_t STAND_AGAIN_TICKS = 5 * 20; /* the same jam goes on: within AGAIN_TICKS after the last drive through */
constexpr uint32_t AGAIN_TICKS = 20 * 20;
constexpr uint32_t PASS_TICKS = 8 * 20;        /* then so long through the others */
constexpr uint32_t EXTRA_TICKS = 12 * 20;      /* and at most so long more while it still stands in another one */
constexpr int64_t STAND_Q12 = Q12_ONE / 2;

struct Unit {
  const void *model = nullptr;
  Q12 x = 0;
  Q12 y = 0;
  uint32_t since = 0;
  uint32_t passedAt = 0; /* when the last drive through ended, 0 = none */
  uint32_t passUntil = 0; /* 0: blocks and is blocked as usual */
};

std::vector<Unit> s_units;
uint32_t s_ticks = 0;
uint32_t s_nextLook = 0;
uint32_t s_passes[8];
uint32_t s_nextReport = 0;

ModelDefinition *MobileDefinition(ModelRuntimeSlot *model)
{
  ModelDefinition *definition = model != nullptr ? model->definitionOrSavedId.runtimeDefinition.get() : nullptr;
  if (definition == nullptr || definition->accelerationPerTick == 0 || definition->footprintRadius == 0 ||
      definition->targetClassIndex == 5) {
    return nullptr;
  }
  return definition;
}

int SlotOf(const ArmyRuntimeSlot *army)
{
  const ptrdiff_t slot = army == nullptr ? -1 : army - g_ArmyRuntimeSlots;
  return slot < 0 || slot >= ARMY_RUNTIME_SLOT_COUNT ? -1 : (int)slot;
}

/* the unit overlaps another one of its faction */
bool InsideAnother(int slot)
{
  const ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
  const ModelDefinition *own = MobileDefinition((army->modelRuntimeOrSavedOffset).modelRuntime);
  for (int i = 0; own != nullptr && i < ARMY_RUNTIME_SLOT_COUNT; i++) {
    const ArmyRuntimeSlot *other = &g_ArmyRuntimeSlots[i];
    if (i == slot || other->modelNodeRuntime == nullptr || other->factionIndex != army->factionIndex) continue;
    const ModelDefinition *definition = MobileDefinition((other->modelRuntimeOrSavedOffset).modelRuntime);
    if (definition == nullptr) continue;
    const int64_t dx = (int64_t)(army->modelNodeRuntime->worldTransform).translation.x -
                       (other->modelNodeRuntime->worldTransform).translation.x;
    const int64_t dy = (int64_t)(army->modelNodeRuntime->worldTransform).translation.y -
                       (other->modelNodeRuntime->worldTransform).translation.y;
    const int64_t touch = (int64_t)own->footprintRadius + definition->footprintRadius;
    if (dx * dx + dy * dy < touch * touch) return true;
  }
  return false;
}

bool Active() /* single-player only (AiImproved_JamPassActive checks single-player & !OriginalMode) */
{
  return AiImproved_JamPassActive() && g_ArmyRuntimeSlots != nullptr;
}

} // namespace

void JamPass_OnSessionStart()
{
  s_units.clear();
  s_ticks = 0;
  s_nextLook = 0;
  s_nextReport = 0;
  for (uint32_t &passes : s_passes) passes = 0;
}

void JamPass_OnSimulationStep(uint32_t stepTicks)
{
  s_ticks += stepTicks;
  if (!Active()) {
    s_units.clear();
    return;
  }
  if (s_ticks < s_nextLook) {
    return;
  }
  s_nextLook = s_ticks + LOOK_TICKS;
  if (s_units.size() != (size_t)ARMY_RUNTIME_SLOT_COUNT) {
    s_units.assign(ARMY_RUNTIME_SLOT_COUNT,Unit());
  }
  for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
    ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
    Unit &unit = s_units[(size_t)slot];
    ModelRuntimeSlot *model = army->modelNodeRuntime != nullptr ? (army->modelRuntimeOrSavedOffset).modelRuntime : nullptr;
    if (MobileDefinition(model) == nullptr || army->factionIndex < 1 || army->factionIndex > 7 ||
        !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      unit = Unit();
      continue;
    }
    const bool queued = (unit.passUntil == 0 && Lines_IsQueued(army));
    const Q12 x = (army->modelNodeRuntime->worldTransform).translation.x;
    const Q12 y = (army->modelNodeRuntime->worldTransform).translation.y;
    const int64_t dx = (int64_t)x - unit.x;
    const int64_t dy = (int64_t)y - unit.y;
    if (unit.model != model) unit = Unit();
    if (unit.model != model || (unit.passUntil == 0 && dx * dx + dy * dy > STAND_Q12 * STAND_Q12)) {
      unit.model = model;
      unit.x = x;
      unit.y = y;
      unit.since = s_ticks;
      unit.passUntil = 0;
      continue;
    }
    if (unit.passUntil != 0) {
      if (s_ticks >= unit.passUntil && (s_ticks >= unit.passUntil + EXTRA_TICKS || !InsideAnother(slot))) {
        unit.passUntil = 0;
        unit.passedAt = s_ticks;
        unit.x = x;
        unit.y = y;
        unit.since = s_ticks;
      }
      continue;
    }
    const bool again = unit.passedAt != 0 && unit.since - unit.passedAt < AGAIN_TICKS;
    const uint32_t waitThreshold = queued ? (25u * 20u) : (again ? STAND_AGAIN_TICKS : STAND_TICKS);
    if (s_ticks - unit.since >= waitThreshold) {
      unit.passUntil = s_ticks + PASS_TICKS;
      unit.x = x;
      unit.y = y;
      /* a new plan at once, now without the own units */
      ArmyMovementRuntime *movement = ModelView_Cast<ArmyMovementRuntime>(army);
      movement->retryCountdown = 0;
      movement->movementStateFlags = movement->movementStateFlags | ARMY_MOVEMENT_ROUTE_POINT_REACHED;
      s_passes[army->factionIndex & 7]++;
    }
  }
  if (s_ticks >= s_nextReport) {
    s_nextReport = s_ticks + 5 * 60 * 20;
    for (int faction = 1; faction < 8; faction++) {
      if (s_passes[faction] != 0) {
        AiImproved_Log("Partei %d: %u Mal ist eine Einheit im Stau durch eigene Einheiten hindurchgefahren (5 Minuten)",
                       faction,s_passes[faction]);
        s_passes[faction] = 0;
      }
    }
  }
}

bool JamPass_Active(ModelRuntimeSlot *moverModelRuntime)
{
  if (s_units.empty() || moverModelRuntime == nullptr) {
    return false;
  }
  const int slot = SlotOf(moverModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime);
  return slot >= 0 && s_units[(size_t)slot].passUntil != 0 && s_units[(size_t)slot].model == moverModelRuntime;
}

bool JamPass_LetsThrough(ModelRuntimeSlot *blockingModelRuntime,ModelRuntimeSlot *moverModelRuntime)
{
  if (s_units.empty()) {
    return false;
  }
  ModelDefinition *own = MobileDefinition(moverModelRuntime);
  ModelDefinition *other = MobileDefinition(blockingModelRuntime);
  if (own == nullptr || other == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *mover = moverModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  ArmyRuntimeSlot *blocker = blockingModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (mover == nullptr || blocker == nullptr || mover->modelNodeRuntime == nullptr || blocker->modelNodeRuntime == nullptr ||
      mover->factionIndex != blocker->factionIndex || mover->factionIndex < 1 || mover->factionIndex > 7) {
    return false;
  }
  if (JamPass_Active(moverModelRuntime)) {
    return true;
  }
  /* two that stand in each other after such a drive may move apart */
  const int64_t dx = (int64_t)(mover->modelNodeRuntime->worldTransform).translation.x -
                     (blocker->modelNodeRuntime->worldTransform).translation.x;
  const int64_t dy = (int64_t)(mover->modelNodeRuntime->worldTransform).translation.y -
                     (blocker->modelNodeRuntime->worldTransform).translation.y;
  const int64_t touch = (int64_t)own->footprintRadius + other->footprintRadius - Q12_ONE / 16;
  return touch > 0 && dx * dx + dy * dy < touch * touch;
}
