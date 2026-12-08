// v18b: tests the damage flap's sums, delays, way down and number texts
// (include/thandor/ui/ingame/damage_flap_core.h) without the game.
// Build: g++ -O2 -std=c++17 -I include tools/test/damage_flap_test.cpp -o damage_flap_test

#include <thandor/ui/ingame/damage_flap_core.h>

#include <cstdio>
#include <string>

using namespace DamageFlapCore;

static int s_failed = 0;

static void Expect(const char *name,long long got,long long want)
{
  const bool ok = got == want;
  std::printf("%-62s %s (%lld)\n",name,ok ? "ok" : "FEHLER",got);
  if (!ok) {
    std::printf("    erwartet %lld\n",want);
    s_failed++;
  }
}

static std::string Text(const uint16_t *units)
{
  std::string text;
  for (; *units != 0; units++) {
    text += *units < 0x80 ? (char)*units : '?';
  }
  return text;
}

static void ExpectText(const char *name,const std::string &got,const char *want)
{
  const bool ok = got == want;
  std::printf("%-62s %s (\"%s\")\n",name,ok ? "ok" : "FEHLER",got.c_str());
  if (!ok) {
    std::printf("    erwartet \"%s\"\n",want);
    s_failed++;
  }
}

int main()
{
  {
    // one cannon: 450 per shot, one shot every 30 ticks (1.5 s) -> 300 per second
    Totals totals;
    AddWeapon(totals,450,1,30);
    Expect("Eine Kanone: Salve 450",totals.damageVolley,450);
    Expect("Eine Kanone: 300 pro Sekunde",PerSecond(totals.damagePerSecondQ8),300);
    Expect("Eine Kanone: Panzerung 16000 in 54 s",SecondsFor(16000,totals.damagePerSecondQ8),54);
    Expect("Eine Kanone: Panzerung 300 in 1 s",SecondsFor(300,totals.damagePerSecondQ8),1);
    Expect("Eine Kanone: Panzerung 301 in 2 s (aufgerundet)",SecondsFor(301,totals.damagePerSecondQ8),2);
  }
  {
    // a group: three of those cannons and a rocket launcher with a volley of 4 x 200 every 100 ticks (5 s)
    Totals totals;
    for (int unit = 0; unit < 3; unit++) {
      AddWeapon(totals,450,1,30);
    }
    AddWeapon(totals,200,4,100);
    Expect("Gruppe: Salve 3 x 450 + 4 x 200",totals.damageVolley,2150);
    Expect("Gruppe: 900 + 160 pro Sekunde",PerSecond(totals.damagePerSecondQ8),1060);
    Expect("Gruppe: vier Waffen gezaehlt",totals.damageWeapons,4);
    Expect("Gruppe: Panzerung 16000 in 16 s",SecondsFor(16000,totals.damagePerSecondQ8),16);
  }
  {
    // a weapon that does nothing to the class (machine gun against a building), a repair module, no weapon
    Totals totals;
    AddWeapon(totals,0,1,10);
    AddWeapon(totals,-100,1,20);
    AddWeapon(totals,500,1,0);
    AddWeapon(totals,500,0,40);
    Expect("Wirkungslose Waffe gezaehlt",totals.harmlessWeapons,1);
    Expect("Reparatur: Salve 100",totals.repairVolley,100);
    Expect("Reparatur: 100 pro Sekunde",PerSecond(totals.repairPerSecondQ8),100);
    Expect("Ohne Nachladezeit: keine Waffe, mit 0 Schuss: ein Schuss",totals.damageWeapons,1);
    Expect("Schaden nur von der vierten: 500",totals.damageVolley,500);
    Expect("Ohne Schaden dauert es ewig (-1)",SecondsFor(1000,0),-1);
    Expect("Nichts zu reparieren: 0 s",SecondsFor(0,totals.repairPerSecondQ8),0);
  }
  {
    // the pointer passes over a unit for 150 ms: the flap stays closed
    Gate gate;
    for (int ms = 0; ms < 150; ms += 10) {
      StepGate(gate,true,10);
    }
    Expect("150 ms auf dem Ziel: noch zu",gate.open,0);
    StepGate(gate,false,10);
    for (int ms = 0; ms < 190; ms += 10) {
      StepGate(gate,true,10);
    }
    Expect("Unterbrochen, dann 190 ms: noch zu",gate.open,0);
    StepGate(gate,true,10);
    Expect("200 ms am Stueck: offen",gate.open,1);
    // the target is lost for 400 ms and found again: stays open
    for (int ms = 0; ms < 400; ms += 10) {
      StepGate(gate,false,10);
    }
    Expect("400 ms ohne Ziel: noch offen",gate.open,1);
    StepGate(gate,true,10);
    for (int ms = 0; ms < 490; ms += 10) {
      StepGate(gate,false,10);
    }
    Expect("Wieder 490 ms ohne Ziel: noch offen",gate.open,1);
    StepGate(gate,false,10);
    Expect("500 ms ohne Ziel: zu",gate.open,0);
  }
  {
    // the way down: 250 ms, never back, slow at both ends; turning round in the middle goes back from there
    int position = 0;
    int last = 0;
    int steps = 0;
    bool monotonic = true;
    int firstStep = 0;
    int middleStep = 0;
    while (position < POSITION_OPEN && steps < 100) {
      position = StepPosition(position,true,10);
      const int offset = Offset(position,67);
      if (offset < last) {
        monotonic = false;
      }
      if (steps == 0) {
        firstStep = offset;
      }
      if (steps == 12) {
        middleStep = offset - last;
      }
      last = offset;
      steps++;
    }
    Expect("Ganz unten nach 25 Schritten zu 10 ms",steps,25);
    Expect("Unten: 67 Pixel",last,67);
    Expect("Nie zurueck",monotonic,1);
    Expect("Erster Schritt hoechstens 1 Pixel",firstStep <= 1,1);
    Expect("In der Mitte am schnellsten (mindestens 3 Pixel)",middleStep >= 3,1);
    position = StepPosition(0,true,100);
    Expect("Nach 100 ms: Stellung 400",position,400);
    position = StepPosition(position,false,50);
    Expect("Umgekehrt, 50 ms: Stellung 200",position,200);
    Expect("Ein langer Schritt bleibt im Bereich",StepPosition(position,true,100000),POSITION_OPEN);
    Expect("Zu bleibt zu",StepPosition(0,false,10),0);
    Expect("Stellung 0: 0 Pixel",Offset(0,67),0);
    Expect("Halb: halbe Hoehe",Offset(500,67),34);
    Expect("Ohne Hoehe: 0 Pixel",Offset(700,0),0);
  }
  {
    // lines: 5 lines of 11 pixels, gap 1, padding 4 need 67 pixels
    Expect("Hoehe von 5 Zeilen",HeightOfLines(5,11,1,4),67);
    Expect("98 Pixel frei: 5 Zeilen",LinesThatFit(5,11,1,4,98),5);
    Expect("66 Pixel frei: 4 Zeilen",LinesThatFit(5,11,1,4,66),4);
    Expect("30 Pixel frei: 1 Zeile",LinesThatFit(5,11,1,4,30),1);
    Expect("Kein Platz: 0 Zeilen",LinesThatFit(5,11,1,4,-20),0);
    Expect("Hoehe von 0 Zeilen",HeightOfLines(0,11,1,4),0);
  }
  {
    uint16_t text[24];
    FormatNumber(text,24,16000);
    ExpectText("Zahl 16000",Text(text),"16000");
    FormatNumber(text,24,0);
    ExpectText("Zahl 0",Text(text),"0");
    FormatNumber(text,24,-125);
    ExpectText("Zahl -125",Text(text),"-125");
    FormatNumber(text,4,123456);
    ExpectText("Zahl in zu kleinem Feld: abgeschnitten, beendet",Text(text),"123");
    FormatDuration(text,24,53,u"ca.");
    ExpectText("53 s",Text(text),"ca. 53 s");
    FormatDuration(text,24,0,u"ca.");
    ExpectText("0 s wird 1 s",Text(text),"ca. 1 s");
    FormatDuration(text,24,119,u"ca.");
    ExpectText("119 s",Text(text),"ca. 119 s");
    FormatDuration(text,24,120,u"ca.");
    ExpectText("120 s sind 2 min",Text(text),"ca. 2 min");
    FormatDuration(text,24,275,u"~");
    ExpectText("275 s sind rund 5 min",Text(text),"~ 5 min");
    FormatDuration(text,24,6000,u"ca.");
    ExpectText("100 min",Text(text),"> 99 min");
    FormatDuration(text,24,-1,u"ca.");
    ExpectText("Nie",Text(text),"-");
  }
  std::printf("%s\n",s_failed == 0 ? "alle Faelle bestanden" : "FEHLER");
  return s_failed == 0 ? 0 : 1;
}
