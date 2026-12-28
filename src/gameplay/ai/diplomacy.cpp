/*
 * Open Thandor
 * File: src/gameplay/ai/diplomacy.cpp
 * Diplomacy of the improved AI (own edition, not part of the original game); see
 * include/thandor/gameplay/ai/diplomacy.h. The arithmetic is in diplomacy_core.h.
 */

#include <thandor/gameplay/ai/diplomacy.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

#include <thandor/thandor.h>
#include <thandor/gameplay/ai/diplomacy_core.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/faction/relations.h>
#include <thandor/platform/sdl3/platform.h>
#include <thandor/ui/ingame/key_commands.h>

using namespace DiplomacyCore;

namespace {

constexpr int FACTIONS = 8; /* records 1..7 are factions, 0 is neutral */
constexpr uint32_t SECOND = 20;
constexpr uint32_t MINUTE = 60 * SECOND;
constexpr uint32_t THINKING_TICKS = 4 * SECOND;       /* an offer is answered after this time */
constexpr uint32_t OFFER_OPEN_TICKS = 5 * MINUTE;     /* an own offer nobody answers is withdrawn */
constexpr uint32_t OFFER_PAUSE_TICKS = 10 * MINUTE;   /* until the AI offers again to the same faction */
constexpr uint32_t PRICE_OPEN_TICKS = 3 * MINUTE;
constexpr uint32_t ALLIANCE_AFTER_TICKS = 3 * MINUTE; /* of peace */
constexpr uint32_t OFFER_ALLIANCE_AFTER_TICKS = 5 * MINUTE;
constexpr uint32_t CAPITULATION_OPEN_TICKS = 3 * MINUTE;
constexpr uint32_t CAPITULATION_PAUSE_TICKS = 5 * MINUTE;
constexpr uint32_t BETRAYAL_WARNING_TICKS = 60 * SECOND;
constexpr uint32_t BETRAYAL_FIRST_TICKS = 6 * MINUTE;
constexpr uint32_t BETRAYAL_PAUSE_TICKS = 8 * MINUTE;
constexpr uint32_t BRIBE_CONFIRM_TICKS = 30 * SECOND;
constexpr uint32_t ASK_PAUSE_TICKS = 5 * MINUTE;
constexpr uint32_t HELP_MESSAGE_TICKS = 2 * MINUTE;
constexpr uint32_t HIT_PAUSE_TICKS = 5 * SECOND;
constexpr uint32_t HITS_FORGOTTEN_TICKS = 3 * MINUTE;
constexpr int HITS_TOO_MANY = 8; /* from the player: a partner breaks with him */
constexpr uint32_t ATTITUDE_FADE_TICKS = 30 * SECOND;
constexpr uint32_t RECENT_ATTACK_TICKS = 60 * SECOND;
constexpr uint32_t STRENGTH_CACHE_TICKS = 3 * SECOND;
constexpr int GIFT_AMOUNT = 500;
constexpr int AI_RESERVE = 500; /* an AI faction keeps this much for itself */

/* ---- what is saved with the game: the 16 free bytes of the faction's record (record 0 is improved.cpp's) ---- */

constexpr int16_t SAVED_MAGIC = 0x4A44;

struct SavedState {
  int16_t attitude[FACTIONS]; /* toward faction n; [own index] holds SAVED_MAGIC, [0] the peak of the buildings */
};
static_assert(sizeof(SavedState) == sizeof(GameFactionRuntimeRecord::reserved78_87),
              "the diplomacy state fills the reserved bytes of a faction record");

SavedState &Saved(int faction)
{
  SavedState &state = *reinterpret_cast<SavedState *>(g_GameFactionRuntimeImage.records[faction].reserved78_87);
  if (state.attitude[faction] != SAVED_MAGIC) {
    state = SavedState{};
    state.attitude[faction] = SAVED_MAGIC;
  }
  return state;
}

int Attitude(int faction,int toward)
{
  return Saved(faction).attitude[toward];
}

void ChangeAttitude(int faction,int toward,int change)
{
  int16_t &value = Saved(faction).attitude[toward];
  value = (int16_t)AddAttitude(value,change);
}

/* The peak of the building value in steps of 16 Xenite. */
constexpr int64_t PEAK_STEP = 16;

int64_t NotePeak(int faction,int64_t buildings)
{
  int16_t &stored = Saved(faction).attitude[0];
  const int64_t steps = Clamp(buildings / PEAK_STEP,0,INT16_MAX);
  if (steps > stored) {
    stored = (int16_t)steps;
  }
  return (int64_t)stored * PEAK_STEP;
}

/* ---- what a loaded game starts afresh ---- */

struct PairMemory {
  uint32_t decisionTick;  /* when the open offer of the other one is answered, 0: none seen yet */
  uint32_t offerTick;     /* when the own open offer was made */
  uint32_t nextOfferTick;
  uint32_t friendlySince; /* peace seen since */
  uint32_t hitTick;
  int hits;               /* by the other one since the peace, a salvo counts once */
  int price;              /* asked for peace, 0: none */
  uint32_t priceUntil;
};

struct FactionMemory {
  PairMemory pair[FACTIONS];
  uint32_t passTick;
  uint32_t fadeTick;
  int attacker; /* the last faction that hit a building, and when */
  uint32_t attackedTick;
  uint32_t capitulationUntil;
  uint32_t nextCapitulationTick;
  uint32_t nextBribeTick;
  uint32_t nextAskTick;
  uint32_t helpMessageTick;
};

/* One faction was paid to break with another one and will do so when the time is up. */
struct BetrayalMemory {
  int briber; /* 0: none under way */
  int traitor;
  int victim;
  int amount;
  uint32_t dueTick;
};

struct BribeQuestion {
  int traitor;
  int partner;
  int price;
  uint32_t until;
};

struct Strength {
  int64_t military;
  int64_t buildings;
  uint32_t armedUnits;
};

FactionMemory s_memory[FACTIONS];
BetrayalMemory s_betrayal;
BribeQuestion s_bribeQuestion;
int s_jointTarget = 0;
Strength s_strength[FACTIONS];
uint32_t s_strengthTick = 0;
bool s_strengthValid = false;

/* ---- small helpers ---- */

uint32_t Now()
{
  return g_GameFactionRuntimeImage.tail.simulationTick;
}

bool Reached(uint32_t tick)
{
  return (int32_t)(Now() - tick) >= 0;
}

/* A tick to remember: never 0, which means "none". */
uint32_t After(uint32_t ticks)
{
  const uint32_t tick = Now() + ticks;
  return tick == 0 ? 1 : tick;
}

uint32_t SecondsUntil(uint32_t tick)
{
  return Reached(tick) ? 0 : (tick - Now() + SECOND - 1) / SECOND;
}

bool IsActiveFaction(int faction)
{
  return faction >= 1 && faction < FACTIONS &&
         g_GameFactionRuntimeImage.tail.factionLifecycleStates[faction] == FACTION_RUNTIME_LIFECYCLE_ACTIVE;
}

int LocalFaction()
{
  return g_InGameRuntimeRoot == nullptr ? 0 : (int)g_InGameRuntimeRoot->worldRuntime.activeFactionRuntimeIndex;
}

bool IsPlayer(int faction)
{
  return faction == LocalFaction() && AiImproved_IsHumanFaction(faction);
}

int State(int faction,int toward)
{
  return GameFactionRuntime_GetPackedStateNibble(toward,faction);
}

/* The player or the AI moves the relation one step: an offer, or the agreement to the other one's offer. */
void Advance(int faction,int toward)
{
  GameFactionRuntime_AdvancePairwiseRelationState(UINT32_MAX,0,toward,faction);
}

/* Takes the open offer between the two back, whoever made it; the peace or alliance below it stays. The original's step
   back does that only from the side that made the offer: from the other side it ends the peace as well. */
void Refuse(int faction,int toward)
{
  const int state = State(faction,toward);
  if (state == 3 || state == 6 || state == 10) {
    GameFactionRuntime_ResetPairwiseRelationState(UINT32_MAX,0,faction,toward);
  }
  else {
    GameFactionRuntime_ResetPairwiseRelationState(UINT32_MAX,0,toward,faction);
  }
}

/* The map keeps this relation as it is. */
bool Frozen(int state)
{
  const GameRelationUiFlags flags = g_GameFactionRuntimeImage.tail.relationUiFlags;
  return Any(flags & FACTION_RELATION_FREEZE_ALL) ||
         (state >= FACTION_RELATION_STATE_FRIENDLY && Any(flags & FACTION_RELATION_FREEZE_FRIENDLY)) ||
         (state >= FACTION_RELATION_STATE_ALLIED && Any(flags & FACTION_RELATION_FREEZE_ALLIED));
}

/* A takeover ends in the highest state: only where the map leaves every relation free (its missions count on the
   factions they name). */
bool TakeoverAllowed()
{
  return !Any(g_GameFactionRuntimeImage.tail.relationUiFlags &
              (FACTION_RELATION_FREEZE_ALL | FACTION_RELATION_FREEZE_FRIENDLY | FACTION_RELATION_FREEZE_ALLIED)) &&
         AiImproved_Level() < 7;
}

int Whole(uint32_t amountQ4)
{
  return (int)(amountQ4 >> 4);
}

/* Moves up to amount whole units from one stock to another; the receiver's storage is the limit. */
int Transfer(uint32_t *fromQ4,uint32_t *toQ4,uint32_t limitQ4,int amount)
{
  const int room = *toQ4 >= limitQ4 ? 0 : Whole(limitQ4 - *toQ4);
  if (amount > Whole(*fromQ4)) amount = Whole(*fromQ4);
  if (amount > room) amount = room;
  if (amount <= 0) return 0;
  *fromQ4 -= (uint32_t)amount << 4;
  *toQ4 += (uint32_t)amount << 4;
  return amount;
}

/* A payment: the payer loses all of it, what the receiver cannot store is lost. */
void Pay(int payer,int receiver,int amount)
{
  GameFactionRuntimeRecord &from = g_GameFactionRuntimeImage.records[payer];
  GameFactionRuntimeRecord &to = g_GameFactionRuntimeImage.records[receiver];
  const int stored = Transfer(&from.xeniteCurrentQ4,&to.xeniteCurrentQ4,to.xeniteStorageLimitQ4,amount);
  const uint32_t restQ4 = (uint32_t)(amount - stored) << 4;
  from.xeniteCurrentQ4 = from.xeniteCurrentQ4 > restQ4 ? from.xeniteCurrentQ4 - restQ4 : 0;
}

/* ---- strength ---- */

bool Armed(const ArmyRuntimeSlot *army)
{
  for (int targetClass = 0; targetClass < 8; targetClass++) {
    if (army->targetClassShotDamage[targetClass] > 0) return true;
  }
  return false;
}

/* Fighting strength: the Xenite value of the armed units times their condition, towers half. */
void MeasureStrength(WorldRuntimeContext *world)
{
  if (s_strengthValid && Now() - s_strengthTick < STRENGTH_CACHE_TICKS) {
    return;
  }
  s_strengthValid = true;
  s_strengthTick = Now();
  std::memset(s_strength,0,sizeof s_strength);
  for (WorldOwnerListNode *node = world->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ArmyRuntimeSlot *army = WorldOwnerNode_ModelRuntime(node)->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (army == nullptr || army->modelNodeRuntime == nullptr || army->factionIndex < 1 ||
        army->factionIndex >= FACTIONS) {
      continue;
    }
    ArmyAssetRecordPrefix *asset = nullptr;
    if (ArmyAssetRegistry_FindById(army->armyAssetId,&asset) != 0) continue;
    /* asset[2].registryId is the asset's xeniteCostQ4, as in GameFactionRuntime_UpdateProgress... */
    const int64_t costQ4 = (int64_t)(uint32_t)asset[2].registryId;
    const Q12 condition =
         ModelRuntime_QueryHierarchyConditionRatioQ12(reinterpret_cast<RuntimeModelFactionPrefix *>(army));
    const int64_t value = (costQ4 * condition / Q12_ONE) >> 4;
    const uint32_t assetId = (uint32_t)army->armyAssetId;
    Strength &strength = s_strength[army->factionIndex];
    if (assetId >= 340 && assetId < 380) {
      strength.military += value / 2;
    }
    else if (assetId >= 300) {
      strength.buildings += value;
    }
    else if (Armed(army)) {
      strength.military += value;
      strength.armedUnits++;
    }
  }
}

/* ---- names, messages, speech ---- */

struct FactionName {
  const char *key;        /* the sound file partei_<key>.wav */
  const char *nominative; /* "Die Devoken" */
  const char *dative;     /* "den Devoken" */
};

const FactionName &Name(int faction)
{
  static const FactionName names[] = {
      {"unbekannt","Die Fremden","den Fremden"},
      {"ares","Die Leute von Ares","den Leuten von Ares"},
      {"thoraner","Die Thoraner","den Thoranern"},
      {"devoken","Die Devoken","den Devoken"},
      {"ilurer","Die Ilurer","den Ilurern"},
      {"albor","Die Albor","den Albor"},
      {"urdoner","Die Urdoner","den Urdonern"},
      {"alderaden","Die Alderaden","den Alderaden"},
      {"golrathen","Die Golrathen","den Golrathen"},
  };
  const uint32_t colour = g_GameFactionRuntimeImage.records[faction].colorIndex;
  return names[colour < sizeof names / sizeof names[0] ? colour : 0];
}

/* This file is UTF-8, the game's texts are Latin-1. */
std::string Latin1(const char *utf8)
{
  std::string out;
  for (const char *c = utf8; *c != 0; c++) {
    const uint8_t byte = (uint8_t)*c;
    if ((byte == 0xC2 || byte == 0xC3) && c[1] != 0) {
      out += (char)((byte == 0xC3 ? 0x40 : 0) | (uint8_t)c[1]);
      c++;
    }
    else {
      out += (char)byte;
    }
  }
  return out;
}

/* A message to the player; speech names the sound files that say it in this order (all or none are played). */
/* The films of the mod: eight parties in the order of their colours, seven sentences each. */
enum class Film { Refuse, Accept, OfferPeace, OfferAlliance, Capitulate, Cancel, CancelAttacked };
constexpr int FILMS_PER_PARTY = 7;

/* The number of a party's film, 0 when the films are off or this one is missing. */
uint32_t FilmOf(int faction,Film film)
{
  const uint32_t color = g_GameFactionRuntimeImage.records[faction].colorIndex;
  if (!Diplomacy_PartActive(DiplomacyPart::Films) || color < 1 || color > 8) {
    return 0;
  }
  const uint32_t number = DIPLOMACY_FILM_FIRST + (color - 1) * FILMS_PER_PARTY + (uint32_t)film;
  char path[64];
  std::snprintf(path,sizeof path,DIPLOMACY_FILM_PATH_FORMAT,(unsigned)number);
  std::FILE *file = std::fopen(path,"rb");
  if (file == nullptr) {
    return 0;
  }
  std::fclose(file);
  return number;
}

/* A message for the player: the text, and with it the film (its number, 0: none) or else the parts of the speech. A film
   takes the place of the original's message about the same change. */
void Say(uint32_t film,std::initializer_list<const char *> speech,const char *format,...)
{
  char text[240];
  va_list arguments;
  va_start(arguments,format);
  std::vsnprintf(text,sizeof text,format,arguments);
  va_end(arguments);
  AiImproved_ShowPlayerMessage(Latin1(text).c_str());
  AiImproved_Log("Diplomatie: %s",text);
  if (film != 0) {
    AiImproved_Log("Diplomatie: Film %u",(unsigned)film);
    InGameNotificationQueue_ReplaceRelationMovie(film);
    return;
  }
  std::string paths[4];
  const char *files[4];
  int count = 0;
  for (const char *part : speech) {
    if (count == 4) break;
    paths[count] = std::string("sprache\\diplomatie\\") + part + ".wav";
    files[count] = paths[count].c_str();
    count++;
  }
  if (count != 0) {
    SdlAudio_PlayWavSequence(files,count,g_UiSoundGainQ15);
  }
}

struct ReasonText {
  const char *key;
  const char *text;
};

ReasonText TextOf(Reason reason)
{
  switch (reason) {
  case Reason::Attacked: return {"grund_angegriffen","Du hast sie zu oft angegriffen."};
  case Reason::Stronger: return {"grund_staerker","Sie halten sich für stärker als dich."};
  case Reason::Helped: return {"grund_geholfen","Du hast ihnen geholfen."};
  case Reason::CommonEnemy: return {"grund_feinde","Ihr habt gemeinsame Feinde."};
  case Reason::Fear: return {"grund_staerke","Sie fürchten deine Stärke."};
  case Reason::UnderAttack: return {"grund_bedraengt","Sie werden gerade angegriffen."};
  case Reason::Threatened: return {"grund_feinde_stark","Ihre anderen Feinde sind stark."};
  default: return {"grund_nutzen","Sie sehen keinen Nutzen darin."};
  }
}

/* ---- the AI's judgement ---- */

Verdict JudgePair(int faction,int other)
{
  Situation situation;
  situation.ownStrength = s_strength[faction].military;
  situation.otherStrength = s_strength[other].military;
  situation.attitude = Attitude(faction,other);
  situation.level = AiImproved_Level();
  for (int third = 1; third < FACTIONS; third++) {
    if (third == faction || third == other || !IsActiveFaction(third) ||
        State(faction,third) >= FACTION_RELATION_STATE_FRIENDLY) {
      continue;
    }
    situation.otherEnemiesStrength += s_strength[third].military;
    if (State(other,third) < FACTION_RELATION_STATE_FRIENDLY) {
      situation.commonEnemy = true;
    }
  }
  const FactionMemory &memory = s_memory[faction];
  situation.attackedByThird = memory.attackedTick != 0 && memory.attacker != other &&
                              Now() - memory.attackedTick < RECENT_ATTACK_TICKS;
  return Judge(situation);
}

/* Why a rise is impossible whatever the AI thinks: the map, Hell, or no opponent would be left. */
bool PeaceImpossible(int faction,int other,ReasonText *reason)
{
  if (!AiImproved_RelationMayRise(other,faction)) {
    *reason = {"grund_hoelle","In der Hölle gibt es keinen Frieden."};
    return true;
  }
  if (Frozen(0)) {
    *reason = {"grund_karte","Die Beziehungen legt hier die Karte fest."};
    return true;
  }
  if (GameFactionRelations_TestPairTransitionAllowed(other,faction)) {
    *reason = {"grund_letzter","Danach wäre kein Gegner mehr übrig."};
    return true;
  }
  return false;
}

void ClosePair(int faction,int other)
{
  PairMemory &pair = s_memory[faction].pair[other];
  pair.decisionTick = 0;
  pair.offerTick = 0;
  pair.price = 0;
  pair.nextOfferTick = After(OFFER_PAUSE_TICKS);
}

void SayRefusal(int faction,int other,const ReasonText &reason)
{
  if (IsPlayer(other)) {
    Say(FilmOf(faction,Film::Refuse),{(std::string("partei_") + Name(faction).key).c_str(),"lehnen_ab",reason.key},"%s lehnen ab: %s",
        Name(faction).nominative,reason.text);
  }
}

void AnswerPeace(int faction,int other)
{
  PairMemory &pair = s_memory[faction].pair[other];
  ReasonText reason{};
  if (PeaceImpossible(faction,other,&reason)) {
    Refuse(faction,other);
    ClosePair(faction,other);
    SayRefusal(faction,other,reason);
    return;
  }
  const Verdict verdict = JudgePair(faction,other);
  const bool player = IsPlayer(other);
  AiImproved_Log("Diplomatie: Partei %d wertet Frieden mit Partei %d: %d (Staerke %lld gegen %lld, Haltung %d)",
                 faction,other,verdict.score,(long long)s_strength[faction].military,
                 (long long)s_strength[other].military,Attitude(faction,other));
  if (verdict.score >= SCORE_PEACE) {
    Advance(faction,other);
    ClosePair(faction,other);
    if (player) {
      reason = TextOf(verdict.agreement);
      Say(FilmOf(faction,Film::Accept),{(std::string("partei_") + Name(faction).key).c_str(),"nehmen_frieden_an",reason.key},
          "%s nehmen den Frieden an: %s",Name(faction).nominative,reason.text);
    }
    else {
      Say(0,{},"%s haben Frieden mit %s geschlossen.",Name(faction).nominative,Name(other).dative);
    }
    return;
  }
  const int price = player && Diplomacy_PartActive(DiplomacyPart::Resources) ? PeacePrice(verdict.score) : 0;
  if (price != 0) {
    pair.price = price;
    pair.priceUntil = After(PRICE_OPEN_TICKS);
    Say(0,{(std::string("partei_") + Name(faction).key).c_str(),"verlangen_xenit"},
        "%s verlangen %d Xenit für den Frieden: Alt+Klick auf ihr Zeichen zahlt.",Name(faction).nominative,price);
    return;
  }
  Refuse(faction,other);
  ClosePair(faction,other);
  SayRefusal(faction,other,TextOf(verdict.refusal));
}

void AnswerAlliance(int faction,int other)
{
  const PairMemory &pair = s_memory[faction].pair[other];
  ReasonText reason{};
  const Verdict verdict = JudgePair(faction,other);
  bool accept = false;
  if (Any(g_GameFactionRuntimeImage.tail.relationUiFlags &
          (FACTION_RELATION_FREEZE_ALL | FACTION_RELATION_FREEZE_FRIENDLY))) {
    reason = {"grund_karte","Die Beziehungen legt hier die Karte fest."};
  }
  else if (Now() - pair.friendlySince < ALLIANCE_AFTER_TICKS) {
    reason = {"grund_zu_frueh","Der Frieden ist noch zu jung."};
  }
  else if (verdict.score < SCORE_ALLIANCE) {
    reason = TextOf(verdict.refusal);
  }
  else {
    accept = true;
    reason = TextOf(verdict.agreement);
  }
  AiImproved_Log("Diplomatie: Partei %d wertet Buendnis mit Partei %d: %d",faction,other,verdict.score);
  if (accept) {
    Advance(faction,other);
  }
  else {
    Refuse(faction,other);
  }
  ClosePair(faction,other);
  if (!accept) {
    SayRefusal(faction,other,reason);
  }
  else if (IsPlayer(other)) {
    Say(FilmOf(faction,Film::Accept),{(std::string("partei_") + Name(faction).key).c_str(),"nehmen_buendnis_an",reason.key},
        "%s nehmen das Bündnis an: %s",Name(faction).nominative,reason.text);
  }
  else {
    Say(0,{},"%s haben ein Bündnis mit %s geschlossen.",Name(faction).nominative,Name(other).dative);
  }
}

void AnswerUnion(int faction,int other)
{
  if (!Frozen(FACTION_RELATION_STATE_ALLIED) && AiImproved_FactionMergeAllowed(other,faction) &&
      WantsUnion(Attitude(faction,other),s_strength[faction].military,s_strength[other].military)) {
    ClosePair(faction,other);
    if (IsPlayer(other)) {
      Say(0,{(std::string("partei_") + Name(faction).key).c_str(),"schliessen_sich_an"},
          "%s schließen sich dir an.",Name(faction).nominative);
    }
    Advance(faction,other);
    return;
  }
  Refuse(faction,other);
  ClosePair(faction,other);
  SayRefusal(faction,other,{"grund_selbststaendig","Sie wollen selbstständig bleiben."});
}

/* Peace or an alliance offered by the AI itself. */
void ConsiderOffer(int faction,int other,int state)
{
  PairMemory &pair = s_memory[faction].pair[other];
  if (pair.nextOfferTick == 0) {
    /* the first offers of a game or a loaded one come spread over the fourth to the seventh minute */
    pair.nextOfferTick = After(3 * MINUTE + (uint32_t)((faction * 5 + other * 3) % 8) * 30 * SECOND);
    return;
  }
  if (!Reached(pair.nextOfferTick)) {
    return;
  }
  const bool player = IsPlayer(other);
  if (state == FACTION_RELATION_STATE_ALLIED) {
    if (player && Diplomacy_PartActive(DiplomacyPart::Capitulation) && TakeoverAllowed() &&
        WantsUnion(Attitude(faction,other),s_strength[faction].military,s_strength[other].military)) {
      Advance(faction,other);
      pair.offerTick = After(0);
      Say(0,{(std::string("partei_") + Name(faction).key).c_str(),"wollen_sich_anschliessen"},
          "%s wollen sich dir anschließen: Linksklick auf ihr Zeichen übernimmt sie, Rechtsklick lehnt ab.",
          Name(faction).nominative);
    }
    return;
  }
  ReasonText impossible{};
  const Verdict verdict = JudgePair(faction,other);
  if (state < FACTION_RELATION_STATE_FRIENDLY) {
    if (verdict.score < SCORE_OFFER_PEACE || PeaceImpossible(faction,other,&impossible)) return;
  }
  else if (verdict.score < SCORE_OFFER_ALLIANCE || Frozen(state) ||
           Now() - pair.friendlySince < OFFER_ALLIANCE_AFTER_TICKS) {
    return;
  }
  Advance(faction,other);
  pair.offerTick = After(0);
  pair.nextOfferTick = After(OFFER_PAUSE_TICKS);
  if (player) {
    const ReasonText reason = TextOf(verdict.agreement);
    const bool peace = state < FACTION_RELATION_STATE_FRIENDLY;
    Say(FilmOf(faction,peace ? Film::OfferPeace : Film::OfferAlliance),{(std::string("partei_") + Name(faction).key).c_str(),peace ? "bieten_frieden" : "bieten_buendnis",reason.key},
        "%s bieten dir %s an: %s",Name(faction).nominative,peace ? "Frieden" : "ein Bündnis",reason.text);
  }
}

/* An AI faction ends its peace or alliance. */
void BreakUp(int traitor,int victim)
{
  /* codes 11 and 12: the texts of a peace and of an alliance broken by an attack */
  const uint32_t code = State(traitor,victim) >= FACTION_RELATION_STATE_ALLIED ? 12 : 11;
  GameFactionRuntime_ApplyPairwiseRelationTransition(code,code,0,0,traitor,victim);
  ClosePair(traitor,victim);
  ClosePair(victim,traitor);
  ChangeAttitude(traitor,victim,-20);
  ChangeAttitude(victim,traitor,-20);
}

/* A partner the player hits again and again breaks with him. */
bool BreakForHits(int faction,int player,int state)
{
  PairMemory &pair = s_memory[faction].pair[player];
  if (state < FACTION_RELATION_STATE_FRIENDLY || state >= FACTION_RELATION_MERGE) {
    pair.hits = 0;
    return false;
  }
  if (!IsPlayer(player) || Frozen(state) || pair.hits < HITS_TOO_MANY) {
    return false;
  }
  const bool allied = state >= FACTION_RELATION_STATE_ALLIED;
  pair.hits = 0;
  BreakUp(faction,player);
  Say(allied ? FilmOf(faction,Film::CancelAttacked) : 0,
      {(std::string("partei_") + Name(faction).key).c_str(),allied ? "kuendigen_buendnis" : "kuendigen_frieden",
       "grund_angegriffen"},
      "%s kündigen %s: Du hast sie zu oft angegriffen.",Name(faction).nominative,allied ? "das Bündnis" : "den Frieden");
  return true;
}

void UpdatePair(int faction,int other)
{
  PairMemory &pair = s_memory[faction].pair[other];
  const int state = State(faction,other);
  if (BreakForHits(faction,other,state)) {
    return;
  }
  if (state < FACTION_RELATION_STATE_FRIENDLY) {
    pair.friendlySince = 0;
  }
  else if (pair.friendlySince == 0) {
    pair.friendlySince = After(0);
  }
  switch (state) {
  case 3:
  case 6:
  case 10:
    if (pair.price != 0) {
      if (Reached(pair.priceUntil)) {
        Refuse(faction,other);
        ClosePair(faction,other);
        Say(0,{},"%s haben kein Xenit bekommen: kein Frieden.",Name(faction).nominative);
      }
    }
    else if (pair.decisionTick == 0) {
      pair.decisionTick = After(THINKING_TICKS);
    }
    else if (Reached(pair.decisionTick)) {
      if (state == 3) AnswerPeace(faction,other);
      else if (state == 6) AnswerAlliance(faction,other);
      else AnswerUnion(faction,other);
    }
    break;
  case 2:
  case 5:
  case 9:
    pair.decisionTick = 0;
    if (pair.offerTick == 0) {
      pair.offerTick = After(0); /* from a loaded game */
    }
    else if (Now() - pair.offerTick >= OFFER_OPEN_TICKS) {
      Refuse(faction,other);
      ClosePair(faction,other);
    }
    break;
  default:
    pair.decisionTick = 0;
    pair.offerTick = 0;
    pair.price = 0;
    ConsiderOffer(faction,other,state);
    break;
  }
}

/* ---- capitulation ---- */

void UpdateCapitulation(int faction)
{
  FactionMemory &memory = s_memory[faction];
  const int player = LocalFaction();
  const int64_t peak = NotePeak(faction,s_strength[faction].buildings);
  if (memory.capitulationUntil != 0) {
    if (Reached(memory.capitulationUntil)) {
      memory.capitulationUntil = 0;
      memory.nextCapitulationTick = After(CAPITULATION_PAUSE_TICKS);
    }
    return;
  }
  if (!IsPlayer(player) || !IsActiveFaction(player) || !TakeoverAllowed() ||
      State(faction,player) >= FACTION_RELATION_STATE_FRIENDLY ||
      (memory.nextCapitulationTick != 0 && !Reached(memory.nextCapitulationTick)) ||
      !Capitulates(s_strength[faction].military,s_strength[player].military,s_strength[faction].buildings,peak)) {
    return;
  }
  memory.capitulationUntil = After(CAPITULATION_OPEN_TICKS);
  Say(FilmOf(faction,Film::Capitulate),{(std::string("partei_") + Name(faction).key).c_str(),"kapitulieren"},
      "%s kapitulieren: Linksklick auf ihr Zeichen übernimmt sie, Rechtsklick lehnt ab.",Name(faction).nominative);
}

void TakeOver(int faction,int player)
{
  s_memory[faction] = FactionMemory{};
  if (s_betrayal.briber == faction || s_betrayal.traitor == faction) {
    s_betrayal = BetrayalMemory{};
  }
  Say(0,{(std::string("partei_") + Name(faction).key).c_str(),"gehoeren_dir"},
      "%s gehören jetzt dir: Einheiten, Gebäude, Vorräte und Forschung.",Name(faction).nominative);
  /* code 8 is the original's text of a union; the faction with the human player survives */
  GameFactionRuntime_ApplyPairwiseRelationTransition(8,8,FACTION_RELATION_MERGE,FACTION_RELATION_MERGE,faction,player);
  s_strengthValid = false;
}

/* ---- betrayal ---- */

bool CanBetray(int traitor,int partner)
{
  const int state = State(traitor,partner);
  return traitor != partner && IsActiveFaction(traitor) && IsActiveFaction(partner) &&
         AiImproved_IsAiFaction(traitor) && state >= FACTION_RELATION_STATE_FRIENDLY &&
         state < FACTION_RELATION_MERGE && !Frozen(state);
}

void FinishBetrayal()
{
  const BetrayalMemory betrayal = s_betrayal;
  s_betrayal = BetrayalMemory{};
  if (!IsActiveFaction(betrayal.briber) || !CanBetray(betrayal.traitor,betrayal.victim) ||
      Whole(g_GameFactionRuntimeImage.records[betrayal.briber].xeniteCurrentQ4) < betrayal.amount) {
    return;
  }
  Pay(betrayal.briber,betrayal.traitor,betrayal.amount);
  const bool allied = State(betrayal.traitor,betrayal.victim) >= FACTION_RELATION_STATE_ALLIED;
  BreakUp(betrayal.traitor,betrayal.victim);
  ChangeAttitude(betrayal.traitor,betrayal.briber,20);
  if (IsPlayer(betrayal.victim)) {
    Say(allied ? FilmOf(betrayal.traitor,Film::Cancel) : 0,{(std::string("partei_") + Name(betrayal.traitor).key).c_str(),"verraten_dich"},
        "%s verraten dich: %d Xenit von %s waren ihnen lieber.",Name(betrayal.traitor).nominative,betrayal.amount,
        Name(betrayal.briber).dative);
  }
  else {
    Say(0,{},"%s brechen für %d Xenit mit %s.",Name(betrayal.traitor).nominative,betrayal.amount,
        Name(betrayal.victim).dative);
  }
}

void UpdateBetrayal(int faction)
{
  if (s_betrayal.briber != 0) {
    if (s_betrayal.briber == faction && Reached(s_betrayal.dueTick)) {
      FinishBetrayal();
    }
    else if (!IsActiveFaction(s_betrayal.briber) || !CanBetray(s_betrayal.traitor,s_betrayal.victim)) {
      s_betrayal = BetrayalMemory{};
    }
    return;
  }
  FactionMemory &memory = s_memory[faction];
  if (memory.nextBribeTick == 0) {
    memory.nextBribeTick = After(BETRAYAL_FIRST_TICKS + (uint32_t)faction * 45 * SECOND);
    return;
  }
  if (!Reached(memory.nextBribeTick) || AiImproved_GraceActive(faction)) {
    return;
  }
  memory.nextBribeTick = After(BETRAYAL_PAUSE_TICKS);
  /* the strongest enemy that has a partner for sale */
  int bestVictim = 0;
  int bestTraitor = 0;
  int bestPrice = 0;
  for (int victim = 1; victim < FACTIONS; victim++) {
    if (victim == faction || !IsActiveFaction(victim) || State(faction,victim) >= FACTION_RELATION_STATE_FRIENDLY ||
        s_strength[victim].military * 10 < s_strength[faction].military * 8 ||
        (bestVictim != 0 && s_strength[victim].military <= s_strength[bestVictim].military)) {
      continue;
    }
    for (int traitor = 1; traitor < FACTIONS; traitor++) {
      if (traitor == faction || !CanBetray(traitor,victim)) continue;
      const int price = BetrayalPrice(Attitude(traitor,victim),
                                      State(traitor,victim) >= FACTION_RELATION_STATE_ALLIED);
      if (price == 0 ||
          Whole(g_GameFactionRuntimeImage.records[faction].xeniteCurrentQ4) < price + AI_RESERVE) {
        continue;
      }
      if (bestVictim != victim || price < bestPrice) {
        bestVictim = victim;
        bestTraitor = traitor;
        bestPrice = price;
      }
    }
  }
  if (bestVictim == 0) {
    return;
  }
  s_betrayal = {faction,bestTraitor,bestVictim,bestPrice,After(BETRAYAL_WARNING_TICKS)};
  if (IsPlayer(bestVictim)) {
    if (Diplomacy_PartActive(DiplomacyPart::Resources)) {
      Say(0,{(std::string("partei_") + Name(bestTraitor).key).c_str(),"kuendigen_in_60_sekunden"},
          "%s bekommen %d Xenit, wenn sie dich verraten. Alt+Klick zahlt ihnen in 60 Sekunden genauso viel.",
          Name(bestTraitor).nominative,bestPrice);
    }
    else {
      Say(0,{(std::string("partei_") + Name(bestTraitor).key).c_str(),"kuendigen_in_60_sekunden"},
          "%s sind bestochen und verlassen dich in 60 Sekunden.",Name(bestTraitor).nominative);
    }
  }
}

/* ---- the player's clicks ---- */

/* The AI's strengths are measured in its passes; a click may come before the first one. */
void MeasureNow()
{
  if (g_InGameRuntimeRoot != nullptr) {
    MeasureStrength(&g_InGameRuntimeRoot->worldRuntime);
  }
}

void PayPeace(int other,int player)
{
  PairMemory &pair = s_memory[other].pair[player];
  const int price = pair.price;
  if (Whole(g_GameFactionRuntimeImage.records[player].xeniteCurrentQ4) < price) {
    Say(0,{},"Dir fehlt Xenit: %s verlangen %d.",Name(other).nominative,price);
    return;
  }
  Pay(player,other,price);
  Advance(other,player);
  ClosePair(other,player);
  /* a bought peace starts without the old grudge */
  if (Attitude(other,player) < 0) {
    ChangeAttitude(other,player,-Attitude(other,player));
  }
  Say(FilmOf(other,Film::Accept),{(std::string("partei_") + Name(other).key).c_str(),"nehmen_frieden_an"},
      "%s nehmen den Frieden an: Du hast %d Xenit bezahlt.",Name(other).nominative,price);
}

/* The player pays a bribed partner as much as the enemy offered. */
void KeepPartner(int other,int player)
{
  const int price = s_betrayal.amount;
  if (Whole(g_GameFactionRuntimeImage.records[player].xeniteCurrentQ4) < price) {
    Say(0,{},"Dir fehlt Xenit: %s verlangen %d.",Name(other).nominative,price);
    return;
  }
  s_betrayal = BetrayalMemory{};
  Pay(player,other,price);
  ChangeAttitude(other,player,GiftAttitude(price));
  Say(0,{(std::string("partei_") + Name(other).key).c_str(),"bleiben_treu"},
      "%s bleiben dir treu: Du hast %d Xenit bezahlt.",Name(other).nominative,price);
}

void Gift(int other,int player,bool xenite)
{
  if (xenite && s_memory[other].pair[player].price != 0 && State(other,player) == 3) {
    PayPeace(other,player);
    return;
  }
  if (xenite && s_betrayal.briber != 0 && s_betrayal.traitor == other && s_betrayal.victim == player) {
    KeepPartner(other,player);
    return;
  }
  GameFactionRuntimeRecord &from = g_GameFactionRuntimeImage.records[player];
  GameFactionRuntimeRecord &to = g_GameFactionRuntimeImage.records[other];
  const char *resource = xenite ? "Xenit" : "Tritium";
  if (Whole(xenite ? from.xeniteCurrentQ4 : from.tritiumCurrentQ4) <= 0) {
    Say(0,{},"Du hast kein %s zum Verschenken.",resource);
    return;
  }
  const int given = xenite ? Transfer(&from.xeniteCurrentQ4,&to.xeniteCurrentQ4,to.xeniteStorageLimitQ4,GIFT_AMOUNT) :
                             Transfer(&from.tritiumCurrentQ4,&to.tritiumCurrentQ4,to.tritiumStorageLimitQ4,GIFT_AMOUNT);
  if (given == 0) {
    Say(0,{},"%s nehmen kein %s an: Ihre Lager sind voll.",Name(other).nominative,resource);
    return;
  }
  ChangeAttitude(other,player,GiftAttitude(given));
  Say(0,{(std::string("partei_") + Name(other).key).c_str(),"danken"},"%s danken dir für %d %s.",Name(other).nominative,
      given,resource);
}

void Ask(int other,int player)
{
  FactionMemory &memory = s_memory[other];
  if (State(other,player) < FACTION_RELATION_STATE_ALLIED) {
    Say(0,{},"%s geben nichts: Nur Verbündete helfen mit Rohstoffen.",Name(other).nominative);
    return;
  }
  if (memory.nextAskTick != 0 && !Reached(memory.nextAskTick)) {
    Say(0,{},"%s haben dir gerade erst geholfen. Frag in %u Sekunden wieder.",Name(other).nominative,
        (unsigned)SecondsUntil(memory.nextAskTick));
    return;
  }
  GameFactionRuntimeRecord &from = g_GameFactionRuntimeImage.records[other];
  GameFactionRuntimeRecord &to = g_GameFactionRuntimeImage.records[player];
  /* what the player is shorter of */
  const uint64_t xeniteFill = (uint64_t)to.xeniteCurrentQ4 * (to.tritiumStorageLimitQ4 + 1ull);
  const uint64_t tritiumFill = (uint64_t)to.tritiumCurrentQ4 * (to.xeniteStorageLimitQ4 + 1ull);
  const bool xeniteSpare = Whole(from.xeniteCurrentQ4) >= GIFT_AMOUNT + AI_RESERVE;
  const bool tritiumSpare = Whole(from.tritiumCurrentQ4) >= GIFT_AMOUNT + AI_RESERVE;
  if (!xeniteSpare && !tritiumSpare) {
    Say(0,{(std::string("partei_") + Name(other).key).c_str(),"brauchen_selbst"},"%s brauchen ihre Rohstoffe selbst.",
        Name(other).nominative);
    return;
  }
  const bool xenite = xeniteSpare && (xeniteFill <= tritiumFill || !tritiumSpare);
  const char *resource = xenite ? "Xenit" : "Tritium";
  const int given = xenite ? Transfer(&from.xeniteCurrentQ4,&to.xeniteCurrentQ4,to.xeniteStorageLimitQ4,GIFT_AMOUNT) :
                             Transfer(&from.tritiumCurrentQ4,&to.tritiumCurrentQ4,to.tritiumStorageLimitQ4,GIFT_AMOUNT);
  if (given == 0) {
    Say(0,{},"Deine Lager sind voll.");
    return;
  }
  memory.nextAskTick = After(ASK_PAUSE_TICKS);
  ChangeAttitude(other,player,-5);
  Say(0,{(std::string("partei_") + Name(other).key).c_str(),"schicken_rohstoffe"},"%s schicken dir %d %s.",
      Name(other).nominative,given,resource);
}

void JointAttack(int other,int player)
{
  if (s_jointTarget == other) {
    s_jointTarget = 0;
    Say(0,{},"Deine Verbündeten wählen ihre Ziele wieder selbst.");
    return;
  }
  if (State(player,other) >= FACTION_RELATION_STATE_FRIENDLY) {
    Say(0,{},"%s sind nicht dein Feind.",Name(other).nominative);
    return;
  }
  int allies = 0;
  int atWar = 0;
  for (int ally = 1; ally < FACTIONS; ally++) {
    if (ally == other || !IsActiveFaction(ally) || !AiImproved_IsAiFaction(ally) ||
        State(ally,player) < FACTION_RELATION_STATE_ALLIED) {
      continue;
    }
    allies++;
    if (State(ally,other) < FACTION_RELATION_STATE_FRIENDLY) atWar++;
  }
  if (allies == 0) {
    Say(0,{},"Du hast keine Verbündeten, die angreifen könnten.");
    return;
  }
  if (atWar == 0) {
    Say(0,{},"Deine Verbündeten haben Frieden mit %s.",Name(other).dative);
    return;
  }
  s_jointTarget = other;
  /* every name begins with "Die": inside a sentence in small letters */
  const std::string target = std::string("d") + (Name(other).nominative + 1);
  Say(0,{"verbuendete_greifen_an",(std::string("partei_") + Name(other).key).c_str()},
      AiImproved_GraceActive(other) ? "Deine Verbündeten greifen %s an, sobald die Schonfrist vorbei ist." :
                                      "Deine Verbündeten greifen %s an.",target.c_str());
}

void Bribe(int other,int player)
{
  /* the strongest enemy of the player among the faction's partners */
  int partner = 0;
  for (int candidate = 1; candidate < FACTIONS; candidate++) {
    if (candidate != player && CanBetray(other,candidate) &&
        State(player,candidate) < FACTION_RELATION_STATE_FRIENDLY &&
        (partner == 0 || s_strength[candidate].military > s_strength[partner].military)) {
      partner = candidate;
    }
  }
  if (partner == 0) {
    Say(0,{},"%s haben kein Bündnis mit einem deiner Feinde.",Name(other).nominative);
    return;
  }
  const int price = BetrayalPrice(Attitude(other,partner),State(other,partner) >= FACTION_RELATION_STATE_ALLIED);
  if (price == 0) {
    Say(0,{(std::string("partei_") + Name(other).key).c_str(),"nicht_bestechlich"},
        "%s sind nicht bestechlich: Sie halten zu %s.",Name(other).nominative,Name(partner).dative);
    return;
  }
  const bool confirmed = s_bribeQuestion.traitor == other && s_bribeQuestion.partner == partner &&
                         s_bribeQuestion.price == price && !Reached(s_bribeQuestion.until);
  if (!confirmed) {
    s_bribeQuestion = {other,partner,price,After(BRIBE_CONFIRM_TICKS)};
    Say(0,{},"%s brechen für %d Xenit mit %s: noch einmal Alt+Umschalt+Klick zahlt.",Name(other).nominative,price,
        Name(partner).dative);
    return;
  }
  if (Whole(g_GameFactionRuntimeImage.records[player].xeniteCurrentQ4) < price) {
    Say(0,{},"Dir fehlt Xenit: %s verlangen %d.",Name(other).nominative,price);
    return;
  }
  s_bribeQuestion = BribeQuestion{};
  Pay(player,other,price);
  BreakUp(other,partner);
  ChangeAttitude(other,player,10);
  Say(0,{(std::string("partei_") + Name(other).key).c_str(),"brechen_buendnis"},"%s brechen mit %s.",
      Name(other).nominative,Name(partner).dative);
}

} // namespace

/* ---- interface ---- */

bool Diplomacy_PartActive(DiplomacyPart part)
{
  return AiImproved_DiplomacyPartActive((int)part);
}

bool Diplomacy_AnyActive()
{
  for (int part = 0; part <= (int)DiplomacyPart::Resources; part++) {
    if (Diplomacy_PartActive((DiplomacyPart)part)) return true;
  }
  return false;
}

void Diplomacy_OnSessionStart()
{
  std::memset(s_memory,0,sizeof s_memory);
  s_betrayal = BetrayalMemory{};
  s_bribeQuestion = BribeQuestion{};
  s_jointTarget = 0;
  s_strengthValid = false;
}

bool Diplomacy_UpdateFaction(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  const bool decisions = Diplomacy_PartActive(DiplomacyPart::Decisions);
  if (!Diplomacy_AnyActive() || !IsActiveFaction(factionIndex) || !AiImproved_IsAiFaction(factionIndex)) {
    return false;
  }
  FactionMemory &memory = s_memory[factionIndex];
  if (memory.passTick != 0 && Now() - memory.passTick < SECOND) {
    return decisions; /* one pass per planning window, however many steps it has */
  }
  memory.passTick = After(0);
  MeasureStrength(worldRuntime);
  if (memory.fadeTick == 0 || Reached(memory.fadeTick)) {
    if (memory.fadeTick != 0) {
      for (int other = 1; other < FACTIONS; other++) {
        const int attitude = other == factionIndex ? 0 : Attitude(factionIndex,other);
        if (attitude != 0) ChangeAttitude(factionIndex,other,attitude > 0 ? -1 : 1);
      }
    }
    memory.fadeTick = After(ATTITUDE_FADE_TICKS);
  }
  if (s_jointTarget != 0 && !IsActiveFaction(s_jointTarget)) {
    s_jointTarget = 0;
  }
  if (Diplomacy_PartActive(DiplomacyPart::Capitulation)) {
    UpdateCapitulation(factionIndex);
  }
  if (Diplomacy_PartActive(DiplomacyPart::Betrayal)) {
    UpdateBetrayal(factionIndex);
  }
  if (decisions) {
    for (int other = FACTIONS - 1; other != 0; other--) {
      /* a union in this loop can end this faction */
      const bool capitulating = other == LocalFaction() && Diplomacy_CapitulationPending(factionIndex);
      if (other != factionIndex && !capitulating && IsActiveFaction(other) && IsActiveFaction(factionIndex)) {
        UpdatePair(factionIndex,other);
      }
    }
  }
  return decisions;
}

void Diplomacy_OnHit(FactionRuntimeIndex targetFaction,FactionRuntimeIndex shooterFaction,bool building)
{
  if (!Diplomacy_AnyActive() || targetFaction == shooterFaction || !IsActiveFaction(targetFaction) ||
      !IsActiveFaction(shooterFaction)) {
    return;
  }
  FactionMemory &memory = s_memory[targetFaction];
  if (building) {
    memory.attacker = shooterFaction;
    memory.attackedTick = After(0);
  }
  PairMemory &pair = memory.pair[shooterFaction];
  if (pair.hitTick != 0 && Now() - pair.hitTick < HIT_PAUSE_TICKS) {
    return; /* a salvo counts once */
  }
  pair.hits = pair.hitTick != 0 && Now() - pair.hitTick < HITS_FORGOTTEN_TICKS ? pair.hits + 1 : 1;
  pair.hitTick = After(0);
  ChangeAttitude(targetFaction,shooterFaction,building ? -2 : -1);
}

void Diplomacy_PlayerAction(uint32_t playerRuntimeId,uint32_t action,FactionRuntimeIndex otherFaction,
                            FactionRuntimeIndex localFaction)
{
  (void)playerRuntimeId;
  if (otherFaction == localFaction || !IsActiveFaction(otherFaction) || !IsActiveFaction(localFaction) ||
      !AiImproved_IsAiFaction(otherFaction)) {
    return;
  }
  MeasureNow();
  switch ((DiplomacyAction)action) {
  case DiplomacyAction::GiftXenite:
  case DiplomacyAction::GiftTritium:
    if (Diplomacy_PartActive(DiplomacyPart::Resources)) {
      Gift(otherFaction,localFaction,(DiplomacyAction)action == DiplomacyAction::GiftXenite);
    }
    break;
  case DiplomacyAction::AskForResources:
    if (Diplomacy_PartActive(DiplomacyPart::Resources)) Ask(otherFaction,localFaction);
    break;
  case DiplomacyAction::JointAttack:
    if (Diplomacy_PartActive(DiplomacyPart::Help)) JointAttack(otherFaction,localFaction);
    break;
  case DiplomacyAction::Bribe:
    if (Diplomacy_PartActive(DiplomacyPart::Betrayal)) Bribe(otherFaction,localFaction);
    break;
  case DiplomacyAction::AcceptCapitulation:
    if (Diplomacy_CapitulationPending(otherFaction)) TakeOver(otherFaction,localFaction);
    break;
  case DiplomacyAction::RefuseCapitulation:
    if (Diplomacy_CapitulationPending(otherFaction)) {
      s_memory[otherFaction].capitulationUntil = 0;
      s_memory[otherFaction].nextCapitulationTick = After(CAPITULATION_PAUSE_TICKS);
      Say(0,{},"Du hast die Kapitulation abgelehnt.");
    }
    break;
  }
}

bool Diplomacy_CapitulationPending(FactionRuntimeIndex factionIndex)
{
  return IsActiveFaction(factionIndex) && s_memory[factionIndex].capitulationUntil != 0 &&
         !Reached(s_memory[factionIndex].capitulationUntil) && Diplomacy_PartActive(DiplomacyPart::Capitulation);
}

void Diplomacy_RowStatus(FactionRuntimeIndex factionIndex,char *out,size_t capacity)
{
  out[0] = 0;
  if (!IsActiveFaction(factionIndex) || !Diplomacy_AnyActive()) {
    return;
  }
  const int player = LocalFaction();
  const FactionMemory &memory = s_memory[factionIndex];
  char text[64] = "";
  if (Diplomacy_CapitulationPending(factionIndex)) {
    const uint32_t seconds = SecondsUntil(memory.capitulationUntil);
    std::snprintf(text,sizeof text,"Kapituliert %u:%02u",(unsigned)(seconds / 60),(unsigned)(seconds % 60));
  }
  else if (s_betrayal.briber != 0 && s_betrayal.traitor == factionIndex && s_betrayal.victim == player) {
    const uint32_t seconds = SecondsUntil(s_betrayal.dueTick);
    std::snprintf(text,sizeof text,"Verrat %u:%02u, %d Xenit",(unsigned)(seconds / 60),(unsigned)(seconds % 60),
                  s_betrayal.amount);
  }
  else if (player >= 1 && player < FACTIONS && memory.pair[player].price != 0) {
    std::snprintf(text,sizeof text,"Will %d Xenit",memory.pair[player].price);
  }
  else if (s_jointTarget == factionIndex) {
    std::snprintf(text,sizeof text,"Gemeinsames Ziel");
  }
  std::snprintf(out,capacity,"%s",Latin1(text).c_str());
}

bool Diplomacy_HelpWanted(FactionRuntimeIndex factionIndex,FactionRuntimeIndex *outAlly,Q12 *outX,Q12 *outY)
{
  if (!Diplomacy_PartActive(DiplomacyPart::Help) || !IsActiveFaction(factionIndex) ||
      g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0) {
    return false; /* its own base first */
  }
  for (int ally = 1; ally < FACTIONS; ally++) {
    const GameFactionRuntimeRecord &record = g_GameFactionRuntimeImage.records[ally];
    if (ally == factionIndex || !IsActiveFaction(ally) || record.primaryAnchorCooldown == 0 ||
        State(factionIndex,ally) < FACTION_RELATION_STATE_ALLIED) {
      continue;
    }
    /* only against a common enemy */
    const FactionMemory &memory = s_memory[ally];
    if (memory.attackedTick == 0 || !IsActiveFaction(memory.attacker) || memory.attacker == factionIndex ||
        State(factionIndex,memory.attacker) >= FACTION_RELATION_STATE_FRIENDLY) {
      continue;
    }
    *outAlly = ally;
    /* the anchor's field names are swapped (see AiUnitCommand_AssignFactionAnchorPoint) */
    *outX = record.primaryAnchorYQ12;
    *outY = record.primaryAnchorXQ12;
    return true;
  }
  return false;
}

uint32_t Diplomacy_HelperLimit(FactionRuntimeIndex factionIndex)
{
  const uint32_t limit = s_strength[factionIndex & 7].armedUnits / 3;
  return limit > 10 ? 10 : limit;
}

void Diplomacy_NoteHelpSent(FactionRuntimeIndex factionIndex,FactionRuntimeIndex ally)
{
  FactionMemory &memory = s_memory[factionIndex & 7];
  if (!IsPlayer(ally) || (memory.helpMessageTick != 0 && Now() - memory.helpMessageTick < HELP_MESSAGE_TICKS)) {
    return;
  }
  memory.helpMessageTick = After(0);
  Say(0,{(std::string("partei_") + Name(factionIndex).key).c_str(),"schicken_einheiten"},"%s schicken dir Einheiten zu Hilfe.",
      Name(factionIndex).nominative);
}

FactionRuntimeIndex Diplomacy_JointTarget(FactionRuntimeIndex factionIndex)
{
  const int player = LocalFaction();
  if (s_jointTarget == 0 || !Diplomacy_PartActive(DiplomacyPart::Help) || factionIndex == player ||
      !IsActiveFaction(s_jointTarget) || !IsActiveFaction(factionIndex) || !IsActiveFaction(player) ||
      State(factionIndex,player) < FACTION_RELATION_STATE_ALLIED ||
      State(factionIndex,s_jointTarget) >= FACTION_RELATION_STATE_FRIENDLY) {
    return 0;
  }
  return s_jointTarget;
}

#ifdef THANDOR_DEV_TOOLS
void Diplomacy_TestCommand(const char *arguments)
{
  char what[16] = "";
  int a = 0;
  int b = 0;
  int value = 0;
  std::sscanf(arguments,"%15s %d %d %d",what,&a,&b,&value);
  a &= 7;
  Thandor_Log("diplo: %s",arguments);
  if (!std::strcmp(what,"relation")) {
    GameFactionRuntime_ApplyPairwiseRelationTransition(0,0,(uint32_t)value,(uint32_t)value,a,b & 7);
  }
  else if (!std::strcmp(what,"attitude")) {
    Saved(a).attitude[b & 7] = (int16_t)value;
  }
  else if (!std::strcmp(what,"xenite")) {
    g_GameFactionRuntimeImage.records[a].xeniteCurrentQ4 = (uint32_t)b << 4;
    g_GameFactionRuntimeImage.records[a].xeniteStorageLimitQ4 = 20000u << 4; /* until the next count of the stores */
  }
  else if (!std::strcmp(what,"tritium")) {
    g_GameFactionRuntimeImage.records[a].tritiumCurrentQ4 = (uint32_t)b << 4;
    g_GameFactionRuntimeImage.records[a].tritiumStorageLimitQ4 = 20000u << 4;
  }
  else if (!std::strcmp(what,"hits")) {
    s_memory[a].pair[b & 7].hits = value;
  }
  else if (!std::strcmp(what,"soon")) {
    for (int faction = 1; faction < FACTIONS; faction++) {
      s_memory[faction].nextBribeTick = After(0);
      for (PairMemory &pair : s_memory[faction].pair) {
        pair.nextOfferTick = After(0);
        if (pair.friendlySince != 0) pair.friendlySince -= OFFER_ALLIANCE_AFTER_TICKS;
      }
    }
  }
  else if (!std::strcmp(what,"take")) {
    for (WorldOwnerListNode *node = g_InGameRuntimeRoot->worldRuntime.ownerListHead; node != nullptr;
         node = node->nextNode) {
      if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
      ArmyRuntimeSlot *army = WorldOwnerNode_ModelRuntime(node)->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      if (army != nullptr && army->factionIndex == (b & 7) && (uint32_t)army->armyAssetId < 300 && Armed(army)) {
        army->factionIndex = a;
      }
    }
  }
  else if (!std::strcmp(what,"ruin")) {
    int counter = 0;
    for (WorldOwnerListNode *node = g_InGameRuntimeRoot->worldRuntime.ownerListHead; node != nullptr;
         node = node->nextNode) {
      if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
      ArmyRuntimeSlot *army = WorldOwnerNode_ModelRuntime(node)->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      if (army != nullptr && army->factionIndex == a && (counter += b) >= 100) {
        counter -= 100;
        ModelRuntimeHierarchy_MarkDestroyedRecursive(&g_InGameRuntimeRoot->worldRuntime,army);
      }
    }
  }
  if (g_InGameRuntimeRoot != nullptr) {
    s_strengthValid = false;
    MeasureNow();
  }
  for (int faction = 1; faction < FACTIONS; faction++) {
    if (!IsActiveFaction(faction)) continue;
    const GameFactionRuntimeRecord &record = g_GameFactionRuntimeImage.records[faction];
    Thandor_Log("diplo: Partei %d Farbe %u: Beziehungen %08x, Kampf %lld, Gebaeude %lld (Hoechststand %d), Xenit %d/%d, "
                "Haltung %d %d %d %d %d %d %d",
                faction,record.colorIndex,record.packedRelationStates,(long long)s_strength[faction].military,
                (long long)s_strength[faction].buildings,(int)(Saved(faction).attitude[0] * PEAK_STEP),
                Whole(record.xeniteCurrentQ4),Whole(record.xeniteStorageLimitQ4),Attitude(faction,1),Attitude(faction,2),
                Attitude(faction,3),Attitude(faction,4),Attitude(faction,5),Attitude(faction,6),Attitude(faction,7));
  }
}
#endif
