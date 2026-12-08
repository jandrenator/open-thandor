// v18e: tests who owns a field of the land (include/thandor/gameplay/ai/territory_core.h) without the game:
// the main seeds' land comes first, a pioneer base or further headquarters only claims what no main seed reaches.
// Build: g++ -O2 -std=c++17 -I include tools/test/territory_test.cpp -o territory_test

#include <thandor/gameplay/ai/territory_core.h>

#include <cstdio>
#include <vector>

using namespace TerritoryCore;

static int s_failed = 0;

static void Expect(const char *name,long long got,long long want)
{
  const bool ok = got == want;
  std::printf("%-66s %s (%lld)\n",name,ok ? "ok" : "FEHLER",got);
  if (!ok) {
    std::printf("    erwartet %lld\n",want);
    s_failed++;
  }
}

/* steps per faction 1..7 (index 0 unused): main and limited */
static Claim Claim7(const uint16_t main[8],const uint16_t limited[8])
{
  Field field;
  for (int f = 1; f <= 7; f++) Add(field,f,main[f],limited[f]);
  return Decide(field);
}

/* A 1-D strip of fields 0..n-1 with a hill chain (steep, nobody passes) between cells ridge and ridge+1; seeds by
   position. Steps = distance, FAR across the ridge unless the pass is open. Returns the owners. */
static std::vector<int> Strip(int n,int ridge,bool pass,int mainA,int mainB,int pioneerA,int pioneerSteps)
{
  std::vector<int> owners((size_t)n,0);
  for (int i = 0; i < n; i++) {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    auto steps = [&](int from,int to) -> uint16_t {
      const bool across = (from <= ridge) != (to <= ridge);
      if (across && !pass) return FAR;
      return (uint16_t)(from < to ? to - from : from - to);
    };
    main[1] = steps(mainA,i);
    main[2] = steps(mainB,i);
    if (pioneerA >= 0) {
      const uint16_t s = steps(pioneerA,i);
      limited[1] = (s != FAR && s <= pioneerSteps) ? s : FAR;
    }
    owners[(size_t)i] = Claim7(main,limited).owner;
  }
  return owners;
}

int main()
{
  /* the user's game of 27.11.2026: faction 2's pioneer base just in front of the user's base (faction 5) */
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    main[2] = 60;    /* P2's start HQ far behind the hill chain, its flood comes round through a pass */
    main[5] = 25;    /* the user's HQ */
    limited[2] = 8;  /* P2's pioneer base close by */
    const Claim claim = Claim7(main,limited);
    Expect("Pionierbasis nah, fremdes Haupt-HQ naeher als eigenes: Partei 5",claim.owner,5);
    Expect("  ... nicht als Pionierland markiert",claim.fromPioneer,0);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    main[2] = 40;
    main[5] = 25;
    limited[2] = 8;
    limited[5] = 30;
    Expect("bis 18d haette die Pionierbasis gewonnen (Kontrolle: naechster Samen P2)",
           [&] { Field f; for (int i = 1; i <= 7; i++) Add(f,i,main[i],limited[i]); return (int)f.bestFaction; }(),2);
    Expect("seit 18e gehoert das Feld dem naechsten Haupt-HQ (P5)",Claim7(main,limited).owner,5);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    limited[2] = 8; /* kein Haupt-HQ erreicht das Feld (hinter Steilhaengen) */
    const Claim claim = Claim7(main,limited);
    Expect("Feld, das kein Haupt-HQ erreicht: Pionierbasis bekommt es",claim.owner,2);
    Expect("  ... als Pionierland",claim.fromPioneer,1);
    Expect("  ... kein Kernland",claim.core,0);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    main[3] = 20;
    limited[3] = 4; /* eigene Pionierbasis im eigenen Land */
    main[4] = 50;
    const Claim claim = Claim7(main,limited);
    Expect("eigene Pionierbasis im eigenen Land: Partei 3",claim.owner,3);
    Expect("  ... als Pionierland markiert (kein zweites HQ dort)",claim.fromPioneer,1);
    Expect("  ... Kernland nach dem Haupt-HQ (3*20 <= 2*50)",claim.core,1);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    main[1] = 30;
    main[2] = 40;
    limited[2] = 10;
    const Claim claim = Claim7(main,limited);
    Expect("Kernland misst gegen den naechsten Samen der anderen (P2-Pionier 10)",claim.otherNearest,10);
    Expect("  ... 3*30 > 2*10: kein Kernland",claim.core,0);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    main[1] = 12;
    main[2] = 12;
    Expect("Gleichstand zweier Haupt-HQs: die kleinere Partei wie bisher",Claim7(main,limited).owner,1);
  }
  {
    uint16_t main[8],limited[8];
    for (int f = 0; f < 8; f++) main[f] = limited[f] = FAR;
    Expect("Feld ohne Samen: niemandes Land",Claim7(main,limited).owner,0);
  }
  /* strips: a hill chain between field 9 and 10 */
  {
    const std::vector<int> closed = Strip(20,9,false,0,19,8,6);
    int foreign = 0;
    for (int i = 10; i < 20; i++) foreign += closed[(size_t)i] == 1 ? 1 : 0;
    Expect("Huegelkette zu, Pionierbasis von P1 an der Kette: 0 Felder dahinter",foreign,0);
    const std::vector<int> open = Strip(20,9,true,0,19,8,6);
    foreign = 0;
    for (int i = 10; i < 20; i++) foreign += open[(size_t)i] == 1 ? 1 : 0;
    Expect("Pass offen, Pionierbasis von P1 bei 8: P2-Land bleibt P2 (0 Felder)",foreign,0);
    int own = 0;
    for (int i = 0; i < 10; i++) own += open[(size_t)i] == 1 ? 1 : 0;
    Expect("  ... P1 behaelt ihr Land diesseits (10 Felder)",own,10);
  }

  std::printf("\n%s\n",s_failed == 0 ? "Alle Tests bestanden." : "Es gibt Fehler.");
  return s_failed == 0 ? 0 : 1;
}
