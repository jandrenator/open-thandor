/*
 * Open Thandor
 * File: include/thandor/gameplay/ai/diplomacy_core.h
 * The arithmetic of the AI's diplomacy (own edition, not part of the original game): pure functions without the game's
 * state, checked by tools/test/diplomacy_test.cpp. The rules that call them are in src/gameplay/ai/diplomacy.cpp.
 */

#ifndef THANDOR_GAMEPLAY_AI_DIPLOMACY_CORE_H
#define THANDOR_GAMEPLAY_AI_DIPLOMACY_CORE_H

#include <cstdint>

namespace DiplomacyCore {

/* The attitude of one faction toward another: hits lower it, gifts raise it, time brings it back to 0. */
inline constexpr int ATTITUDE_LIMIT = 60;
inline constexpr int ATTITUDE_WEIGHT_LIMIT = 40; /* what it counts for at most in a decision */

inline constexpr int SCORE_PEACE = 0;         /* accepts peace */
inline constexpr int SCORE_OFFER_PEACE = 15;  /* offers peace by itself */
inline constexpr int SCORE_ALLIANCE = 20;     /* accepts an alliance */
inline constexpr int SCORE_OFFER_ALLIANCE = 35;
inline constexpr int SCORE_PRICE = -25;       /* down to here peace can be bought */
inline constexpr int PRICE_PER_POINT = 40;    /* Xenite */
inline constexpr int PRICE_STEP = 100;
inline constexpr int PRICE_MINIMUM = 200;
inline constexpr int UNION_ATTITUDE = 40;

enum class Reason : uint8_t {
  None,
  Attacked,     /* refusal: the other one attacked it too often */
  Stronger,     /* refusal: it is the stronger one */
  NoUse,        /* refusal: nothing speaks for it */
  Helped,       /* agreement: gifts */
  CommonEnemy,  /* agreement: both fight the same faction */
  Fear,         /* agreement: the other one is stronger */
  UnderAttack,  /* agreement: a third faction attacks it */
  Threatened    /* agreement: its other enemies are strong */
};

struct Situation {
  int64_t ownStrength = 0;         /* Xenite value of the fighting units times their condition, towers half */
  int64_t otherStrength = 0;
  int64_t otherEnemiesStrength = 0; /* all other factions hostile to it */
  bool commonEnemy = false;
  bool attackedByThird = false;
  int attitude = 0;
  int level = 4;                   /* AI level 1..7 */
};

struct Verdict {
  int score = 0;
  Reason agreement = Reason::NoUse;
  Reason refusal = Reason::NoUse;
};

inline int Clamp(int64_t value,int low,int high)
{
  return value < low ? low : value > high ? high : (int)value;
}

inline int AddAttitude(int attitude,int change)
{
  return Clamp((int64_t)attitude + change,-ATTITUDE_LIMIT,ATTITUDE_LIMIT);
}

inline Verdict Judge(const Situation &situation)
{
  const int64_t own = situation.ownStrength < 1 ? 1 : situation.ownStrength;
  const int64_t other = situation.otherStrength < 1 ? 1 : situation.otherStrength;
  const int64_t larger = own > other ? own : other;
  const int base = situation.level <= 3 ? -15 : situation.level <= 5 ? -20 : -30;
  const int power = Clamp((other - own) * 30 / larger,-20,30);
  const int64_t threatening = situation.otherEnemiesStrength < 0 ? 0 : situation.otherEnemiesStrength;
  const int threat = (int)(20 * threatening / (own + threatening));
  const int common = situation.commonEnemy ? 10 : 0;
  const int attacked = situation.attackedByThird ? 10 : 0;
  const int attitude = Clamp(situation.attitude,-ATTITUDE_WEIGHT_LIMIT,ATTITUDE_WEIGHT_LIMIT);

  Verdict verdict;
  verdict.score = base + power + threat + common + attacked + attitude;
  /* the reason named is the part that weighs most in its direction */
  int most = 0;
  const auto agree = [&](int weight,Reason reason) {
    if (weight > most) {
      most = weight;
      verdict.agreement = reason;
    }
  };
  agree(attitude,Reason::Helped);
  agree(power,Reason::Fear);
  agree(attacked,Reason::UnderAttack);
  agree(common,Reason::CommonEnemy);
  agree(threat,Reason::Threatened);
  if (attitude < 0 && attitude <= power) {
    verdict.refusal = Reason::Attacked;
  }
  else if (power < -5) {
    verdict.refusal = Reason::Stronger;
  }
  return verdict;
}

/* What the faction wants for peace, 0 when it is not for sale. */
inline int PeacePrice(int score)
{
  if (score >= SCORE_PEACE || score < SCORE_PRICE) {
    return 0;
  }
  const int price = (-score * PRICE_PER_POINT + PRICE_STEP - 1) / PRICE_STEP * PRICE_STEP;
  return price < PRICE_MINIMUM ? PRICE_MINIMUM : price;
}

/* What a faction takes to break with a partner it has this attitude to; 0: it cannot be bought. */
inline int BetrayalPrice(int attitudeToPartner,bool allied)
{
  if (attitudeToPartner >= UNION_ATTITUDE) {
    return 0;
  }
  const int attitude = attitudeToPartner < -15 ? -15 : attitudeToPartner;
  return ((300 + 20 * (20 + attitude) + (allied ? 300 : 0)) + PRICE_STEP - 1) / PRICE_STEP * PRICE_STEP;
}

/* Close to destruction: almost no fighting strength left against the opponent and at most a third of its buildings. */
inline bool Capitulates(int64_t ownStrength,int64_t otherStrength,int64_t buildings,int64_t buildingsPeak)
{
  return otherStrength > 0 && buildingsPeak > 0 && ownStrength * 100 < otherStrength * 15 &&
         buildings * 3 <= buildingsPeak;
}

/* The peaceful way to the same end: a devoted ally with less than a third of the partner's strength joins it. */
inline bool WantsUnion(int attitude,int64_t ownStrength,int64_t otherStrength)
{
  return attitude >= UNION_ATTITUDE && ownStrength * 3 < otherStrength;
}

/* The attitude a gift brings: 10 points for 500 units, at least 1 for a real gift. */
inline int GiftAttitude(int amount)
{
  return amount <= 0 ? 0 : amount < 50 ? 1 : amount / 50;
}

} // namespace DiplomacyCore

#endif /* THANDOR_GAMEPLAY_AI_DIPLOMACY_CORE_H */
