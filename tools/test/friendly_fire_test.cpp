// v18g: tests whether a damaging shot flies through a model (include/thandor/gameplay/ai/friendly_fire_core.h).
// Build: g++ -O2 -std=c++17 -I include tools/test/friendly_fire_test.cpp -o friendly_fire_test

#include <thandor/gameplay/ai/friendly_fire_core.h>

#include <cstdio>

static int s_failed = 0;

static void Expect(const char *name,bool got,bool want)
{
  std::printf("%-64s %s\n",name,got == want ? "ok" : "FEHLER");
  if (got != want) s_failed++;
}

int main()
{
  using FriendlyFireCore::Passes;
  const uint32_t F = 4; /* FACTION_RELATION_STATE_FRIENDLY */
  Expect("an: eigene Einheit wird getroffen (Original)",Passes(0,2,2,false,0,F),false);
  Expect("aus: durch eigene Einheit",Passes(1,2,2,false,0,F),true);
  Expect("aus: Gegner wird getroffen",Passes(1,2,3,false,0,F),false);
  Expect("aus: verbuendete Einheit wird getroffen",Passes(1,2,3,false,8,F),false);
  Expect("verbuendete: durch eigene Einheit",Passes(2,2,2,false,0,F),true);
  Expect("verbuendete: durch befreundete Einheit (Stufe 4)",Passes(2,2,3,false,4,F),true);
  Expect("verbuendete: durch verbuendete Einheit (Stufe 10)",Passes(2,2,3,false,10,F),true);
  Expect("verbuendete: neutrale Einheit (Stufe 3) wird getroffen",Passes(2,2,3,false,3,F),false);
  Expect("verbuendete: Feind (Stufe 0) wird getroffen",Passes(2,2,3,false,0,F),false);
  Expect("aus: befohlenes Ziel der eigenen Partei wird getroffen",Passes(1,2,2,true,0,F),false);
  Expect("verbuendete: befohlenes verbuendetes Ziel wird getroffen",Passes(2,2,3,true,8,F),false);
  Expect("Schuetze ohne Partei (0): Original",Passes(1,0,0,false,0,F),false);
  Expect("Ziel ohne Partei (0): wird getroffen",Passes(2,2,0,false,8,F),false);
  std::printf("\n%s\n",s_failed == 0 ? "Alle Tests bestanden." : "Es gibt Fehler.");
  return s_failed == 0 ? 0 : 1;
}
