/*
 * Open Thandor (ThJaNDoR)
 * In-game AI Compendium ("KI-Nachschlagewerk") modal overlay opened from the previously unused
 * middle door in the 3D main menu hall (raum11.spr, right of the glass booth).
 *
 * Node tree attached as the topmost child of g_FrontendRootNode->frontendRoot.root.base:
 *   s_CompLayer  (full-screen hit-swallowing layer)
 *     s_CompPanel (centered framed Thandor window, draws title + footer hint)
 *       s_CompTabs (5 clickable chapter tabs)
 *       s_CompScroller (UiScrollableControl, native vertical scrollbar + wheel)
 *         s_CompContent (word-wrapped chapter text lines)
 *       s_CompBackButton (UiFramedTextButtonControl, action 0x3600, Esc/Enter)
 */

#include <thandor/ui/frontend/ai_compendium_panel.h>
#include <thandor/thandor.h>
#include <thandor/assets/text/resources.h>
#include <thandor/platform/bootstrap/image.h>
#include <thandor/ui/controls/text_buttons.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static constexpr UiActionHandlerPageIndex COMPENDIUM_ACTION_PAGE = 0x36;
static constexpr UiActionId COMPENDIUM_ACTION_CLOSE = (COMPENDIUM_ACTION_PAGE << 8) | 0;

static constexpr UiAnchorFractionQ31 COMP_ANCHOR_HALF = 0x40000000;
static constexpr UiAnchorFractionQ31 COMP_ANCHOR_FULL = 0x80000000;

static constexpr int32_t COMP_PANEL_MAX_W = 620;
static constexpr int32_t COMP_PANEL_MAX_H = 440;
static constexpr int32_t COMP_PANEL_MARGIN = 10;
static constexpr int32_t COMP_INSET = 14;
static constexpr int32_t COMP_TITLE_H = 24;
static constexpr int32_t COMP_TABS_H = 24;
static constexpr int32_t COMP_BUTTON_H = 24;
static constexpr int32_t COMP_BUTTON_W = 112;
static constexpr int32_t COMP_GAP = 6;

namespace {

enum class CompLineKind : uint8_t { Heading, Subhead, Bullet, Text, Blank };

struct CompRawLine {
  CompLineKind kind;
  const char *text; /* Latin-1 */
};

struct CompChapter {
  const char *tabLabel;   /* Short Latin-1 label on the tab button */
  const char *fullTitle;  /* Latin-1 header line */
  const CompRawLine *lines;
  size_t lineCount;
};

/* ---- Chapter 1: Stufen 0-10 ---- */
static const CompRawLine kChapter1Lines[] = {
    {CompLineKind::Heading, "Schwierigkeitsstufen 0 bis 10 (Draugr bis Ragnar\xf6""k)"},
    {CompLineKind::Text, "Die ThJaNDoR-/Jdnr-KI ersetzt stufenweise die Original-KI. Unter Optionen -> Erweitert -> Original Thandor l\xe4""sst sich jederzeit auf das reine Original umschalten."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Stufen\xfc""bersicht (F\xf6""rderung, Einheiten, T\xfc""rme, Panzerung, Pause, Schonfrist)"},
    {CompLineKind::Bullet, "Stufe 0 - Draugr: 100% F\xf6""rderung, 11 Einheiten, 1x Panzerung, 0 Min. Schonfrist (Original-Tempo)."},
    {CompLineKind::Bullet, "Stufe 1 - Warg: 110% F\xf6""rderung, 11 Einheiten, 1x Panzerung, 120s Pause, 20 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 2 - Troll: 125% F\xf6""rderung, 16 Einheiten, bis 5 T\xfc""rme, 1x Panzerung, 90s Pause, 60 Min. Schonfrist. Ab hier sind KI-Verhalten, Labor-Abriss und aktiver Basisausbau eingeschaltet."},
    {CompLineKind::Bullet, "Stufe 3 - Berserker: 150% F\xf6""rderung, 26 Einheiten, bis 7 T\xfc""rme, 1x Panzerung, 75s Pause, 60 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 4 - Einherjer: 175% F\xf6""rderung, 36 Einheiten, bis 9 T\xfc""rme, 1x Panzerung, 60s Pause, 60 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 5 - Walk\xfc""re: 200% F\xf6""rderung, 51 Einheiten, bis 11 T\xfc""rme, 1x Panzerung, 45s Pause, 30 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 6 - J\xf6""tunn: 250% F\xf6""rderung, 51 Einheiten, bis 13 T\xfc""rme, 1,3x Panzerung (alle Klassen), 45s Pause, 30 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 7 - Fenrir: 300% F\xf6""rderung, 64 Einheiten, bis 15 T\xfc""rme, Geb\xe4""ude & T\xfc""rme 2x Panzerung (Fahrgestelle 1x), 30s Pause, 10 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 8 - J\xf6""rmungandr: 400% F\xf6""rderung, 128 Einheiten, bis 30 T\xfc""rme, Panzerung 1,5x Fahrgestelle / 2,5x Geb\xe4""ude / 3x T\xfc""rme, 25s Pause, 5 Min. Schonfrist."},
    {CompLineKind::Bullet, "Stufe 9 - Surtur: 500% F\xf6""rderung (Spieler bleibt normal!), 128 Einheiten, T\xfc""rme unbegrenzt, Panzerung 2,5x Fahrgestelle / 3,5x Geb\xe4""ude / 4x T\xfc""rme, 20s Pause, 0 Min. Schonfrist. Startet mit ausgebauter Basis und Start-Laboren."},
    {CompLineKind::Bullet, "Stufe 10 - Ragnar\xf6""k: 600% F\xf6""rderung & endlose Xenit-/Tritium-Quellen (Spieler bleibt normal!), 256 Einheiten, T\xfc""rme unbegrenzt, doppelte Panzerung von Stufe 9 (5x Fahrgestelle / 7x Geb\xe4""ude / 8x T\xfc""rme), 15s Pause, 0 Min. Schonfrist."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Heading, "Truppenfilter ab Stufe 8 und Sonderregeln auf Stufe 10"},
    {CompLineKind::Bullet, "Stufe 8 (J\xf6""rmungandr): KI blendet leichte T\xfc""rme (MDL 370-377) sowie Wiesel, Moskito, Kr\xe4""he und Delfin aus."},
    {CompLineKind::Bullet, "Stufe 9 (Surtur): Zus\xe4""tzlich keine mittleren Boden-T\xfc""rme (Flakgesch\xfc""tz 362 & ThermoRaketen 366 bleiben gesch\xfc""tzt!) sowie kein Dingo, Dachs, Emu und Libelle."},
    {CompLineKind::Bullet, "Stufe 10 (Ragnar\xf6""k): Zus\xe4""tzlich kein Wolf und Orang (Reparatur-Varianten bleiben frei), sodass Stufe 10 konsequent Top-Tier-Armeen & schwere T\xfc""rme baut."},
    {CompLineKind::Bullet, "Stufe 10 - Sonderregeln: Alle Cheats sind komplett gesperrt (kein Cheat-Knopf im ESC-Men\xfc"", keine Cheat-Tasten, kein Cheat-Code). Zudem reduziert keines der 11 Verhalten das Einheiten- oder Turmlimit der Stufe 10."},
};

/* ---- Chapter 2: 11 Verhalten ---- */
static const CompRawLine kChapter2Lines[] = {
    {CompLineKind::Heading, "Die 11 KI-Verhalten & angepasste Stufengrenzen"},
    {CompLineKind::Text, "Jede Computerpartei kann ab Stufe 2 ein eigenes Verhalten erhalten - global unter Optionen -> Jdnr -> Computergegner (verhalten_1..8) oder einzeln pro Partei direkt in der Spalte 'Verhalten' auf der Seite 'Partei ausw\xe4""hlen'."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Heading, "Stufengrenzen je Verhalten (Stufe 2 bis 9)"},
    {CompLineKind::Text, "Damit sich die Doktrinen im Spiel deutlich unterschiedlich anf\xfc""hlen, verschiebt jedes Verhalten auf den Stufen 2 bis 9 die Fahrzeug- und Turmgrenzen der gew\xe4""hlten Stufe. Ausnahme: Auf Stufe 10 (Ragnar\xf6""k) gelten immer die vollen Grenzen (256 Fahrzeuge, unbegrenzte T\xfc""rme)."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "1. Ausgewogen (Standard)"},
    {CompLineKind::Bullet, "Grenzen: 100% Fahrzeuge, 100% T\xfc""rme, 100% Angriffspause, 1,0x Flugzeuge/Spulen. Ausgeglichene Mischung aller Waffengattungen."},
    {CompLineKind::Subhead, "2. Versorgungsj\xe4""ger"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 110% Fahrzeuge, 75% T\xfc""rme (80% Kappe), 75% Angriffspause, 1,5x Flugzeuge (bis 20). 3x Zielpriorit\xe4""t auf Kraftwerke, Minen, Pumpen, Silos, Tanks und HQ (Boden & Luft)."},
    {CompLineKind::Subhead, "3. Festungsbauer"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 65% Fahrzeuge (weniger Einheiten), daf\xfc""r 160% (+2) T\xfc""rme, 1,5x Turmkappe, 2,0x Laserspulen (bis 24), 0,66x Flugzeuge, 150% Angriffspause. Bunkert Basis und Rohstofffelder massiv ein."},
    {CompLineKind::Subhead, "4. Blitzkrieg"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 125% Fahrzeuge (deutlich mehr Einheiten), nur 55% T\xfc""rme (60% Kappe), 0,5x Spulen, 50% Angriffspause. Greift fr\xfc""h, rastlos und mit schnellen Sto\xdf""trupps an."},
    {CompLineKind::Subhead, "5. Wirtschaft/Tech"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 115% Fahrzeuge, 110% T\xfc""rme (110% Kappe), 135% Angriffspause. Maximiert zuerst F\xf6""rderung, Energie und Forschung und rollt sp\xe4""ter mit \xfc""berlegener Hightech-Armee an."},
    {CompLineKind::Subhead, "6. Himmelsherr"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 80% Fahrzeuge, 85% T\xfc""rme (85% Kappe), 0,66x Spulen, 85% Angriffspause, 2,0x Flugzeuge (6 bis 24) und fr\xfc""her Flughafen-Bau. Dominiert aus der Luft."},
    {CompLineKind::Subhead, "7. Belagerer"},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 85% Fahrzeuge, 115% (+1) T\xfc""rme (115% Kappe), 0,66x Flugzeuge, 120% Angriffspause. Fokus auf schwere Artillerie, Haubitzen, M\xf6""rser und Raketen gegen Befestigungen."},
    {CompLineKind::Subhead, "8. Panzer-Spez."},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 95% Fahrzeuge, 100% T\xfc""rme, 100% Pause. Hebt den 40-%-Klassen-Malus f\xfc""r Kettenpanzer auf und erzwingt Panzerfabriken f\xfc""r massive gepanzerte Durchbr\xfc""che."},
    {CompLineKind::Subhead, "9. Walker-Spez."},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 100% Fahrzeuge, 100% T\xfc""rme, 100% Pause. Hebt den 40-%-Klassen-Malus f\xfc""r Kampfl\xe4""ufer (Walker) auf und baut gezielt schwere L\xe4""ufer-Verb\xe4""nde."},
    {CompLineKind::Subhead, "10. Gleiter-Spez."},
    {CompLineKind::Bullet, "Grenzen (Stufe 2-9): 115% Fahrzeuge, 85% T\xfc""rme (85% Kappe), 100% Pause. Hebt den 40-%-Klassen-Malus f\xfc""r Schwebegleiter auf - ideale Flankenangriffe \xfc""ber Wasser und schweres Gel\xe4""nde."},
    {CompLineKind::Subhead, "11. Zufall"},
    {CompLineKind::Bullet, "Lost bei Spielstart deterministisch je Partie und Partei eines der 10 festen Profile (1-10) aus."},
};

/* ---- Chapter 3: Wirtschaft & Bau ---- */
static const CompRawLine kChapter3Lines[] = {
    {CompLineKind::Heading, "Wirtschaft, Basisbau & Verteidigungslogik"},
    {CompLineKind::Subhead, "Rohstoff-Priorit\xe4""t & Energie"},
    {CompLineKind::Bullet, "Feste Aufbaufolge: Zuerst sichere Xenit-Minen und Tritium-Pumpen, parallel stabile Energieversorgung, erst danach Fabriken und Massenproduktion."},
    {CompLineKind::Bullet, "Energie-W\xe4""chter: Bei Engp\xe4""ssen baut die KI sofort neue Kraftwerke bzw. Fusionskraftwerke nach, damit T\xfc""rme und Fabriken nicht stillstehen."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Skalierende Rohstoff-Speicher"},
    {CompLineKind::Bullet, "Die KI berechnet ihre Zielzahl an Xenit- und Tritium-Speichern automatisch aus Stufe und aktiven F\xf6""rdergeb\xe4""uden: Ziel = min(Stufe x F\xf6""rderer, 20)."},
    {CompLineKind::Bullet, "Dadurch laufen hohe Stufen (300% bis 600% F\xf6""rderung) nicht mehr dauerhaft am Lagerdeckel voll."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Labore nach Fertigforschung abrei\xdf""en"},
    {CompLineKind::Bullet, "Ab Stufe 2 pr\xfc""ft die KI jedes fertige Forschungslabor (auch die Start-Labore auf Stufe 9 und 10)."},
    {CompLineKind::Bullet, "Sobald alle Technologien eines Labors erforscht sind, wird es abgerissen - das spart Energie und macht wertvolle Baufl\xe4""che frei."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Turm-Erneuerung, Laserspulen & Mauern"},
    {CompLineKind::Bullet, "Aktive Turm-Modernisierung: Schwache Fr\xfc""hspiel-T\xfc""rme werden durch st\xe4""rkere Gesch\xfc""tze ersetzt, sobald Forschung und Mittel bereitstehen."},
    {CompLineKind::Bullet, "Spezialschutz: Flakgesch\xfc""tze (MDL 362) und ThermoRaketen (MDL 366) werden dabei ausdr\xfc""cklich gesch\xfc""tzt und nicht abgerissen."},
    {CompLineKind::Bullet, "Laserspulen: Kollisionsradius leicht unter die Fu\xdf""fl\xe4""che verkleinert, damit Fahrzeuge im dichten Basisnetz nicht h\xe4""ngenbleiben."},
    {CompLineKind::Bullet, "Mauern & Engstellen: Die KI erkennt Gel\xe4""nde-Engp\xe4""sse, baut Verteidigungslinien mit Toren und sichert neue Rohstoff-Au\xdf""enposten mit Pionieren und Zweitbasen."},
    {CompLineKind::Bullet, "Reparaturen: Besch\xe4""digte Kerngeb\xe4""ude und Gesch\xfc""tze werden je nach Einstellung aktiv instand gesetzt."},
};

/* ---- Chapter 4: Kampf & Wege ---- */
static const CompRawLine kChapter4Lines[] = {
    {CompLineKind::Heading, "Kampff\xfc""hrung, Angriffswellen & Gro\xdf""armeen-Wegfindung"},
    {CompLineKind::Subhead, "Wellen-Angriffe & Angriffspausen"},
    {CompLineKind::Bullet, "Statt einzelner Vorst\xf6""\xdf""e sammelt die KI ihre Kampfverb\xe4""nde am Sammelplatz und startet koordinierte Angriffswellen."},
    {CompLineKind::Bullet, "Nach dem Start einer vollen Welle l\xe4""uft eine feste Ruhepause je Stufe (120s auf Stufe 1 bis 15s auf Stufe 10), skaliert durch das gew\xe4""hlte Verhalten und den Briefing-Regler 'KI-Aggressivit\xe4""t'."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Zwei stufenlose Briefing-Schieberegler"},
    {CompLineKind::Bullet, "KI-Aggressivit\xe4""t (50% bis 200%): Steuert Angriffstempo und Pausen aller Computerparteien mit direkter Prozentanzeige."},
    {CompLineKind::Bullet, "Eigene F\xf6""rderung (50% bis 250%): Passt die eigene Xenit- und Tritium-F\xf6""rderung fein an, ohne die KI zu ver\xe4""ndern."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Gefechts-Taktik & Meldungen"},
    {CompLineKind::Bullet, "Zielpriorit\xe4""t: Bedrohliche Gesch\xfc""tze, Radar, Luftabwehr und angeschlagene Ziele werden bevorzugt bek\xe4""mpft; blockierende 'Squatter' in der Basis werden gezielt ger\xe4""umt."},
    {CompLineKind::Bullet, "R\xfc""ckzug & Geleitschutz: Schwer angeschlagene Einheiten ziehen sich nach M\xf6""glichkeit zur Reparatur zur\xfc""ck; Pioniere und Artillerie erhalten Begleitschutz."},
    {CompLineKind::Bullet, "Flugzeug-Alarm gedrosselt: Bei gro\xdf""en Luftangriffswellen (20+ Flugzeuge) werden doppelte Alarmmeldungen geb\xfc""ndelt, damit die Sprachausgabe nicht im Sekundentakt spammt."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Wegfindung & Leistung f\xfc""r 40+ bis 256 Einheiten"},
    {CompLineKind::Bullet, "Eigene A*-Pfadsuche mit Regionen-Erreichbarkeit, Str\xf6""mungsfeld (Flow-Field), vorausschauendem Ausweichen, Tor-\xd6""ffnung und Stau-Aufl\xf6""sung - gro\xdf""e Verb\xe4""nde bleiben nicht mehr in der Basis stecken."},
    {CompLineKind::Bullet, "Stufe-10-Performance: Multi-Thread-Aufgabenverteilung, r\xe4""umliches Suchgitter f\xfc""r Kollisionen/Ziele und ein Schatten-Pass-Cache reduzieren Ruckler bei hunderten Fahrzeugen und erh\xf6""hter Spielgeschwindigkeit drastisch."},
};

/* ---- Chapter 5: Diplomatie & Extras ---- */
static const CompRawLine kChapter5Lines[] = {
    {CompLineKind::Heading, "Diplomatie, ESC-Men\xfc"" & Zusatzfunktionen"},
    {CompLineKind::Subhead, "Schonfrist-Timer & Sanduhr"},
    {CompLineKind::Bullet, "Jede Stufe besitzt eine eigene Schonfrist (einstellbar in Optionen -> Jdnr -> Computergegner). Im Diplomatie-Modus zeigt ein Sanduhr-Symbol die aktive Friedenszeit."},
    {CompLineKind::Bullet, "Der Countdown wechselt alle 10 Sekunden in den Parteifarben und zeigt ab 60 Minuten Std:Min, darunter Min:Sek an."},
    {CompLineKind::Bullet, "Alle 8 V\xf6""lker verf\xfc""gen \xfc""ber erweiterte deutsche Diplomatie-Sprachmeldungen (Frieden/B\xfc""ndnis anbieten, annehmen, ablehnen, k\xfc""ndigen, kapitulieren, zu oft angegriffen)."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "ESC-Men\xfc"" -> Kampfrechner"},
    {CompLineKind::Bullet, "Im laufenden Spiel \xfc""ber ESC -> Kampfrechner erreichbar. Berechnet Schusszahl, Trefferzeit (TTK), Schaden pro Treffer und DPS aus 100% originalen Thandor-Daten (DATEN.PCK)."},
    {CompLineKind::Bullet, "Unterst\xfc""tzt volle Doppelbewaffnung (Waffe 1 + Waffe 2 mit eigener Stufe), korrigierte Namen (Ionenstrahler / Ionenwerfer), alle Original-Fahrzeuge, T\xfc""rme und Geb\xe4""ude sowie die aktuelle Stufen-Panzerung 0-10."},
    {CompLineKind::Bullet, "Au\xdf""erhalb des Spiels steht derselbe Rechner als eigenst\xe4""ndige Datei 'Thandor-Kampfrechner.html' direkt im Thandor-Ordner bereit."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "ESC-Men\xfc"" -> Cheats (nur Stufe 0-9)"},
    {CompLineKind::Bullet, "Komfort-Men\xfc"" f\xfc""r Einzelspieler (Xenit/Tritium +5.000 oder unendlich, Energie, Schnellbau 16x, Alles erforschen, Karte aufdecken, Schonfrist beenden), ohne Speichern oder Kampagne zu sperren."},
    {CompLineKind::Bullet, "Wichtig: Auf Stufe 10 (Ragnar\xf6""k) ist das komplette Cheat-System deaktiviert."},
    {CompLineKind::Blank, ""},
    {CompLineKind::Subhead, "Weitere ThJaNDoR-Extras"},
    {CompLineKind::Bullet, "Optionen -> Jdnr & Grafik: Feinjustierung aller Mods, HD-Schrift, Schatten, Texturen, Konturen und Schadensklappe."},
    {CompLineKind::Bullet, "Gegnerparteien spielbar, freigeschaltete Kampagnenmissionen und saubere Trennung aller Einstellungen \xfc""ber ki.ini und mods\\*.ini."},
};

static const CompChapter kChapters[] = {
    {"Stufen 0-10", "Kapitel 1/5: Schwierigkeitsstufen 0-10", kChapter1Lines, sizeof(kChapter1Lines) / sizeof(kChapter1Lines[0])},
    {"11 Verhalten", "Kapitel 2/5: 11 KI-Verhalten & Stufengrenzen", kChapter2Lines, sizeof(kChapter2Lines) / sizeof(kChapter2Lines[0])},
    {"Wirtschaft", "Kapitel 3/5: Wirtschaft, Basis & Bau", kChapter3Lines, sizeof(kChapter3Lines) / sizeof(kChapter3Lines[0])},
    {"Kampf/Wege", "Kapitel 4/5: Kampf, Wellen & Wegfindung", kChapter4Lines, sizeof(kChapter4Lines) / sizeof(kChapter4Lines[0])},
    {"Extras", "Kapitel 5/5: Diplomatie, ESC-Men\xfc"" & Extras", kChapter5Lines, sizeof(kChapter5Lines) / sizeof(kChapter5Lines[0])},
};
static constexpr int kChapterCount = static_cast<int>(sizeof(kChapters) / sizeof(kChapters[0]));

struct WrappedLine {
  CompLineKind kind;
  int32_t indentPx;
  int32_t yOffset;
  int32_t heightPx;
  std::vector<uint16_t> utf16; /* null-terminated */
};

static int s_ActiveChapter = 0;
static int s_HoveredTab = -1;
static int32_t s_WrapWidthPx = -1;
static int32_t s_TotalContentHeight = 0;
static int32_t s_LineHeight = 16;
static std::vector<WrappedLine> s_WrappedLines;

static bool s_CompOpen = false;
static UiNodeBase *s_CompPrevFocus = UI_NODE_NONE;
static UiPanelControl s_CompLayer;
static UiPanelControl s_CompPanel;
static UiNodeBase s_CompTabs;
static UiScrollableControl s_CompScroller;
static UiNodeBase s_CompContent;
static UiFramedTextButtonControl s_CompBackButton;
static UiActionHandlerPage s_CompActionPage;

static void Comp_ToUtf16(const char *src, uint16_t *dst, size_t cap)
{
  if (cap == 0) return;
  size_t i = 0;
  while (src != nullptr && src[i] != '\0' && i + 1 < cap) {
    dst[i] = static_cast<uint16_t>(static_cast<uint8_t>(src[i]));
    i++;
  }
  dst[i] = 0;
}

static std::vector<uint16_t> Comp_VecUtf16(const std::string &src)
{
  std::vector<uint16_t> out(src.size() + 1u);
  for (size_t i = 0; i < src.size(); i++) {
    out[i] = static_cast<uint16_t>(static_cast<uint8_t>(src[i]));
  }
  out[src.size()] = 0;
  return out;
}

static UiPackedTextStyle Comp_StyleFor(CompLineKind kind)
{
  switch (kind) {
    case CompLineKind::Heading:
    case CompLineKind::Subhead:
      return g_UiTextStyleSelected;
    case CompLineKind::Bullet:
      return g_UiListTextStyle;
    default:
      return g_UiTextStyleNormal;
  }
}

static void Comp_RebuildWrappedLines(int32_t availableWidth)
{
  s_WrappedLines.clear();
  s_WrapWidthPx = availableWidth;
  uint32_t fontH = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &fontH);
  s_LineHeight = std::max<int32_t>(14, static_cast<int32_t>(fontH) + 3);

  const CompChapter &ch = kChapters[std::clamp(s_ActiveChapter, 0, kChapterCount - 1)];
  int32_t y = 4;

  auto measureWidth = [](UiPackedTextStyle style, const std::string &str) -> int32_t {
    std::vector<uint16_t> u = Comp_VecUtf16(str);
    return static_cast<int32_t>(RichTextCommandStream_MeasureLine(style, u.data()).widthPixels);
  };

  for (size_t idx = 0; idx < ch.lineCount; idx++) {
    const CompRawLine &raw = ch.lines[idx];
    if (raw.kind == CompLineKind::Blank) {
      WrappedLine blank;
      blank.kind = CompLineKind::Blank;
      blank.indentPx = 0;
      blank.yOffset = y;
      blank.heightPx = std::max<int32_t>(6, s_LineHeight / 2);
      blank.utf16.push_back(0);
      y += blank.heightPx;
      s_WrappedLines.push_back(std::move(blank));
      continue;
    }

    const UiPackedTextStyle style = Comp_StyleFor(raw.kind);
    const int32_t baseIndent = (raw.kind == CompLineKind::Heading) ? 6
                             : (raw.kind == CompLineKind::Subhead) ? 8
                             : (raw.kind == CompLineKind::Bullet) ? 14
                             : 8;
    const int32_t contIndent = (raw.kind == CompLineKind::Bullet) ? 24 : baseIndent;
    const int32_t maxFirstW = std::max<int32_t>(120, availableWidth - baseIndent - 10);
    const int32_t maxContW = std::max<int32_t>(120, availableWidth - contIndent - 10);

    std::string full = (raw.kind == CompLineKind::Bullet)
                           ? (std::string("- ") + raw.text)
                           : std::string(raw.text);
    size_t pos = 0;
    bool firstLine = true;
    while (pos < full.size()) {
      const int32_t indent = firstLine ? baseIndent : contIndent;
      const int32_t limitW = firstLine ? maxFirstW : maxContW;
      size_t end = full.size();
      std::string slice = full.substr(pos, end - pos);
      if (measureWidth(style, slice) > limitW) {
        size_t bestEnd = pos;
        size_t scan = pos;
        while (scan < full.size()) {
          size_t nextSpace = full.find(' ', scan);
          if (nextSpace == std::string::npos) nextSpace = full.size();
          std::string cand = full.substr(pos, nextSpace - pos);
          if (measureWidth(style, cand) <= limitW) {
            bestEnd = nextSpace;
            scan = (nextSpace < full.size()) ? nextSpace + 1 : full.size();
          }
          else {
            break;
          }
        }
        if (bestEnd > pos) {
          end = bestEnd;
        }
        else {
          /* Single very long token: cut by character */
          end = pos + 1;
          while (end < full.size() && measureWidth(style, full.substr(pos, end - pos + 1)) <= limitW) {
            end++;
          }
        }
        slice = full.substr(pos, end - pos);
      }

      WrappedLine wl;
      wl.kind = raw.kind;
      wl.indentPx = indent;
      wl.yOffset = y;
      wl.heightPx = (raw.kind == CompLineKind::Heading) ? (s_LineHeight + 3) : s_LineHeight;
      wl.utf16 = Comp_VecUtf16(slice);
      y += wl.heightPx;
      s_WrappedLines.push_back(std::move(wl));

      pos = end;
      while (pos < full.size() && full[pos] == ' ') pos++;
      firstLine = false;
    }
  }
  s_TotalContentHeight = y + 8;
}

static void Comp_FitContent()
{
  UiScrollableControl *scroller = &s_CompScroller;
  const GraphicsTextureLogicalSize frame =
      g_GraphicsTextureSourceGetLogicalSize(UI_WINDOW_SUBRESOURCE_FRAME_A_FIRST, g_UiWindowTextureSource);
  const GraphicsTextureLogicalSize bar =
      g_GraphicsTextureSourceGetLogicalSize(UI_WINDOW_SUBRESOURCE_VERTICAL_ARROW, g_UiWindowTextureSource);
  const int32_t width = std::max<int32_t>(160, (scroller->base.right - scroller->base.left) -
                                                   2 * static_cast<int32_t>(frame.logicalWidthPixels) -
                                                   static_cast<int32_t>(bar.logicalWidthPixels));
  if (width != s_WrapWidthPx || s_WrappedLines.empty()) {
    Comp_RebuildWrappedLines(width);
  }
  s_CompContent.rightOffset = width;
  s_CompContent.bottomOffset = s_TotalContentHeight;
  scroller->base.vtable->layout(&scroller->base);
}

static void Comp_SelectChapter(int idx)
{
  const int clamped = std::clamp(idx, 0, kChapterCount - 1);
  if (clamped == s_ActiveChapter && !s_WrappedLines.empty()) {
    return;
  }
  s_ActiveChapter = clamped;
  s_WrapWidthPx = -1;
  s_CompScroller.scrollOffsetX = 0;
  s_CompScroller.scrollOffsetY = 0;
  if (s_CompOpen) {
    Comp_FitContent();
    UiNode_InvalidateRoot(&s_CompLayer.root.base);
  }
}

static void Comp_PlayClickSound()
{
  if (g_UiButtonSoundVoiceSets7[3] != nullptr) {
    g_SoundPlayOneShot(g_UiSoundGainQ15, g_UiSoundGainQ15, g_UiButtonSoundVoiceSets7[3], nullptr);
  }
}

static void Comp_InitNode(UiNodeBase *node, UiNodeVtable *vtable, UiNodeBase *parent,
                          UiNodeBase *nextSibling, UiNodeBase *firstChild,
                          UiAnchorFractionQ31 leftAnchor, int32_t leftOffset,
                          UiAnchorFractionQ31 topAnchor, int32_t topOffset,
                          UiAnchorFractionQ31 rightAnchor, int32_t rightOffset,
                          UiAnchorFractionQ31 bottomAnchor, int32_t bottomOffset,
                          UiNodeFlags flags)
{
  std::memset(static_cast<void *>(node), 0, sizeof(*node));
  node->vtable = vtable;
  node->parent = parent;
  node->nextSibling = nextSibling;
  node->firstChild = firstChild;
  node->leftAnchorQ31 = leftAnchor;
  node->leftOffset = leftOffset;
  node->topAnchorQ31 = topAnchor;
  node->topOffset = topOffset;
  node->rightAnchorQ31 = rightAnchor;
  node->rightOffset = rightOffset;
  node->bottomAnchorQ31 = bottomAnchor;
  node->bottomOffset = bottomOffset;
  node->nodeFlags = flags;
}

static void Comp_Relocate(UiSerializedRelocationDelta, UiNodeBase *) {}
static void Comp_IgnorePress(UiPointerWheelDelta, UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *) {}

/* ---- Tabs Bar ---- */

static int CompTabs_TabAt(UiPixelCoordinate pointerX, UiPixelCoordinate pointerY, UiNodeBase *node)
{
  if (pointerX < node->left || pointerX >= node->right || pointerY < node->top || pointerY >= node->bottom) {
    return -1;
  }
  const int32_t w = node->right - node->left;
  if (w <= 0) return -1;
  const int tab = ((pointerX - node->left) * kChapterCount) / w;
  return std::clamp(tab, 0, kChapterCount - 1);
}

static void CompTabs_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                          UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft, UiNodeBase *node)
{
  clipLeft = std::max(clipLeft, node->left);
  clipTop = std::max(clipTop, node->top);
  clipRight = std::min(clipRight, node->right);
  clipBottom = std::min(clipBottom, node->bottom);
  if (clipLeft >= clipRight || clipTop >= clipBottom) return;
  if (g_GraphicsFramebufferBeginAccess()) return;

  uint32_t lineH = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &lineH);
  const int32_t totalW = node->right - node->left;
  const int32_t gap = 4;
  const int32_t tabW = std::max<int32_t>(40, (totalW - gap * (kChapterCount - 1)) / kChapterCount);
  uint16_t buf[64];

  for (int i = 0; i < kChapterCount; i++) {
    const int32_t x0 = node->left + i * (tabW + gap);
    const int32_t x1 = (i == kChapterCount - 1) ? node->right : (x0 + tabW);
    const UiPixelRect r = {x0, node->top, x1, node->bottom};
    const bool active = (i == s_ActiveChapter);
    UiFramedFrame_Draw(r, active ? UI_WINDOW_SUBRESOURCE_INSET_BUTTON_FRAME : UI_WINDOW_SUBRESOURCE_BUTTON_FRAME,
                       UiPixelRect{clipLeft, clipTop, clipRight, clipBottom});
    Comp_ToUtf16(kChapters[i].tabLabel, buf, 64);
    const UiPackedTextStyle st = active ? g_UiTextStyleSelected
                               : (i == s_HoveredTab ? g_UiTextStyleNormal : g_UiListTextStyle);
    const RichTextExtent ext = RichTextCommandStream_MeasureLine(st, buf);
    const int32_t tx = x0 + std::max<int32_t>(3, ((x1 - x0) - static_cast<int32_t>(ext.widthPixels)) / 2);
    const int32_t ty = node->top + std::max<int32_t>(1, ((node->bottom - node->top) - static_cast<int32_t>(lineH)) / 2);
    RichTextCommandStream_DrawSingleLine(std::min(clipBottom, r.bottom - 1), std::min(clipRight, r.right - 2),
                                         std::max(clipTop, r.top + 1), std::max(clipLeft, r.left + 2),
                                         st, buf, ty, tx);
  }
  g_GraphicsFramebufferEndAccess();
}

static void CompTabs_Layout(UiNodeBase *node)
{
  node->layoutWidth = node->right - node->left;
  node->layoutHeight = node->bottom - node->top;
}

static UiNodeBase *CompTabs_HitTest(UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *node)
{
  return node;
}

static uint32_t CompTabs_PointerMove(UiPixelCoordinate pointerY, UiPixelCoordinate pointerX, UiNodeBase *node)
{
  const int hovered = CompTabs_TabAt(pointerX, pointerY, node);
  if (hovered != s_HoveredTab) {
    s_HoveredTab = hovered;
    UiNode_InvalidateRoot(&s_CompLayer.root.base);
  }
  return 0;
}

static void CompTabs_LeftPress(UiPointerWheelDelta, UiPixelCoordinate pointerY,
                               UiPixelCoordinate pointerX, UiNodeBase *node)
{
  const int tab = CompTabs_TabAt(pointerX, pointerY, node);
  if (tab >= 0) {
    Comp_PlayClickSound();
    Comp_SelectChapter(tab);
  }
}

static void CompTabs_Wheel(UiPointerWheelDelta wheelDelta, UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *)
{
  if (wheelDelta == 0) return;
  const int next = (s_ActiveChapter + (wheelDelta > 0 ? -1 : 1) + kChapterCount) % kChapterCount;
  Comp_PlayClickSound();
  Comp_SelectChapter(next);
}

/* ---- Scrollable Content Node ---- */

static void CompContent_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                             UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft, UiNodeBase *node)
{
  clipLeft = std::max(clipLeft, node->left);
  clipTop = std::max(clipTop, node->top);
  clipRight = std::min(clipRight, node->right);
  clipBottom = std::min(clipBottom, node->bottom);
  if (clipLeft >= clipRight || clipTop >= clipBottom) return;
  if (g_GraphicsFramebufferBeginAccess()) return;

  for (const WrappedLine &line : s_WrappedLines) {
    if (line.kind == CompLineKind::Blank) continue;
    const int32_t y0 = node->top + line.yOffset;
    const int32_t y1 = y0 + line.heightPx;
    if (y1 < clipTop) continue;
    if (y0 > clipBottom) break;
    RichTextCommandStream_DrawSingleLine(clipBottom, clipRight, clipTop, clipLeft,
                                         Comp_StyleFor(line.kind),
                                         const_cast<uint16_t *>(line.utf16.data()),
                                         y0 + 1, node->left + line.indentPx);
  }
  g_GraphicsFramebufferEndAccess();
}

static void CompContent_Layout(UiNodeBase *node)
{
  node->layoutWidth = node->right - node->left;
  node->layoutHeight = node->bottom - node->top;
}

static UiNodeBase *CompContent_HitTest(UiPixelCoordinate, UiPixelCoordinate, UiNodeBase *node)
{
  return node;
}

/* ---- Panel Draw & Layout ---- */

static void CompPanel_Draw(UiPixelCoordinate clipBottom, UiPixelCoordinate clipRight,
                           UiPixelCoordinate clipTop, UiPixelCoordinate clipLeft, UiNodeBase *node)
{
  UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren(clipBottom, clipRight, clipTop, clipLeft, &s_CompPanel);
  if (g_GraphicsFramebufferBeginAccess()) return;

  uint32_t lineH = 0;
  FontGlyph_GetLogicalSizeActiveFont(0, &lineH);
  uint16_t buf[160];

  /* Title line */
  const int32_t titleTop = node->top + COMP_INSET;
  const int32_t titleY = titleTop + std::max<int32_t>(0, (COMP_TITLE_H - static_cast<int32_t>(lineH)) / 2);
  Comp_ToUtf16(kChapters[std::clamp(s_ActiveChapter, 0, kChapterCount - 1)].fullTitle, buf, 160);
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, titleTop + COMP_TITLE_H),
                                       std::min(clipRight, node->right - COMP_INSET),
                                       std::max(clipTop, titleTop),
                                       std::max(clipLeft, node->left + COMP_INSET),
                                       g_UiTextStyleSelected, buf, titleY, node->left + COMP_INSET);

  /* Footer hint left of Back button */
  const int32_t footerTop = node->bottom - COMP_INSET - COMP_BUTTON_H;
  const int32_t footerY = footerTop + std::max<int32_t>(0, (COMP_BUTTON_H - static_cast<int32_t>(lineH)) / 2);
  Comp_ToUtf16("Mausrad / Balken: Bl\xe4""ttern  |  Tab klicken: Kapitel  |  Esc: Schlie\xdf""en", buf, 160);
  RichTextCommandStream_DrawSingleLine(std::min(clipBottom, node->bottom - COMP_INSET),
                                       std::min(clipRight, node->right - COMP_INSET - COMP_BUTTON_W - 8),
                                       std::max(clipTop, footerTop),
                                       std::max(clipLeft, node->left + COMP_INSET),
                                       g_UiTextStyleNormal, buf, footerY, node->left + COMP_INSET);

  g_GraphicsFramebufferEndAccess();
}

static void CompPanel_Layout(UiNodeBase *node)
{
  UiContainer_LayoutChildren(node);
  Comp_FitContent();
}

static void CompAction_Close(void *)
{
  FrontendCompendiumOverlay_Close();
}

static void Comp_RegisterActions()
{
  std::memset(&s_CompActionPage, 0, sizeof(s_CompActionPage));
  s_CompActionPage.handlers[COMPENDIUM_ACTION_CLOSE & 0xFF] = &CompAction_Close;
  UiActionHandlers_SetPage(COMPENDIUM_ACTION_PAGE, &s_CompActionPage);
}

static bool Comp_Contains(UiNodeBase *node)
{
  for (; node != nullptr && node != UI_NODE_NONE; node = node->parent) {
    if (node == &s_CompLayer.root.base) return true;
  }
  return false;
}

} // namespace

extern UiNodeVtable g_FrontendCompLayerVtable;
extern UiNodeVtable g_FrontendCompPanelVtable;
extern UiNodeVtable g_FrontendCompTabsVtable;
extern UiNodeVtable g_FrontendCompContentVtable;

void FrontendCompendiumOverlay_Open(UiNodeBase *frontendRoot)
{
  if (frontendRoot == nullptr || frontendRoot == UI_NODE_NONE) return;
  Comp_RegisterActions();
  UiNodeBase *root = frontendRoot;
  while (root->parent != UI_NODE_NONE) root = root->parent;
  FrontendCompendiumOverlay_Close();
  s_CompPrevFocus = g_UiKeyboardFocusNode;
  s_HoveredTab = -1;
  s_WrapWidthPx = -1;

  UiNodeBase *layer = &s_CompLayer.root.base;
  std::memset(static_cast<void *>(&s_CompLayer), 0, sizeof(s_CompLayer));
  layer->vtable = &g_FrontendCompLayerVtable;
  layer->parent = root;
  layer->nextSibling = UI_NODE_NONE;
  layer->firstChild = &s_CompPanel.root.base;
  layer->rightAnchorQ31 = COMP_ANCHOR_FULL;
  layer->bottomAnchorQ31 = COMP_ANCHOR_FULL;
  layer->left = root->left;
  layer->top = root->top;
  layer->right = root->right;
  layer->bottom = root->bottom;
  layer->layoutWidth = layer->right - layer->left;
  layer->layoutHeight = layer->bottom - layer->top;

  const int32_t rootW = std::max<int32_t>(320, layer->right - layer->left);
  const int32_t rootH = std::max<int32_t>(240, layer->bottom - layer->top);
  const int32_t panelW = std::min(COMP_PANEL_MAX_W, rootW - 2 * COMP_PANEL_MARGIN);
  const int32_t panelH = std::min(COMP_PANEL_MAX_H, rootH - 2 * COMP_PANEL_MARGIN);
  const int32_t halfW = panelW / 2;
  const int32_t halfH = panelH / 2;

  std::memset(static_cast<void *>(&s_CompPanel), 0, sizeof(s_CompPanel));
  Comp_InitNode(&s_CompPanel.root.base, &g_FrontendCompPanelVtable, layer, UI_NODE_NONE, &s_CompTabs,
                COMP_ANCHOR_HALF, -halfW, COMP_ANCHOR_HALF, -halfH,
                COMP_ANCHOR_HALF, panelW - halfW, COMP_ANCHOR_HALF, panelH - halfH,
                FromBits<UiNodeFlags>(0));
  s_CompPanel.root.rootFlags = UI_ROOT_TILED_BACKGROUND | UI_ROOT_FRAME;

  const int32_t tabsTop = COMP_INSET + COMP_TITLE_H + 4;
  const int32_t tabsBot = tabsTop + COMP_TABS_H;
  Comp_InitNode(&s_CompTabs, &g_FrontendCompTabsVtable, &s_CompPanel.root.base,
                &s_CompScroller.base, UI_NODE_NONE,
                0, COMP_INSET, 0, tabsTop,
                COMP_ANCHOR_FULL, -COMP_INSET, 0, tabsBot,
                FromBits<UiNodeFlags>(0));

  const int32_t scrollTop = tabsBot + COMP_GAP;
  const int32_t scrollBot = -COMP_INSET - COMP_BUTTON_H - COMP_GAP;
  std::memset(static_cast<void *>(&s_CompScroller), 0, sizeof(s_CompScroller));
  Comp_InitNode(&s_CompScroller.base, &g_UiScrollableControlVtable, &s_CompPanel.root.base,
                &s_CompBackButton.selectable.base, &s_CompContent,
                0, COMP_INSET, 0, scrollTop,
                COMP_ANCHOR_FULL, -COMP_INSET, COMP_ANCHOR_FULL, scrollBot,
                FromBits<UiNodeFlags>(0));
  s_CompScroller.scrollStateFlags = UI_SCROLL_FRAME_STYLE_A | FromBits<UiScrollableStateFlags>(0x80);
  s_CompScroller.autoScrollStepX = 16;
  s_CompScroller.autoScrollStepY = 18;

  Comp_InitNode(&s_CompContent, &g_FrontendCompContentVtable, &s_CompScroller.base,
                UI_NODE_NONE, UI_NODE_NONE,
                0, 0, 0, 0, 0, 0, 0, 0,
                UI_NODE_FALLBACK_FOCUS_TARGET);

  std::memset(static_cast<void *>(&s_CompBackButton), 0, sizeof(s_CompBackButton));
  Comp_InitNode(&s_CompBackButton.selectable.base, &g_UiFramedTextButtonControlVtable,
                &s_CompPanel.root.base, UI_NODE_NONE, UI_NODE_NONE,
                COMP_ANCHOR_FULL, -COMP_INSET - COMP_BUTTON_W,
                COMP_ANCHOR_FULL, -COMP_INSET - COMP_BUTTON_H,
                COMP_ANCHOR_FULL, -COMP_INSET,
                COMP_ANCHOR_FULL, -COMP_INSET,
                UI_NODE_FALLBACK_FOCUS_TARGET);
  s_CompBackButton.selectable.stateFlags = UI_BUTTON_PLAY_ACTIVATION_SOUND |
                                           UI_SELECTABLE_ACTIVATE_ON_ENTER |
                                           UI_SELECTABLE_ACTIVATE_ON_ESCAPE;
  s_CompBackButton.selectable.actionId = COMPENDIUM_ACTION_CLOSE;
  s_CompBackButton.textResourceId = TEXT_ID_KEYS_PANEL_BUTTON_BACK;
  s_CompBackButton.activationSound = g_UiButtonSoundVoiceSets7[3];

  if (root->firstChild == UI_NODE_NONE) {
    root->firstChild = layer;
  }
  else {
    UiNodeBase *last = root->firstChild;
    while (last->nextSibling != UI_NODE_NONE) last = last->nextSibling;
    last->nextSibling = layer;
  }
  s_CompOpen = true;
  s_CompScroller.scrollOffsetX = 0;
  s_CompScroller.scrollOffsetY = 0;
  layer->vtable->layout(layer);
  UiKeyboardFocus_Set(&s_CompBackButton.selectable.base);
  Thandor_Log("KI-Nachschlagewerk ge\xf6""ffnet (Kapitel %d)", s_ActiveChapter + 1);
  UiNode_InvalidateRoot(root);
}

void FrontendCompendiumOverlay_Close()
{
  if (!s_CompOpen) return;
  UiNodeBase *layer = &s_CompLayer.root.base;
  if (Comp_Contains(g_UiPointerCaptureTarget)) {
    g_UiPointerCaptureTarget = UI_NODE_NONE;
    g_UiPointerCaptureButton = UI_POINTER_CAPTURE_NONE;
  }
  if (Comp_Contains(g_UiTooltipState.targetNode)) {
    g_UiTooltipState.targetNode = nullptr;
  }
  if (g_UiImageControlHoverTarget != nullptr &&
      Comp_Contains(&g_UiImageControlHoverTarget->selectable.base)) {
    g_UiImageControlHoverTarget = nullptr;
  }
  UiNodeBase *root = layer->parent;
  if (root != nullptr && root != UI_NODE_NONE) {
    if (root->firstChild == layer) {
      root->firstChild = layer->nextSibling;
    }
    else {
      for (UiNodeBase *n = root->firstChild; n != UI_NODE_NONE && n != nullptr; n = n->nextSibling) {
        if (n->nextSibling == layer) {
          n->nextSibling = layer->nextSibling;
          break;
        }
      }
    }
  }
  layer->parent = UI_NODE_NONE;
  layer->nextSibling = UI_NODE_NONE;
  layer->firstChild = UI_NODE_NONE;
  s_CompOpen = false;
  s_HoveredTab = -1;
  if (g_UiKeyboardFocusNode == UI_NODE_NONE || Comp_Contains(g_UiKeyboardFocusNode)) {
    UiKeyboardFocus_Set(s_CompPrevFocus);
  }
  s_CompPrevFocus = UI_NODE_NONE;
  if (root != nullptr && root != UI_NODE_NONE) {
    UiNode_InvalidateRoot(root);
  }
}

bool FrontendCompendiumOverlay_IsOpen()
{
  return s_CompOpen;
}

void FrontendCompendiumOverlay_Reset()
{
  FrontendCompendiumOverlay_Close();
  s_WrappedLines.clear();
  s_WrapWidthPx = -1;
}

UiNodeVtable g_FrontendCompLayerVtable = {
    .relocate = UI_SLOT(Comp_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(UiPanelControl_DrawOptionalTiledBackgroundFrameAndChildren),
    .layout = UI_SLOT(UiContainer_LayoutChildren),
    .nonRightPress = UI_SLOT(Comp_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(Comp_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(UiContainer_HitTestChildren),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(Comp_IgnorePress)};

UiNodeVtable g_FrontendCompPanelVtable = {
    .relocate = UI_SLOT(Comp_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(CompPanel_Draw),
    .layout = UI_SLOT(CompPanel_Layout),
    .nonRightPress = UI_SLOT(Comp_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(Comp_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(UiContainer_HitTestChildren),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(Comp_IgnorePress)};

UiNodeVtable g_FrontendCompTabsVtable = {
    .relocate = UI_SLOT(Comp_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(CompTabs_Draw),
    .layout = UI_SLOT(CompTabs_Layout),
    .nonRightPress = UI_SLOT(CompTabs_LeftPress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(Comp_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(CompTabs_PointerMove),
    .hitTest = UI_SLOT(CompTabs_HitTest),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(CompTabs_Wheel)};

UiNodeVtable g_FrontendCompContentVtable = {
    .relocate = UI_SLOT(Comp_Relocate),
    .method04 = UI_SLOT(UiNode_DefaultMethod04_NoOp),
    .drawClipped = UI_SLOT(CompContent_Draw),
    .layout = UI_SLOT(CompContent_Layout),
    .nonRightPress = UI_SLOT(Comp_IgnorePress),
    .nonRightRelease = UI_SLOT(UiNode_DefaultNonRightRelease),
    .rightPress = UI_SLOT(Comp_IgnorePress),
    .rightRelease = UI_SLOT(UiNode_DefaultRightRelease),
    .nonRightDrag = UI_SLOT(UiNode_DefaultNonRightDrag),
    .rightDrag = UI_SLOT(UiNode_DefaultRightDrag),
    .pointerMove = UI_SLOT(UiNode_DefaultPointerMove),
    .hitTest = UI_SLOT(CompContent_HitTest),
    .keyboardEvent = UI_SLOT(UiNode_DefaultKeyboardEventMoveFocusNext),
    .applyFlags = UI_SLOT(UiNode_ApplyFlagsRecursive),
    .suppressActionId = UI_SLOT(UiContainer_SuppressActionId),
    .unsuppressActionId = UI_SLOT(UiContainer_UnsuppressActionId),
    .tick = UI_SLOT(UiNode_DefaultTick),
    .pointerWheel = UI_SLOT(UiNode_ForwardPointerWheelToParent)};
