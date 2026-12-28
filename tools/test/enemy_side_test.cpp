// v18a: tests the choice of the faction for the opposing side (include/thandor/gameplay/session/enemy_side_core.h)
// without the game.
// Build: g++ -O2 -std=c++17 -I include tools/test/enemy_side_test.cpp -o enemy_side_test
//
// The facts are modelled on the stock levels as docs/plans/objective_overlay_levels.md lists them (which factions
// take part, which have end triggers) with start objects and group masks as the cases need them.

#include <thandor/gameplay/session/enemy_side_core.h>

#include <cstdio>
#include <initializer_list>

using EnemySideCore::LevelFacts;

static int s_failed = 0;

static void Expect(const char *name,int got,int want)
{
  const bool ok = got == want;
  std::printf("%-66s %s (%d%s)\n",name,ok ? "ok" : "FEHLER",got,ok ? "" : ", erwartet anders");
  if (!ok) {
    std::printf("    erwartet %d\n",want);
    s_failed++;
  }
}

static uint32_t Bits(std::initializer_list<int> factions)
{
  uint32_t mask = 0;
  for (int faction : factions) {
    mask |= 1u << faction;
  }
  return mask;
}

int main()
{
  {
    // the usual main mission: Ares (1) against one opponent (2)
    LevelFacts facts;
    facts.activeMask = Bits({1,2});
    facts.triggerFactionMask = Bits({1});
    facts.placements[1] = 12;
    facts.placements[2] = 40;
    Expect("Zwei Parteien: auto nimmt Partei 2",EnemySideCore::Choose(facts,0),2);
    Expect("Zwei Parteien: Wunsch 2 bleibt 2",EnemySideCore::Choose(facts,2),2);
    Expect("Zwei Parteien: Wunsch 5 (nicht dabei) wird 2",EnemySideCore::Choose(facts,5),2);
    Expect("Zwei Parteien: waehlbar ist nur 2",(int)EnemySideCore::Candidates(facts),(int)Bits({2}));
  }
  {
    // the tutorial: Ares against 2..5, the script has triggers for faction 1 only
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3,4,5});
    facts.triggerFactionMask = Bits({1});
    facts.placements[1] = 5;
    facts.placements[2] = 9;
    facts.placements[3] = 21;
    facts.placements[4] = 21;
    facts.placements[5] = 3;
    Expect("Mehrere Gegner: auto nimmt die groesste (3 vor 4)",EnemySideCore::Choose(facts,0),3);
    Expect("Mehrere Gegner: Wunsch 5 gilt",EnemySideCore::Choose(facts,5),5);
    Expect("Mehrere Gegner: Wunsch 1 (Ares) wird auto",EnemySideCore::Choose(facts,1),3);
    Expect("Mehrere Gegner: Wunsch 6 (nicht dabei) wird auto",EnemySideCore::Choose(facts,6),3);
  }
  {
    // the co-op campaigns (Luke / Nimm 2): 1 and 2 play together against 3, both have triggers
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3});
    facts.triggerFactionMask = Bits({1,2});
    facts.alliedGroups = Bits({1,2});
    facts.placements[1] = 30;
    facts.placements[2] = 30;
    facts.placements[3] = 18;
    Expect("Zu zweit gegen 3: auto nimmt 3",EnemySideCore::Choose(facts,0),3);
    Expect("Zu zweit gegen 3: Wunsch 2 (Partner) wird 3",EnemySideCore::Choose(facts,2),3);
    Expect("Zu zweit gegen 3: Seite der Mission ist 1+2",(int)EnemySideCore::MissionSide(facts),(int)Bits({1,2}));
  }
  {
    // Ares with a helper that has no trigger of its own but starts allied (group) or friendly
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3,4});
    facts.triggerFactionMask = Bits({1});
    facts.alliedGroups = Bits({1,4});
    facts.placements[1] = 10;
    facts.placements[2] = 15;
    facts.placements[3] = 8;
    facts.placements[4] = 50;
    Expect("Verbuendeter Helfer 4: nicht waehlbar, auto nimmt 2",EnemySideCore::Choose(facts,0),2);
    Expect("Verbuendeter Helfer 4: Wunsch 4 wird 2",EnemySideCore::Choose(facts,4),2);
    facts.alliedGroups = 0;
    facts.friendlyGroups = Bits({1,4});
    Expect("Befreundeter Helfer 4: nicht waehlbar, auto nimmt 2",EnemySideCore::Choose(facts,0),2);
    // a friend of a friend: 4 allied with 1, 3 friendly with 4
    facts.alliedGroups = Bits({1,4});
    facts.friendlyGroups = Bits({3,4});
    Expect("Freund des Helfers (3): auch nicht waehlbar",(int)EnemySideCore::Candidates(facts),(int)Bits({2}));
    // second group in the upper byte
    facts.alliedGroups = Bits({2,3}) | (Bits({1,4}) << 8);
    facts.friendlyGroups = 0;
    Expect("Zweite Gruppe (1+4) zaehlt: waehlbar 2 und 3",(int)EnemySideCore::Candidates(facts),(int)Bits({2,3}));
    // original quirk: an empty first group skips the later ones
    facts.alliedGroups = Bits({1,4}) << 8;
    Expect("Leere erste Gruppe: die zweite gilt nicht, 4 waehlbar",(int)EnemySideCore::Candidates(facts),
           (int)Bits({2,3,4}));
  }
  {
    // Landunter: 3 (the dam) starts friendly with Ares (1) and with Ares' opponent 2
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3});
    facts.triggerFactionMask = Bits({1});
    facts.friendlyGroups = Bits({1,3}) | (Bits({2,3}) << 8);
    facts.placements[1] = 11;
    facts.placements[2] = 21;
    facts.placements[3] = 1;
    Expect("Landunter: 3 mit beiden befreundet, auto nimmt 2",EnemySideCore::Choose(facts,0),2);
    Expect("Landunter: Wunsch 3 (Freund von Ares) wird 2",EnemySideCore::Choose(facts,3),2);
  }
  {
    // an opponent that takes part but has nothing on the map, and one with objects that does not take part
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3});
    facts.triggerFactionMask = Bits({1});
    facts.placements[1] = 10;
    facts.placements[2] = 0;
    facts.placements[3] = 6;
    facts.placements[4] = 99;
    Expect("Leere Partei 2, inaktive 4: auto nimmt 3",EnemySideCore::Choose(facts,0),3);
    Expect("Leere Partei 2: Wunsch 2 wird 3",EnemySideCore::Choose(facts,2),3);
    Expect("Inaktive Partei 4: Wunsch 4 wird 3",EnemySideCore::Choose(facts,4),3);
  }
  {
    // a skirmish map: every faction has its own triggers - nobody to oppose
    LevelFacts facts;
    facts.activeMask = Bits({1,2,3,4});
    facts.triggerFactionMask = Bits({1,2,3,4});
    for (int faction = 1; faction <= 4; faction++) {
      facts.placements[faction] = 5;
    }
    Expect("Einzelkarte (alle mit Endbedingung): keine Gegenseite",EnemySideCore::Choose(facts,0),0);
    Expect("Einzelkarte: auch mit Wunsch keine",EnemySideCore::Choose(facts,3),0);
  }
  {
    // a level without any end trigger, and a mission without an opponent on the map
    LevelFacts facts;
    facts.activeMask = Bits({1,2});
    facts.placements[1] = 5;
    facts.placements[2] = 5;
    Expect("Level ohne Endbedingung: keine Gegenseite",EnemySideCore::Choose(facts,0),0);
    facts.triggerFactionMask = Bits({1});
    facts.activeMask = Bits({1});
    Expect("Mission ohne aktive Gegnerpartei: keine Gegenseite",EnemySideCore::Choose(facts,0),0);
  }
  {
    // v18c: who still has to be defeated - Trommelfeuer-like: player 5, Ares 1 ended, 2 and 3 left, 4 allied
    const uint32_t active = Bits({2,3,4,5});
    const uint32_t models = Bits({1,2,3,4,5});
    Expect("Uebrig: 2 und 3 (4 ist Partner, 1 nicht mehr aktiv)",
           (int)EnemySideCore::RemainingOpponents(active,models,Bits({4}),5),(int)Bits({2,3}));
    Expect("Partei 3 ohne Einheiten: nur noch 2",
           (int)EnemySideCore::RemainingOpponents(active,Bits({2,4,5}),Bits({4}),5),(int)Bits({2}));
    Expect("Alle besiegt: 0",(int)EnemySideCore::RemainingOpponents(Bits({4,5}),Bits({4,5}),Bits({4}),5),0);
    Expect("Eigene Partei zaehlt nie",(int)EnemySideCore::RemainingOpponents(Bits({5}),Bits({5}),0,5),0);
    Expect("Aktive Partei ohne Objekte zaehlt nicht",
           (int)EnemySideCore::RemainingOpponents(Bits({2,6}),Bits({2}),0,5),(int)Bits({2}));
  }
  std::printf("%s\n",s_failed == 0 ? "alle Faelle bestanden" : "FEHLER");
  return s_failed == 0 ? 0 : 1;
}
