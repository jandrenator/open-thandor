/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/ui/ingame/treaty_icon_core.h
 */

#ifndef THANDOR_UI_INGAME_TREATY_ICON_CORE_H
#define THANDOR_UI_INGAME_TREATY_ICON_CORE_H

/* open-thandor v18d (the user's wish of 28.11.2026: "ein Friedensvertrag mit einem geeigneten Symbol, der die
   Schonfrist zeigt, mit Rechtsklick beenden, im Diplomatie-Menue"): the pieces of the peace treaty in the
   diplomacy panel that need no game - the symbol (since v18f two grey triangles tip to tip) and the text of the row. Free of game headers, so tools/test/treaty_icon_test.cpp checks it
   natively. */

#include <stdint.h>
#include <stdio.h>

namespace TreatyIcon {

/* straight-alpha ARGB of one colour scaled by coverage 0..1 */
inline uint32_t WithCoverage(uint32_t rgb, double coverage)
{
  if (coverage <= 0.0) return 0;
  if (coverage > 1.0) coverage = 1.0;
  const uint32_t alpha = (uint32_t)(coverage * 255.0 + 0.5);
  return (alpha << 24) | (rgb & 0xFFFFFFu);
}

/* v18f (the user's word of 28.11.2026 with a picture of the crossed swords of the diplomacy panel: "in dem
   Ton/Farbe und einfach zwei Dreiecke spitz uebereinander"): two triangles tip to tip, shaded like the swords' blades -
   a lit facet left of the ridge (light grey), a shaded one right of it (dark grey), the edges a little darker, no
   outline, on the panel's black. Shape in 0..1 of the icon. */
inline constexpr double TRI_TOP = 0.08, TRI_BOTTOM = 0.92, TRI_WAIST = 0.50, TRI_HALF = 0.36, TRI_NECK = 0.03;

/* half width of the two triangles at height y, 0 outside */
inline double TriangleHalfWidth(double y)
{
  if (y < TRI_TOP || y > TRI_BOTTOM) return 0.0;
  const double t = (y < TRI_WAIST) ? (TRI_WAIST - y) / (TRI_WAIST - TRI_TOP) : (y - TRI_WAIST) / (TRI_BOTTOM - TRI_WAIST);
  return TRI_NECK + (TRI_HALF - TRI_NECK) * t;
}

inline bool InSymbol(double x, double y)
{
  const double half = TriangleHalfWidth(y);
  const double dx = x - 0.5;
  return half > 0.0 && dx >= -half && dx <= half;
}

/* grey level of one sample point, -1 outside: the facet by the side of the ridge, darker towards the edges */
inline int SampleGrey(double x, double y, double rim)
{
  if (!InSymbol(x, y)) return -1;
  const double half = TriangleHalfWidth(y);
  const double across = (x - 0.5) / half; /* -1 left edge .. 0 ridge .. 1 right edge */
  double grey;
  if (across < 0.0) {
    grey = 222.0 - 70.0 * (-across);     /* lit facet: 222 at the ridge .. 152 at the edge */
  }
  else {
    grey = 132.0 - 62.0 * across;        /* shaded facet: 132 at the ridge .. 70 at the edge */
  }
  /* the top and bottom edges of the triangles catch a little light, the slanted ones fall off */
  if (y - TRI_TOP < rim || TRI_BOTTOM - y < rim) grey += 18.0;
  const double d = rim * 0.7071;
  if (!InSymbol(x - rim, y) || !InSymbol(x + rim, y) || !InSymbol(x - d, y - d) || !InSymbol(x + d, y - d) ||
      !InSymbol(x - d, y + d) || !InSymbol(x + d, y + d)) {
    grey *= 0.62;
  }
  if (grey > 235.0) grey = 235.0;
  return (int)(grey + 0.5);
}

/* Draws the symbol into w x h straight-alpha ARGB pixels (row by row), 4 x 4 samples per pixel. */
inline void Render(uint32_t *pixels, int w, int h)
{
  if (pixels == nullptr || w <= 0 || h <= 0) return;
  const double size = (w < h) ? (double)w : (double)h;
  const double rim = 1.0 / size;
  for (int py = 0; py < h; py++) {
    for (int px = 0; px < w; px++) {
      double sum = 0.0, cover = 0.0;
      for (int sy = 0; sy < 4; sy++) {
        for (int sx = 0; sx < 4; sx++) {
          const double x = (px + (sx + 0.5) / 4.0) / (double)w;
          const double y = (py + (sy + 0.5) / 4.0) / (double)h;
          const int grey = SampleGrey(x, y, rim);
          if (grey < 0) continue;
          sum += grey;
          cover += 1.0;
        }
      }
      if (cover == 0.0) {
        pixels[py * w + px] = 0;
        continue;
      }
      const uint32_t g = (uint32_t)(sum / cover + 0.5);
      /* the swords' grey is a touch warm: red 4 above green and blue on the light facet */
      const uint32_t r = g + (g > 150 ? 4u : 0u) > 255u ? 255u : g + (g > 150 ? 4u : 0u);
      uint32_t argb = WithCoverage((r << 16) | (g << 8) | g, cover / 16.0);
      /* the blits skip a texel of exactly 0: a fully transparent one stays 0 */
      if ((argb >> 24) == 0) argb = 0;
      pixels[py * w + px] = argb;
    }
  }
}

/* The time of the row: from an hour up hours:minutes and "h", below minutes:seconds and "min" (the row has more room
   than the countdown field; the unit says which), so "2:04 h" is not taken for two minutes. */
inline int FormatTime(char *out, size_t size, uint32_t secondsLeft)
{
  if (secondsLeft >= 3600) {
    return snprintf(out, size, "%u:%02u h", (unsigned)(secondsLeft / 3600), (unsigned)(secondsLeft / 60 % 60));
  }
  return snprintf(out, size, "%u:%02u min", (unsigned)(secondsLeft / 60), (unsigned)(secondsLeft % 60));
}

/* v18e: the grace period's countdown without leading space: from 10 minutes up hours:minutes ("2:04", "0:10"),
   below minutes:seconds ("9:59"); at most 99 hours ("99:59"). */
inline int FormatClock(char *out, size_t size, uint32_t secondsLeft)
{
  if (secondsLeft >= 600) {
    uint32_t hours = secondsLeft / 3600;
    if (hours > 99) hours = 99;
    return snprintf(out, size, "%u:%02u", (unsigned)hours, (unsigned)(secondsLeft / 60 % 60));
  }
  return snprintf(out, size, "%u:%02u", (unsigned)(secondsLeft / 60), (unsigned)(secondsLeft % 60));
}

/* Which faction's colour the countdown shows: in turn each faction of the list for blockSeconds seconds. */
inline int TurnFaction(const int *factions, int count, uint32_t secondsLeft, uint32_t blockSeconds)
{
  if (count <= 0) return 0;
  if (blockSeconds == 0) blockSeconds = 1;
  return factions[(secondsLeft / blockSeconds) % (uint32_t)count];
}

} // namespace TreatyIcon

#endif /* THANDOR_UI_INGAME_TREATY_ICON_CORE_H */
