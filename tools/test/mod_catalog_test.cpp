// v18h: tests the mod table and the mod values (include/thandor/gameplay/ai/mod_catalog.h, mod_settings_core.h).
// v18k: four mods and ki.ini with groups, the move from the files of 18h..18j and from ki.ini up to 18g.
// Build: g++ -O2 -std=c++17 -I include tools/test/mod_catalog_test.cpp -o mod_catalog_test

#include <thandor/gameplay/ai/mod_settings_core.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

using namespace ModCatalog;
using namespace ModSettingsCore;

static int s_failed = 0;

static void Expect(const std::string &name,bool ok)
{
  std::printf("%-78s %s\n",name.c_str(),ok ? "ok" : "FEHLER");
  if (!ok) s_failed++;
}

static std::string Value(const std::vector<std::pair<std::string,std::string>> &values,const char *key)
{
  for (const auto &value : values) if (value.first == key) return value.second;
  return "?";
}

static std::string Get(const std::string &text,const char *key)
{
  std::string value;
  return GetValue(text,key,&value) ? value : std::string("?");
}

static int Legacy(const char *id)
{
  for (int legacy = 0; legacy < LEGACY_COUNT; legacy++) if (!std::strcmp(LEGACY_IDS[legacy],id)) return legacy;
  return -1;
}

static std::vector<std::pair<std::string,std::string>> AllOf(const std::vector<std::string> &texts,
                                                             const std::vector<bool> &present)
{
  std::vector<const std::string *> files(MOD_COUNT,nullptr);
  for (int mod = 0; mod < MOD_COUNT; mod++) if (present[mod]) files[mod] = &texts[mod];
  return EffectiveValuesAll(files);
}

int main()
{
  /* every key of the ki.ini of 18g has exactly one home: ki.ini's own keys or one mod/group */
  const char *oldKeys[] = {"stufe","reparaturen","schonfrist_minuten","friedensvertrag","eigenbeschuss","protokoll",
      "zuschauen","zuschauen_alles","gegenseite","ausweichen","ausweichen_verbuendete","linien","hintereinander",
      "nicht_wegschieben","zuruecksetzen","kurven","warten","ankommen","gleiter","astar","regionen","vorausschau",
      "ausweichen_fahrend","aufstellung","zielplatz","aufzeichnung","wellen","dicht_bauen","bau_abstand",
      "tuerme_nur_einheiten","zielwahl","schadensklappe","mauern_oeffnen","mauer_tempofix","tritium_tempofix",
      "boden_angleichen","flugzeuge","spezial_labor","laserspulen","radar","reparaturfahrzeuge","mauern",
      "tuerme_erneuern","panzerbonus","kartendatei","huegelketten","energie","sammelplatz","mauergrenze",
      "bauplatz_streng","nur_gesehenes","kaufliste","alarm_sofort","abstand","wege_teilen","golrathen",
      "baumenue_alle","wege_protokoll","zusammenschluss","forschung_teilen"};
  int homeless = 0;
  int twice = 0;
  for (const char *key : oldKeys) {
    int homes = ModOfKey(key) >= 0 ? 1 : 0;
    for (const char *kiKey : KI_KEYS) if (!std::strcmp(kiKey,key)) homes++;
    if (homes == 0) { homeless++; std::printf("  ohne Platz: %s\n",key); }
    if (homes > 1) { twice++; std::printf("  doppelt: %s\n",key); }
  }
  Expect("alle 60 Schluessel von 18g haben genau einen Platz",homeless == 0 && twice == 0);

  /* the table */
  std::set<std::string> keys;
  bool unique = true;
  bool choicesOk = true;
  int settingTotal = 0;
  int groupTotal = 0;
  auto check = [&](const ModSetting &row) {
    settingTotal++;
    if (!keys.insert(row.key).second) unique = false;
    if (row.kind == ModKind::Choice) {
      const std::string choices = std::string("|") + row.choices + "|";
      if (choices.find(std::string("|") + row.defaultValue + "|") == std::string::npos) choicesOk = false;
    }
  };
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    for (int setting = 0; setting < MODS[mod].settingCount; setting++) check(MODS[mod].settings[setting]);
    for (int group = 0; group < MODS[mod].groupCount; group++) {
      groupTotal++;
      if (!keys.insert(GroupKey(MODS[mod].groups[group])).second) unique = false;
      for (int setting = 0; setting < MODS[mod].groups[group].settingCount; setting++) {
        check(MODS[mod].groups[group].settings[setting]);
      }
    }
  }
  Expect("Schluessel und Gruppenschalter einmalig",unique);
  Expect("Standardwerte stehen in der Auswahl",choicesOk);
  Expect("8 Eintraege: jdnr, ki, wegfindung, gefecht, spielhilfen, sandkasten, grafik, diplomatie",
         MOD_COUNT == 8 && ModById("jdnr") == MOD_JDNR && ModById("ki") == MOD_KI && ModById("wegfindung") == 2 &&
         ModById("gefecht") == 3 && ModById("spielhilfen") == 4 && ModById("sandkasten") == MOD_SANDKASTEN &&
         ModById("grafik") == MOD_GRAFIK && ModById("diplomatie") == 7);
  Expect("119 Einzelschalter in 26 Gruppen (18n: +11, 18o: +2, Jdnr: mauern_umfahren, mauern_durchfahrt, auswahl_einheiten, kampagne_farbwahl, karte_aufdecken, zeitraffer, kolonne, buendnis_halten, punkte_fenster, maus_im_fenster, glaettung, konturen, texturfilter, modelldetails, boden, haenge, wasser, himmel, ultra_glaettung, textur_relief, kontaktschatten, bloom, atmosphaere, 6 der Mod diplomatie, stroemungsfeld, max_fahrzeuge, 11 Angriffspausen, flugzeug_alarm; wieder da: kaufliste, ankommen, ausweichen_fahrend)",settingTotal == 119 && groupTotal == 26);
  bool grafikOff = MODS[MOD_GRAFIK].defaultActive && MODS[MOD_GRAFIK].hasSwitch;
  for (const char *key : {"glaettung","konturen","texturfilter","modelldetails","boden","haenge","wasser","himmel"}) {
    grafikOff = grafikOff && FindSetting(key) != nullptr && std::string(FindSetting(key)->offValue) == "aus" &&
                std::string(FindSetting(key)->defaultValue) == "an" && ModOfKey(key) == MOD_GRAFIK;
  }
  Expect("Grafik ab Werk an, alle acht Schalter ohne Datei aus, in der Datei an",grafikOff);
  Expect("Sandkasten ab Werk aus",!MODS[MOD_SANDKASTEN].defaultActive && MODS[MOD_SANDKASTEN].hasSwitch);
  Expect("nur ki.ini liegt nicht im Ordner mods",MODS[MOD_KI].file != nullptr && !MODS[MOD_KI].hasSwitch &&
         MODS[MOD_JDNR].file == nullptr);
  Expect("Aufzeichnung ab Werk aus",FindSetting("aufzeichnung")->defaultValue == std::string("aus"));
  Expect("Eigenbeschuss: eigene|verbuendete, aus = Original (an)",
         FindSetting("eigenbeschuss")->choices == std::string("eigene|verbuendete") &&
         FindSetting("eigenbeschuss")->offValue == std::string("an"));
  int mod = -1;
  int group = -1;
  FindSetting("wege_teilen",&mod,&group);
  Expect("wege_teilen in der KI (Angriff)",mod == MOD_KI && MODS[mod].groups[group].id == std::string("angriff"));
  FindSetting("mauern_oeffnen",&mod,&group);
  Expect("mauern_oeffnen in der Wegfindung (Platz machen)",mod == 2 && MODS[mod].groups[group].id == std::string("platz"));
  FindSetting("golrathen",&mod,&group);
  Expect("golrathen in Spielhilfen (Anzeigen)",mod == 4 && MODS[mod].groups[group].id == std::string("anzeigen"));
  Expect("Gruppe Gegenseite und Versuche ab Werk aus",
         !MODS[4].groups[FindGroupKey("gruppe_gegenseite")].defaultActive &&
         !MODS[2].groups[FindGroupKey("gruppe_versuche")].defaultActive);

  /* fresh files */
  std::vector<std::string> fresh(MOD_COUNT);
  std::vector<bool> all(MOD_COUNT,true);
  for (int each = 0; each < MOD_COUNT; each++) fresh[each] = DefaultText(MODS[each]);
  {
    const auto values = AllOf(fresh,all);
    Expect("frisch: Zielwahl an, Eigenbeschuss eigene, Gegenseite aus",
           Value(values,"zielwahl") == "an" && Value(values,"eigenbeschuss") == "eigene" && Value(values,"gegenseite") == "aus");
    Expect("frisch: Abstand aus (Gruppe Versuche aus), Kurven an",
           Value(values,"abstand") == "aus" && Value(values,"kurven") == "an");
    Expect("frisch: Flugzeuge an (ki.ini da), Aufzeichnung aus",
           Value(values,"flugzeuge") == "an" && Value(values,"aufzeichnung") == "aus");
    bool layout = true;
    for (int each = 0; each < MOD_COUNT; each++) layout = layout && !OldLayout(each,fresh[each]);
    Expect("frische Dateien haben das neue Format",layout && !KiIniHasModKeys(fresh[MOD_KI]));
    Expect("ki.ini frisch: alle 7 eigenen Schluessel",Get(fresh[MOD_KI],"stufe") == "0" &&
           Get(fresh[MOD_KI],"forschung_teilen") == "an" && Get(fresh[MOD_KI],"gruppe_technik") == "an");
  }
  {
    const auto values = AllOf(fresh,all);
    std::vector<std::string> texts = fresh;
    SetValue(texts[MOD_SANDKASTEN],"aktiv","an");
    SetValue(texts[MOD_SANDKASTEN],"gruppe_gegner","aus");
    const auto on = AllOf(texts,all);
    Expect("Sandkasten: frisch alles aus; an mit Gruppe Gegner aus: erforscht an, Frieden aus",
           Value(values,"alles_erforscht") == "aus" && Value(on,"alles_erforscht") == "an" &&
           Value(on,"frieden") == "aus" && Value(on,"ki_baut_nicht") == "aus" && Value(on,"alles_sehen") == "an");
  }
  {
    std::vector<std::string> texts = fresh;
    SetValue(texts[4],"gruppe_gegenseite","weg");
    SetValue(texts[4],"gegenseite","3");
    const auto values = AllOf(texts,all);
    Expect("gruppe_gegenseite = weg: Gegenseite aus",Value(values,"gegenseite") == "aus");
  }
  {
    std::vector<std::string> texts = fresh;
    SetValue(texts[4],"gruppe_bauen","aus");
    SetValue(texts[4],"bau_abstand","80");
    const auto values = AllOf(texts,all);
    Expect("Gruppe Bauen aus: dicht_bauen aus, Bauabstand 75, Schadensklappe bleibt an",
           Value(values,"dicht_bauen") == "aus" && Value(values,"bau_abstand") == "75" &&
           Value(values,"schadensklappe") == "an");
  }
  {
    std::vector<std::string> texts = fresh;
    SetValue(texts[3],"aktiv","aus");
    const auto values = AllOf(texts,all);
    Expect("Mod Gefecht aus: Eigenbeschuss wie Original (an), Zielwahl aus",
           Value(values,"eigenbeschuss") == "an" && Value(values,"zielwahl") == "aus");
  }
  {
    std::vector<std::string> texts = fresh;
    SetValue(texts[2],"wegfindung","crankerer");
    const auto values = AllOf(texts,all);
    Expect("Crankerer: alle Gruppen der Wegfindung ruhen",Value(values,"wegfindung") == "crankerer" &&
           Value(values,"kurven") == "aus" && Value(values,"ausweichen") == "aus" && Value(values,"mauern_oeffnen") == "aus");
  }
  {
    std::vector<bool> present = all;
    present[MOD_JDNR] = false;
    const auto values = AllOf(fresh,present);
    Expect("ohne Hauptmod: alles aus, auch die Gruppen der KI",
           Value(values,"zielwahl") == "aus" && Value(values,"flugzeuge") == "aus" && Value(values,"kurven") == "aus" &&
           Value(values,"eigenbeschuss") == "an");
    present = all;
    present[MOD_KI] = false;
    const auto noKi = AllOf(fresh,present);
    Expect("ohne ki.ini: KI-Gruppen aus, Mods an",Value(noKi,"flugzeuge") == "aus" && Value(noKi,"zielwahl") == "an");
  }

  /* the move from 18h..18j */
  const std::string kiOld = "stufe = 4\r\nreparaturen = an\r\nschonfrist_minuten = -1\r\nzuschauen = aus\r\n"
                            "zuschauen_alles = an\r\nzusammenschluss = aus\r\nforschung_teilen = an\r\n";
  {
    FileSet files;
    files.present[MOD_KI] = true;
    files.text[MOD_KI] = kiOld;
    files.present[MOD_JDNR] = true;
    files.text[MOD_JDNR] = "aktiv = an\r\nmauer_tempofix = an\r\ntritium_tempofix = an\r\nprotokoll = an\r\naufzeichnung = an\r\n"
                           "wege_protokoll = aus\r\n";
    files.present[2] = true;
    files.text[2] = "aktiv = an\r\nwegfindung = crankerer\r\nkurven = aus\r\nabstand = an\r\nwege_teilen = an\r\n";
    auto legacy = [&](const char *id,const char *text) {
      files.legacyPresent[Legacy(id)] = true;
      files.legacyText[Legacy(id)] = text;
    };
    legacy("ki-module","aktiv = an\r\nflugzeuge = aus\r\n");
    legacy("schadensklappe","aktiv = aus\r\n");
    legacy("friedensvertrag","aktiv = an\r\n");
    legacy("eigenbeschuss","aktiv = an\r\neigenbeschuss = verbuendete\r\n");
    legacy("gegenseite","aktiv = aus\r\ngegenseite = auto\r\n");
    legacy("bauen","aktiv = an\r\nbau_abstand = 80\r\n");
    legacy("spielregeln","aktiv = an\r\ngolrathen = aus\r\n");
    Expect("18j-Dateien: Umzug noetig",NeedsMigration(files));
    std::vector<bool> changed;
    Expect("18j-Dateien: Umzug laeuft",Migrate(files,changed));
    Expect("ki.ini: Stufe 4, Gruppen an, Flugzeuge aus, wege_teilen an",
           Get(files.text[MOD_KI],"stufe") == "4" && Get(files.text[MOD_KI],"gruppe_technik") == "an" &&
           Get(files.text[MOD_KI],"flugzeuge") == "aus" && Get(files.text[MOD_KI],"wege_teilen") == "an");
    Expect("jdnr: Protokoll und Aufzeichnung an bleiben",Get(files.text[MOD_JDNR],"protokoll") == "an" &&
           Get(files.text[MOD_JDNR],"aufzeichnung") == "an" && Get(files.text[MOD_JDNR],"gruppe_protokolle") == "an");
    Expect("wegfindung: crankerer, Kurven aus, Versuche an, Mauern oeffnen an",
           Get(files.text[2],"wegfindung") == "crankerer" && Get(files.text[2],"kurven") == "aus" &&
           Get(files.text[2],"gruppe_versuche") == "an" && Get(files.text[2],"mauern_oeffnen") == "an");
    Expect("gefecht neu: Eigenbeschuss verbuendete, Zielwahl an",
           files.present[3] && changed[3] && Get(files.text[3],"gruppe_eigenbeschuss") == "an" &&
           Get(files.text[3],"eigenbeschuss") == "verbuendete" && Get(files.text[3],"gruppe_zielwahl") == "an");
    Expect("spielhilfen neu: Schadensklappe aus, Friedensvertrag an, Zielplatz aus, Golrathen aus",
           files.present[4] && Get(files.text[4],"schadensklappe") == "aus" &&
           Get(files.text[4],"friedensvertrag") == "an" && Get(files.text[4],"zielplatz") == "aus" &&
           Get(files.text[4],"golrathen") == "aus" && Get(files.text[4],"gruppe_anzeigen") == "an");
    Expect("spielhilfen neu: Gegenseite aus, Bauen an mit 80",
           Get(files.text[4],"gruppe_gegenseite") == "aus" && Get(files.text[4],"gruppe_bauen") == "an" &&
           Get(files.text[4],"bau_abstand") == "80");
    for (int each = 0; each < LEGACY_COUNT; each++) files.legacyPresent[each] = false;
    Expect("danach kein Umzug mehr",!NeedsMigration(files) && !Migrate(files,changed));
  }
  {
    /* ki.ini of 18j without ki-module.ini: the KI modules were not installed */
    FileSet files;
    files.present[MOD_KI] = true;
    files.text[MOD_KI] = kiOld;
    files.present[MOD_JDNR] = true;
    files.text[MOD_JDNR] = DefaultText(MODS[MOD_JDNR]);
    std::vector<bool> changed;
    Migrate(files,changed);
    Expect("18j ohne ki-module.ini: alle KI-Gruppen aus, Stufe 4",
           Get(files.text[MOD_KI],"gruppe_angriff") == "aus" && Get(files.text[MOD_KI],"gruppe_land") == "aus" &&
           Get(files.text[MOD_KI],"stufe") == "4" && !files.present[3]);
  }
  {
    /* the setup of 18k put fresh files next to the old ones */
    FileSet files;
    for (int each = 0; each < MOD_COUNT; each++) { files.present[each] = true; files.text[each] = fresh[each]; }
    files.legacyPresent[Legacy("eigenbeschuss")] = true;
    files.legacyText[Legacy("eigenbeschuss")] = "aktiv = aus\r\neigenbeschuss = aus\r\n";
    std::vector<bool> changed;
    Migrate(files,changed);
    Expect("frische 18k-Dateien + alte eigenbeschuss.ini (aus): Gruppe aus, Rest bleibt",
           Get(files.text[3],"gruppe_eigenbeschuss") == "aus" && Get(files.text[3],"gruppe_zielwahl") == "an" &&
           !changed[4] && Get(files.text[4],"gruppe_bauen") == "an");
  }
  {
    /* ki.ini up to 18g: every key in it */
    FileSet files;
    files.present[MOD_KI] = true;
    files.text[MOD_KI] = kiOld + "schadensklappe = aus\r\neigenbeschuss = an\r\ngegenseite = 3\r\nflugzeuge = aus\r\n"
                         "aufzeichnung = an\r\ndicht_bauen = aus\r\n";
    for (int each = 0; each < MOD_COUNT; each++) {
      if (each == MOD_KI || each == 3) continue;
      files.present[each] = true;
      files.text[each] = fresh[each];
    }
    Expect("ki.ini von 18g: hat Mod-Schluessel",KiIniHasModKeys(files.text[MOD_KI]));
    std::vector<bool> changed;
    Migrate(files,changed);
    Expect("18g: Schadensklappe aus, Gegenseite 3 an, dicht_bauen aus",
           Get(files.text[4],"schadensklappe") == "aus" && Get(files.text[4],"gruppe_gegenseite") == "an" &&
           Get(files.text[4],"gegenseite") == "3" && Get(files.text[4],"dicht_bauen") == "aus");
    Expect("18g: ki.ini Gruppen an, Flugzeuge aus, keine fremden Schluessel",
           Get(files.text[MOD_KI],"gruppe_angriff") == "an" && Get(files.text[MOD_KI],"flugzeuge") == "aus" &&
           !KiIniHasModKeys(files.text[MOD_KI]) && Get(files.text[MOD_KI],"stufe") == "4");
    Expect("18g: Aufzeichnung an bleibt, fehlende gefecht.ini wird nicht angelegt",
           Get(files.text[MOD_JDNR],"aufzeichnung") == "an" && !files.present[3]);
  }

  std::printf("\n%s (%d Fehler)\n",s_failed == 0 ? "ALLES OK" : "FEHLER",s_failed);
  return s_failed == 0 ? 0 : 1;
}
