/*
 * Open Thandor
 * File: include/thandor/gameplay/army/avoid_core.h
 * The choice of the mutual avoidance (v17w, gameplay/army/avoid.h), without the game: used by avoid.cpp and by the
 * native test tools/test/avoid_test.cpp.
 */

#ifndef THANDOR_GAMEPLAY_ARMY_AVOID_CORE_H
#define THANDOR_GAMEPLAY_ARMY_AVOID_CORE_H

#include <math.h>
#include <stdint.h>

inline constexpr uint32_t AVOID_HORIZON_TICKS = 30;                 /* 1.5 s */
inline constexpr int AVOID_MIN_POINT_DISTANCE_Q12 = 0x1000;         /* nearer to the route point: as before */
inline constexpr int AVOID_FINAL_TARGET_Q12 = 3 * 0x1000;           /* ... and to the final target ("ankommen") */
inline constexpr int AVOID_MARGIN_Q12 = 0x180;                      /* 0.09 fields more than both footprints */
inline constexpr int AVOID_SENSE_MAX_Q12 = 8 * 0x1000;              /* never farther than 8 fields */
inline constexpr uint32_t AVOID_STEP = 0x10000 * 15 / 360;          /* 15 degrees */
inline constexpr int AVOID_MAX_STEPS = 4;                           /* up to 60 degrees to either side */
inline constexpr uint32_t AVOID_TURN_LIMIT = 0x10000 * 60 / 360;    /* = OWN_DRIVE_TURN_ON_SPOT: beyond, it stops to turn */
inline constexpr int AVOID_MAX_NEIGHBOURS = 24;
inline constexpr int AVOID_MAX_PROBES = 4;
inline constexpr double AVOID_WEIGHT = 0.5;
inline constexpr double AVOID_CRAWL_SHARE = 0.15;                   /* "nearly standing": 15 % of the top speed */
inline constexpr double AVOID_SIDE_BIAS = 0.04;
inline constexpr double AVOID_KEEP_BIAS = 0.1;

namespace AvoidCore {

inline constexpr double NEVER = 1.0e30;
inline constexpr uint32_t ANGLE_MASK = 0xffff;
inline constexpr uint32_t FULL_TURN = 0x10000;

/* A neighbour as the choice sees it: where it is from this unit (Q12), how it moves (Q12 per tick), both radii and
   the margin, and whether it avoids as well (then it takes half of the way out). */
struct Near {
  double dx;
  double dy;
  double vx;
  double vy;
  double reach;
  bool reciprocal;
};

/* The choice: conflict false - nothing within the horizon, drive as wished. Else the heading step (-AVOID_MAX_STEPS
   .. AVOID_MAX_STEPS, steps of AVOID_STEP, negative = to the right of the way) and the speed (0 full, 1 half,
   2 a crawl); code = step * 4 + speed is what the next tick's hysteresis compares. */
struct Choice {
  bool conflict = false;
  int step = 0;
  int speed = 0;
  int code = 0;
};

inline uint32_t HeadingError(uint32_t a,uint32_t b)
{
  uint32_t difference = (a - b) & ANGLE_MASK;
  if (difference > FULL_TURN / 2) {
    difference = FULL_TURN - difference;
  }
  return difference;
}

/* Time (ticks) until two circles touch: the other one at (dx, dy), relative velocity (wx, wy) of this one towards
   it, reach the sum of the radii. 0 when they overlap and close in, NEVER when they do not meet. */
inline double TimeToContact(double dx,double dy,double wx,double wy,double reach)
{
  const double c = dx * dx + dy * dy - reach * reach;
  const double b = dx * wx + dy * wy;
  if (c <= 0.0) {
    return b > 0.0 ? 0.0 : NEVER;
  }
  if (b <= 0.0) {
    return NEVER;
  }
  const double a = wx * wx + wy * wy;
  const double discriminant = b * b - a * c;
  if (discriminant <= 0.0 || a <= 0.0) {
    return NEVER;
  }
  return (b - sqrt(discriminant)) / a;
}

/* The earliest contact with any neighbour when this unit drives (vx, vy) and drives (cx, cy) now. */
inline double EarliestContact(const Near *nearUnits,int nearCount,double vx,double vy,double cx,double cy)
{
  double earliest = NEVER;
  for (int index = 0; index < nearCount; index++) {
    const Near &other = nearUnits[index];
    double testX = vx;
    double testY = vy;
    if (other.reciprocal) {
      /* both take half of the way out: as if this one changed its velocity twice as much */
      testX = 2.0 * vx - cx;
      testY = 2.0 * vy - cy;
    }
    const double contact = TimeToContact(other.dx,other.dy,testX - other.vx,testY - other.vy,other.reach);
    if (contact < earliest) {
      earliest = contact;
    }
  }
  return earliest;
}

/* direction(angle, &x, &y): unit vector of a heading (angle16). blockedAhead(heading): true when the ground a field
   ahead in that heading is not free (asked only for headings to the side, at most AVOID_MAX_PROBES times). */
template <typename DirectionFn,typename ProbeFn>
inline Choice Choose(const Near *nearUnits,int nearCount,uint32_t wish,uint32_t facing,double currentAdvance,
                     double topSpeed,bool recent,int lastCode,DirectionFn direction,ProbeFn blockedAhead,
                     uint32_t *probesBlocked)
{
  Choice result;
  wish &= ANGLE_MASK;
  facing &= ANGLE_MASK;
  if (nearCount <= 0 || topSpeed <= 0.0) {
    return result;
  }
  double wishX;
  double wishY;
  direction(wish,&wishX,&wishY);
  /* the reciprocal share is taken from the wish, not from the velocity now: the facing changes a little every tick
     while the unit turns, and with it the test velocity 2 v - v now - the two units rocked each other from side to
     side (test of 27.11.2026: 16 changes of side in a head-on meeting of two jeeps, 0 with the wish) */
  (void)currentAdvance;
  const double currentX = wishX * topSpeed;
  const double currentY = wishY * topSpeed;
  const double horizon = (double)AVOID_HORIZON_TICKS;
  if (EarliestContact(nearUnits,nearCount,wishX * topSpeed,wishY * topSpeed,currentX,currentY) >= horizon) {
    return result;
  }
  result.conflict = true;
  struct Candidate {
    int step;
    int speed;
    double cost;
  };
  Candidate candidates[(2 * AVOID_MAX_STEPS + 1) * 2 + 1];
  int candidateCount = 0;
  for (int step = -AVOID_MAX_STEPS; step <= AVOID_MAX_STEPS; step++) {
    const uint32_t heading = (wish + (uint32_t)(step * (int)AVOID_STEP)) & ANGLE_MASK;
    if (step != 0 && HeadingError(heading,facing) > AVOID_TURN_LIMIT) {
      continue; /* it would have to stop and turn */
    }
    double directionX;
    double directionY;
    direction(heading,&directionX,&directionY);
    for (int speed = 0; speed < (step == 0 ? 3 : 2); speed++) {
      const double share = speed == 0 ? 1.0 : (speed == 1 ? 0.5 : AVOID_CRAWL_SHARE);
      const double vx = directionX * topSpeed * share;
      const double vy = directionY * topSpeed * share;
      const double contact = EarliestContact(nearUnits,nearCount,vx,vy,currentX,currentY);
      double cost = 0.0;
      if (contact < NEVER) {
        /* every contact counts, also one beyond the horizon: slowing down only puts it off (before a standing
           unit it never ends it), so a later contact costs less but not nothing */
        cost += AVOID_WEIGHT * horizon / (contact > 0.5 ? contact : 0.5);
      }
      const double offX = vx - wishX * topSpeed;
      const double offY = vy - wishY * topSpeed;
      cost += sqrt(offX * offX + offY * offY) / topSpeed;
      if (step > 0) {
        cost += AVOID_SIDE_BIAS * step; /* right of the way first */
      }
      if (recent && step * 4 + speed != lastCode) {
        cost += AVOID_KEEP_BIAS;
      }
      candidates[candidateCount++] = Candidate{step,speed,cost};
    }
  }
  /* cheapest first (stable: on a tie the right side and the faster speed, as listed) */
  for (int i = 1; i < candidateCount; i++) {
    const Candidate moving = candidates[i];
    int j = i - 1;
    while (j >= 0 && candidates[j].cost > moving.cost) {
      candidates[j + 1] = candidates[j];
      j--;
    }
    candidates[j + 1] = moving;
  }
  int probes = 0;
  for (int index = 0; index < candidateCount; index++) {
    const Candidate &candidate = candidates[index];
    if (candidate.step != 0) {
      if (probes >= AVOID_MAX_PROBES) {
        continue;
      }
      probes++;
      const uint32_t heading = (wish + (uint32_t)(candidate.step * (int)AVOID_STEP)) & ANGLE_MASK;
      if (blockedAhead(heading)) {
        if (probesBlocked != nullptr) {
          (*probesBlocked)++;
        }
        continue;
      }
    }
    result.step = candidate.step;
    result.speed = candidate.speed;
    result.code = candidate.step * 4 + candidate.speed;
    return result;
  }
  result.conflict = false; /* nothing usable: as before */
  return result;
}

} // namespace AvoidCore

#endif /* THANDOR_GAMEPLAY_ARMY_AVOID_CORE_H */
