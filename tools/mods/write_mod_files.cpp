// v18h: writes the fresh mod files mods\<id>.ini (include/thandor/gameplay/ai/mod_catalog.h) into a directory, for
// the setup and the test package. v18k: with a second argument also ki.ini (the computer opponents and their groups;
// v18l: only the carrier the game takes into thandor.ini [ki]); v18l: a third writes Jdnr-Erklaerungen.txt.
// Build: g++ -O2 -std=c++17 -I include tools/mods/write_mod_files.cpp -o write_mod_files
// Use:   write_mod_files <mods directory> [<path of ki.ini> [<path of Jdnr-Erklaerungen.txt>]]
//        write_mod_files --demo <path of ki.ini>   (v18m: the one file of the Jdnr Demo)

#include <thandor/gameplay/ai/mod_catalog.h>

#include <cstdio>
#include <string>

static bool WriteFile(const std::string &path,const std::string &text)
{
  std::FILE *file = std::fopen(path.c_str(),"wb");
  if (file == nullptr || std::fwrite(text.data(),1,text.size(),file) != text.size()) {
    std::fprintf(stderr,"nicht geschrieben: %s\n",path.c_str());
    if (file != nullptr) std::fclose(file);
    return false;
  }
  std::fclose(file);
  std::printf("%s\n",path.c_str());
  return true;
}

static void AppendGroup(std::string &text,const ModCatalog::ModGroup &row)
{
  text += "\r\n\r\n# ==================== " + ModCatalog::AsciiText(row.label) + " ====================\r\n";
  ModCatalog::AppendComment(text,row.comment);
  text += "# " + ModCatalog::GroupKey(row) + ": an = die Schalter darunter gelten, aus = alles darin wie im Original.\r\n";
  text += ModCatalog::GroupKey(row) + " = " + (row.defaultActive ? "an" : "aus") + "\r\n";
  for (int setting = 0; setting < row.settingCount; setting++) ModCatalog::AppendSetting(text,row.settings[setting]);
}

/* v18m: ki.ini of the Jdnr Demo: the computer opponents (level 0 or 2), their groups, the fixes of the game core, the
   protocol and Gefecht; everything else of the mods is missing there. */
static std::string DemoText()
{
  std::string text =
      "# Open Thandor 1.0.8 + Jdnr Demo (Jandrenator): Einstellungen\r\n"
      "# Das Spiel liest diese Datei bei jedem Missionsstart. Aendern mit einem Texteditor (Editor/Notepad),\r\n"
      "# die Stufe auch mit dem Regler in der Missionsbeschreibung. an oder aus bei jedem Schalter.\r\n"
      "# Gilt nur fuer Spiele allein gegen den Computer; Netzwerkspiele laufen immer wie Open Thandor 1.0.8.\r\n"
      "# Steht auf der Seite Erweitert \"Original Thandor\" an, ist alles aus. Ohne diese Datei laeuft alles wie\r\n"
      "# Open Thandor 1.0.8. Die Wegfindung ist die von Open Thandor 1.0.8 (Haekchen auf der Seite Erweitert).\r\n"
      "\r\n"
      "# Stufe der KI: 0 = Original-KI wie im Originalspiel.\r\n"
      "#   2 = verbesserte KI: die Original-KI mit behobenen Fehlern (Reparaturen), sie baut und forscht alles\r\n"
      "#       (Radar, Flughafen mit Flugzeugen, Laserspulen, Spezial-Labor, Mauern, Tuerme), baut zuerst eine\r\n"
      "#       Grundarmee von 5 Einheiten, 5 Tuerme schon im Frieden, 1 Stunde Schonfrist.\r\n"
      "# Der Regler in der Missionsbeschreibung hat genau diese zwei Stellungen.\r\n"
      "stufe = 2\r\n";
  /* the other keys of ki.ini with their explanations (KI_BASE_TEXT after its head, without "stufe") */
  const std::string base = ModCatalog::KI_BASE_TEXT;
  size_t at = base.find("stufe = ");
  at = base.find('\n',at) + 1;
  const size_t end = base.find("# Hinweis: Die festen Zahlen");
  text += base.substr(at,end - at);
  text += "# Protokoll: an = je Spiel eine Datei im Ordner protokolle (bitte bei Fehlermeldungen mitschicken).\r\n"
          "protokoll = an\r\n";
  const ModCatalog::ModEntry &ki = ModCatalog::MODS[ModCatalog::MOD_KI];
  for (int group = 0; group < ki.groupCount; group++) AppendGroup(text,ki.groups[group]);
  const ModCatalog::ModEntry &main = ModCatalog::MODS[ModCatalog::MOD_JDNR];
  for (int group = 0; group < main.groupCount; group++) {
    if (std::string(main.groups[group].id) == "fehler") AppendGroup(text,main.groups[group]);
  }
  const ModCatalog::ModEntry &fight = ModCatalog::MODS[ModCatalog::ModById("gefecht")];
  for (int group = 0; group < fight.groupCount; group++) AppendGroup(text,fight.groups[group]);
  text += "\r\n";
  return text;
}

int main(int argc,char **argv)
{
  if (argc == 3 && std::string(argv[1]) == "--demo") return WriteFile(argv[2],DemoText()) ? 0 : 1;
  if (argc < 2 || argc > 4) {
    std::fprintf(stderr,"Aufruf: write_mod_files <Ordner mods> [<Pfad der ki.ini> [<Pfad der Erklaerungen>]]\n");
    return 2;
  }
  if (argc == 4 && !WriteFile(argv[3],ModCatalog::ExplanationText())) return 1;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
    if (entry.file != nullptr) {
      if (argc >= 3 && !WriteFile(argv[2],ModCatalog::DefaultText(entry))) return 1;
      continue;
    }
    if (!WriteFile(std::string(argv[1]) + "/" + entry.id + ".ini",ModCatalog::DefaultText(entry))) return 1;
  }
  return 0;
}
