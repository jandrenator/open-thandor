// v18d: tests the peace treaty symbol, the time text of the diplomacy rows and the colour turn of the countdown
// (include/thandor/ui/ingame/treaty_icon_core.h) without the game.
// Build: g++ -O2 -std=c++17 -I include tools/test/treaty_icon_test.cpp -o treaty_icon_test

#include <thandor/ui/ingame/treaty_icon_core.h>

#include <cstdio>
#include <cstring>
#include <vector>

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

static void ExpectText(const char *name,const char *got,const char *want)
{
  const bool ok = std::strcmp(got,want) == 0;
  std::printf("%-62s %s (%s)\n",name,ok ? "ok" : "FEHLER",got);
  if (!ok) {
    std::printf("    erwartet %s\n",want);
    s_failed++;
  }
}

/* counts of the symbol at one size: transparent corners, only greys (r, g, b within 12 of each other), a light and
   a dark facet, darker edges, no texel with alpha 0 but colour (the blits skip only exact 0) */
static void CheckSymbol(int w,int h)
{
  std::vector<uint32_t> pixels((size_t)w * h,0xDEADBEEFu);
  TreatyIcon::Render(pixels.data(),w,h);
  int dirty = 0, coloured = 0, light = 0, dark = 0, outline = 0, covered = 0;
  for (uint32_t argb : pixels) {
    const int a = (int)(argb >> 24), r = (int)((argb >> 16) & 0xFF), g = (int)((argb >> 8) & 0xFF), b = (int)(argb & 0xFF);
    if (a == 0 && argb != 0) dirty++;
    if (a == 0) continue;
    covered++;
    const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (hi - lo > 12) coloured++;
    if (a > 128 && r > 180) light++;
    if (a > 200 && r > 60 && r < 135) dark++;
    if (a > 200 && r < 110) outline++;
  }
  char name[80];
  std::snprintf(name,sizeof name,"%dx%d: Ecken durchsichtig",w,h);
  Expect(name,pixels[0] == 0 && pixels[(size_t)w - 1] == 0 && pixels[(size_t)w * h - 1] == 0 &&
              pixels[(size_t)w * (h - 1)] == 0,1);
  std::snprintf(name,sizeof name,"%dx%d: kein Texel mit Alpha 0 und Farbe",w,h);
  Expect(name,dirty,0);
  std::snprintf(name,sizeof name,"%dx%d: nur Grautoene",w,h);
  Expect(name,coloured,0);
  std::snprintf(name,sizeof name,"%dx%d: helle und dunkle Seite, dunklerer Rand",w,h);
  Expect(name,light > 0 && dark > 0 && outline > 0,1);
  std::snprintf(name,sizeof name,"%dx%d: Sanduhr deckt 25-70 %% der Flaeche",w,h);
  Expect(name,covered * 4 >= w * h && covered * 10 <= w * h * 7,1);
  std::snprintf(name,sizeof name,"%dx%d: Taille schmaler als die Platten",w,h);
  int widthTop = 0, widthWaist = 0;
  for (int x = 0; x < w; x++) {
    widthTop += (pixels[(size_t)(h * 14 / 100) * w + x] >> 24) > 128 ? 1 : 0;
    widthWaist += (pixels[(size_t)(h / 2) * w + x] >> 24) > 128 ? 1 : 0;
  }
  Expect(name,widthWaist * 2 < widthTop,1);
  std::snprintf(name,sizeof name,"%dx%d: links und rechts symmetrisch",w,h);
  int asymmetric = 0;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w / 2; x++) {
      const uint32_t left = pixels[(size_t)y * w + x] >> 24, right = pixels[(size_t)y * w + (w - 1 - x)] >> 24;
      if ((left > right ? left - right : right - left) > 40) asymmetric++;
    }
  }
  Expect(name,asymmetric,0);
}

int main()
{
  CheckSymbol(16,16);
  CheckSymbol(20,20);
  CheckSymbol(24,24);
  CheckSymbol(32,32);
  CheckSymbol(20,24);

  char text[32];
  TreatyIcon::FormatTime(text,sizeof text,7200);
  ExpectText("Zeit 120 min",text,"2:00 h");
  TreatyIcon::FormatTime(text,sizeof text,3599 + 1);
  ExpectText("Zeit 60 min",text,"1:00 h");
  TreatyIcon::FormatTime(text,sizeof text,1234);
  ExpectText("Zeit 20:34",text,"20:34 min");
  TreatyIcon::FormatTime(text,sizeof text,3599);
  ExpectText("Zeit 59:59",text,"59:59 min");
  TreatyIcon::FormatTime(text,sizeof text,599);
  ExpectText("Zeit 9:59",text,"9:59 min");
  TreatyIcon::FormatTime(text,sizeof text,5);
  ExpectText("Zeit 5 s",text,"0:05 min");

  TreatyIcon::FormatClock(text,sizeof text,7200);
  ExpectText("Countdown 120 min",text,"2:00");
  TreatyIcon::FormatClock(text,sizeof text,754);
  ExpectText("Countdown 12:34 -> Std:Min",text,"0:12");
  TreatyIcon::FormatClock(text,sizeof text,599);
  ExpectText("Countdown 9:59 ohne Leerzeichen",text,"9:59");
  TreatyIcon::FormatClock(text,sizeof text,7);
  ExpectText("Countdown 0:07",text,"0:07");
  TreatyIcon::FormatClock(text,sizeof text,500u * 3600u);
  ExpectText("Countdown hoechstens 99 Stunden",text,"99:00");

  const int factions[3] = {2,4,6};
  Expect("Farbe: Sekunde 120 (Block 12) -> erste Partei",TreatyIcon::TurnFaction(factions,3,120,10),2);
  Expect("Farbe: Sekunde 135 (Block 13) -> zweite Partei",TreatyIcon::TurnFaction(factions,3,135,10),4);
  Expect("Farbe: Sekunden 120..129 bleibt dieselbe",
         TreatyIcon::TurnFaction(factions,3,120,10) == TreatyIcon::TurnFaction(factions,3,129,10),1);
  Expect("Farbe: nach 10 s die naechste",
         TreatyIcon::TurnFaction(factions,3,130,10) != TreatyIcon::TurnFaction(factions,3,129,10),1);
  Expect("Farbe: ohne Partei 0",TreatyIcon::TurnFaction(factions,0,130,10),0);
  Expect("Farbe: eine Partei immer sie",TreatyIcon::TurnFaction(factions,1,77,10),2);

  std::printf("\n%s\n",s_failed == 0 ? "Alle Tests bestanden." : "Es gibt Fehler.");
  return s_failed == 0 ? 0 : 1;
}
