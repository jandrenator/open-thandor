/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/mod_catalog.h
 */

#ifndef THANDOR_GAMEPLAY_AI_MOD_CATALOG_H
#define THANDOR_GAMEPLAY_AI_MOD_CATALOG_H

/* Own edition v18h (the user's wish of 30.11.2026): everything that is not the computer opponents themselves is a
   mod with its own file mods\<id>.ini next to the game. A mod exists only while its file is there (the setup lets
   the player choose which to install); "aktiv = an/aus" in the file switches it, the other lines are its settings.
   Without the file, or with aktiv = aus, every key of the mod takes its offValue (as in the original game).
   v18i: the main mod "jdnr" (MODS[0]) must be there for any other mod and for the computer opponents of ki.ini; it
   holds the two fixes of the game core and the protocols. The pathing mod chooses between Crankerer's improved
   pathing of 1.0.8 and the own one ("wegfindung").
   v18k (the user's wish of 30.11.2026 late): fewer mods, the switches in groups. A mod's page shows its groups; each
   group has one switch ("gruppe_<id> = an/aus" in the file) and its own page with the single switches. A group that
   is off gives every one of its keys the offValue, as a mod that is off. The nine mods of 18h..18j became four:
   jdnr, wegfindung, gefecht (Kein Eigenbeschuss, Zielwahl) and spielhilfen (Bauen, Anzeigen, Gegenseite); the KI
   modules moved into ki.ini as the groups of the computer opponents (MODS[MOD_KI], file ki.ini, no "aktiv").
   v18l (the user's wish of 30.11.2026 night): the sandbox, up to now a separate test build with sandkasten.ini, is
   the mod "sandkasten" (aktiv = an: the sandbox; ab Werk aus).

   Free of game headers: the game (gameplay/ai/improved.cpp, ui/frontend/ai_settings_panel.cpp), the native test
   tools/test/mod_catalog_test.cpp and the file writer tools/mods/write_mod_files.cpp use the same table.
   Strings are Latin-1 (labels) or ASCII (comments, written into the files). */

#include <cstddef>
#include <string>

namespace ModCatalog {

enum class ModKind : unsigned char { Switch, Choice };

struct ModSetting {
  const char *key;          /* the ini key (the same name ki.ini had up to 18g) */
  const char *label;        /* Latin-1, the settings page */
  ModKind kind;
  const char *choices;      /* Choice: the values in order, separated by '|' */
  const char *defaultValue; /* the value in a fresh file */
  const char *offValue;     /* the value while the mod or its group is missing or off (as in the original) */
  const char *comment;      /* lines (separated by '\n') written above the key, "# " in front */
};

/* v18k: a group of switches with one switch of its own, "gruppe_<id>" in the file */
struct ModGroup {
  const char *id;
  const char *label;        /* Latin-1, the settings page */
  const char *comment;      /* one line above the group switch */
  bool defaultActive;
  const ModSetting *settings;
  int settingCount;
};

struct ModEntry {
  const char *id;            /* file mods\<id>.ini, or file */
  const char *file;          /* nullptr: mods\<id>.ini; else this file next to the game (ki.ini) */
  const char *title;         /* Latin-1, the settings page */
  const char *intro;         /* comment lines at the head of the file, or nullptr */
  bool hasSwitch;            /* the line "aktiv" (ki.ini has none: there while the file is there) */
  bool defaultActive;        /* aktiv in a fresh file */
  const ModSetting *settings; /* settings above the groups (the choice of pathing), or nullptr */
  int settingCount;
  const ModGroup *groups;
  int groupCount;
};

/* The head of ki.ini: the computer opponents' own keys (KI_KEYS); the groups follow (DefaultText). v18l: the setup's
   ki.ini only carries the values into thandor.ini [ki] at the first start (gameplay/ai/improved.cpp). */
inline const char KI_BASE_TEXT[] =
    "# Open Thandor KI-Ausgabe: Einstellungen der Computergegner (KI)\r\n"
    "# Seit 18l gibt es keine eigene ki.ini mehr: beim ersten Start uebernimmt das Spiel diese Werte in die\r\n"
    "# thandor.ini (Abschnitt [ki]) und loescht diese Datei. Danach stellst du alles im Spiel ein: Optionen ->\r\n"
    "# Jdnr -> Computergegner. Was jeder Schalter tut,\r\n"
    "# steht in Jdnr-Erklaerungen.txt neben dem Spiel.\r\n"
    "# Gilt nur fuer Spiele allein gegen den Computer. Netzwerkspiele laufen immer mit der Original-KI.\r\n"
    "# Steht auf der Seite Erweitert der Schalter \"Original Thandor\" an, gilt Stufe 0 und alle Zusaetze sind aus;\r\n"
    "# die Werte bleiben stehen und gelten wieder, sobald der Schalter aus ist.\r\n"
    "# Die Teile der KI (Angriff, Waffen und Technik, Basisbau, Land und Karte) stehen in Gruppen; jede Gruppe\r\n"
    "# laesst sich ganz abschalten. Alles andere (Wegfindung, Gefecht, Spielhilfen, Sandkasten) sind Mods im\r\n"
    "# Ordner mods neben dem Spiel. Ohne die Hauptmod mods\\jdnr.ini spielt die Original-KI.\r\n"
    "\r\n"
    "# Stufe der KI:\r\n"
    "# Im Spiel stellst du sie unter Optionen -> Jdnr -> Computergegner ein. In der Missionsbeschreibung stehen\r\n"
    "# seit 31.12.2026 zwei andere Regler: ki_aggressivitaet (50 bis 200 %) und spieler_foerderung (50 bis 250 %).\r\n"
    "#   0 = Draugr (hirnloser Untoter): Original-KI, wie im Originalspiel.\r\n"
    "#   1 = Warg (wilder Wolf, noch unkoordiniert): Original-KI mit 20 Minuten Schonfrist, dazu Flughafen mit 2 Flugzeugen,\r\n"
    "#       2 Laserspulen und mehr Forschung. Achtung: schon ab Stufe 1 baut die KI nach den neuen\r\n"
    "#       Regeln (Versorgung zuerst, Spezial-Labor, Mauern, Fabriktor, eine Mine je Quelle).\r\n"
    "#       Einzelne Teile schaltest du unten in den Gruppen ab; wie das Original baut nur Stufe 0.\r\n"
    "#   Ab Stufe 2 je Stufe ein Flugzeug und eine Laserspule mehr (Stufe 7: je 8, Stufe 8: je 16), und die KI\r\n"
    "#   baut zuerst eine Grundarmee (5, 6, 8, 10, 10, 14, 18, 22 Einheiten auf Stufe 2 bis 9), bevor\r\n"
    "#   Tuerme, weitere Fabriken, Flughafen und Forschung an die Reihe kommen.\r\n"
    "#   Seit 18n foerdern Minen und Pumpen der KI ab Stufe 1 mehr (Schalter foerderung): Stufe 1 x1,1,\r\n"
    "#   2 x1,25, 3 x1,5, 4 x1,75, 5 x2, 6 x2,5, 7 x3, 8 x4, 9 x5, 10 x6.\r\n"
    "#   2 = Troll (stark, aber plump): verbesserte KI (1 Stunde Schonfrist, 5 Tuerme schon im Frieden)\r\n"
    "#   3 = Berserker (wuetend und gefaehrlich): verbesserte KI (1 Stunde Schonfrist, 7 Tuerme)\r\n"
    "#   4 = Einherjer (geuebter Krieger aus Walhalla): verbesserte KI (1 Stunde Schonfrist, 9 Tuerme, zweites Hauptquartier\r\n"
    "#       und zweites Kraftwerk als Reserve, sobald die Tritiumpumpe steht; bei vollem\r\n"
    "#       Xenitlager bauen auch die freien Fabriken)\r\n"
    "#   5 = Walkuere (schnell, praezise und toedlich): verbesserte KI (30 Minuten Schonfrist, 11 Tuerme, dazu mindestens\r\n"
    "#       eine schwere Fabrik; seit 29.12.2026 haelt die KI ab hier die Plaetze fuer Fabriken und\r\n"
    "#       Kraftwerke frei, benutzt jede Runde alle Fabriken und baut an jeder erreichbaren Quelle)\r\n"
    "#   6 = Joetunn (maechtiger Eisriese) (wie 5, dazu 13 Tuerme, groesserer Alarmradius und 30 %\r\n"
    "#       mehr Panzerung gegen deine Waffen)\r\n"
    "#   7 = Fenrir (der entfesselte Hoellenwolf) (10 Minuten Schonfrist, 15 Tuerme, Gebaeude und Tuerme doppelt gepanzert\r\n"
    "#       gegen deine Waffen, Angriffsgruppen ab 12 Einheiten, fast keine Einheitengrenze)\r\n"
    "#   8 = Joermungandr (die alles umschlingende Weltenschlange) (5 Minuten Schonfrist; die Grenzen von Stufe 7 doppelt: 30 Tuerme, bis 128 Einheiten,\r\n"
    "#       16 Flugzeuge; die KI hat zu Beginn alles bis zur ersten Verbesserung erforscht, breitet sich\r\n"
    "#       staerker aus und baut je zwei Panzer-, Walker- und Gleiterfabriken; du bekommst den groessten\r\n"
    "#       Ausgleich beim Foerdern; doppeltes Bautempo)\r\n"
    "#   9 = Surtur (der Feuerriese, der alles niederbrennt) (nie eine Schonfrist, auch nicht mit schonfrist_minuten; die KI hat alles erforscht\r\n"
    "#       und braucht kein Labor, hat immer genug Energie und keine Grenze bei Tuermen und\r\n"
    "#       Flugzeugen, Panzerung 2,5- bis 4-fach, dreifaches Bautempo, dazu bis zu vier Fabriken je Art; kein Ausgleich fuer dich)\r\n"
    "#  10 = Ragnaroek (die vereinigte Macht des Untergangs) (wie 9, dazu unendlich Xenit und Tritium, beliebig viele Fabriken, vierfaches Bautempo,\r\n"
    "#       bis 256 Einheiten, Panzerung 5- bis 8-fach, Angriffsgruppen ab 18 Einheiten; ihre Einheiten und Tuerme\r\n"
    "#       sehen so weit wie ein verbessertes Radar (44), ihr Radar dreimal so weit; dein Radar sieht\r\n"
    "#       hoechstens 40 und deine Fahrzeuge ein Viertel weniger)\r\n"
    "#   Ab Stufe 8 besetzt die KI jedes freie Vorkommen, das sie kennt, mit Fahrzeugen, baut dort Minen\r\n"
    "#   und Pumpen und schuetzt jede ferne Quelle mit 3 (Stufe 9: 4, Stufe 10: 6) Tuermen und ebenso\r\n"
    "#   vielen Einheiten.\r\n"
    "stufe = 0\r\n"
    "\r\n"
    "# Reparaturen: behebt Fehler der Original-KI. Ohne sie greifen Einheiten nach ihrem ersten Angriff\r\n"
    "# nie wieder an, Angriffsgruppen bleiben nach einem Sammelpunkt stehen, Einheiten beschiessen Mauern\r\n"
    "# statt Tuerme, kommen bei Alarm kaum zur Verteidigung, das Pionierfahrzeug wartet ewig, nahe\r\n"
    "# Vorkommen bleiben ungenutzt, die KI baut Minen mitten in fremde Basen, hortet Xenit, weil ein zu\r\n"
    "# teurer Kauf alles blockiert, und baut unter Dauerbeschuss keine Fabrik und kein Kraftwerk mehr.\r\n"
    "# Sie stellt ausserdem eigene Rohstoffquellen mit Gebaeuden zu, schliesst geparkte Einheiten mit\r\n"
    "# Tuermen ein, und eine Einheit mit abgeschnittenem Ziel plant ihren Weg endlos neu.\r\n"
    "# Gilt auch fuer die Original-KI (Stufe 0 und 1). an oder aus.\r\n"
    "reparaturen = an\r\n"
    "\r\n"
    "# Schonfrist in Minuten Spielzeit: so lange schickt die KI keine Angriffe gegen dich und laesst\r\n"
    "# deine Gebaeude in Ruhe. Ihre Verteidigung bleibt aktiv. Die Schonfrist endet sofort, wenn du ein\r\n"
    "# Gebaeude der KI triffst oder mit bewaffneten Einheiten in ihre Basis faehrst.\r\n"
    "# -1 = nach Stufe (0: keine, 1: 20, 2 bis 4: 60, 5 und 6: 30, 7: 10, 8: 5 Minuten), 0 = keine. Ab Stufe 9: nie.\r\n"
    "# Eine Zahl (bis 600) gilt als eigene Schonfrist fuer alle Stufen, z. B. schonfrist_minuten = 45.\r\n"
    "# Die Restzeit laeuft als Countdown in der Seitenleiste mit. Missionen mit eigenem Countdown\r\n"
    "# (Zeitbombe, Flucht nach vorne) haben keine Schonfrist. Strg+Alt+S beendet sie sofort.\r\n"
    "schonfrist_minuten = -1\r\n"
    "\r\n"
    "# Zuschauen: an = der Computer spielt auch deine Partei, alle Parteien spielen KI gegen KI. Deine Befehle\r\n"
    "# gelten weiter, die KI gibt deinen Einheiten aber eigene. Keine Schonfrist. an oder aus.\r\n"
    "zuschauen = aus\r\n"
    "\r\n"
    "# Beim Zuschauen alles sehen: an = du siehst alles, was irgendeine Partei gerade sieht oder schon\r\n"
    "# erkundet hat (Nebel, Einheiten, Gebaeude, Schuesse, Karte). Nur die Anzeige: jede KI weiss weiter nur,\r\n"
    "# was sie selbst sieht. aus = nur die Sicht deiner Partei. Gilt nur mit zuschauen = an.\r\n"
    "zuschauen_alles = an\r\n"
    "\r\n"
    "# Zusammenschluss (ab Stufe 1): aus = zwei Computerparteien schliessen sich nicht zu einer zusammen.\r\n"
    "# Im Original werden aus zwei Gegnern mit der Zeit einer, und du hast einen Gegner weniger.\r\n"
    "# an = wie im Original. Mit dir schliesst sich die KI weiterhin zusammen, wenn das Spiel es vorsieht.\r\n"
    "zusammenschluss = aus\r\n"
    "\r\n"
    "# Forschung teilen (ab Stufe 1, seit 18k nur noch unter Verbuendeten): an = sobald zwei Parteien\r\n"
    "# verbuendet sind, bekommt jede alles, was die andere erforscht hat, auch ohne Gegenleistung. Unter\r\n"
    "# befreundeten Parteien wird nichts geteilt. Im Original wird unter Verbuendeten nur Stueck gegen Stueck\r\n"
    "# getauscht: hat eine nichts Neues zu geben, bekommt sie auch nichts. aus = wie im Original. an oder aus.\r\n"
    "forschung_teilen = an\r\n"
    "\r\n"
    "# Hinweis: Die festen Zahlen der KI (aus KI.DAT, z. B. wie wichtig ihr eine Xenitmine ist) stehen in\r\n"
    "# der Datei ki-werte.ini daneben. Ab Stufe 1 gelten die Werte, die dort eingetragen sind; Stufe 0 und\r\n"
    "# Netzwerkspiele benutzen immer die Originalwerte.\r\n";

inline const ModSetting s_jdnr_fehler[] = {
    {"mauer_tempofix","Mauer-Tempofehler behoben",ModKind::Switch,nullptr,"an","aus",
     "Mauer-Tempofehler beheben: an = Mauern halten beim Heben und Senken genau am Endpunkt an, auch wenn\ndas Spieltempo (Taste G) wechselt; weggeflogene Mauern kommen zurueck. aus = Fehler wie im Original."},
    {"tritium_tempofix","Tritium-Tempofehler behoben",ModKind::Switch,nullptr,"an","aus",
     "Tritium-Tempofehler beheben: an = bei Tempo 2 bis 5 wird nie mehr Tritium verbrannt, als im Lager ist.\naus = wie im Original: ein leeres Tritiumlager springt auf eine riesige Zahl und danach auf voll."},
};

inline const ModSetting s_jdnr_protokolle[] = {
    {"protokoll","Protokoll der KI schreiben",ModKind::Switch,nullptr,"aus","aus",
     "Protokoll: schreibt die Entscheidungen der KI mit (fuer die Fehlersuche), je Spielstart eine eigene\nDatei im Ordner protokolle neben dem Spiel. Am Anfang steht, welche Mods aktiv sind. an oder aus."},
    {"aufzeichnung","Deine Befehle aufzeichnen",ModKind::Switch,nullptr,"aus","aus",
     "Aufzeichnung: an = deine eigenen Befehle (Fahren, Angreifen, Bauen, Kaufen, Forschen, Diplomatie)\nkommen in eine eigene Datei im Ordner protokolle (Name des Protokolls mit _spieler), dazu alle\n5 Minuten dein Stand. Seit 18o auch jedes neue Fahrzeug und Gebaeude (\"Neu:\"), jedes verlorene\n(\"Verloren:\", mit der Partei, die es zerstoert hat), was du beim Gegner zerstoerst (\"Zerstoert:\") und alle\n5 Minuten die Bilanz. Nur fuer die Auswertung, das Spiel aendert sich dadurch nicht. an oder aus."},
    {"wege_protokoll","Wege-Protokoll",ModKind::Choice,"aus|blockiert|alle","aus","aus",
     "Wege-Protokoll: schreibt in die Protokolldatei, was die Wegsuche gemacht hat.\n  aus       = nichts (Standard)\n  blockiert = nur was schiefgeht: Ziel nicht erreichbar, Einheit steht 15 Sekunden fest\n  alle      = jeder geplante Weg mit Start, Ziel und Ergebnis (viele Zeilen)"},
};

inline const ModSetting s_ki_angriff[] = {
    {"wellen","Angriffe der KI in Wellen",ModKind::Switch,nullptr,"an","aus",
     "Wellen (nur verbesserte KI, ab Stufe 2): an = eine Angriffsgruppe der KI faehrt in bis zu 5 Wellen\nlos, alle 2,5 Sekunden eine, die schnellen und leichten Einheiten zuerst. aus = alle auf einmal wie\nbisher. an oder aus."},
    {"alarm_sofort","Alarm sofort",ModKind::Switch,nullptr,"an","aus",
     "Alarm sofort: beginnt ein Alarm, teilt die KI ihre fahrenden Bodeneinheiten sofort neu ein. Im Original\nkam eine fahrende Einheit erst nach bis zu 25,6 Sekunden wieder an die Reihe. Ab Stufe 1."},
    {"nur_gesehenes","Nur auf Gesehenes reagieren",ModKind::Switch,nullptr,"an","aus",
     "Nur Gesehenes: die KI benutzt keine Gegner, die sie nie gesehen hat. Im Original (und bis 17r) nahm sie\nsolche als Ziel der Angriffsgruppe, wenn sie noch nichts gesehen hatte, zog einzelne Einheiten zu ihnen,\nstellte Tuerme in ihre Richtung und hielt Pionier, Minen und Pumpen von ihnen fern. Mit an bleibt eine\nGruppe ohne gesehenen Gegner als Verteidigung zu Hause, bis die Einheiten der KI den Gegner gefunden\nhaben. Ab Stufe 1."},
    {"panzerbonus","Panzerbonus (ab Stufe 6)",ModKind::Switch,nullptr,"an","aus",
     "Ab Stufe 6: mehr Panzerung der KI gegen deine Waffen. Stufe 6: alles 1,3x; Stufe 7: Gebaeude & Tuerme 2x,\nFahrgestelle 1x; Stufe 8: Fahrgestelle 1,5x, Gebaeude 2,5x, Tuerme 3x; Stufe 9 (+1): 2,5x / 3,5x / 4x;\nStufe 10 (x2): Fahrgestelle 5x, Gebaeude 7x, Tuerme 8x."},
    {"geleitschutz","Geleitschutz f\xfc""r den Pionier",ModKind::Switch,nullptr,"an","aus",
     "Geleitschutz (seit 18n): faehrt der Pionier der KI los, begleiten ihn Stufe + 2 Einheiten (Stufe 2: 4,\nab Stufe 7: 9), freie bewaffnete Einheiten aus der Naehe; fehlen welche, kauft die KI sie: Stufe 2 und 3\nDachs oder Wolf, Stufe 4 und 5 Panther, Hornisse oder Orang, Stufe 6 und 7 Gorilla, Hummel oder\nGoliath, jeweils wenn erforscht, sonst die naechst schwaecheren. Sie fahren 2 Felder vor ihm Richtung\nZiel, nie mehr als 5 Felder von ihm weg, und schiessen auf gesehene Gegner. Am neuen Platz bleiben sie\nals Wache, bis dort ein Turm steht (hoechstens 5 Minuten). Solange die KI noch keine\nXenitmine hat, faehrt der Pionier ohne Geleit (seit 28.12.2026). Ab Stufe 2."},
    {"beschuss","Beschuss bekannter Stellungen",ModKind::Switch,nullptr,"an","aus",
     "Beschuss (seit 18n): Einheiten der KI mit Haubitze, Moerser oder Artillerie (Dingo, Dachs, Goliath,\nHummel, Orkan, Taifun) nehmen einen gesehenen gegnerischen Turm in ihrer Reichweite zuerst als Ziel, so\ntrifft die Angriffsgruppe auf weniger Tuerme. Nicht auf deine Gebaeude waehrend der Schonfrist. Ab Stufe 2."},
    {"konter_verluste","Konter nach Verlusten",ModKind::Switch,nullptr,"an","aus",
     "Konter nach Verlusten (seit 18n): verliert die KI eine Einheit, zaehlt das wie gesehene Einheiten der\nArt, die sie zerstoert hat (je nach Preis der verlorenen Einheit wie 1 bis 4), und die KI waehlt\nihre Waffen staerker gegen diese Art. Bisher richtete sie sich nur nach dem, was sie gerade sieht. Ab\nStufe 2."},
    {"wege_teilen","Geteilte Wege (Versuch)",ModKind::Switch,nullptr,"aus","aus",
     "Wege teilen: an = eine Angriffsgruppe der KI teilt sich auf bis zu drei Wege des Wegenetzes der Karte auf\n(Kartendatei ki-plaetze: Wege und Umwege zwischen den Basen). Jede zweite bzw. dritte Einheit faehrt erst\ndurch eine andere Gasse und greift dann an. Ab Stufe 1. Noch Versuch: in den Tests (Sumpfland, Massiver\nAngriff, Stufe 7) blieben nicht weniger Einheiten stecken, darum aus."},
};

inline const ModSetting s_ki_technik[] = {
    {"flugzeuge","Flugzeuge",ModKind::Switch,nullptr,"an","aus",
     "Flugzeuge: Flughafen, Kraehe/Habicht/Adler und Luftangriffe"},
    {"spezial_labor","Spezial-Labor",ModKind::Switch,nullptr,"an","aus",
     "Spezial-Forschungslabor (Flammenwerfer, Radar, Laserspule, Reparaturmodul)"},
    {"laserspulen","Laserspulen",ModKind::Switch,nullptr,"an","aus",
     "Laserspulen (Stufe 1: 2, je Stufe eine mehr)"},
    {"radar","Radar",ModKind::Switch,nullptr,"an","aus",
     "Radar: Radar-Goliath, Radarturm, AR-R-Silo gegen gegnerisches Radar"},
    {"reparaturfahrzeuge","Reparaturfahrzeuge",ModKind::Switch,nullptr,"an","aus",
     "Reparaturfahrzeuge (ab Stufe 3)"},
    {"pumpe_zuerst","Pumpe verbessern zuerst",ModKind::Switch,nullptr,"an","aus",
     "Pumpe zuerst (seit 18n): fehlt der KI Energie, weil das Tritium nicht reicht (die Kraftwerke stehen still\noder ein Turm wartet und die Tritium-Foerderung ist kleiner als das, was die Kraftwerke verbrennen\nkoennten), erforscht sie zuerst \"Tritiumpumpe verbessern 1\" und dann \"2\" (je 1900 Xenit). Nur wenn\nschon eine Pumpe steht. Ab Stufe 2."},
    {"eine_hauptfabrik","Eine Hauptfabrik",ModKind::Switch,nullptr,"an","aus",
     "Eine Hauptfabrik (seit 18n): die KI baut nur eine Art schwerer Fabrik (Panzer-, Walker- oder\nGleiterfabrik), passend zu dem, was sie beim Gegner gesehen hat: Panzer schlagen Walker, Walker schlagen\nGleiter, Gleiter schlagen Panzer; nichts gesehen = Panzerfabrik. Eine zweite schwere Fabrik (dieselbe\noder eine andere Art) nur, wenn die Energie dafuer reicht. Gewechselt wird erst, wenn die Fabrik 20 Minuten steht, 10 Einheiten\ngebaut hat und die KI in den letzten 10 Minuten weniger zerstoert hat, als ihre Einheiten gekostet haben.\nDie alte Fabrik reisst sie ab, wenn die neue steht und 1500 Xenit da sind. Leichte Waffenfabrik, Hafen\nund Flughafen bleiben wie bisher. Ab Stufe 2. Stufe 8 baut nach der Hauptfabrik je zwei Fabriken jeder\nArt, Stufe 9 je bis zu vier, Stufe 10 beliebig viele; dort wird keine abgerissen."},
    {"foerderung","F\xf6""rderung der KI",ModKind::Choice,"stufe|1|1,25|1,5|2|2,5|3|4|5|6|8|10","stufe","1",
     "Foerderung der KI: wie viel Xenit und Tritium die Minen und Pumpen der KI foerdern, mal dieser Zahl.\nstufe = je nach KI-Stufe: Stufe 1 x1,1, Stufe 2 x1,25, Stufe 3 x1,5, Stufe 4 x1,75, Stufe 5 x2,\nStufe 6 x2,5, Stufe 7 x3, Stufe 8 x4, Stufe 9 x5, Stufe 10 x6 (plus unendliche Rohstoffe).\nEine Zahl (z. B. 1,5 oder 3) gilt fuer jede Stufe ab 1; 1 = wie im Original."},
    {"max_fahrzeuge","Max. Fahrzeuge pro KI",ModKind::Choice,"stufe|15|25|40|60|80|100|128|160|200|256","stufe","stufe",
     "Max. Fahrzeuge pro KI: wie viele mobile Einheiten eine KI gleichzeitig haben darf (stufe = nach KI-Stufe:\nStufe 7 = 64, Stufe 8/9 = 128, Stufe 10 = 256). Feste Zahl gilt direkt fuer alle Stufen ab 1."},
};

inline const ModSetting s_ki_angriffspause[] = {
    {"angriffspause","Pause nach kompletter Angriffswelle",ModKind::Switch,nullptr,"an","aus",
     "Angriffspause: an = nachdem ALLE Wellen einer Angriffsgruppe gestartet sind, wartet die KI die\neingestellte Pausenzeit dieser Stufe, bevor die naechste Angriffsgruppe losgeschickt wird. Verhindert\nueberlappende Dauerwellen."},
    {"angriffspause_1","Stufe 1 (Warg): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","120","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 1."},
    {"angriffspause_2","Stufe 2 (Troll): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","90","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 2."},
    {"angriffspause_3","Stufe 3 (Berserker): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","75","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 3."},
    {"angriffspause_4","Stufe 4 (Einherjer): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","60","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 4."},
    {"angriffspause_5","Stufe 5 (Walk\xfc""re): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","45","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 5."},
    {"angriffspause_6","Stufe 6 (J\xf6""tunn): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","45","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 6."},
    {"angriffspause_7","Stufe 7 (Fenrir): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","30","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 7."},
    {"angriffspause_8","Stufe 8 (J\xf6""rmungandr): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","25","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 8."},
    {"angriffspause_9","Stufe 9 (Surtur): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","20","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 9."},
    {"angriffspause_10","Stufe 10 (Ragnar\xf6""k): Pause in Sek.",ModKind::Choice,"0|15|20|25|30|45|60|75|90|120|180|240|300","15","0",
     "Wartezeit in Sekunden nach dem Start der letzten Welle auf Stufe 10."},
};

inline const ModSetting s_ki_verhalten[] = {
    {"verhalten_1","Partei 1: Ares (Blau)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer Ares (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe; auf der Seite Partei auswaehlen\nauch direkt vor dem Start umschaltbar): ausgewogen, versorgungsjaeger (Kraftwerke/Pumpen/Minen/Silos/HQ),\nfestungsbauer, blitzkrieg, wirtschaft, himmelsherr (Flugzeuge), belagerer (Artillerie), panzer, walker,\ngleiter oder zufall."},
    {"verhalten_2","Partei 2: Thoraner (Gr\xfc""n)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Thoraner (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_3","Partei 3: Devoken (Rot)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Devoken (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_4","Partei 4: Ilurer (Gelb)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Ilurer (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_5","Partei 5: Albor (Orange)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Albor (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_6","Partei 6: Urdoner (T\xfc""rkis)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Urdoner (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_7","Partei 7: Alderaden (Lila)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Alderaden (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
    {"verhalten_8","Partei 8: Golrathen (Grau)",ModKind::Choice,
     "ausgewogen|versorgungsjaeger|festungsbauer|blitzkrieg|wirtschaft|himmelsherr|belagerer|panzer|walker|gleiter|zufall",
     "ausgewogen","ausgewogen",
     "KI-Verhalten fuer die Golrathen (ab Stufe 2, unabhaengig von der Schwierigkeitsstufe)."},
};

inline const ModSetting s_ki_basisbau[] = {
    {"mauern","Mauern",ModKind::Switch,nullptr,"an","aus",
     "Mauerreihen an den Zugaengen der Basis (aus der Kartendatei)"},
    {"tuerme_erneuern","T\xfc""rme erneuern",ModKind::Switch,nullptr,"an","aus",
     "Veraltete schwache Tuerme ab Stufe 2 zuegig durch staerkere ersetzen (Flakgeschuetz und ThermoRaketen bleiben\nals Luftabwehr geschuetzt)."},
    {"energie","Auf die Energie achten",ModKind::Switch,nullptr,"an","aus",
     "Energie: reicht die Energie nicht und kann kein Kraftwerk dazukommen (kein Platz, kein Tritium), baut\ndie KI keine weitere Fabrik, kein Labor und keinen Flughafen. Ab Stufe 2 reisst die KI fertig erforschte\nLabore auch ohne Energiemangel ab (inkl. Start-Labore auf Stufe 9 und 10), um Strom und Bauplatz zu sparen."},
    {"sammelplatz","Sammelplatz freihalten",ModKind::Switch,nullptr,"an","aus",
     "Sammelplatz: sobald die schwere Fabrik steht (spaetestens nach 30 Minuten), bleibt ein runder Platz\n(Radius 3) 4 bis 10 Felder vor dem HQ, auf dem Weg hinaus Richtung naechste Basis, frei von Gebaeuden\nder KI, fuer die Einheiten; nicht auf den Plaetzen der grossen Gebaeude. Findet eine Fabrik, ein Labor\noder der Flughafen 4 Minuten lang keinen Platz, gibt die KI den Sammelplatz auf und waehlt 10 Minuten\nspaeter einen neuen (hoechstens 3 je HQ). Ab Stufe 1."},
    {"bauplatz_streng","Tore nicht zum Hang, nichts einbauen",ModKind::Switch,nullptr,"an","aus",
     "Bauplatz streng (seit 17v): Fabriktore zeigen nie zu einem Hang, auch nicht bergab, und neben geparkten\neigenen Einheiten wird nicht gebaut. Erst wenn ein Gebaeude eine Weile (Fabriken 3 Minuten, andere\n1 Minute) keinen solchen Platz findet, nimmt die KI wie bisher den letzten Ausweg."},
    {"turmlimit","Turmlimit und Energie f\xfc""r T\xfc""rme",ModKind::Switch,nullptr,"an","aus",
     "Turmlimit (seit 18n): die Turmzahl der Stufe (Stufe 2 bis 8: 5, 7, 9, 11, 13, 15, 30) gilt fuer die Basis;\ndie Minen und Pumpen ausserhalb der Basis bekommen zusammen hoechstens noch einmal so viele, je einen\nTurm, wo dort schon gekaempft wurde bis zu drei. Alle Tuerme zusammen nie mehr als das Dreifache der\nStufenzahl, auch im Alarm (vorher gab es im Alarm keine Grenze). Radarturm und Laserspulen zaehlen\nextra. Vor jedem Turm prueft die KI, ob seine Energie (die Zahl, die das Spiel beim Bauen zeigt) noch\nreicht; sonst wartet der Turm, und es kommt zuerst ein Kraftwerk, wenn die Kraftwerke fehlen. Ab Stufe 2.\nAb Stufe 9 gibt es keine Turmgrenze und immer genug Energie."},
    {"wachen_statt_tuerme","Wache statt Turm",ModKind::Switch,nullptr,"an","aus",
     "Wache statt Turm (seit 18n): wartet ein Turm auf Energie oder findet er keinen Bauplatz, stellt die KI\neine freie bewaffnete Einheit (nicht aus einer Angriffsgruppe) als Wache dorthin: an die ferne Mine\noder Pumpe ohne Turm, sonst etwa 10 Felder vor die Basis Richtung naechster Gegner. Sie bleibt, bis\nder Turm gebaut werden kann (hoechstens 3 Minuten nach dem letzten Warten), dann kehrt sie in den\nnormalen Dienst zurueck. Immer nur eine Wache je Partei. Ab Stufe 2."},
    {"sammeln_draussen","Armee hinter der Engstelle sammeln",ModKind::Switch,nullptr,"an","aus",
     "Draussen sammeln (nur mit sammelpunkt_einheiten = an, ab Stufe 5): liegt die Basis der KI hinter einer\nEngstelle, fahren drei von vier neuen oder reparierten Einheiten gleich hindurch und sammeln sich dahinter,\nabseits vom Weg und weit genug von Gegnern. Die vierte bleibt als Wache in der Basis. an oder aus."},
    {"sammelpunkt_einheiten","Neue Einheiten zum Sammelplatz",ModKind::Switch,nullptr,"an","aus",
     "Sammelpunkt mit Einheiten (seit 18n, nur mit sammelplatz = an): jede neue Kampfeinheit der KI faehrt\neinmal auf den Sammelplatz vor dem HQ, jede auf einen eigenen Platz, statt vor dem Fabriktor stehen zu\nbleiben. Danach hat sie ihren normalen Dienst. Ab Stufe 2."},
    {"tropfenform","Tropfenform vor dem Fabriktor",ModKind::Switch,nullptr,"an","aus",
     "Tropfenform (seit 18n): vor dem Tor jeder Fabrik der KI bleibt ein Fuenfeck frei - am Tor so breit wie die\nFabrik und 2 Felder mehr auf jeder Seite, 1 Feld gerade, dann spitz zulaufend bis 8 Felder vor dem Tor.\nDarin kein Gebaeude, kein Wasser, kein Steilhang (mehr als 0,45 Hoehe je Feld), alles befahrbar. Passt\ndas nicht, dreht die KI das Tor oder sucht einen anderen Platz; erst nach 3 Minuten nimmt sie den letzten\nAusweg. Kommt zu \"Tore nicht zum Hang\" dazu. Ab Stufe 2."},
    {"tropfenform_ausfahren","Einheiten fahren aus der Tropfenform",ModKind::Switch,nullptr,"an","aus",
     "Aus der Tropfenform fahren (seit 18o, nur mit tropfenform = an): steht eine Einheit der KI still im\nFuenfeck vor einem Fabriktor (nicht in einer Angriffsgruppe, kein Pionier, kein Flugzeug), faehrt sie\nheraus: auf einen eigenen Platz im Sammelplatz, wenn es einen gibt, sonst 2 Felder hinter die Spitze\ndes Fuenfecks. Jede Einheit hoechstens alle 20 Sekunden. Ab Stufe 2."},
    {"zweite_basis","Zweite Basis nach einem Sieg",ModKind::Switch,nullptr,"an","aus",
     "Zweite Basis (seit 18o): ist eine Partei aus dem Spiel, gruendet die KI dort, wo deren HQ stand, eine\nzweite Basis: zuerst faehrt der Pionier zu einer freien Quelle im Umkreis von 14 Feldern (mit Mine oder\nPumpe daneben), dann baut sie dort ein HQ, sobald das Lager seinen Preis hat. Nicht, wo eine andere\nPartei schon ein HQ oder eine Pionierbasis hat, und nicht im Land einer anderen Partei. Weitere Gebaeude\nbaut die KI wie bisher bei der Hauptbasis. Ab Stufe 2."},
    {"kaufliste","Kaufliste jedes Mal neu",ModKind::Switch,nullptr,"an","aus",
     "Kaufliste: die KI plant ihre Einkaeufe in jedem Durchgang neu. Im Original behielt sie nach einem\nDurchgang ohne Kauf nur ihre drei obersten Wuensche und sah nichts anderes mehr, bis einer davon gekauft\nwar (eine verlorene Mine, der Pionier, ein Kraftwerk mussten so lange warten). Ab Stufe 1."},
};

inline const ModSetting s_ki_land[] = {
    {"kartendatei","Kartendatei (ki-plaetze)",ModKind::Switch,nullptr,"an","aus",
     "Kartendatei ki-plaetze: Wege freihalten, Mauerreihen, Turmplaetze, Engstellen. aus = ohne"},
    {"huegelketten","H\xfc""gelketten: nur im eigenen Land bauen",ModKind::Switch,nullptr,"an","aus",
     "Huegelketten: jedes Start-HQ bekommt das Land, das es ueber den Boden zuerst erreicht, ohne Steilhang\nund ohne Wasser; Pionierbasen und weitere HQs nur ihre Umgebung (etwa 11 Felder); eine Partei, die mit\nEinheiten und ohne HQ anfaengt, bekommt Land um ihren Startplatz. Die Grenze zwischen zwei Basen liegt\nso auf der Huegelkette oder dem Wasser dazwischen, auf offenem Boden in der Mitte. Die KI baut nur im\neigenen Land; Fabriken, Labore, Flughafen und HQ nur im Kernland (bis 40 % des Weges zur naechsten\nBasis), dazwischen bleibt freies Land. Minen, Pumpen und die Lagerkette duerfen weiter hinaus. Ab Stufe 1.\nSeit 18e: Pionierbasen und weitere HQs bekommen nur Land, das kein Start-HQ erreicht (nicht mehr das Land\ndes Nachbarn hinter der Huegelkette); Mauerreihen und Tuerme der Kartendatei nicht ins Land einer anderen\nPartei; eine Partei, die ihr HQ verloren hat, aber noch Gebaeude oder Einheiten hat, behaelt ihr Land."},
    {"mauergrenze","Land endet an den eigenen Mauern",ModKind::Switch,nullptr,"an","aus",
     "Mauergrenze (nur mit huegelketten = an): die aeussersten eigenen Mauern sind die Grenze der Basis. Was das\nHQ nur ueber die eigenen Mauern hinweg erreicht, ist kein eigenes Land mehr; dort baut die KI keine\nFabriken, Labore, Kraftwerke, Silos oder Tanks. Eine Mauerreihe zaehlt mit den Tuermen an ihren Enden\nund wird bis 2,5 Einheiten verlaengert, bis sie auf Hang oder Wasser trifft. Ab Stufe 1."},
};

inline const ModSetting s_wegfindung_wegsuche[] = {
    {"astar","Gezielte Wegsuche (A*)",ModKind::Switch,nullptr,"an","aus",
     "A*: an = der Weg wird gezielt von Ziel zur Einheit gesucht (A*, nach dem Vorbild von MicroPather), statt\ndie Kosten wie im Original blind in alle Richtungen ueber die halbe Karte zu verteilen. Gleiche Wege,\nviel weniger Rechenzeit je Planung. an oder aus."},
    {"regionen","Unerreichbare Ziele sofort erkennen",ModKind::Switch,nullptr,"an","aus",
     "Regionen: an = liegt das Ziel in einem anderen Gelaende als die Einheit (hinter Klippen, auf einem\nPlateau ohne Rampe, ueber Wasser), faehrt sie gleich zum naechsten erreichbaren Platz, statt erst die\nganze Karte abzusuchen oder gegen den Hang zu fahren. Gebaeude und Einheiten zaehlen dabei nicht, nur\ndas Gelaende. an oder aus."},
    {"mauern_umfahren","Um geschlossene Mauern herumfahren",ModKind::Switch,nullptr,"an","aus",
     "Mauern umfahren: an = Mauern und Panzersperren, die sich fuer eine Einheit nicht oeffnen (die des Gegners),\nzaehlen bei der Wegsuche als Hindernis: sie faehrt durch die naechste Luecke oder aussen herum. Nur wenn\nalles zu ist, faehrt sie an die Mauer heran. Im Original gilt jede Mauer als befahrbar, und Einheiten bleiben\ndavor haengen. Eigene Mauern senken sich wie immer. Braucht astar = an. an oder aus."},
    {"vorausschau","Vorausschau: mehrere Wegpunkte ohne Halt",ModKind::Switch,nullptr,"an","aus",
     "Vorausschau: an = aus einer Planung werden bis zu 4 weitere Wegpunkte gemerkt. Die Einheit nimmt den\nnaechsten Punkt schon kurz vor dem jetzigen, ohne anzuhalten und ohne neu zu planen, solange die\nStrecke dorthin frei ist. Ist sie zu, wird der Weg wie bisher neu geplant. Die letzten 4 Felder vor\ndem Ziel plant das Spiel immer neu. an oder aus."},
    {"linien","Linien: weite Fahrten \xfc""ber Eds Wegenetz",ModKind::Switch,nullptr,"an","aus",
     "Linien: an = weite Fahrten laufen ueber Eds Wegenetz der Karte (Ordner ki-plaetze: Wege, Umwege und\nQuellwege). Schickst du eine Gruppe los, wird sie einmal auf mehrere Linien verteilt, jede Einheit\nbehaelt ihre Linie bis zum Ziel. Ohne Kartendatei fahren die Einheiten wie bisher. an oder aus."},
    {"stroemungsfeld","Str\xf6""mungsfeld f\xfc""r gro\xdf""e Armeen (>6 Einheiten)",ModKind::Switch,nullptr,"an","aus",
     "Stroemungsfeld (Flow Field): an = fahren viele Einheiten (auch 40+) gemeinsam zu einem Ziel oder aus der\nBasis, berechnet das Spiel ein gemeinsames statisches Stroemungsfeld ohne gegenseitige Fahrzeug-Blockaden,\nmit automatischem Wandabstand und Reissverschluss-Vorfahrt an der Basisausfahrt. an oder aus."},
};

inline const ModSetting s_wegfindung_fahren[] = {
    {"kurven","Kurven fahren statt im Stand drehen",ModKind::Switch,nullptr,"an","aus",
     "Kurven: an = ein Fahrzeug faehrt beim Drehen weiter und faehrt eine Kurve, statt stehen zu bleiben und\nsich auf der Stelle zu drehen. Je schaerfer die Kurve, desto langsamer. Genau ausgerichtet wird es nur\nam Ziel. an oder aus."},
    {"gleiter","Gleiter behalten ihr Tempo",ModKind::Switch,nullptr,"an","aus",
     "Gleiter: an = ein Gleiter behaelt an jedem Wegpunkt seine Geschwindigkeit, wenn sich die Richtung wenig\naendert (im Original bremst er an jedem Punkt auf 0). an oder aus."},
    {"stau_durchfahren","KI-Einheiten im Stau fahren durch",ModKind::Switch,nullptr,"an","aus",
     "Stau durchfahren: an = steht eine Einheit der KI 15 Sekunden im Stau, faehrt sie durch die eigenen\nEinheiten ihrer Partei hindurch, nie durch fremde, durch Gebaeude oder durch Gelaende. Deine Einheiten\nfahren wie bisher. an oder aus."},
    {"reparatur_vorfahrt","KI: Vorfahrt zur Reparatur",ModKind::Switch,nullptr,"an","aus",
     "Vorfahrt zur Reparatur (nur mit hintereinander = an): beschaedigte Einheiten der KI auf dem Rueckzug\nhaben in einer Engstelle Vorfahrt, der eigene Gegenverkehr wartet davor. Hoechstens drei fahren zugleich\ndurch, die anderen warten draussen. Wird die Basis angegriffen, gilt die Grenze nicht. an oder aus."},
    {"warten","Hinter fahrenden Einheiten kurz warten",ModKind::Switch,nullptr,"an","aus",
     "Warten: an = faehrt ein Fahrzeug auf eine eigene oder verbuendete Einheit auf, die gerade faehrt, wartet\nes kurz (hoechstens 1,5 Sekunden), statt sofort einen neuen Weg zu suchen. Im Gegenverkehr weicht eine\nder beiden zur Seite aus, zwischen dir und der KI immer die Einheit der KI. an oder aus."},
    {"kolonne","Kolonne: eine Gruppe f\xe4""hrt hintereinander",ModKind::Switch,nullptr,"an","aus",
     "Kolonne (aus Open Thandor Rust): Fahrzeuge, die du mit einem Befehl losschickst (Ziele hoechstens 12\nFelder auseinander, gleiche Richtung), sind eine Kolonne. Sie sind fuereinander nie Gegenverkehr: in\neiner Engstelle wartet keine vor der eigenen Kolonne, der hintere wartet bis zu 3 Sekunden auf den\nvorderen, statt zur Seite auszuweichen, zurueckzusetzen oder gleich einen Umweg zu planen. Gilt auch\nfuer die KI. an oder aus."},
    {"ankommen","Am besetzten Ziel ankommen",ModKind::Switch,nullptr,"an","aus",
     "Ankommen: an = stehen am Ziel schon eigene oder verbuendete Einheiten, gilt eine Einheit dicht davor als\nangekommen, statt immer wieder einen neuen Weg dorthin zu suchen. an oder aus."},
    {"ausweichen_fahrend","Fahrende Einheiten weichen sich aus",ModKind::Switch,nullptr,"an","aus",
     "Fahrend ausweichen: an = Fahrzeuge, die gleich zusammenstossen wuerden, lenken schon vorher etwas zur\nSeite oder werden langsamer (nach dem Vorbild von RVO, eigene Umsetzung). Beide Seiten weichen je zur\nHaelfte aus, im Gegenverkehr nach rechts. Stehende Einheiten umfahren sie. an oder aus."},
};

inline const ModSetting s_wegfindung_platz[] = {
    {"ausweichen","Ausweichen und Platz machen",ModKind::Switch,nullptr,"an","aus",
     "Ausweichen: an = ein stehendes Fahrzeug macht Platz, wenn eine eigene oder verbuendete Einheit\ndagegen faehrt. Im Original bleibt es stehen, und an Engstellen staut sich die ganze Armee dahinter.\nGilt fuer alle Fahrzeuge und fuer deine Einheiten genauso wie fuer die der KI. Einheiten eines\nVerbuendeten werden nur bewegt, wenn sie gerade keinen eigenen Befehl haben. Seit 17s auch am\nFabriktor: bleibt eine neue Einheit im Tor ihrer Fabrik stehen (die Fabrik baut dann nichts mehr),\nfaehrt sie nach 3 Sekunden erneut hinaus, und wer vor dem Tor steht, macht Platz. an oder aus."},
    {"ausweichen_verbuendete","Auch Verb\xfc""ndete machen Platz",ModKind::Switch,nullptr,"an","aus",
     "Ausweichen unter Verbuendeten (nur mit ausweichen = an): an = Einheiten befreundeter oder verbuendeter\nParteien machen einander Platz wie eigene. Eine Einheit wartet kurz hinter der Einheit des Verbuendeten\nund plant dann um sie herum; im Gegenverkehr weicht eine nach rechts aus (zwischen dir und der KI die\nEinheit der KI). Eine stehende Einheit der verbuendeten KI macht auch dann Platz, wenn sie ein eigenes\nZiel hat; deine Einheiten mit Befehl bleiben stehen. Die verbesserte Wegfindung von 1.0.8 kennt das nur\ninnerhalb einer Partei. Nur im Einzelspiel. an oder aus."},
    {"nicht_wegschieben","Stehende Einheiten nicht wegschieben",ModKind::Switch,nullptr,"an","aus",
     "Nicht wegschieben: an = der Fahrplan einer anderen Einheit schickt eine stehende Einheit nicht mehr\nweg (im Original rueckten so auch Verteidiger von ihrem Posten ab). Wer wirklich im Weg steht, setzt\nzurueck (zuruecksetzen). an oder aus."},
    {"zuruecksetzen","Zur\xfc""cksetzen, wer im Weg steht oder festsitzt",ModKind::Switch,nullptr,"an","aus",
     "Zuruecksetzen: an = wer im Weg steht, faehrt einen Schritt rueckwaerts (ohne sich umzudrehen) statt\nweggeschickt zu werden, und kehrt danach auf seinen Platz zurueck, wenn er keinen Befehl hatte.\nWer selbst festsitzt (Gegenverkehr in einer Gasse), setzt nach 4 Sekunden zurueck und versucht es\nneu; in einer Engstelle faehrt der zurueck, der gegen die Fahrtrichtung kam. Der Teil \"wer im Weg\nsteht\" braucht ausweichen = an. an oder aus."},
    {"hintereinander","In Engstellen hintereinander",ModKind::Switch,nullptr,"an","aus",
     "Hintereinander: an = in einer Engstelle (nur eine Linie Platz, aus dem Gelaende gemessen) faehrt immer\nnur eine Richtung, und die Einheiten fahren hintereinander hinein, nicht nebeneinander. Wer kommt,\nwaehrend Gegenverkehr drin ist, wartet davor (hoechstens 12 Sekunden). an oder aus."},
    {"aufstellung","Aufstellung: jeder Einheit ein eigener Platz",ModKind::Switch,nullptr,"an","aus",
     "Aufstellung: an = schickst du eine weit auseinander stehende Auswahl irgendwohin, bekommt jede Einheit\neinen eigenen freien Platz rund um den Zielpunkt, die schnellen und leichten vorn Richtung Ziel, die\nschweren dahinter. Im Original fahren alle auf denselben Punkt und draengeln sich dort. Ausserdem\nplant das Spiel die Wege von mehr Einheiten gemeinsam. an oder aus."},
    {"mauern_oeffnen","Mauern \xf6""ffnen sich f\xfc""r Verb\xfc""ndete",ModKind::Switch,nullptr,"an","aus",
     "Mauern oeffnen: an = Mauern und Panzersperren senken sich auch fuer verbuendete Einheiten (bisher nur fuer\ndie eigenen); kommt eine Einheit an einer Mauer, die sich fuer sie nicht oeffnet, nicht weiter, setzt sie\nein Stueck zurueck, statt den Weg zu versperren. aus = wie im Original. Nur im Einzelspiel."},
    {"mauern_durchfahrt","Kein Stau an eigenen Mauern",ModKind::Switch,nullptr,"an","aus",
     "Mauern durchfahren: an = eine eigene Mauer oder Panzersperre senkt sich schon kurz bevor eine Einheit\nankommt, laesst alle durch und bleibt unten, bis die letzte durch ist. Im Original laesst sie immer nur\neine Einheit durch, geht wieder hoch, und die anderen stauen sich davor. Gegner kommen nicht durch.\nGilt fuer alle Parteien, nur im Einzelspiel. an oder aus."},
};

inline const ModSetting s_wegfindung_versuche[] = {
    {"abstand","Abstand zum Vordermann",ModKind::Switch,nullptr,"an","aus",
     "Abstand in Engstellen: an = in den engen Stellen der Karte faehrt eine Einheit nicht dichter als eine\nDreiviertel-Einheit auf die eigene oder verbuendete Einheit vor ihr auf, die in dieselbe Richtung faehrt,\nsondern wartet kurz (hoechstens 3 Sekunden am Stueck). So verkeilen sie sich nicht. Gilt fuer alle\nParteien, nur im Einzelspiel und nur mit ausweichen = an. Noch Versuch: im Test auf Sumpfland nicht\nbesser, darum steht die Gruppe Versuche ab Werk aus."},
};

inline const ModSetting s_gefecht_eigenbeschuss[] = {
    {"eigenbeschuss","Sch\xfc""sse fliegen durch",ModKind::Choice,"eigene|verbuendete","eigene","an",
     "Schuesse fliegen durch (seit 18k neu beschriftet): eigene = durch deine eigenen Einheiten und Gebaeude\nhindurch und treffen dahinter; verbuendete = auch durch die von befreundeten und verbuendeten Parteien.\nGilt fuer alle Parteien, auch die KI. Reparaturstrahlen und das befohlene Ziel treffen immer.\nIm Original trifft ein Schuss die erste Einheit auf seinem Weg, auch eine eigene - darum zerschiessen\nsich eigene Einheiten oft gegenseitig. Gruppe aus = wie im Original."},
};

inline const ModSetting s_gefecht_zielwahl[] = {
    {"zielwahl","Zielwahl: bewaffnete Ziele zuerst",ModKind::Switch,nullptr,"an","aus",
     "Zielwahl: an = Einheiten und Tuerme (deine und die der KI) suchen sich von selbst zuerst bewaffnete\nZiele (Einheiten, Tuerme), bleiben nicht lange an einem Gebaeude haengen, wenden sich dem Schuetzen zu,\nder sie trifft, und geben ein Ziel auf, das sie in Reichweite nicht treffen (z. B. zu steil am Hang).\nDeine Befehle gelten wie bisher. aus = wie im Original. Nur im Einzelspiel."},
    {"tuerme_nur_einheiten","T\xfc""rme schie\xdf""en nur auf Einheiten",ModKind::Switch,nullptr,"an","aus",
     "Tuerme nur auf Einheiten: an = Geschuetztuerme (deine und die der KI) suchen sich von selbst nur\nEinheiten und bewaffnete Gebaeude (Tuerme) als Ziel, keine Minen, Lager oder anderen Gebaeude. Auf ein\nGebaeude schiessen sie, wenn du es ihnen befiehlst. aus = wie im Original. Nur im Einzelspiel."},
};

inline const ModSetting s_gefecht_buendnis[] = {
    {"buendnis_halten","B\xfc""ndnis halten",ModKind::Switch,nullptr,"an","aus",
     "Buendnis halten (aus Open Thandor Rust): an = ein Treffer bricht nie ein Buendnis. Mit einer anderen\nPartei gibt es Krieg nur, wenn du (oder die KI) sie ausdruecklich angreifst, nicht durch einen\nverirrten Schuss. Im Original erklaert schon ein Treffer den Krieg. Gilt fuer alle Parteien, auch die KI.\nNur im Einzelspiel."},
};

inline const ModSetting s_spielhilfen_bauen[] = {
    {"dicht_bauen","Deine Geb\xe4ude dicht bauen",ModKind::Switch,nullptr,"an","aus",
     "Dicht bauen (nur deine Gebaeude): an = deine Gebaeude, Tuerme und Mauern duerfen beim Bauen naeher\nan andere Gebaeude (3/4 des Abstands), sodass sie sich beruehren. Durchfahren koennen Einheiten dort\nnicht, sie fahren wie vorher drumherum. Die KI baut weiter mit dem alten Abstand. aus = wie im\nOriginal. Deine hohe Mauer laesst sich immer, auch mit aus, wie die anderen Mauern Stueck an Stueck\nbauen."},
    {"bau_abstand","Bauabstand in Prozent",ModKind::Choice,"50|55|60|65|70|75|80|85|90|95|100","75","75",
     "Bauabstand in Prozent (nur mit dicht_bauen = an, 50 bis 100): wie dicht deine Gebaeude stehen duerfen.\n100 = Abstand wie im Original, 75 = Standard, kleiner = noch dichter (Lager und Silos Sechseck an\nSechseck). Unter etwa 70 koennen sich grosse Gebaeude auf dem Bild leicht ueberschneiden."},
    {"boden_angleichen","Boden angleichen beim Bauen",ModKind::Switch,nullptr,"an","aus",
     "Boden angleichen: an = Gebaeude duerfen auf doppelt so unebenem Boden stehen (bis 1/2 statt 1/4\nEinheit Hoehenunterschied unter dem Gebaeude); beim Aufstellen wird der Boden darunter eingeebnet.\nSteilhaenge bleiben gesperrt. Gilt fuer dich und die KI. aus = wie im Original."},
    {"baumenue_alle","Baumen\xfc"": alle Ausf\xfc""hrungen",ModKind::Switch,nullptr,"an","aus",
     "Baumenue alle: an = im Baumenue stehen alle Ausfuehrungen nebeneinander (MK- und Zwillingskanonen-Turm,\nTaifun mit Ionenkanone und mit Radar, Gorilla MK). Im Original verschwindet die aeltere Ausfuehrung,\nsobald die neue erforscht ist. Fahrzeuge ohne Waffe verschwinden wie im Original, sobald es das\nFahrzeug mit Waffe gibt. Nur im Einzelspiel. an oder aus."},
    {"ausgleich","Ausgleich: deine Minen und Pumpen f\xf6""rdern mehr",ModKind::Switch,nullptr,"an","aus",
     "Ausgleich (seit 18n): jede der zwei Verbesserungen deiner Xenit-Mine und deiner Tritiumpumpe bringt\nmehr als im Original (Mine +12,5 %, Pumpe +25 % je Verbesserung), steigend mit der KI-Stufe:\nStufe 1 und 2 je +35 %, Stufe 3 und 4 je +50 %, Stufe 5 und 6 je +75 %, Stufe 7 je +100 %,\nStufe 8 je +150 %, ab Stufe 9 kein Ausgleich (wie im Original). Gilt nur\nfuer dich, nicht fuer die KI, und nur mit den Computergegnern dieser Ausgabe ab Stufe 1. Nur im\nEinzelspiel. an oder aus."},
};

inline const ModSetting s_spielhilfen_anzeigen[] = {
    {"schadensklappe","Schadensklappe",ModKind::Switch,nullptr,"an","aus",
     "Schadensklappe: an = die graue Platte unter dem THANDOR-Logo in der Seitenleiste faehrt nach unten,\nsolange der Mauszeiger mit dem Zielkreuz auf einer Einheit oder einem Gebaeude steht. Dahinter steht als\nText: Name und Panzerung des Ziels, der Schaden einer Salve deiner ausgewaehlten Einheiten gegen dieses\nZiel, der Schaden pro Sekunde und etwa wie lange das dauert. Bei Reparaturfahrzeugen auf einer eigenen\nbeschaedigten Einheit dasselbe mit der Reparatur. Ohne Ziel faehrt die Platte wieder hoch. Nur eine\nAnzeige, am Spiel aendert sie nichts. Die Platte gibt es nur, wenn das Fenster hoeher als 600 Zeilen\nist (bei UI-Groesse 2 hoeher als 1200). aus = wie im Original. Nur im Einzelspiel."},
    {"zielplatz","Zielplatz am Ende des Marsches",ModKind::Switch,nullptr,"an","aus",
     "Zielplatz (seit 18c): an = schickst du Einheiten irgendwohin, steht die Zielmarkierung am Platz, wo jede\nEinheit am Ende ankommen soll, nicht am Wegpunkt, den die Wegfindung gerade ansteuert (der wandert auf\nlangen Wegen Stueck fuer Stueck mit). Jede Einheit einer Gruppe bekommt ihren eigenen Platz am Ziel,\nauch wenn \"aufstellung\" aus ist. Nur im Einzelspiel. an oder aus."},
    {"auswahl_einheiten","Auswahlrahmen w\xe4hlt nur Einheiten",ModKind::Switch,nullptr,"an","aus",
     "Auswahlrahmen: an = ziehst du mit der Maus einen Rahmen auf, in dem Einheiten stehen, waehlt er nur die\nEinheiten. Mauern, Tuerme und andere Gebaeude darin bleiben weg. Im Original zaehlen sie mit, und weil\nhoechstens 32 ausgewaehlt sein koennen, blieben neben Mauern und Tuermen Einheiten zurueck, wenn du die\nGruppe losgeschickt hast. Stehen im Rahmen nur Gebaeude, waehlt er sie wie bisher. Nur im Einzelspiel. an oder aus."},
    {"karte_aufdecken","Karte aufdecken (kein Nebel)",ModKind::Switch,nullptr,"aus","aus",
     "Karte aufdecken: an = kein Nebel, du siehst die ganze Karte mit allen Einheiten und Gebaeuden, auch auf der\nMinikarte. Gilt im normalen Spiel, nicht nur beim Zuschauen. Strg+Alt+A schaltet es im laufenden Spiel\num. Nur die Anzeige: die KI merkt nichts davon, und bauen kannst du weiter nur, wo du schon erkundet hast.\nNach dem Ausschalten ist nur zu sehen, was du selbst erkundet hast. Nur im Einzelspiel. an oder aus."},
    {"zeitraffer","Zeitraffer bis x20 (Taste G)",ModKind::Switch,nullptr,"an","aus",
     "Zeitraffer: an = die Taste G macht das Spiel in Stufen schneller: x2, x3, x4, x5, x10 und x20. Alt+G,\nUmschalt+G oder AltGr+G macht es eine Stufe langsamer, Strg+G stellt sofort das normale Tempo ein. Anders\nals im Original rechnet das Spiel dabei mehr normale Schritte, nicht groessere: die KI plant, baut und\nfaehrt im Zeitraffer genauso oft wie bei normalem Tempo. Schafft der Rechner x10 oder x20 nicht, laeuft\nes so schnell wie moeglich. Nur im Einzelspiel. aus = wie im Original (hoechstens x5, groessere Schritte)."},
    {"kampagne_farbwahl","Partei und Farben bei Nimm 2 und Luke",ModKind::Switch,nullptr,"an","aus",
     "Kampagne Farbwahl: an = vor jeder Mission der Kampagnen Kyrrdon (Nimm 2) und Piraten (Luke) kommt die Seite\n\"Partei auswaehlen\": du waehlst, welche der zwei verbuendeten Parteien du fuehrst, und klickst die Farbe jeder\nPartei durch. Jede Farbe gibt es nur einmal. Die Wahl gilt fuer die naechsten Missionen, bis du das Spiel\nbeendest. Nicht auf der Gegenseite. Nur im Einzelspiel. aus = wie im Original."},
    {"friedensvertrag","Friedensvertrag im Diplomatie-Men\xfc""",ModKind::Switch,nullptr,"an","aus",
     "Friedensvertrag (seit 18d): an = im Diplomatie-Menue steht bei jeder Partei, deren Schonfrist noch\nlaeuft, ein graues Zeichen (zwei Dreiecke Spitze an Spitze) und daneben die Restzeit. Rechtsklick darauf beendet\nden Vertrag: die Schonfrist dieser einen Partei ist vorbei, die anderen behalten ihre. Linksklick\naendert die Beziehung wie bisher. Nur im Einzelspiel. an oder aus."},
    {"punkte_fenster","Punkte in einem kleinen Fenster",ModKind::Switch,nullptr,"an","aus",
     "Punkte-Fenster (aus Open Thandor Rust): an = die Punkte der Parteien (Taste O) stehen in einem kleinen\nFenster wie das Ziel, die Farben heller und die Schrift mit dunkler Kontur, damit auch dunkle Farben\n(Blau, Schwarz) gut lesbar sind. Waechst mit der Oberflaeche. aus = wie im Original."},
    {"maus_im_fenster","Maus im Fenster halten",ModKind::Switch,nullptr,"an","aus",
     "Maus im Fenster halten (aus Open Thandor Rust): an = spielst du im Fenster, bleibt der Mauszeiger in der\nSchlacht im Spielfenster, solange es vorn ist. So schiebt der Rand die Karte an allen vier Seiten, auch\nmit einem zweiten Monitor daneben. Frei im Spielmenue, in Pause, am Spielende und nach Alt+Tab. Im\nVollbild faengt das Spiel die Maus ohnehin. aus = wie im Original."},
    {"golrathen","Golrathen w\xe4hlbar",ModKind::Switch,nullptr,"an","aus",
     "Golrathen: an = die achte Partei laesst sich auf der Parteienseite immer auswaehlen. Im Original muss\nman dafuer jedes Mal Strg+F1 druecken. Nur im Einzelspiel. an oder aus."},
    {"flugzeug_alarm","Flugzeug-Alarm: Abstand in Sekunden",ModKind::Choice,"7|20|45|60|90|120|aus","60","7",
     "Flugzeug-Alarm: begrenzt Fliegeralarm-Sirene und Sprachmeldungen bei Flugzeugangriffen auf hoechstens\neine Meldung pro gewaehlter Sekundenanzahl (Standard 60 s statt alle 6,8 s wie im Original; aus = stumm\nfuer Luftangriffe). Bodenangriffe melden wie gewohnt."},
};

inline const ModSetting s_spielhilfen_gegenseite[] = {
    {"gegenseite","Partei",ModKind::Choice,"auto|2|3|4|5|6|7","auto","aus",
     "Gegenseite (Gruppe an): in einer Kampagnen-Mission spielst du nicht Ares, sondern eine Partei der\nGegner. Ares (und ein Verbuendeter von Ares) spielt der Computer. Du gewinnst, wenn Ares die Mission\nverliert und alle anderen Gegner keine Einheiten und Gebaeude mehr haben. Du verlierst, wenn Ares sein\nMissionsziel erreicht oder deine Partei nichts mehr hat. Waehrend der Schonfrist einer Partei kannst du\nihre Gebaeude nicht beschaedigen, nur ihre Fahrzeuge. Die Mission waehlst du wie sonst auf der\nKampagnenkarte; es gibt dafuer keinen Haken, danach geht es zurueck zur Missionswahl. Speichern geht.\nGruppe aus: du spielst Ares wie immer.\nPartei: auto = die Gegnerpartei mit den meisten Einheiten und Gebaeuden beim Start, 2 bis 7 = genau\ndiese Partei (hat sie in der Mission nichts oder gehoert sie zu Ares, gilt auto)."},
};

inline const ModSetting s_wegfindung_lead[] = {
    {"wegfindung","Welche Wegfindung",ModKind::Choice,"crankerer|jandrenator","jandrenator","aus",
     "Welche Wegfindung fahren die Einheiten (seit 18i):\n  crankerer   = die verbesserte Wegfindung von Crankerer aus Open Thandor 1.0.8 (die Schalter darunter\n                ruhen dann)\n  jandrenator = die eigene Wegfindung und Fahrt dieser Ausgabe mit den Schaltern darunter\nIst die Mod aus oder fehlt die Datei, gilt das Haekchen \"Verbesserte Wegfindung\" auf der Seite Erweitert."},
};

inline const ModGroup s_jdnr_groups[] = {
    {"fehler","Fehlerbehebungen","Zwei Fehler im Spielkern von Thandor.",true,s_jdnr_fehler,2},
    {"protokolle","Protokolle","Dateien im Ordner protokolle neben dem Spiel, fuer die Fehlersuche. Am Spiel aendern sie nichts.",true,s_jdnr_protokolle,3},
};

inline const ModGroup s_ki_groups[] = {
    {"verhalten","KI-Verhalten je Partei","Wie jede Partei ab Stufe 2 baut, forscht und angreift (unabhaengig von der Schwierigkeit).",true,s_ki_verhalten,8},
    {"angriff","Angriff","Wie die KI angreift und auf dich reagiert.",true,s_ki_angriff,8},
    {"angriffspause","Angriffspause je Stufe","Pause nachdem alle Wellen einer Gruppe gestartet sind.",true,s_ki_angriffspause,11},
    {"technik","Waffen und Technik","Was die KI baut, erforscht und foerdert.",true,s_ki_technik,9},
    {"basisbau","Basisbau","Wie die KI ihre Basis baut und schuetzt.",true,s_ki_basisbau,13},
    {"land","Land und Karte","Wo die KI bauen darf (Kartendatei ki-plaetze und Huegelketten).",true,s_ki_land,3},
};

inline const ModGroup s_wegfindung_groups[] = {
    {"wegsuche","Wegsuche","Wie der Weg geplant wird.",true,s_wegfindung_wegsuche,6},
    {"fahren","Fahren","Wie die Fahrzeuge fahren.",true,s_wegfindung_fahren,8},
    {"platz","Platz machen","Wer wem Platz macht und wo jede Einheit am Ziel steht.",true,s_wegfindung_platz,8},
    {"versuche","Versuche","Noch nicht fertig, darum ab Werk aus.",false,s_wegfindung_versuche,1},
};

inline const ModGroup s_gefecht_groups[] = {
    {"eigenbeschuss","Kein Eigenbeschuss","Schuesse treffen keine eigenen Einheiten. Gruppe aus = wie im Original.",true,s_gefecht_eigenbeschuss,1},
    {"zielwahl","Zielwahl","Welche Ziele Einheiten und Tuerme sich von selbst suchen.",true,s_gefecht_zielwahl,2},
    {"buendnis","B\xfc""ndnisse halten","Wann ein Treffer Krieg bedeutet.",true,s_gefecht_buendnis,1},
};

inline const ModGroup s_spielhilfen_groups[] = {
    {"bauen","Bauen und F\xf6""rdern","Bauhilfen fuer deine Gebaeude und mehr Foerderung deiner Minen und Pumpen.",true,s_spielhilfen_bauen,5},
    {"anzeigen","Anzeigen und Bedienung","Zusaetzliche Anzeigen und Bedienhilfen; die Spielregeln aendern sie nicht.",true,s_spielhilfen_anzeigen,11},
    {"gegenseite","Gegenseite","Kampagne als Gegner von Ares spielen (ab Werk aus).",false,s_spielhilfen_gegenseite,1},
};

inline const ModSetting s_sandkasten_vorrat[] = {
    {"alles_erforscht","Alles erforscht",ModKind::Switch,nullptr,"an","aus",
     "Alles erforscht: alle Forschungen der Karte sind fuer alle Parteien erforscht."},
    {"rohstoffe_unendlich","Xenit und Tritium unendlich",ModKind::Switch,nullptr,"an","aus",
     "Rohstoffe unendlich: Xenit und Tritium gehen nie aus."},
    {"energie_unendlich","Energie unendlich",ModKind::Switch,nullptr,"an","aus",
     "Energie unendlich: die Energie reicht immer."},
};
inline const ModSetting s_sandkasten_gegner[] = {
    {"ki_baut_nicht","Computergegner bauen nicht",ModKind::Switch,nullptr,"an","aus",
     "KI baut nicht: die Computergegner bauen, kaufen, forschen und greifen nicht an (Strg+Alt+L: ab da spielt\nsie wieder)."},
    {"frieden","Frieden: niemand schie\xdf""t",ModKind::Switch,nullptr,"an","aus",
     "Frieden: alle Parteien befreundet, niemand schiesst."},
};
inline const ModSetting s_sandkasten_sicht[] = {
    {"alles_sehen","Alles sehen (kein Nebel)",ModKind::Switch,nullptr,"an","aus",
     "Alles sehen: kein Nebel, die ganze Karte und alle Einheiten sind zu sehen."},
};
inline const ModGroup s_sandkasten_groups[] = {
    {"vorrat","Forschung und Vorrat","Was im Sandkasten von Anfang an da ist.",true,s_sandkasten_vorrat,3},
    {"gegner","Gegner","Was die Computergegner im Sandkasten tun.",true,s_sandkasten_gegner,2},
    {"sicht","Sicht","Was du im Sandkasten siehst.",true,s_sandkasten_sicht,1},
};

/* Jdnr (from Open Thandor Rust): the mod "grafik" - how the battle is drawn (platform/sdl3/gpu_renderer.cpp). Display
   only, also in network games; never with "Original Thandor"; Vulkan and DirectX 12 only. */
inline const ModSetting s_grafik_bild[] = {
    {"glaettung","Gl\xe4""ttung (doppelt so fein gezeichnet)",ModKind::Switch,nullptr,"an","aus",
     "Glaettung (aus Open Thandor Rust): an = die Schlacht wird in doppelter Breite und Hoehe gezeichnet und dann\nauf dein Bild verkleinert (4 Abtastungen je Bildpunkt). Kanten, Kanonenrohre, Zaeune und Baeume treppen\nund flimmern kaum noch. Braucht etwa viermal so viel Grafikleistung fuer die Schlacht. Nur mit Vulkan oder\nDirectX 12, nicht mit dem Software-Renderer. aus = wie im Original."},
    {"ultra_glaettung","Ultra-Gl\xe4""ttung (3-fach, starke GPU)",ModKind::Switch,nullptr,"aus","aus",
     "Ultra-Glaettung: an = zeichnet die Schlacht in dreifacher Breite und Hoehe (9 Abtastungen je Bildpunkt statt 4),\nwenn \"Glaettung\" aktiv ist. Maximale Kantenruhe, braucht eine schnelle Grafikkarte. Nur mit Vulkan oder DirectX 12."},
    {"konturen","Konturen 2.0 an Kanten & Spitzlicht",ModKind::Switch,nullptr,"an","aus",
     "Konturen 2.0: an = saubere 8-Richtungs-Tiefenkanten um Einheiten, Gebaeude, Baeume und Huegelgrate plus\ndezentes Sonnen-Spitzlicht (Rim-Light) auf den zugewandten Kanten. Nur auf dem Schlachtfeld und nur mit Vulkan\noder DirectX 12. aus = wie im Original."},
    {"texturfilter","Glatte Texturen",ModKind::Switch,nullptr,"an","aus",
     "Glatte Texturen (wie in Open Thandor Rust): an = die Bilder auf Boden, Einheiten und Gebaeuden werden weich\nzwischen ihren Bildpunkten ueberblendet und in der Ferne in kleineren Stufen gezeichnet (bis 16-fach anisotrop).\nDer Boden flimmert und griesselt beim Fahren der Kamera nicht mehr, nahe Flaechen zeigen keine Kloetzchen.\nNur mit Vulkan oder DirectX 12. aus = wie im Original (jeder Bildpunkt einzeln, hart)."},
    {"textur_relief","Textur-Relief, Sch\xe4""rfe & Metallglanz",ModKind::Switch,nullptr,"an","aus",
     "Textur-Relief & Schaerfe: an = feine prozedurale Mikro-Koernung und Relief-Beleuchtung fuer Boden und Haenge\nsowie kontrast-adaptive Texturschaerfung (CAS) und subtiler Metallglanz fuer Panzer, Tuerme und Gebaeude.\nOhne PCK-Aenderung, nur mit Vulkan oder DirectX 12. aus = glatt ohne Relief."},
    {"modelldetails","Volle Modelldetails in der Ferne",ModKind::Switch,nullptr,"an","aus",
     "Modelldetails (wie in Open Thandor Rust): Das Original zeichnet Einheiten und Gebaeude ab einer Entfernung\nmit groeberen Modellen (die Entfernung stellt der Detail-Regler der 3D-Einstellungen), Kanonenrohre und\nKanten gehen dabei verloren.\nan = immer das feine Modell, auch weit herausgezoomt. Nur das Bild; kostet etwas Tempo. aus = wie im Original."},
};

/* Jdnr (as the mod "Grafik" of Open Thandor Rust, "Boden" and "Umgebung"): what the SDL_GPU renderer changes in the
   picture of the ground, the water and the sky (gpu_renderer.cpp, "terrain tiles"; shaders/grafik_scene.hlsl). */
inline const ModSetting s_grafik_umgebung[] = {
    {"boden","Boden ohne Spiegelmuster",ModKind::Switch,nullptr,"an","aus",
     "Boden (wie in Open Thandor Rust): Das Original legt das Bodenbild auf jedes Dreieck der Karte gedreht und\ngespiegelt, darum sieht man ueberall dieselben Sterne und Sechsecke. an = der Boden wird durchgehend ueber die\nKarte gelegt, eine zweite gedrehte Lage blendet grossflaechig ein und sanfte Helligkeits- und Farbflecken\nnehmen das Kachelraster weg. Nur mit Vulkan oder DirectX 12. aus = wie im Original."},
    {"haenge","H\xe4""nge ohne verzogenes Bild",ModKind::Switch,nullptr,"an","aus",
     "Haenge (wie in Open Thandor Rust): Das Original legt das Bodenbild von oben auf die Karte, an steilen Haengen\nund Klippen wird es darum zu langen Streifen verzogen. an = steiler Boden nimmt das Bild auch von der Seite,\ndie Koernung bleibt ueberall gleich fein. Wirkt nur zusammen mit \"Boden ohne Spiegelmuster\". Nur mit\nVulkan oder DirectX 12. aus = verzogen wie im Original."},
    {"wasser","Wasser 2.0 (Wellen & Reflexion)",ModKind::Switch,nullptr,"an","aus",
     "Wasser 2.0: an = zwei driftende Wasserlagen plus feine Wellen-Normalen fuer lebendige Sonnen-Reflexionen,\nkraeftigere Tiefenwirkung und leichten Himmels-Schimmer. Nur mit Vulkan oder DirectX 12. aus = wie im Original."},
    {"himmel","Himmel am Kartenrand",ModKind::Switch,nullptr,"an","aus",
     "Himmel (wie in Open Thandor Rust): an = hinter dem Kartenrand liegt ein dunkles Abendblau statt Schwarz,\nund der Boden laeuft am Rand weich in diese Farbe aus. Unerforschtes Gebiet bleibt schwarz. Nur mit\nVulkan oder DirectX 12. aus = Schwarz wie im Original."},
};

/* Jdnr Grafik Ultra: contact shadows (SSAO), multi-pass weapon/explosion bloom, and filmic atmosphere. */
inline const ModSetting s_grafik_licht[] = {
    {"kontaktschatten","Kontaktschatten (SSAO)",ModKind::Switch,nullptr,"an","aus",
     "Kontaktschatten (SSAO): an = berechnet echte, weiche Umgebungsverdeckung aus der Tiefenkarte unter Panzern,\nTuermen, Mauern, Gebaeuden und Klippen (ohne Hang-Artefakte). Nur auf dem Schlachtfeld mit Vulkan oder DirectX 12."},
    {"bloom","Lichtschein (Bloom f\xfc""r Waffen & Feuer)",ModKind::Switch,nullptr,"an","aus",
     "Lichtschein (Bloom): an = helle Laser, Ionenstrahlen, Explosionen, Raketen, Kraftwerke und funkelnde Rohstoffe\nbekommen einen weichen Lichtschein ueber einen eigenen Bloom-Pass. Nur auf dem Schlachtfeld mit Vulkan oder DirectX 12."},
    {"atmosphaere","Atmosph\xe4""re & Filmic-Kontrast",ModKind::Switch,nullptr,"an","aus",
     "Atmosphaere & Kontrast: an = sehr dezenter Tiefennebel am fernen Horizont (schwarzer Kriegsnebel bleibt schwarz)\nsowie modernes Filmic-Tone-Mapping und sanfte Farbsaettigung. Nur auf dem Schlachtfeld mit Vulkan oder DirectX 12."},
};

inline const ModGroup s_grafik_groups[] = {
    {"bild","Bild der Schlacht","Wie fein und plastisch die Schlacht gezeichnet wird.",true,s_grafik_bild,6},
    {"umgebung","Umgebung","Boden, Haenge, Wasser und Himmel.",true,s_grafik_umgebung,4},
    {"licht","Licht, Schatten und Atmosph\xe4""re","Kontaktschatten, Waffen-Bloom und Kontrast.",true,s_grafik_licht,3},
};

/* Jdnr: the mod "diplomatie" (gameplay/ai/diplomacy.cpp); its films lie in mods\diplomatie\movieNNNN.flm. */
inline const ModSetting s_diplomatie_verhandeln[] = {
    {"ki_diplomatie","KI entscheidet mit Verstand",ModKind::Switch,nullptr,"an","aus",
     "KI-Diplomatie: an = die Computergegner wuerfeln Frieden und Buendnis nicht mehr aus. Sie vergleichen die\nStaerke (Xenit-Wert der Einheiten mal Zustand, Tuerme halb), zaehlen gemeinsame Feinde und merken sich,\nwer sie angegriffen oder beschenkt hat. Sie antworten nach wenigen Sekunden, nennen den Grund und bieten\nselbst Frieden oder ein Buendnis an. Rechtsklick auf das Zeichen lehnt ab oder kuendigt. Ab Stufe 7 macht die KI mit\ndir nie Frieden, der letzte Gegner auch nicht. Nur im Einzelspiel ab KI-Stufe 1. aus = Zufall wie im\nOriginal."},
    {"kapitulation","Kapitulation: Partei \xfc""bernehmen",ModKind::Switch,nullptr,"an","aus",
     "Kapitulation: an = eine Partei kurz vor dem Ende (kaum noch Kampfkraft und hoechstens ein Drittel ihrer\nGebaeude) ergibt sich dir. Linksklick auf ihr Zeichen im Diplomatiefenster uebernimmt Einheiten, Gebaeude,\nVorraete und Forschung, Rechtsklick lehnt ab. Auch ein treuer, viel schwaecherer Verbuendeter kann sich dir\nanschliessen. Nicht ab Stufe 7 und nicht auf Karten, die Buendnisse festlegen (die meisten Missionen).\nNur im Einzelspiel ab KI-Stufe 1. an oder aus."},
    {"verrat","Verrat: Parteien lassen sich bestechen",ModKind::Switch,nullptr,"an","aus",
     "Verrat: an = eine Gegnerpartei kann deinem Partner Xenit bieten, damit er dich verlaesst. Du wirst 60\nSekunden vorher gewarnt und kannst mit Alt+Klick auf sein Zeichen genauso viel bieten (braucht\nrohstoffe_schenken = an). Du kannst das auch: Alt+Umschalt+Klick auf eine Partei nennt den Preis, damit sie\nmit deinem Feind bricht, ein zweiter Klick zahlt. Wer dir sehr zugetan ist, laesst sich nicht kaufen. Nur im\nEinzelspiel ab KI-Stufe 1. an oder aus."},
};
inline const ModSetting s_diplomatie_beistand[] = {
    {"verbuendete_helfen","Verb\xfcndete helfen im Kampf",ModKind::Switch,nullptr,"an","aus",
     "Verbuendete helfen: an = werden Gebaeude eines Verbuendeten angegriffen, schickt die KI bis zu einem Drittel\nihrer Kampfeinheiten (hoechstens 10), solange ihre eigene Basis ruhig ist. Umschalt+Klick auf einen Gegner im\nDiplomatiefenster: alle deine Verbuendeten greifen ihn an, noch einmal hebt es auf. Nur im Einzelspiel ab\nKI-Stufe 1. an oder aus."},
    {"rohstoffe_schenken","Rohstoffe schenken und fordern",ModKind::Switch,nullptr,"an","aus",
     "Rohstoffe schenken: an = Alt+Klick auf das Zeichen einer Partei schenkt ihr 500 Xenit, Alt+Rechtsklick 500\nTritium. Das merkt sie sich. Umschalt+Rechtsklick bittet einen Verbuendeten um Rohstoffe, er gibt nur, wenn\ner genug hat. Reicht es nicht ganz fuer den Frieden, nennt die KI einen Preis, Alt+Klick zahlt ihn. Nur im\nEinzelspiel ab KI-Stufe 1. an oder aus."},
};
inline const ModSetting s_diplomatie_meldungen[] = {
    {"diplomatie_filme","Gesprochene Meldungen mit Bild",ModKind::Switch,nullptr,"an","aus",
     "Gesprochene Meldungen: an = lehnt eine Partei ab, nimmt sie an, bietet sie Frieden oder ein Buendnis an,\nkapituliert sie oder kuendigt sie dein Buendnis, laeuft dazu ein kleiner Film mit Sprache rechts im\nMeldungsfenster (Ordner mods\\diplomatie, movie1000.flm bis movie1055.flm). Fehlt ein Film, bleibt es beim\nText. aus = nur Text und die Meldungen des Originals."},
};
inline const ModGroup s_diplomatie_groups[] = {
    {"verhandeln","Verhandeln und Verrat","Frieden, Buendnis, Kapitulation und Verrat.",true,s_diplomatie_verhandeln,3},
    {"beistand","Verb\xfcndete und Rohstoffe","Was Verbuendete fuereinander tun.",true,s_diplomatie_beistand,2},
    {"meldungen","Meldungen","Wie die Parteien mit dir reden.",true,s_diplomatie_meldungen,1},
};

inline const ModEntry MODS[] = {
    {"jdnr",nullptr,"Jdnr (Hauptmod)","Die Hauptmod von Jandrenator: ohne sie gibt es keine der anderen Mods und keine KI-Ausgabe, das Spiel\nlaeuft dann wie Open Thandor 1.0.8. Sie bringt den Knopf \"Jdnr\" in die Optionen, die Behebung zweier\nFehler im Spielkern und die Protokolle. Uebergangsweise, bis Open Thandor selbst Mods einbinden kann.",
     true,true,nullptr,0,s_jdnr_groups,2},
    {"ki","ki.ini","Computergegner",nullptr,false,true,nullptr,0,s_ki_groups,6},
    {"wegfindung",nullptr,"Wegfindung und Fahrt","Eigene Wegfindung und Fahrt (seit 17t). Gilt fuer alle Fahrzeuge, deine und die der KI, auf jeder Stufe,\nnur im Einzelspiel und nie mit \"Original Thandor\". Jeder Teil laesst sich einzeln abschalten.",
     true,true,s_wegfindung_lead,1,s_wegfindung_groups,4},
    {"gefecht",nullptr,"Gefecht","Gefecht (seit 18k, frueher die Mods Kein Eigenbeschuss und Spielregeln): wie Einheiten und Tuerme\nkaempfen. Gilt fuer alle Parteien, auch die KI, nur im Einzelspiel.",
     true,true,nullptr,0,s_gefecht_groups,3},
    {"spielhilfen",nullptr,"Spielhilfen","Spielhilfen (seit 18k, frueher die Mods Bauhilfen, Schadensklappe, Zielplatz, Friedensvertrag und\nGegenseite, dazu Golrathen aus den Spielregeln). Nur im Einzelspiel.",
     true,true,nullptr,0,s_spielhilfen_groups,3},
    {"sandkasten",nullptr,"Sandkasten","Sandkasten (seit 18l eine Mod, vorher ein eigenes Testpaket mit sandkasten.ini): freies Bauen, z. B. um\nBasen von Hand zu bauen und zu zeigen, wie die KI sie bauen koennte. aktiv = an: jedes Spiel allein gegen den\nComputer ist ein Sandkasten; aktiv = aus (ab Werk): normales Spiel. Nie im Netzwerk, nie mit \"Original Thandor\".\nStrg+Alt+P: du spielst die naechste Partei (B springt zu ihrem Hauptquartier). Strg+Alt+L: ab da spielt die\nKI weiter (Frieden und unendliche Rohstoffe enden, Forschung bleibt). Strg+Alt+K oder Speichern im Spielmenue:\nKartenabbild (sandkasten_<karte>_<n>.txt und .bmp im Ordner kartenabbilder). Ein Sandkasten-Spiel laesst sich\nnicht speichern, und eine gewonnene Mission bekommt keinen Haken auf der Kampagnenkarte.",
     true,false,nullptr,0,s_sandkasten_groups,3},
    {"grafik",nullptr,"Grafik","Grafik (aus Open Thandor Rust + Grafik Ultra): wie die Schlacht gezeichnet wird. Nur eine Anzeige, am Spiel aendert sie\nnichts; sie gilt darum auch im Netzwerkspiel. Nur mit dem Renderer Vulkan oder DirectX 12, nie mit\n\"Original Thandor\".",
     true,true,nullptr,0,s_grafik_groups,3},
    {"diplomatie",nullptr,"Diplomatie","Diplomatie: die Computergegner verhandeln mit Verstand, helfen Verbuendeten, lassen sich bestechen und\nkapitulieren. Bedient wird sie im Diplomatiefenster. Nur im Einzelspiel ab KI-Stufe 1 und nicht auf Karten mit\nfesten Buendnissen (die meisten Missionen), nie mit \"Original Thandor\".",
     true,true,nullptr,0,s_diplomatie_groups,3},
};

inline constexpr int MOD_COUNT = (int)(sizeof MODS / sizeof MODS[0]);

/* v18l: the sandbox (gameplay/sandbox) is a mod; "aktiv" turns it on, ab Werk aus. */
inline constexpr int MOD_SANDKASTEN = 5;

/* Jdnr (from Open Thandor Rust): the mod "grafik" (mods\grafik.ini, aktiv ab Werk an). */
inline constexpr int MOD_GRAFIK = 6;

/* The main mod (Hauptmod): MODS[0]. Without it (file missing or aktiv = aus) every other mod and the computer
   opponents of ki.ini rest, and the game runs as Open Thandor 1.0.8. */
inline constexpr int MOD_JDNR = 0;
/* v18k: the computer opponents' groups (the KI modules up to 18j), in ki.ini */
inline constexpr int MOD_KI = 1;

/* The computer opponents' own keys in ki.ini (their values: KI_BASE_TEXT); not in any group. */
inline const char *const KI_KEYS[] = {"stufe","reparaturen","schonfrist_minuten","zuschauen","zuschauen_alles",
                                      "zusammenschluss","forschung_teilen"};

/* v18k: the files of 18h..18j that are gone; the game moves their values once into the new files. */
inline const char *const LEGACY_IDS[] = {"ki-module","schadensklappe","friedensvertrag","zielplatz","eigenbeschuss",
                                         "gegenseite","bauen","spielregeln"};
inline constexpr int LEGACY_COUNT = (int)(sizeof LEGACY_IDS / sizeof LEGACY_IDS[0]);

inline std::string GroupKey(const ModGroup &group) { return std::string("gruppe_") + group.id; }

/* The setting of a key: its mod, its group (-1: above the groups), its index there; nullptr for none. */
inline const ModSetting *FindSetting(const char *key,int *outMod = nullptr,int *outGroup = nullptr,int *outIndex = nullptr)
{
  const std::string wanted = key;
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    const ModEntry &entry = MODS[mod];
    for (int setting = 0; setting < entry.settingCount; setting++) {
      if (wanted == entry.settings[setting].key) {
        if (outMod != nullptr) *outMod = mod;
        if (outGroup != nullptr) *outGroup = -1;
        if (outIndex != nullptr) *outIndex = setting;
        return &entry.settings[setting];
      }
    }
    for (int group = 0; group < entry.groupCount; group++) {
      for (int setting = 0; setting < entry.groups[group].settingCount; setting++) {
        if (wanted == entry.groups[group].settings[setting].key) {
          if (outMod != nullptr) *outMod = mod;
          if (outGroup != nullptr) *outGroup = group;
          if (outIndex != nullptr) *outIndex = setting;
          return &entry.groups[group].settings[setting];
        }
      }
    }
  }
  return nullptr;
}

/* The group whose switch is key ("gruppe_<id>"): its index, and its mod; -1 for none. */
inline int FindGroupKey(const char *key,int *outMod = nullptr)
{
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    for (int group = 0; group < MODS[mod].groupCount; group++) {
      if (GroupKey(MODS[mod].groups[group]) == key) {
        if (outMod != nullptr) *outMod = mod;
        return group;
      }
    }
  }
  return -1;
}

/* The mod (index) a key belongs to, as a setting or a group switch; -1 for none. */
inline int ModOfKey(const char *key)
{
  int mod = -1;
  if (FindSetting(key,&mod) != nullptr) return mod;
  if (FindGroupKey(key,&mod) >= 0) return mod;
  return -1;
}

inline int ModById(const char *id)
{
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    if (std::string(MODS[mod].id) == id) return mod;
  }
  return -1;
}

/* "# " before every line of a comment, CRLF line ends. */
inline void AppendComment(std::string &out,const char *comment)
{
  if (comment == nullptr) return;
  out += "# ";
  for (const char *cursor = comment; *cursor != 0; cursor++) {
    if (*cursor == '\n') out += "\r\n# ";
    else out += *cursor;
  }
  out += "\r\n";
}

inline void AppendSetting(std::string &text,const ModSetting &row)
{
  text += "\r\n";
  AppendComment(text,row.comment);
  text += row.key;
  text += " = ";
  text += row.defaultValue;
  text += "\r\n";
}

/* The text of a fresh mods\<id>.ini (ki.ini: KI_BASE_TEXT and the groups). */
inline std::string DefaultText(const ModEntry &mod)
{
  std::string text;
  if (mod.file != nullptr) {
    text += KI_BASE_TEXT;
  }
  else {
    text += "# Open Thandor KI-Ausgabe - Mod: ";
    text += mod.title;
    text += "\r\n# Liegt diese Datei im Ordner mods neben dem Spiel, steht die Mod im Spiel unter Optionen -> Jdnr.\r\n"
            "# Ohne diese Datei gibt es die Mod nicht (alles wie im Original). Jede Mod braucht die Hauptmod jdnr.ini.\r\n"
            "# Die Schalter stehen in Gruppen: gruppe_... = aus schaltet die ganze Gruppe ab (wie im Original).\r\n"
            "# Aendern im Spiel oder hier.\r\n";
    if (mod.intro != nullptr) {
      text += "#\r\n";
      AppendComment(text,mod.intro);
    }
    text += "\r\n# aktiv: an = die Mod wirkt, aus = sie ist da, wirkt aber nicht.\r\n";
    text += "aktiv = ";
    text += mod.defaultActive ? "an" : "aus";
    text += "\r\n";
  }
  for (int setting = 0; setting < mod.settingCount; setting++) AppendSetting(text,mod.settings[setting]);
  for (int group = 0; group < mod.groupCount; group++) {
    const ModGroup &row = mod.groups[group];
    text += "\r\n\r\n# ==================== Gruppe: ";
    for (const char *cursor = row.label; *cursor != 0; cursor++) {
      /* the file stays ASCII */
      const unsigned char c = (unsigned char)*cursor;
      if (c == 0xe4) text += "ae";
      else if (c == 0xf6) text += "oe";
      else if (c == 0xfc) text += "ue";
      else if (c == 0xdf) text += "ss";
      else text += *cursor;
    }
    text += " ====================\r\n";
    AppendComment(text,row.comment);
    text += "# ";
    text += GroupKey(row);
    text += ": an = die Schalter dieser Gruppe gelten, aus = die ganze Gruppe wie im Original,\r\n# weg = aus und im Spiel nicht angeboten.\r\n";
    text += GroupKey(row);
    text += " = ";
    text += row.defaultActive ? "an" : "aus";
    text += "\r\n";
    for (int setting = 0; setting < row.settingCount; setting++) AppendSetting(text,row.settings[setting]);
  }
  return text;
}

/* v18l: a Latin-1 label as ASCII (ae, oe, ue, ss) for the text files */
inline std::string AsciiText(const char *text)
{
  std::string out;
  for (const char *cursor = text; cursor != nullptr && *cursor != 0; cursor++) {
    const unsigned char c = (unsigned char)*cursor;
    if (c == 0xe4) out += "ae";
    else if (c == 0xf6) out += "oe";
    else if (c == 0xfc) out += "ue";
    else if (c == 0xc4) out += "Ae";
    else if (c == 0xd6) out += "Oe";
    else if (c == 0xdc) out += "Ue";
    else if (c == 0xdf) out += "ss";
    else out += *cursor;
  }
  return out;
}

/* comment lines, each indented */
inline void AppendIndented(std::string &out,const char *text,const char *indent)
{
  if (text == nullptr) return;
  out += indent;
  for (const char *cursor = text; *cursor != 0; cursor++) {
    if (*cursor == '\n') {
      out += "\r\n";
      out += indent;
    }
    else {
      out += *cursor;
    }
  }
  out += "\r\n";
}

inline void AppendExplainedSetting(std::string &out,const ModSetting &row)
{
  out += "\r\n    ";
  out += AsciiText(row.label);
  out += "   [";
  out += row.key;
  if (row.kind == ModKind::Choice) {
    out += ": ";
    out += row.choices;
  }
  out += ", ab Werk ";
  out += row.defaultValue;
  out += "]\r\n";
  AppendIndented(out,row.comment,"      ");
}

/* v18l (the user's wish of 30.11.2026 night): every switch explained in one text file (Jdnr-Erklaerungen.txt), as
   the computer opponents' settings have no file with comments any more. */
inline std::string ExplanationText()
{
  std::string out;
  out += "JDNR - WAS JEDER SCHALTER TUT\r\n"
         "=============================\r\n"
         "\r\n"
         "Alles stellst du im Spiel ein: Optionen -> Jdnr. Dort stehen die Hauptmod, die Computergegner und die\r\n"
         "Mods. Klick auf einen Namen oeffnet die Seite, Klick auf an/aus schaltet. Jede Mod hat Gruppen: eine\r\n"
         "Gruppe aus = alles darin wie im Original; wer will, oeffnet die Gruppe und stellt einzeln ein.\r\n"
         "Die Werte gelten ab dem naechsten Spiel, nur im Spiel allein gegen den Computer. Steht auf der Seite\r\n"
         "Erweitert \"Original Thandor\" an, ist alles aus. In [eckigen Klammern]: der Name in der Datei, die\r\n"
         "moeglichen Werte und der Wert ab Werk.\r\n";
  int number = 1;
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    const ModEntry &entry = MODS[mod];
    out += "\r\n\r\n";
    const std::string title = std::to_string(number++) + ". " + AsciiText(entry.title);
    out += title + "\r\n";
    out += std::string(title.size(),'-') + "\r\n";
    if (entry.file != nullptr) {
      out += "Gespeichert in thandor.ini, Abschnitt [ki]. Nur in der eigenen Ausgabe (nicht in den Mods von GitHub).\r\n";
      /* the explanations of ki.ini's own keys: its comments, each key after its lines */
      const std::string base = KI_BASE_TEXT;
      size_t lineBegin = 0;
      bool head = true;
      while (lineBegin < base.size()) {
        size_t lineEnd = base.find('\n',lineBegin);
        if (lineEnd == std::string::npos) lineEnd = base.size();
        std::string line = base.substr(lineBegin,lineEnd - lineBegin);
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        lineBegin = lineEnd + 1;
        if (head) {
          /* the file's own head (how the file is used) is not needed here */
          if (line.empty()) head = false;
          continue;
        }
        if (line.empty()) {
          out += "\r\n";
        }
        else if (line[0] == '#') {
          out += "  " + (line.size() > 2 ? line.substr(2) : std::string()) + "\r\n";
        }
        else {
          const size_t equals = line.find('=');
          std::string key = line.substr(0,equals);
          while (!key.empty() && key[key.size() - 1] == ' ') key.erase(key.size() - 1);
          std::string value = equals == std::string::npos ? std::string() : line.substr(equals + 1);
          while (!value.empty() && value[0] == ' ') value.erase(0,1);
          out += "    [" + key + ", ab Werk " + value + "]\r\n";
        }
      }
    }
    else {
      out += std::string("Datei mods\\") + entry.id + ".ini. Ohne die Datei gibt es die Mod nicht. ";
      out += entry.defaultActive ? "Ab Werk an.\r\n" : "Ab Werk aus.\r\n";
      if (entry.intro != nullptr) {
        out += "\r\n";
        AppendIndented(out,entry.intro,"  ");
      }
    }
    for (int setting = 0; setting < entry.settingCount; setting++) AppendExplainedSetting(out,entry.settings[setting]);
    for (int group = 0; group < entry.groupCount; group++) {
      const ModGroup &row = entry.groups[group];
      out += "\r\n  Gruppe \"" + AsciiText(row.label) + "\"   [" + GroupKey(row) + ", ab Werk " +
             (row.defaultActive ? "an" : "aus") + "]\r\n";
      AppendIndented(out,row.comment,"    ");
      for (int setting = 0; setting < row.settingCount; setting++) AppendExplainedSetting(out,row.settings[setting]);
    }
  }
  return out;
}

} // namespace ModCatalog

#endif /* THANDOR_GAMEPLAY_AI_MOD_CATALOG_H */
