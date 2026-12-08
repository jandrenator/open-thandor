/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/mod_settings_core.h
 */

#ifndef THANDOR_GAMEPLAY_AI_MOD_SETTINGS_CORE_H
#define THANDOR_GAMEPLAY_AI_MOD_SETTINGS_CORE_H

/* Own edition v18h: the values a mod puts into the game's settings, and (v18k) the one-time move of the files of
   older editions into the grouped files. Free of game headers (tools/test/mod_catalog_test.cpp). */

#include <thandor/gameplay/ai/mod_catalog.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ModSettingsCore {

inline bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* The value part [begin, end) of the line "key = value" of an ini text ('#' and ';' start comments). */
inline bool FindValue(const std::string &text,const char *key,size_t *outBegin,size_t *outEnd)
{
  const std::string wanted = key;
  size_t lineBegin = 0;
  while (lineBegin < text.size()) {
    size_t lineEnd = text.find('\n',lineBegin);
    if (lineEnd == std::string::npos) lineEnd = text.size();
    size_t cursor = lineBegin;
    while (cursor < lineEnd && (text[cursor] == ' ' || text[cursor] == '\t')) cursor++;
    const size_t equals = text.find('=',cursor);
    if (cursor < lineEnd && text[cursor] != '#' && text[cursor] != ';' && equals != std::string::npos && equals < lineEnd) {
      size_t keyEnd = equals;
      while (keyEnd > cursor && IsSpace(text[keyEnd - 1])) keyEnd--;
      if (text.compare(cursor,keyEnd - cursor,wanted) == 0 && keyEnd - cursor == wanted.size()) {
        size_t valueBegin = equals + 1;
        while (valueBegin < lineEnd && (text[valueBegin] == ' ' || text[valueBegin] == '\t')) valueBegin++;
        size_t valueEnd = lineEnd;
        const size_t comment = text.find_first_of("#;",valueBegin);
        if (comment != std::string::npos && comment < valueEnd) valueEnd = comment;
        while (valueEnd > valueBegin && IsSpace(text[valueEnd - 1])) valueEnd--;
        *outBegin = valueBegin;
        *outEnd = valueEnd;
        return true;
      }
    }
    lineBegin = lineEnd + 1;
  }
  return false;
}

inline bool GetValue(const std::string &text,const char *key,std::string *out)
{
  size_t begin;
  size_t end;
  if (!FindValue(text,key,&begin,&end)) return false;
  *out = text.substr(begin,end - begin);
  return true;
}

/* Replaces the value of key, or adds "key = value" at the end. */
inline void SetValue(std::string &text,const char *key,const std::string &value)
{
  size_t begin;
  size_t end;
  if (FindValue(text,key,&begin,&end)) {
    text.replace(begin,end - begin,value);
    return;
  }
  if (!text.empty() && text[text.size() - 1] != '\n') text += "\r\n";
  text += key;
  text += " = ";
  text += value;
  text += "\r\n";
}

inline bool IsOn(const std::string &value)
{
  return value == "an" || value == "on" || value == "1" || value == "ja" || value == "yes" || value == "true";
}

/* Whether the mod acts: its file is there (fileText != nullptr) and says aktiv = an (a file without the line: the
   mod's default; ki.ini has no such line and acts while it is there). */
inline bool Active(int mod,const std::string *fileText)
{
  if (fileText == nullptr) return false;
  if (!ModCatalog::MODS[mod].hasSwitch) return true;
  std::string value;
  if (!GetValue(*fileText,"aktiv",&value)) return ModCatalog::MODS[mod].defaultActive;
  return IsOn(value);
}

/* v18k: whether a group of an active mod acts (its line gruppe_<id>; a file without it: the group's default). */
inline bool GroupActive(int mod,int group,const std::string *fileText)
{
  if (!Active(mod,fileText)) return false;
  const ModCatalog::ModGroup &row = ModCatalog::MODS[mod].groups[group];
  std::string value;
  if (!GetValue(*fileText,ModCatalog::GroupKey(row).c_str(),&value)) return row.defaultActive;
  return IsOn(value);
}

/* The (key, value) pairs the mod gives the game: its settings from the file (a missing line: the default) while it and
   their group are active, every key's offValue while the mod is missing or off or the group is off. */
inline std::vector<std::pair<std::string,std::string>> EffectiveValues(int mod,const std::string *fileText)
{
  const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
  std::vector<std::pair<std::string,std::string>> values;
  const bool active = Active(mod,fileText);
  bool crankerer = false;
  for (int setting = 0; setting < entry.settingCount; setting++) {
    const ModCatalog::ModSetting &row = entry.settings[setting];
    std::string value = active ? row.defaultValue : row.offValue;
    if (active) GetValue(*fileText,row.key,&value);
    /* v18i: the pathing mod with Crankerer's pathing chosen - the own pathing's switches rest */
    if (active && std::string(row.key) == "wegfindung" && value == "crankerer") crankerer = true;
    values.emplace_back(row.key,value);
  }
  for (int group = 0; group < entry.groupCount; group++) {
    const ModCatalog::ModGroup &rowGroup = entry.groups[group];
    const bool on = !crankerer && GroupActive(mod,group,fileText);
    for (int setting = 0; setting < rowGroup.settingCount; setting++) {
      const ModCatalog::ModSetting &row = rowGroup.settings[setting];
      std::string value = on ? row.defaultValue : row.offValue;
      if (on) GetValue(*fileText,row.key,&value);
      values.emplace_back(row.key,value);
    }
  }
  return values;
}

/* v18i: all mods together; fileTexts[mod] is the mod's file or nullptr. Without an active main mod (MOD_JDNR) every
   other mod (and the computer opponents' groups of ki.ini) counts as missing. */
inline bool MainModActive(const std::vector<const std::string *> &fileTexts)
{
  return !fileTexts.empty() && Active(ModCatalog::MOD_JDNR,fileTexts[ModCatalog::MOD_JDNR]);
}

inline std::vector<std::pair<std::string,std::string>> EffectiveValuesAll(const std::vector<const std::string *> &fileTexts)
{
  const bool main = MainModActive(fileTexts);
  std::vector<std::pair<std::string,std::string>> all;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    const std::string *text = (mod < (int)fileTexts.size() && (main || mod == ModCatalog::MOD_JDNR)) ? fileTexts[mod]
                                                                                                    : nullptr;
    for (auto &value : EffectiveValues(mod,text)) all.push_back(value);
  }
  return all;
}

/* ---- v18k: the one-time move to the grouped files ----
   Up to 18g every key was in ki.ini; 18h..18j had ten mod files (LEGACY_IDS and jdnr, wegfindung) and ki.ini with
   only the seven keys of the computer opponents. From 18k: jdnr, wegfindung, gefecht, spielhilfen and ki.ini with
   the groups. The game moves the values once; the old files are kept as <name>.alt. */

struct FileSet {
  std::vector<std::string> text;       /* per mod (MODS index) */
  std::vector<bool> present;
  std::vector<std::string> legacyText; /* per LEGACY_IDS index */
  std::vector<bool> legacyPresent;
  FileSet() : text(ModCatalog::MOD_COUNT),present(ModCatalog::MOD_COUNT,false),legacyText(ModCatalog::LEGACY_COUNT),
              legacyPresent(ModCatalog::LEGACY_COUNT,false) {}
};

/* A file of a grouped mod still in the layout before 18k (no line of its first group's switch). */
inline bool OldLayout(int mod,const std::string &text)
{
  const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
  std::string value;
  return entry.groupCount > 0 && !GetValue(text,ModCatalog::GroupKey(entry.groups[0]).c_str(),&value);
}

/* ki.ini of 18g or older: it still holds keys of the other mods. */
inline bool KiIniHasModKeys(const std::string &kiText)
{
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    if (mod == ModCatalog::MOD_KI) continue;
    const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
    std::string value;
    for (int setting = 0; setting < entry.settingCount; setting++) {
      if (GetValue(kiText,entry.settings[setting].key,&value)) return true;
    }
    for (int group = 0; group < entry.groupCount; group++) {
      for (int setting = 0; setting < entry.groups[group].settingCount; setting++) {
        if (GetValue(kiText,entry.groups[group].settings[setting].key,&value)) return true;
      }
    }
  }
  return false;
}

inline bool NeedsMigration(const FileSet &files)
{
  for (int legacy = 0; legacy < ModCatalog::LEGACY_COUNT; legacy++) {
    if (files.legacyPresent[legacy]) return true;
  }
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    if (files.present[mod] && OldLayout(mod,files.text[mod])) return true;
  }
  return false;
}

/* The group a key's switch belongs to, as its gruppe_ key ("" when the key is above the groups or unknown). */
inline std::string GroupKeyOf(const char *key)
{
  int mod = -1;
  int group = -1;
  if (ModCatalog::FindSetting(key,&mod,&group) == nullptr || group < 0) return std::string();
  return ModCatalog::GroupKey(ModCatalog::MODS[mod].groups[group]);
}

/* Moves the values; changed[mod] = the new text of that mod differs (a missing mod file may be created: present[mod]
   becomes true). Returns false when nothing was to do. ki.ini is never created. */
inline bool Migrate(FileSet &files,std::vector<bool> &changed)
{
  using namespace ModCatalog;
  changed.assign(MOD_COUNT,false);
  if (!NeedsMigration(files)) return false;
  std::vector<std::pair<std::string,std::string>> values; /* key or gruppe_ key, value; later ones win */
  std::vector<bool> sourced(MOD_COUNT,false);             /* a file of the old layout gave this mod values */
  std::vector<std::string> sourcedGroups;                 /* groups an old file gave values to */
  bool markSource = true; /* ki.ini up to 18g does not create mod files (the setup chose which to install) */
  auto put = [&](const std::string &key,const std::string &value) {
    values.emplace_back(key,value);
    int mod = ModOfKey(key.c_str());
    if (mod >= 0 && markSource) sourced[mod] = true;
    const std::string group = key.compare(0,7,"gruppe_") == 0 ? key : GroupKeyOf(key.c_str());
    if (!group.empty()) sourcedGroups.push_back(group);
  };
  /* the old meaning of two keys (ki.ini up to 18g, eigenbeschuss up to 18j) */
  auto putTranslated = [&](const std::string &key,const std::string &value,bool active) {
    if (key == "eigenbeschuss") {
      const bool on = active && value != "an";
      put("gruppe_eigenbeschuss",on ? "an" : "aus");
      if (on) put("eigenbeschuss",value == "verbuendete" ? "verbuendete" : "eigene");
      return;
    }
    if (key == "gegenseite") {
      const bool on = active && value != "aus";
      put("gruppe_gegenseite",on ? "an" : "aus");
      if (on) put("gegenseite",value);
      return;
    }
    put(key,value);
  };
  auto collectKeys = [&](const std::string &text,bool active,bool kiOwnKeysOnly) {
    for (int mod = 0; mod < MOD_COUNT; mod++) {
      if (kiOwnKeysOnly && mod != MOD_KI) continue;
      const ModEntry &entry = MODS[mod];
      std::string value;
      for (int setting = 0; setting < entry.settingCount; setting++) {
        if (GetValue(text,entry.settings[setting].key,&value)) putTranslated(entry.settings[setting].key,value,active);
      }
      for (int group = 0; group < entry.groupCount; group++) {
        for (int setting = 0; setting < entry.groups[group].settingCount; setting++) {
          const ModSetting &row = entry.groups[group].settings[setting];
          if (GetValue(text,row.key,&value)) putTranslated(row.key,value,active);
        }
      }
    }
  };
  /* 1. ki.ini of 18g or older: every key was there; of 18h..18j: only its own seven */
  const bool kiOld = files.present[MOD_KI] && OldLayout(MOD_KI,files.text[MOD_KI]);
  const bool kiUpTo18g = kiOld && KiIniHasModKeys(files.text[MOD_KI]);
  markSource = false;
  if (kiUpTo18g) collectKeys(files.text[MOD_KI],true,false);
  else if (kiOld) collectKeys(files.text[MOD_KI],true,true);
  markSource = true;
  /* 2. jdnr and wegfindung of 18h..18j (same file names, no groups yet) */
  std::vector<std::string> oldAktiv(MOD_COUNT);
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    if (mod == MOD_KI || !files.present[mod] || !OldLayout(mod,files.text[mod])) continue;
    const std::string &text = files.text[mod];
    std::string value;
    oldAktiv[mod] = MODS[mod].defaultActive ? "an" : "aus";
    if (GetValue(text,"aktiv",&value)) oldAktiv[mod] = IsOn(value) ? "an" : "aus";
    for (int setting = 0; setting < MODS[mod].settingCount; setting++) {
      if (GetValue(text,MODS[mod].settings[setting].key,&value)) put(MODS[mod].settings[setting].key,value);
    }
    for (int group = 0; group < MODS[mod].groupCount; group++) {
      for (int setting = 0; setting < MODS[mod].groups[group].settingCount; setting++) {
        const char *key = MODS[mod].groups[group].settings[setting].key;
        if (GetValue(text,key,&value)) put(key,value);
      }
    }
    /* wege_teilen was in wegfindung.ini (now ki.ini); abstand was the only trial and is now group "Versuche" */
    if (GetValue(text,"wege_teilen",&value)) put("wege_teilen",value);
    if (GetValue(text,"abstand",&value)) {
      put("gruppe_versuche",IsOn(value) ? "an" : "aus");
      put("abstand","an");
    }
  }
  /* 3. the files of 18h..18j that are gone */
  for (int legacy = 0; legacy < LEGACY_COUNT; legacy++) {
    if (!files.legacyPresent[legacy]) continue;
    const std::string id = LEGACY_IDS[legacy];
    const std::string &text = files.legacyText[legacy];
    std::string value;
    bool active = true;
    if (GetValue(text,"aktiv",&value)) active = IsOn(value);
    else if (id == "gegenseite") active = false;
    if (id == "schadensklappe" || id == "friedensvertrag" || id == "zielplatz") {
      put(id,active ? "an" : "aus");
      continue;
    }
    if (id == "ki-module") {
      for (int group = 0; group < MODS[MOD_KI].groupCount; group++) {
        const ModGroup &row = MODS[MOD_KI].groups[group];
        put(GroupKey(row),active ? "an" : "aus");
        for (int setting = 0; setting < row.settingCount; setting++) {
          if (GetValue(text,row.settings[setting].key,&value)) put(row.settings[setting].key,value);
        }
      }
      continue;
    }
    if (id == "eigenbeschuss" || id == "gegenseite") {
      if (!GetValue(text,id.c_str(),&value)) value = id == "eigenbeschuss" ? "aus" : "auto";
      putTranslated(id,value,active);
      continue;
    }
    if (id == "bauen") {
      put("gruppe_bauen",active ? "an" : "aus");
      for (const char *key : {"dicht_bauen","bau_abstand","boden_angleichen","baumenue_alle"}) {
        if (GetValue(text,key,&value)) put(key,value);
      }
      continue;
    }
    if (id == "spielregeln") {
      put("gruppe_zielwahl",active ? "an" : "aus");
      for (const char *key : {"zielwahl","tuerme_nur_einheiten"}) {
        if (GetValue(text,key,&value)) put(key,value);
      }
      for (const char *key : {"mauern_oeffnen","golrathen"}) {
        if (!GetValue(text,key,&value)) value = "an";
        put(key,active ? value : "aus");
      }
    }
  }
  /* 4. the new texts */
  /* an install of 18h..18j (a file that is gone, or a mod file or ki.ini of that layout): what had no file then was off */
  bool anyLegacy = kiOld && !kiUpTo18g;
  for (int legacy = 0; legacy < LEGACY_COUNT; legacy++) anyLegacy = anyLegacy || files.legacyPresent[legacy];
  for (int each = 0; each < MOD_COUNT; each++) {
    if (each != MOD_KI && files.present[each] && !oldAktiv[each].empty()) anyLegacy = true;
  }
  for (int mod = 0; mod < MOD_COUNT; mod++) {
    const ModEntry &entry = MODS[mod];
    std::string text;
    bool rebuilt = false;
    if (files.present[mod] && !OldLayout(mod,files.text[mod])) {
      text = files.text[mod];
    }
    else if (files.present[mod]) {
      text = DefaultText(entry);
      rebuilt = true;
      if (!oldAktiv[mod].empty()) SetValue(text,"aktiv",oldAktiv[mod]);
      if (mod == MOD_KI) {
        for (const char *key : KI_KEYS) {
          std::string value;
          if (GetValue(files.text[mod],key,&value)) SetValue(text,key,value);
        }
      }
    }
    else if (mod != MOD_KI && sourced[mod]) {
      text = DefaultText(entry);
      rebuilt = true;
    }
    else {
      continue;
    }
    /* a rebuilt file from the layout of 18h..18j: a group no old file filled was not installed then */
    if (rebuilt && anyLegacy) {
      for (int group = 0; group < entry.groupCount; group++) {
        const std::string key = GroupKey(entry.groups[group]);
        if (std::find(sourcedGroups.begin(),sourcedGroups.end(),key) == sourcedGroups.end()) SetValue(text,key.c_str(),"aus");
      }
    }
    /* the same for the switches that were a mod file of their own (or came with the file spielregeln) */
    if (rebuilt && anyLegacy) {
      static const char *const s_OwnFile[][2] = {{"schadensklappe","schadensklappe"},{"friedensvertrag","friedensvertrag"},
                                                 {"zielplatz","zielplatz"},{"spielregeln","golrathen"},
                                                 {"spielregeln","mauern_oeffnen"}};
      for (const auto &pair : s_OwnFile) {
        int legacy = 0;
        while (legacy < LEGACY_COUNT && std::string(LEGACY_IDS[legacy]) != pair[0]) legacy++;
        if (legacy < LEGACY_COUNT && !files.legacyPresent[legacy] && ModOfKey(pair[1]) == mod) SetValue(text,pair[1],"aus");
      }
    }
    for (const auto &value : values) {
      if (ModOfKey(value.first.c_str()) == mod) SetValue(text,value.first.c_str(),value.second);
    }
    if (!files.present[mod] || text != files.text[mod]) {
      files.text[mod] = text;
      files.present[mod] = true;
      changed[mod] = true;
    }
  }
  return true;
}

} // namespace ModSettingsCore

#endif /* THANDOR_GAMEPLAY_AI_MOD_SETTINGS_CORE_H */
