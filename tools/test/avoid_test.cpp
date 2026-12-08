/*
 * Open Thandor - native test of the mutual avoidance (v17w, include/thandor/gameplay/army/avoid_core.h), without the
 * game. Units are circles that turn with a turn rate, drive by the curve rule of 17u ("kurven": full speed up to 45
 * degrees heading error, 60 % at 60, beyond that turn on the spot) and stop when the next step would overlap
 * another unit (the collision of the original). Nothing re-plans, waits or steps aside here, so without avoidance a
 * head-on meeting stays stuck: the test shows what the avoidance alone does.
 *
 *   g++ -O2 -std=c++17 -I include tools/test/avoid_test.cpp -o /tmp/avoid_test && /tmp/avoid_test
 */

#include <thandor/gameplay/army/avoid_core.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

namespace {

constexpr double FIELD = 4096.0;
constexpr double PI = 3.14159265358979323846;

struct Unit {
  const char *name;
  double x, y;
  double goalX, goalY;
  uint32_t facing;
  double advance = 0.0;
  double topSpeed;
  double acceleration;
  uint32_t turnRate;      /* angle16 per tick */
  double radius;
  bool mobile = true;     /* false: a standing unit (no goal) */
  bool arrived = false;
  int arrivedTick = -1;
  int lastCode = 0;
  int lastConflictTick = -100;
  int blockedTicks = 0;
  int steerChanges = 0;   /* the side of the chosen heading changed (zigzag) */
  int lastSide = 0;
  double prevX = 0.0, prevY = 0.0;
};

void Direction(uint32_t angle,double *outX,double *outY)
{
  const double radians = (double)(angle & 0xffff) * 2.0 * PI / 65536.0;
  *outX = cos(radians);
  *outY = sin(radians);
}

uint32_t AngleOf(double dx,double dy)
{
  double radians = atan2(dy,dx);
  if (radians < 0) radians += 2.0 * PI;
  return (uint32_t)(radians / (2.0 * PI) * 65536.0 + 0.5) & 0xffff;
}

uint32_t TurnTowards(uint32_t facing,uint32_t heading,uint32_t rate)
{
  const uint32_t difference = (heading - facing) & 0xffff;
  if (difference == 0) return facing;
  if (difference < 0x8000) {
    return difference <= rate ? heading : (facing + rate) & 0xffff;
  }
  const uint32_t back = 0x10000 - difference;
  return back <= rate ? heading : (facing - rate) & 0xffff;
}

Unit Vehicle(const char *name,double x,double y,double goalX,double goalY,double speed,uint32_t turnRate,double radius)
{
  Unit unit;
  unit.name = name;
  unit.x = x * FIELD;
  unit.y = y * FIELD;
  unit.goalX = goalX * FIELD;
  unit.goalY = goalY * FIELD;
  unit.facing = AngleOf(unit.goalX - unit.x,unit.goalY - unit.y);
  unit.topSpeed = speed;
  unit.acceleration = speed / 10.0;
  unit.turnRate = turnRate;
  unit.radius = radius;
  unit.prevX = unit.x;
  unit.prevY = unit.y;
  return unit;
}

Unit Standing(const char *name,double x,double y,double radius)
{
  Unit unit = Vehicle(name,x,y,x,y,0.0,0,radius);
  unit.mobile = false;
  unit.arrived = true;
  return unit;
}

struct Result {
  int allArrivedTick = -1;
  int arrived = 0;
  int movers = 0;
  int blockedTicks = 0;
  int zigzags = 0;
  double minGap = 1e30;      /* smallest distance minus both radii, fields */
  uint32_t conflicts = 0;
};

Result Run(std::vector<Unit> units,bool avoid,int maxTicks,bool verbose)
{
  Result result;
  for (const Unit &unit : units) {
    if (unit.mobile) result.movers++;
  }
  for (int tick = 0; tick < maxTicks; tick++) {
    /* the snapshot: velocity from the last tick */
    std::vector<double> vx(units.size()), vy(units.size());
    for (size_t i = 0; i < units.size(); i++) {
      vx[i] = units[i].x - units[i].prevX;
      vy[i] = units[i].y - units[i].prevY;
      units[i].prevX = units[i].x;
      units[i].prevY = units[i].y;
    }
    for (size_t i = 0; i < units.size(); i++) {
      Unit &unit = units[i];
      if (!unit.mobile || unit.arrived) {
        unit.advance = 0.0;
        continue;
      }
      const double toGoalX = unit.goalX - unit.x;
      const double toGoalY = unit.goalY - unit.y;
      const double distance = sqrt(toGoalX * toGoalX + toGoalY * toGoalY);
      if (distance < 0.25 * FIELD) {
        unit.arrived = true;
        unit.arrivedTick = tick;
        unit.advance = 0.0;
        continue;
      }
      uint32_t heading = AngleOf(toGoalX,toGoalY);
      double cap = -1.0;
      if (avoid && distance >= AVOID_FINAL_TARGET_Q12) {
        AvoidCore::Near nearUnits[AVOID_MAX_NEIGHBOURS];
        int nearCount = 0;
        for (size_t j = 0; j < units.size() && nearCount < AVOID_MAX_NEIGHBOURS; j++) {
          if (j == i) continue;
          const Unit &other = units[j];
          const double dx = other.x - unit.x;
          const double dy = other.y - unit.y;
          const double reach = unit.radius + other.radius + AVOID_MARGIN_Q12;
          const double otherSpeed = sqrt(vx[j] * vx[j] + vy[j] * vy[j]);
          const double relevant = reach + AVOID_HORIZON_TICKS * (unit.topSpeed + otherSpeed);
          if (dx * dx + dy * dy > relevant * relevant) continue;
          AvoidCore::Near &n = nearUnits[nearCount++];
          n.dx = dx;
          n.dy = dy;
          n.vx = vx[j];
          n.vy = vy[j];
          n.reach = reach;
          n.reciprocal = other.mobile && !other.arrived && otherSpeed > 0.0;
        }
        uint32_t probes = 0;
        const bool recent = tick - unit.lastConflictTick <= 3;
        const AvoidCore::Choice choice =
            AvoidCore::Choose(nearUnits,nearCount,heading,unit.facing,unit.advance,unit.topSpeed,recent,unit.lastCode,
                              Direction,[](uint32_t) { return false; },&probes);
        if (choice.conflict) {
          if (getenv("AVOID_TRACE") != nullptr && i == 0) {
            printf("      t=%4d x=%6.2f y=%6.2f facing=%5.1f step=%d speed=%d\n",tick,unit.x / FIELD,unit.y / FIELD,
                   unit.facing * 360.0 / 65536.0,choice.step,choice.speed);
          }
          result.conflicts++;
          unit.lastCode = choice.code;
          unit.lastConflictTick = tick;
          const int side = choice.step > 0 ? 1 : (choice.step < 0 ? -1 : 0);
          if (side != 0 && unit.lastSide != 0 && side != unit.lastSide) unit.steerChanges++;
          if (side != 0) unit.lastSide = side;
          heading = (heading + (uint32_t)(choice.step * (int)AVOID_STEP)) & 0xffff;
          if (choice.speed == 1) cap = unit.topSpeed * 0.5;
          if (choice.speed == 2) cap = unit.topSpeed * AVOID_CRAWL_SHARE;
        }
        else {
          unit.lastCode = 0;
        }
      }
      unit.facing = TurnTowards(unit.facing,heading,unit.turnRate);
      const uint32_t error = AvoidCore::HeadingError(unit.facing,heading);
      if (error > AVOID_TURN_LIMIT) {
        unit.advance = 0.0;
      }
      else {
        unit.advance = unit.advance + unit.acceleration;
        if (unit.advance > unit.topSpeed) unit.advance = unit.topSpeed;
        const uint32_t fullSpeed = 0x10000 * 45 / 360;
        if (error > fullSpeed) {
          const double share = 1.0 - (double)(error - fullSpeed) / (double)(AVOID_TURN_LIMIT - fullSpeed) * 0.4;
          if (unit.advance > unit.topSpeed * share) unit.advance = unit.topSpeed * share;
        }
      }
      if (cap >= 0.0 && unit.advance > cap) unit.advance = cap;
      double stepX;
      double stepY;
      Direction(unit.facing,&stepX,&stepY);
      double nextX = unit.x + stepX * unit.advance;
      double nextY = unit.y + stepY * unit.advance;
      if (unit.advance * 2.0 >= distance) {
        nextX = unit.goalX;
        nextY = unit.goalY;
      }
      bool blocked = false;
      for (size_t j = 0; j < units.size(); j++) {
        if (j == i) continue;
        const double dx = units[j].x - nextX;
        const double dy = units[j].y - nextY;
        const double reach = unit.radius + units[j].radius;
        if (dx * dx + dy * dy < reach * reach) {
          blocked = true;
          break;
        }
      }
      if (blocked) {
        unit.advance = 0.0;
        unit.blockedTicks++;
      }
      else {
        unit.x = nextX;
        unit.y = nextY;
      }
    }
    for (size_t i = 0; i < units.size(); i++) {
      for (size_t j = i + 1; j < units.size(); j++) {
        const double dx = units[j].x - units[i].x;
        const double dy = units[j].y - units[i].y;
        const double gap = (sqrt(dx * dx + dy * dy) - units[i].radius - units[j].radius) / FIELD;
        if (gap < result.minGap) result.minGap = gap;
      }
    }
    bool all = true;
    for (const Unit &unit : units) {
      if (unit.mobile && !unit.arrived) all = false;
    }
    if (all) {
      result.allArrivedTick = tick;
      break;
    }
  }
  for (const Unit &unit : units) {
    if (!unit.mobile) continue;
    if (unit.arrived) result.arrived++;
    result.blockedTicks += unit.blockedTicks;
    result.zigzags += unit.steerChanges;
    if (verbose) {
      printf("    %-10s angekommen %s nach %5.1f s, blockiert %d Takte, Seitenwechsel %d\n",unit.name,
             unit.arrived ? "ja  " : "nein",unit.arrivedTick / 20.0,unit.blockedTicks,unit.steerChanges);
    }
  }
  return result;
}

/* speeds (Q12 per tick) and radii of the original: jeep 168, dingo 144, dachs 96, panther 84, goliath 72 */
constexpr uint32_t TURN_FAST = 0x10000 * 6 / 360;   /* 6 degrees per tick = 120 per second */
constexpr uint32_t TURN_TANK = 0x10000 * 3 / 360;   /* 3 degrees per tick = 60 per second */
constexpr double R_JEEP = 0x500;
constexpr double R_TANK = 0x700;

void Scenario(const char *title,const std::vector<Unit> &units)
{
  printf("%s\n",title);
  for (int pass = 0; pass < 2; pass++) {
    const bool avoid = pass == 1;
    const Result r = Run(units,avoid,3000,avoid);
    printf("  %-14s %d/%d angekommen, alle nach %s, blockiert %4d Takte, kleinste Luecke %+.2f Felder, "
           "Seitenwechsel %d, Konflikt-Takte %u\n",
           avoid ? "mit Ausweichen" : "ohne",r.arrived,r.movers,
           r.allArrivedTick >= 0 ? (std::to_string(r.allArrivedTick / 20.0).substr(0,5) + " s").c_str() : "nie   ",
           r.blockedTicks,r.minGap,r.zigzags,r.conflicts);
  }
}

} // namespace

int main()
{
  Scenario("1. Gegenverkehr, zwei Jeeps genau auf einer Linie",
           {Vehicle("Jeep A",0,0,12,0,168,TURN_FAST,R_JEEP),Vehicle("Jeep B",12,0,0,0,168,TURN_FAST,R_JEEP)});
  Scenario("2. Gegenverkehr, zwei Dachs, 0,2 Felder versetzt",
           {Vehicle("Dachs A",0,0,12,0,96,TURN_TANK,R_TANK),Vehicle("Dachs B",12,0.2,0,0.2,96,TURN_TANK,R_TANK)});
  Scenario("3. Kreuzung im rechten Winkel, gleichzeitig in der Mitte",
           {Vehicle("Ost",0,6,12,6,96,TURN_TANK,R_TANK),Vehicle("Nord",6,0,6,12,96,TURN_TANK,R_TANK)});
  {
    std::vector<Unit> units;
    for (int k = 0; k < 4; k++) {
      units.push_back(Vehicle("West",-1.4 * k,0,16 - 1.4 * k,0,96,TURN_TANK,R_TANK));
      units.push_back(Vehicle("Ost",16 + 1.4 * k,0,1.4 * k,0,96,TURN_TANK,R_TANK));
    }
    Scenario("4. Zwei Kolonnen zu je 4 Panzern frontal auf einer Linie",units);
  }
  Scenario("5. Ueberholen: Jeep hinter Goliath",
           {Vehicle("Goliath",2,0,20,0,72,TURN_TANK,R_TANK),Vehicle("Jeep",0,0,22,0,168,TURN_FAST,R_JEEP)});
  Scenario("6. Stehende Einheit mitten auf dem Weg",
           {Vehicle("Dachs",0,0,12,0,96,TURN_TANK,R_TANK),Standing("steht",6,0,R_TANK)});
  {
    std::vector<Unit> units;
    for (int k = 0; k < 3; k++) {
      units.push_back(Vehicle("Gruppe W",0,-1.5 + 1.5 * k,16,-1.5 + 1.5 * k,96,TURN_TANK,R_TANK));
      units.push_back(Vehicle("Gruppe S",8,-8 + -1.5 * k,8,8 - 1.5 * k,96,TURN_TANK,R_TANK));
    }
    Scenario("7. Zwei Gruppen zu je 3 kreuzen sich",units);
  }
  {
    std::vector<Unit> units;
    for (int k = 0; k < 5; k++) {
      units.push_back(Vehicle("Kolonne",-1.3 * k,0,20 - 1.3 * k,0,96,TURN_TANK,R_TANK));
    }
    Scenario("8. Kolonne von 5 hintereinander, gleiche Richtung",units);
  }
  return 0;
}
