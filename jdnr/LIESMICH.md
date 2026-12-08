# Open Thandor – KI-Patch v18n-eigen (Jdnr 18n) auf 1.0.8 (Stand 01.12.2026)

Von Jandrenator, für CaptainEdMercer zum Nachziehen im Map-Editor. Grundlage ist **Open Thandor 1.0.8** (Tag `v1.0.8`, Commit `a99dbd18d031a110ad049c0c0a52bcdf363df8e2`). Seit 18i ist die verbesserte Wegfindung von 1.0.8 wieder da und in der Mod Wegfindung wählbar.

## Neu in v18n-eigen (01.12.2026)

Patch gegen v1.0.8: `open-thandor-ki-v18n-eigen-1.0.8.patch` (148 Dateien, +31676 / −264, geprüft), Schrittpatch `open-thandor-ki-v18l-bis-v18n-eigen.patch` (18 Dateien, +1422 / −31; 18l + Schrittpatch = 18n, enthält auch 18m: Gruppe „weg“ und den Bau der Jdnr Demo `THANDOR_JDNR_DEMO`).

Erster Teil der neuen KI-Teile nach Eds Rust-Profilen (nur die Ideen, kein Code) und den Wünschen des Users. Alles im Einzelspiel, Stufe 0 bleibt Original; jeder Teil hat einen Schalter in den Gruppen der Computergegner.

- **Förderung je Stufe** (`foerderung`, Gruppe Waffen und Technik): `s_AiImprovedLevelExtraction` = 100, 125, 150, 200, 250, 300, 400, 600 % für Stufe 0–7; `stufe` oder eine feste Zahl (1 bis 10, Komma oder Punkt). Gilt ab Stufe 1 (`AiImproved_ExtractionScaled`), `planning.cpp` setzt `terrainContributionScaleQ8` damit. Der alte Wert `extractionPercent` der Stufentabelle wird nicht mehr benutzt.
- **Ausgleich** (`ausgleich`, seit dem zweiten Stand in der Mod Spielhilfen, Gruppe „Bauen und Fördern“): `AiImproved_HumanExtractionShare` in `economy.cpp` (PayCollectedRegion): eine verbesserte Mine oder Pumpe des Menschen bringt je Verbesserung +35/+50/+75/+100 % (Stufe 1–2/3–4/5–6/7) statt des Originalanteils.
- **Turmlimit** (`turmlimit`, Gruppe Basisbau): `AiImproved_ProactiveTowerLimit` = Stufenzahl für die Basis + ferne Quellen (je 1, wo gekämpft wurde 3; zusammen höchstens die Stufenzahl), alles zusammen höchstens `AiImproved_TowerCap()` = 3 × Stufenzahl, auch im Alarm (`AiImproved_TowerCapReached` in `purchasing.cpp`). Radarturm (340) und Laserspulen (345) zählen extra (`AiImproved_CountsAsTower`). Kampfplätze außerhalb der Basis merkt sich `CollectUnprotectedRemoteSources` aus dem Alarmanker. Energie vor jedem Turm: `AiImproved_TowerEnergyFits` mit `ArmyAssetHierarchy_SumFactionUnlockedDisplayedEnergyQ4` und `AiFactionRuntime_TestPlanningCapacityExceeded`; wartet ein Turm und sind die Kraftwerke der Engpass, gilt das in `BalanceResourceCandidates` als Energiemangel (Kraftwerk vorgezogen).
- **Pumpe zuerst** (`pumpe_zuerst`): ist das Tritium der Engpass (Kraftwerke stehen still oder Turm wartet und Förderung < Kraftwerke) und steht eine Pumpe, gibt `technology.cpp` den Pumpenverbesserungen 213/214 das Vierfache ihres Grundwerts (`AiImproved_PumpUpgradeWanted`).
- **Wache statt Turm** (`wachen_statt_tuerme`): `AiImproved_HandleGuardUnit` in `units.cpp` nach dem Späher: eine freie bewaffnete Einheit (keine Gruppe, kein Pionier/Späher/Radar/Reparatur) steht an der fernen Quelle ohne Turm oder 10 Felder vor der Basis Richtung Gegner, solange ein Turm auf Energie wartet oder keinen Platz fand (`AiImproved_NoteTowerNoPlace` in `construction.cpp`), höchstens 3 Minuten danach.
- **Eine Hauptfabrik** (`eine_hauptfabrik`, Gruppe Waffen und Technik): `AiImproved_PlanMainFactory` am Anfang von `AiImproved_FilterModuleCandidates`. Art nach `seenProductionClasses` (jetzt auch ohne Protokoll geführt): Panzer > Walker > Gleiter > Panzer, nichts gesehen = Panzerfabrik; eine schon stehende schwere Fabrik bleibt Hauptfabrik. Kandidaten anderer schwerer Fabriken werden gestrichen; schlug die Planung eine schwere Fabrik vor, kommt stattdessen die Hauptfabrik mit deren Gewicht (die Sperren für Energie und Grundarmee bleiben so wirksam). Zweite schwere Fabrik (Wunsch vom 02.12.: dieselbe oder eine andere Art) nur mit `!AiFactionRuntime_TestPlanningCapacityExceeded(30)` und ohne Energiemangel: die Konter-Art, wenn sie nicht die Hauptfabrik ist, sonst die Art, die schlägt, was die Hauptfabrik schlägt; höchstens zwei schwere Fabriken; eine alte Hauptfabrik dieser Art bleibt beim Wechsel stehen. Wirkung: neue Zählung `AiImproved_OnKill` in `damage.cpp` (Xenitwert des zerstörten Ziels, Thandor zählt das sonst nirgends) gegen den Kaufpreis der Einheiten aus `AiImproved_OnPurchase`, je Minute über 10 Minuten. Wechsel nach 20 Minuten und 10 Einheiten der Art (gezählt in `AiImproved_OnArmyCreated` über die Modellklasse), Abriss der alten mit `ARMY_MODEL_STATE_DISMANTLING` ab 1500 Xenit.
- **Neue Einheiten zum Sammelplatz** (`sammelpunkt_einheiten`, Gruppe Basisbau): `AiImproved_HandleRallyUnit` in `units.cpp`; eine neue bewaffnete Einheit (nicht beim Kartenstart) fährt einmal auf einen eigenen Platz im Sammelplatz (`sammelplatz` muss an sein).
- **Geleitschutz** (`geleitschutz`, Gruppe Angriff): `AiImproved_HandleEscortUnit` in `units.cpp` (vor der Wache); Stufe + 2 freie bewaffnete Einheiten im Umkreis von 25 Feldern des zuletzt geschickten Pioniers (`pioneerSentSlot`), Ziel 2 Felder vor ihm Richtung Platz, je Einheit ein eigener Versatz, neue Fahrt höchstens alle 3 s, wenn mehr als 5 Felder zurück oder 2 Felder vom Platz. Danach Wache am Platz bis ein Turm in `SOURCE_GUARD` steht, höchstens 5 Minuten. Kauf: `AiImproved_AddEscortCandidates` in `FilterModuleCandidates` verdoppelt die Kandidaten der Stufen-Arten (Dachs 60–66, Wolf 30–37; Panther 80–87, Hornisse 200–206, Orang 130–138; Gorilla 150–156, Hummel 220–223, Goliath 100–103), sonst schwächere Stufe; ist keiner in der Liste, kommt der erste erforschte dazu.
- **Beschuss** (`beschuss`, Gruppe Angriff): `AiImproved_BombardTarget` am Anfang von `AiCombatDecision_UpdateTargetAssignment` (`combat.cpp`): Dingo-Mörser 12, Dachs-Haubitze 60, Goliath-Artillerie 101, Hummel-Artillerie 220, Orkan 260, Taifun 280 nehmen den nächsten gesehenen gegnerischen Turm (341–379) in `weaponRangeQ12`, nicht während der Schonfrist (`AiImproved_GraceShieldsBuilding`), nicht gegen einen Befehl.
- **Konter nach Verlusten** (`konter_verluste`, Gruppe Angriff): `AiImproved_OnHostileHit` merkt je Einheit die Zielklasse des letzten Schützen; `AiImproved_NoteLoss` (aus `AiImproved_OnKill`) zählt einen Verlust als 1–4 × 256 Druck dieser Klasse (`aiPressureValues`, ein Punkt je 250 Xenit Preis), so greift die vorhandene Waffenwahl.
- **Tropfenform** (`tropfenform`, Gruppe Basisbau): `AiConstruction_DropShapeClear` in `construction.cpp`, am Ende von `AiConstruction_KeepsWayOut` für alle Torrichtungen der Maske: Fünfeck ab dem Tor, halbe Breite = `footprintRadius` + 2, 1 Feld gerade, Spitze bei 8; Abtastung je halbes Feld mit `AiBaseReach_PointHasWayOut` und Stufe > 0,225 je halbes Feld; nach 3 Minuten Warten (`AiConstruction_WaitedForStrictPlace`) entfällt die Prüfung.
- Tests ohne Spiel: `mod_catalog_test.cpp` 40 Fälle (71 Schalter in 18 Gruppen). Im Spiel nicht getestet.
- Noch nicht drin: zweite Basis (`zweite_basis` wird gelesen, ohne Wirkung). Parkende Einheiten fahren bei der Tropfenform noch nicht von selbst weg.

SHA256:
- `open-thandor-ki-v18n-eigen-1.0.8.patch`: `4aed8fd119e9ca6c9a3d64d7b261ad5924db4f119fa82a181a2549408b56a35e`
- `open-thandor-ki-v18l-bis-v18n-eigen.patch`: `89d69e6bc0bdc813ed00ec753553d739afe18e38947feb4eadf727be24e5b591`

## Davor: v18l-eigen (01.12.2026)

Patch gegen v1.0.8: `open-thandor-ki-v18l-eigen-1.0.8.patch` (148 Dateien, +32132 / −263, geprüft), Schrittpatch `open-thandor-ki-v18k-bis-v18l-eigen.patch` (21 Dateien, +443 / −302; 18k + Schrittpatch = 18l).

- **Sandkasten als Mod:** `MODS[MOD_SANDKASTEN]` (`mods\sandkasten.ini`, `aktiv` ab Werk aus) mit den Gruppen Forschung und Vorrat, Gegner, Sicht. `Sandbox_LoadSettings` liest `AiMods_IsActive(MOD_SANDKASTEN)` und `AiMods_EffectiveSwitch(<schalter>)`; die CMake-Option `THANDOR_SANDBOX` und `THANDOR_NO_SANDBOX` sind weg, der Sandkasten ist immer eingebaut. `sandkasten.ini` wird nicht mehr gelesen oder geschrieben. Hauptmenü „+ Sandkasten“, solange die Mod an ist.
- **Keine ki.ini mehr:** die Werte der Computergegner stehen in `thandor.ini`, Abschnitt `[ki]` (`PersistentSettings_RegisterSection("ki", …)`, `AiKiSection_Register` in `runtime.cpp` neben `KeyBindingsIni_Register`). `installiert = an` = Computergegner da. Eine `ki.ini` neben dem Spiel (Setup oder alt) übernimmt `AiKiSection_ImportFile` beim ersten Laden (erst nach dem Lesen der thandor.ini) und löscht sie; die alte bleibt als `ki.ini.alt`. Sind im Abschnitt schon Werte, schaltet die Datei die KI nur wieder ein. Das Setup schreibt beim Abwählen `installiert=aus` (ein doppelter Schlüssel: die spätere Zeile gilt).
- **Jdnr-Erklaerungen.txt:** `ModCatalog::ExplanationText()`, alle Mods, Gruppen und Schalter mit Schlüssel, Auswahl und Wert ab Werk; `write_mod_files <mods> <ki.ini> <erklaerungen>`.
- Tests ohne Spiel: `mod_catalog_test.cpp` 39 Fälle (6 Einträge, 60 Schalter in 18 Gruppen, Sandkasten). Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18l-eigen-1.0.8.patch`: `9afeffe962cc07a17c14566ac940604a0f2463e0fed502cc46ac1607cd4bdf5e`
- `open-thandor-ki-v18k-bis-v18l-eigen.patch`: `c17df706993fa993629a78e37960dffaabe0c847f03eef0a44d1444eed32bd9b`

## Davor: v18k-eigen (30.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18k-eigen-1.0.8.patch` (147 Dateien, +31991 / −263, geprüft), Schrittpatch `open-thandor-ki-v18j-bis-v18k-eigen.patch` (9 Dateien, +1124 / −478; 18j + Schrittpatch = 18k).

- **Mods mit Gruppen** (Wunsch: weniger Mods, Gruppen statt vieler Schalter): `ModGroup` in `mod_catalog.h`; jede Gruppe hat den Schalter `gruppe_<id>`, eine Gruppe aus gibt allen ihren Schlüsseln den `offValue` (`ModSettingsCore::GroupActive`, `EffectiveValues`). Vier Mods statt neun: `jdnr` (Fehlerbehebungen, Protokolle), `wegfindung` (Wahl crankerer/jandrenator; Wegsuche, Fahren, Platz machen, Versuche), `gefecht` (Kein Eigenbeschuss, Zielwahl), `spielhilfen` (Bauen, Anzeigen und Bedienung, Gegenseite). 54 Einzelschalter in 15 Gruppen.
- **KI-Module in der ki.ini:** `MODS[MOD_KI]` (Datei `ki.ini`, ohne `aktiv`) mit den Gruppen Angriff, Waffen und Technik, Basisbau, Land und Karte. Der Kopf der ki.ini steht jetzt als `ModCatalog::KI_BASE_TEXT` in der Tabelle (`AiImproved_DefaultIniText()` = `DefaultText(MODS[MOD_KI])`); `write_mod_files <mods> <ki.ini>` schreibt auch die ki.ini.
- Umgezogen: `wege_teilen` → KI (Angriff), `mauern_oeffnen` → Wegfindung (Platz machen), `golrathen` → Spielhilfen (Anzeigen). `schadensklappe`, `zielplatz`, `friedensvertrag` sind normale Schalter der Gruppe Anzeigen.
- **Eigenbeschuss:** Auswahl `eigene|verbuendete` (neu: `eigene` = `friendlyFire 1`), Gruppe aus = Original (`an`).
- **Umzug** (`ModSettingsCore::Migrate`, im Spiel `AiMods_Migrate18k`): Dateien von 18h..18j (`LEGACY_IDS`), jdnr/wegfindung/ki.ini ohne Gruppen und die ki.ini bis 18g → neue Dateien; was in 18j keine Datei hatte, ist aus; alte Dateien als `.alt`, die weggefallenen werden danach gelöscht (`g_FileSystemDelete`).
- **Forschung teilen** (`relations.cpp`): nur noch ab Zustand 8 (verbündet), dann einseitig alles (4 je Richtung und Durchlauf); befreundet teilt nichts mehr.
- **Hauptmenü:** „Open Thandor 1.0.8 + Jdnr 18k“, „+ KI“ nur mit Hauptmod und ki.ini (`FrontendVersionLabel_Text`). `AI_IMPROVED_VERSION_STRING` = „18k“, `AI_IMPROVED_VERSION_TEXT` = „Jdnr 18k“.
- `aufzeichnung` ab Werk aus. Protokoll: Gruppen aus und „Mods: geaenderte Werte: …“.
- Seite Jdnr: drei Ebenen (Übersicht → Mod → Gruppe), Zurück eine Ebene hoch, Standardwerte je Seite.
- Tests ohne Spiel: `mod_catalog_test.cpp` 37 Fälle (Gruppen, Umzug 18j/18g, frische 18k-Dateien neben alten). Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18k-eigen-1.0.8.patch`: `795f46fe24965f8ec68843c8eef8b83f152a8652e164161919042d1793fe6cbd`
- `open-thandor-ki-v18j-bis-v18k-eigen.patch`: `77830c7d53a289b000dd7dfda6dc5cbb3a1ddd763f3d1ecf27c6b4438bbb50fd`

## Davor: v18j-eigen (30.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18j-eigen-1.0.8.patch` (147 Dateien, +31341 / −259, geprüft), Schrittpatch `open-thandor-ki-v18i-bis-v18j-eigen.patch` (4 Dateien, +35 / −15; 18i + Schrittpatch = 18j).

- Testlauf 30.11. (Wine, Software-Renderer): zwei Fehler behoben.
  - `FrontendLevelSlider_Prepare`: `opponentSettingsGroup.labelFlags |= UI_LABEL_TEXT_IS_STREAM`, solange der Titel der eigene Text ist (sonst wurde der Zeiger als TextResourceId gelesen → leeres Kästchen); beim Rückweg zum Original wieder gelöscht.
  - `FrontendModsButton_Ensure`: ohne `mods\jdnr.ini` wird der Knopf aus der Kinderkette der Optionsseite genommen (vorher `UI_NODE_SUPPRESSED`, das ihn grau zeichnete).
- Mod-Dateien und ki.ini unverändert.

SHA256:
- `open-thandor-ki-v18j-eigen-1.0.8.patch`: `808db003200d06b89b65f6515a57ce0d3358265223dc8af3eb9613da0cda5579`
- `open-thandor-ki-v18i-bis-v18j-eigen.patch`: `5db041c0128578b9ea38fe41e3941367ed9e6040de76249cafa33271d3fc73d7`

## Davor: v18i-eigen (30.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18i-eigen-1.0.8.patch` (147 Dateien, +31321 / −259, geprüft), Schrittpatch `open-thandor-ki-v18h-bis-v18i-eigen.patch` (11 Dateien, +276 / −90; 18h + Schrittpatch = 18i).

- **Hauptmod `mods\jdnr.ini`** (`ModCatalog::MOD_JDNR`, MODS[0]): ohne sie (oder mit `aktiv = aus`) zählen alle anderen Mods als fehlend (`ModSettingsCore::EffectiveValuesAll`) und die KI-Werte der ki.ini ruhen – das Spiel verhält sich wie Open Thandor 1.0.8. Inhalt: `mauer_tempofix`, `tritium_tempofix`, `protokoll`, `aufzeichnung`, `wege_protokoll` (die Mod „fehlerbehebungen“ entfällt). Übergangsweise, bis Open Thandor Mods selbst einbinden kann.
- **Knopf „Jdnr“** (vorher „Mods“) nur, wenn `jdnr.ini` da ist (`FrontendModsButton_Ensure` unterdrückt ihn sonst). Das Häkchen „Verbesserte Wegfindung“ auf „Erweitert“ ist wieder Crankerers.
- **ki.ini = Computergegner:** fehlt sie, Original-KI (`g_AiImprovedKiInstalled`); keine Standard-ki.ini wird mehr geschrieben. `protokoll`/`aufzeichnung` wandern beim Umzug in die Hauptmod.
- **Wegfindung wählbar:** `PATHING_IMPROVED_AVAILABLE = true`; Schlüssel `wegfindung = crankerer|jandrenator` in `mods\wegfindung.ini` → `AiImproved_PathingChoice()`; `PathingMode_EffectiveSetting` nimmt bei 1 `PATHING_MODE_IMPROVED`, bei 2 `PATHING_MODE_ORIGINAL` (die eigene Fahrt liegt auf dem Original-Planer), sonst das Häkchen. Bei `crankerer` setzen die Werte der Mod alle eigenen Schalter auf aus. Netzwerk wie 1.0.8.
- **Protokoll:** `AiMods_LogActive` schreibt zu Spielbeginn „Mods: jdnr an, ki-module an, wegfindung an (jandrenator), …; ki.ini da“.
- **Setup:** Komponenten Hauptmod, Computergegner (abgewählt: `ki.ini` → `ki.ini.aus`), 8 weitere Mods. **Alle Mods in einer Zip:** `Jdnr-Mods-18i.zip`.
- **Tests ohne Spiel:** `mod_catalog_test.cpp` jetzt 34 Fälle (ohne Hauptmod alles aus, Wahl crankerer).
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18i-eigen-1.0.8.patch`: `a7ffdde39f5f454a3cf7522e9ea54a4fc4f0c0ff1847782d84be179c0c8662f4`
- `open-thandor-ki-v18h-bis-v18i-eigen.patch`: `26e16aa8a4938069d2cb832d334a9667c15a2d1c7305545141b646338d106da1`

## Davor: v18h-eigen (30.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18h-eigen-1.0.8.patch` (147 Dateien, +31134 / −258, geprüft), Schrittpatch `open-thandor-ki-v18g-bis-v18h-eigen.patch` (17 Dateien, +1257 / −432; 18g + Schrittpatch = 18h).

- **Mods** (Wunsch des Users: die KI bleibt die KI, alles andere Mods, abgekapselt, nur was man will): Tabelle `include/thandor/gameplay/ai/mod_catalog.h` (10 Mods, je Datei `mods\<id>.ini`), Werte in `mod_settings_core.h`. In `AiImproved_LoadSettings` gibt `AiMods_Apply` jeder Mod-Taste ihren Wert: aus der Datei, wenn sie da ist und `aktiv = an`, sonst den `offValue` (Original). Die ki.ini behält nur `stufe, reparaturen, schonfrist_minuten, zuschauen, zuschauen_alles, zusammenschluss, forschung_teilen, protokoll, aufzeichnung`.
  - Einmaliger Umzug (`AiMods_MigrateKiIni`): hat die ki.ini noch Mod-Schlüssel und ist mindestens eine Mod-Datei da, wandern die Werte in die Dateien, die ki.ini wird neu, die alte bleibt als `ki.ini.alt`.
  - Frische Dateien schreibt `tools/mods/write_mod_files.cpp` aus derselben Tabelle (für Setup und Zip).
- **Seite „KI & Mods“** (`ai_settings_panel.cpp`): Übersicht → Computergegner (ki.ini) oder eine Mod; Klick auf den Namen öffnet, Klick auf die Zelle schaltet `aktiv`. Neuer Knopf **„Mods“** auf der Optionsseite unter „Tastatur“, zur Laufzeit angehängt (`FrontendModsButton_Ensure`); die Knopfspalte der Vorlage ist dafür 32 Pixel nach oben gerückt.
- **Regler = Stufe** (`mission_briefing.cpp`): im Einzelspiel ohne „Original Thandor“ läuft `gameSpeedSlider` 0…7 und schreibt `stufe`; Titel „Computergegner: Stufe n – Name“; die Förderung bleibt dann 100 % (`session.cpp`). Sonst wie im Original 80…120 %.
- **Setup:** Komponentenseite mit allen Mods; abgewählte Mod-Dateien werden entfernt, vorhandene behalten ihre Werte.
- **Test ohne Spiel:** `tools/test/mod_catalog_test.cpp` (27 Fälle: jeder alte Schlüssel genau ein Platz, frische Dateien, fehlende Datei = Original, Umzug einer alten ki.ini).
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18h-eigen-1.0.8.patch`: `f89a3ae00c3fd9dd5e732433ed64809f6e93419476e9a76825b3b9b5d6924dec`
- `open-thandor-ki-v18g-bis-v18h-eigen.patch`: `4a6e4d0a4c3805f48651032d739da7ae7dc43d7a8acc035a86e2821f95608088`

## Davor: v18g-eigen (30.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18g-eigen-1.0.8.patch` (137 Dateien, +30301 / −250, geprüft), Schrittpatch `open-thandor-ki-v18f-bis-v18g-eigen.patch` (9 Dateien, +170 / −12; 18f + Schrittpatch = 18g).

- **Eigenbeschuss abschaltbar** (ki.ini `eigenbeschuss = an|aus|verbuendete`, ab Werk `aus`; Kern `include/thandor/gameplay/ai/friendly_fire_core.h`). Ursache im Original: `ShotModel_CastHitRays` nimmt über `ModelRuntime_RaycastCandidateListNearest` das nächste Modell auf der Flugbahn, gleich welcher Partei; `ArmyWeaponRuntime_IsBlockedByHitEntity` lässt eigene Einheiten als nicht blockierend durch – der Schütze feuert also durch die eigenen Reihen und trifft den Vordermann.
  - Neu: `ModelRuntime_RaycastCandidateListNearestFiltered` (picking.cpp) mit Rückruf zum Überspringen; der alte Aufruf ruft ihn mit `nullptr` (unverändert).
  - flight.cpp: bei Schaden (`targetClassImpactDamageQ12[0] >= 0`, also keine Reparaturstrahlen) und abgeschaltetem Eigenbeschuss überspringt `ShotModel_SkipFriendlyCandidate` Modelle, für die `AiImproved_ShotPassesArmy` wahr ist: gleiche Partei (1…7); bei `verbuendete` auch Parteien mit `AiImproved_RelationState >= FACTION_RELATION_STATE_FRIENDLY`. Das befohlene Ziel (`ARMY_COMMAND_MODE_TARGET_ARMY`) wird nie übersprungen.
  - Nur Einzelspiel; Originalmodus erzwingt `an`. Auswahl auch im KI-Einstellungsfenster.
- **Test ohne Spiel:** `g++ -O2 -std=c++17 -I include tools/test/friendly_fire_test.cpp` (13 Fälle).
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18g-eigen-1.0.8.patch`: `50434c49d9c6f889b7201dbb1ae006dafaaac31f00d12b3dc39b2c12fdb54445`
- `open-thandor-ki-v18f-bis-v18g-eigen.patch`: `9d5fc2852558e47c3c7fceb2bec51886441e1c1f932a78d365d94bf0a69453ec`

## Davor: v18f-eigen (28.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18f-eigen-1.0.8.patch` (geprüft), Schrittpatch `open-thandor-ki-v18e-bis-v18f-eigen.patch` (18e + Schrittpatch = 18f).

- **Friedensvertrag-Zeichen** (`treaty_icon_core.h`): zwei Dreiecke Spitze an Spitze, schattiert wie die gekreuzten Schwerter des Diplomatie-Menüs (helle Fläche links vom Grat, dunkle rechts, Ränder dunkler, kein Umriss). Sonst unverändert.
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18f-eigen-1.0.8.patch`: `c929c04768c38ccbd92e78b87042aa65705a428e888eb3ce09cf3f0c7b83bf33`
- `open-thandor-ki-v18e-bis-v18f-eigen.patch`: `cb6a45db3d140fd9edaba9e44c8c5902339c84876e67b3e52ca8b4cdb31ded50`

## Davor: v18e-eigen (28.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18e-eigen-1.0.8.patch` (132 Dateien, +30164 / −247, geprüft), Schrittpatch `open-thandor-ki-v18d-bis-v18e-eigen.patch` (10 Dateien, +474 / −110; 18d + Schrittpatch = 18e).

- **Hügelketten strenger** (ki.ini `huegelketten`, Kern `include/thandor/gameplay/ai/territory_core.h`): In `AiImproved_RefreshTerritory` gehört ein Feld zuerst dem nächsten Haupt-Samen (Start-HQ bzw. ältestes HQ); Pionierbasen und weitere HQs bekommen nur Felder, die kein Haupt-Samen erreicht. Bis 18d gewann der nächste Samen gleich welcher Art (Spiel des Users 27.11.: Pionierbasis von P2 bei 50/-20 nahm das Land vor seiner Basis bei 49/-16).
  - Hat eine Partei kein HQ mehr, ist aber noch aktiv (`factionLifecycleStates`), bleibt der Ort ihres letzten Haupt-HQs als Samen (Slot `AI_IMPROVED_LOST_HQ_SLOT`, im Protokoll „(HQ verloren)“; nur im Speicher, nach dem Laden ab dem nächsten gesehenen HQ).
  - `AiImproved_InForeignLand`: Mauerreihen (`AiMapSites_PlanWalls`, `AiMapSites_NextWallPiece`) und Türme der Kartendatei (`AiMapSites_CollectTowerCandidates`) nicht ins Land einer anderen Partei; eine Reihe braucht Kreuzung und mindestens die Hälfte der Stücke außerhalb fremden Landes (auf der Kette selbst, niemandes Land, erlaubt).
- **Friedensvertrag:** Symbol nur noch eine graue Sanduhr mit dunklem Rand.
- **Countdown:** wieder „F“, ohne Leerzeichen und ohne führendes Leerzeichen der Zeit („F2:04“).
- **Tests ohne Spiel:** `tools/test/territory_test.cpp` (17 Fälle), `treaty_icon_test.cpp` (52).
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18e-eigen-1.0.8.patch`: `59d6dce14a85c57f3497a818acc52b574c2cb73aa04a2e063f974a1e98d5ffcd`
- `open-thandor-ki-v18d-bis-v18e-eigen.patch`: `bdee2d5325a51af37e2e452a3cd8cd394a21b4ff7e05f220d7fa673f12c28017`

## Davor: v18d-eigen (28.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18d-eigen-1.0.8.patch` (130 Dateien, +29800 / −247, geprüft), Schrittpatch `open-thandor-ki-v18c-bis-v18d-eigen.patch` (9 Dateien, +512 / −14; 18c + Schrittpatch = 18d).

- **Friedensvertrag** (ki.ini `friedensvertrag = an`, `src/ui/ingame/hud.cpp`, Symbol in `include/thandor/ui/ingame/treaty_icon_core.h`): In `InGameDiplomacyPanel_FillRow` bekommt eine Zeile, deren Computerpartei noch Schonfrist hat (`AiImproved_PeaceTreatyMask`) und die der Spieler nicht als befreundet führt, statt des Beziehungssymbols ein eigenes Symbol: ein `gfx`-Asset im Speicher mit einer Unterressource in direkten ARGB-Farben (paletteIndex −1), so groß wie das Beziehungssymbol (0xA9…0xAB); `primaryTextureSource` des Knopfes zeigt darauf, der gedrückte Rahmen kommt wie bisher aus der Alternativtextur. Im Namensfeld (im Einzelspiel leer) steht die Restzeit in Grün.
  - `InGameOtherPlayerCommand_DispatchSelectedTarget`: Rechtsklick (`UI_COMMAND_ACTIVATION_RELATION_RESET_REQUEST_MASK`) auf das Vertragssymbol ruft `AiImproved_EndPeaceTreaty` (Schonfrist nur dieser Partei vorbei, Meldung), Linksklick wie bisher, außer die Karte legt die Beziehung fest.
  - `InGameDiplomacyPanel_UpdatePeaceTreaties` je Bild aus `InGameUiRoot_UpdateFrame`: baut das Menü neu, wenn ein Vertrag dazukommt oder endet, und schreibt die Restzeit.
  - Mit `FACTION_RELATION_FREEZE_ALL` bleibt das Menü sichtbar, solange ein Vertrag läuft; dann ohne Beziehungssymbole und ohne Beziehungsänderung.
- **Countdown:** ohne „F “ (passt wieder in das Feld wie der Missions-Countdown), Farbe der Parteien im Wechsel alle 10 s statt 2 s.
- **Test ohne Spiel:** `g++ -O2 -std=c++17 -I include tools/test/treaty_icon_test.cpp` (Symbol in fünf Größen, Zeittexte, Farbwechsel).
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18d-eigen-1.0.8.patch`: `4ea02ece5efb974137d7e12ab7b9cfbd1f5cc69461a717410e78c4e5223825f1`
- `open-thandor-ki-v18c-bis-v18d-eigen.patch`: `459355906e583780d7126b5c96615c0f8d5f3dc0fab2f2db5e9cabe78f9d3abc`

## Davor: v18c-eigen (28.11.2026)

Patch gegen v1.0.8 damals: `open-thandor-ki-v18c-eigen-1.0.8.patch` (127 Dateien, +29301 / −246, geprüft), Schrittpatch `open-thandor-ki-v18b-bis-v18c-eigen.patch` (17 Dateien, +266 / −26; 18b + Schrittpatch = 18c).

- **Gegenseite, Schonfrist:** `AiImproved_GraceShieldsBuilding` – in einer Gegenseite-Sitzung nimmt ein Gebäude (Modell ohne Beschleunigung) einer Computerpartei mit laufender Schonfrist keinen Treffer des Spielers: `ArmyRuntime_ApplyImpactDamageToRuntimeAndParent` kehrt vorher zurück (kein Schaden, keine Beziehungsänderung, kein Ende der Schonfrist); `AiCombatTarget_SelectBestCandidate` überspringt solche Ziele für die eigenen Einheiten.
- **Gegenseite, Sieg:** Sieg erst, wenn keine aktive, nicht befreundete Partei mit Modellen mehr übrig ist (`EnemySide_RemainingOpponents`). `InGameConditionRuntime_EndTriggerFaction` fragt vor dem Endfilm `EnemySide_DefersMissionEnd`; `EnemySide_CheckMissionEnd` beendet die Mission, wenn alle weg sind. Zielanzeige mit `MissionObjective_BuildOpposing(…, EnemySide_OpponentsBeyondMission())`.
- **Zielplatz** (ki.ini `zielplatz = an`): Wegpunkt-Markierung (EWAYP0) der ausgewählten Einheiten an `movementTargetWorldX/Y` statt an `pathCoordinate0/1`; weit verteilte Auswahl bekommt Ringplätze (`ArmyFormation_SendSelectionLightFirst`) auch ohne `aufstellung`.
- Im Spiel nicht getestet.

SHA256:
- `open-thandor-ki-v18c-eigen-1.0.8.patch`: `325dfc464378ad9aa27726555bbd2b7a2eecc850ce354fd2850468c0cc9ea92e`
- `open-thandor-ki-v18b-bis-v18c-eigen.patch`: `5c7b3e9828868873a6b925206c85d7beebd1be18ae55f754c9d28a29aeb7ef2c`

## Davor: v18b-eigen (28.11.2026)

Patch gegen v1.0.8: `open-thandor-ki-v18b-eigen-1.0.8.patch` (126 Dateien, +29060 / −245, mit `git apply --check` geprüft), nur die Änderung seit 18a: `open-thandor-ki-v18a-bis-v18b-eigen.patch` (11 Dateien, +1109 / −14; 18a + Schrittpatch ergibt genau 18b).

- **Schadensklappe** (`src/ui/ingame/damage_flap.cpp`, Kern `include/thandor/ui/ingame/damage_flap_core.h`, ki.ini `schadensklappe = an`): Die graue Platte unter dem THANDOR-Logo (Fortsetzung von panel0.gfx Unterressource 5 unter Zeile 600) fährt nach unten, solange der Zeiger das Zielkreuz (`WORLD_CURSOR_TARGET`) zeigt. Dahinter nur Text: Name, Panzerung, Schaden einer Salve der Auswahl gegen die Zielklasse (`ShotDefinition.targetClassImpactDamageQ12`), Schaden pro Sekunde (`reloadTicks`, Schüsse je Salve), Dauer bis die Panzerung weg ist; für Reparaturfahrzeuge auf eigenen Einheiten die Reparatur.
  - Knoten in Modulspeicher wie das Zielfenster von 1.0.8, hinter `sidePanelFrameBottomCap` eingehängt (`DamageFlap_AttachToRoot` / `DetachFromRoot` in `startup.cpp`), Aktualisierung je Bild in `InGameUiRoot_UpdateFrame` nach dem Zeiger (`DamageFlap_UpdateFrame(cursorFrame)`).
  - Öffnen nach 0,2 s auf dem Ziel, Schließen nach 0,5 s ohne Ziel, Weg 0,25 s in Echtzeit (an beiden Enden langsam). Die Platte wird tiefer noch einmal gezeichnet, auf den Schacht beschnitten.
  - Schacht am Bild `docs/images/hero.jpg` gemessen (12 bzw. 13 Pixel von den Rändern der Seitenleiste), im Spiel nicht gesehen.
  - Stufen 6/7: die stärkere Panzerung der KI ist eingerechnet (`AiImproved_PreviewDamageFromPlayer`, ohne Protokollzeile; `AiImproved_ScaleDamageFromPlayer` rechnet unverändert).
- **Test ohne Spiel:** `g++ -O2 -std=c++17 -I include tools/test/damage_flap_test.cpp` (51 Fälle).
- Im Spiel nicht getestet (kein Wine, keine Spieldaten).

SHA256:
- `open-thandor-ki-v18b-eigen-1.0.8.patch`: `9d9f8cd6a4bd4737c476e2366a52ed4af0ce8f3d6b541799ce6c3a82c11879eb`
- `open-thandor-ki-v18a-bis-v18b-eigen.patch`: `1014fc136a542e574f6f6c6cd13dd7a3f9499731de45065ad980f7a6e7634fe1`

## Davor: v18a-eigen (28.11.2026)

Patch gegen v1.0.8: `open-thandor-ki-v18a-eigen-1.0.8.patch` (122 Dateien, +27965 / −245, mit `git apply --check` geprüft), nur die Änderung seit 17w: `open-thandor-ki-v17w-bis-v18a-eigen.patch` (19 Dateien, +821 / −10, ebenfalls geprüft; 17w + Schrittpatch ergibt genau 18a).

- **Gegenseite** (`src/gameplay/session/enemy_side.cpp`, Kern `include/thandor/gameplay/session/enemy_side_core.h`, ki.ini `gegenseite = aus / auto / 2..7`, ab Werk aus): Der Spieler führt in einer Kampagnen-Mission eine Partei der Gegner, Ares spielt der Computer. Am Levelskript wird nichts geändert.
  - **Start:** `InGameRuntime_InitializeNewSession` ruft vor `InGameNewSession_ResetSessionState` `EnemySide_ApplyBeforeNewSession`. Aus dem LEV-Abbild: aktive Parteien, Gruppenmasken für verbündet/befreundet (`relationState8/4FactionGroupMasks`, mit der Eigenheit der leeren ersten Gruppe), Parteien mit Endbedingung, Startobjekte je Partei (`LevelInitialArmyPlacementRecord20`). Wählbar ist eine aktive Partei mit Startobjekten, die nicht zur Seite einer Partei mit Endbedingung gehört; `auto` nimmt die mit den meisten Startobjekten. Gesetzt wird nur `factionAssignment.factionAssignmentIndex` im Frontend-Spielerblock, danach läuft der Weg des Originals für einen Spieler dieser Partei. Ist die Startkamera oder sind die Startrohstoffe des Platzes leer, kommen sie aus dem Platz der Missions-Partei.
  - **Ende:** `InGameConditionRuntime_RequestEndMovie` kippt die Filmvariante schon für eine nicht befreundete Partei, Ares' Niederlage-Trigger ist also der Sieg des Spielers. Neu am Ende von `InGameConditionRuntime_UpdateScheduledRecords` (`EnemySide_CheckMissionEnd`): Niederlage, wenn die eigene Partei kein Modell mehr hat; und Ende, wenn alle Parteien mit Endbedingung am Ende sind, das Original aber weiterlaufen ließe (zwei übrige Parteien nicht verbündet). `startup.cpp` merkt sich vor dem Endfilm, ob es eine Gegenseite-Sitzung war: allgemeiner Film statt Kampagnenfilm (`end_movie.cpp`), kein Eintrag im Kampagnen-Fortschritt, `OldUnitRuntime_ResetPendingTables`, Kampagne freigeben und zurück zur Szenarioauswahl (`main_loop.cpp`).
  - **Erkennung** nur am Zustand (`EnemySide_SessionActive`): lokale Kampagnen-Sitzung, deren lokale Partei keinen eigenen End-Trigger hat, während eine andere einen hat. Gilt damit auch für geladene Spielstände.
  - **Zielanzeige:** `MissionObjective_BuildOpposing` baut Zeile 1 und den Fortschritt aus den Niederlage-Triggern (Variante 0) der anderen Parteien; zwei Trigger einer Partei als „A oder B“, mehrere Parteien ohne Einheiten als „Alle Gegner vernichten“.
- **Seite KI-Einstellungen:** Zeile „Kampagne: Gegenseite spielen (Partei)“; ein Schlüssel, der in einer älteren ki.ini fehlt, zeigt „aus“.
- **Test ohne Spiel:** `g++ -O2 -std=c++17 -I include tools/test/enemy_side_test.cpp` (Parteiwahl, 24 Fälle).
- Im Spiel nicht getestet (kein Wine, keine Spieldaten).

SHA256:
- `open-thandor-ki-v18a-eigen-1.0.8.patch`: `2740ba0ea7bbd5d36873bb84b4308e7f43606bc6d05bb4ee78fe9bb4818cf544`
- `open-thandor-ki-v17w-bis-v18a-eigen.patch`: `b4351eb11b31eeb8f1981fee0b4054ae24d3be6dcb3aa00e4859b0463d275ac0`

## Davor: v17w-eigen (27.11.2026)

Patch gegen v1.0.8: `open-thandor-ki-v17w-eigen-1.0.8.patch` (mit `git apply --check` geprüft), nur die Änderung seit 17v: `open-thandor-ki-v17v-bis-v17w-eigen.patch` (ebenfalls geprüft).

- **Vorausschau** (`src/gameplay/army/lookahead.cpp`, ki.ini `vorausschau`): Endet eine Planung in `EntityPathing_ResolveDestinationAndRebuildRoutes` mit einer Rückverfolgung vor dem Ziel, wird nach der Gruppenplanung dasselbe Kostenfeld (es liegt noch auf dem primären Raster, die Gruppenplanung arbeitet auf der Kopie) von dem gewählten Punkt aus erneut mit `GridPathCost_BacktrackBestHexRoute` zurückverfolgt, bis zu 4-mal. Punkte nur ab 1,5 Feldern Abstand und nicht in den letzten 4 Feldern vor dem Ziel. Am Anfang von `ArmyRuntime_UpdateMovementAndWaypoints` nimmt die Einheit den nächsten Punkt 1,25 Felder vor dem jetzigen (oder wenn sie ihn erreicht hat), ohne `ROUTE_POINT_REACHED` und ohne Planung, wenn `GridPathLine_TestHexSegmentBlocked` von ihrer Stelle aus frei meldet (eigene Scheibe gehoben). Verworfen bei neuer Planung, anderem Routenende, verschobenem Routenpunkt (Gruppenplanung einer anderen Einheit), Zusammenstoß weit vom Punkt und nach 12 s.
- **Fahrend ausweichen** (`src/gameplay/army/avoid.cpp`, Kern `include/thandor/gameplay/army/avoid_core.h`, ki.ini `ausweichen_fahrend`): Je Simulationsschritt ein Abbild aller beweglichen Boden- und Wassereinheiten (Geschwindigkeit aus dem Weg seit dem letzten Schritt, Eimer zu 4×4 Feldern). In `ArmyGroundMovement_SteerAndDrive` prüft jede fahrende Einheit ab 1 Feld vor dem Routenpunkt (3 Felder vor dem Endziel) die Zeit bis zur Berührung (Radien + 0,09 Felder). Fahrende Rad-, Ketten- und Wassereinheiten zählen gegenseitig (Testgeschwindigkeit 2 v − v_Wunsch), stehende, Laufmaschinen und Gleiter wie sie fahren. Bei Berührung innerhalb 1,5 s: Wahl unter ±4 Schritten zu 15°, voll/halb, geradeaus auch kriechend (15 %); Kosten 0,5 · 30 / Zeit bis Berührung + Abstand zum Wunsch, rechts billiger (0,04 je Schritt), Wechsel der Wahl +0,1. Richtungen über 60° von der Ausrichtung oder mit belegtem Boden ein Feld voraus (`GridScratch_TestProjectedCellMaskBands`, eigene Scheibe gehoben) fallen weg. Ergebnis: Lenkrichtung und Tempodeckel für diesen Takt. Vorbild RVO (van den Berg u. a. 2008), kein Code aus RVO2.
- **Tests ohne Spiel:** `tools/test/lookahead_test.cpp` (Kette: jeder Punkt näher am Ziel, Strecke frei, 13–43 % weniger Planungen, Punkte wie bei Neuplanung) und `tools/test/avoid_test.cpp` (8 Fälle, ohne Ausweichen 7 festgefahren, mit Ausweichen alle angekommen).
- Im Spiel nicht getestet (Wine lief nicht).

SHA256:
- `open-thandor-ki-v17w-eigen-1.0.8.patch`: `4be5c87f1b71b72977b9dc4b1c1c100d36ec3b6804d84f889d86c6c90055973e`
- `open-thandor-ki-v17v-bis-v17w-eigen.patch`: `4293debeb37dbd1d1536a030dee21543339a60e11b526a1682044a225b50ca7d`

## Davor: v17v-eigen (26.11.2026)

Patch gegen v1.0.8: `open-thandor-ki-v17v-eigen-1.0.8.patch` (mit `git apply --check` geprüft), nur die Änderung seit 17u: `open-thandor-ki-v17u-bis-v17v-eigen.patch`.

- **Gezielte Wegsuche** (`src/world/pathing/own_search.cpp`, Kern in `include/thandor/world/pathing/own_search_core.h`, ki.ini `astar`): In `EntityPathing_ResolveDestinationAndRebuildRoutes` ersetzt A* beide Aufrufe von `GridPathCost_PropagateWeightedHexNeighbors`. Gleiche Schrittkosten (4/3/12), gleiche Wände (Bit 31, Sperrband nur mit Präsenzbit), besuchte Zellen werden nicht erweitert. Offene Liste nach Kosten + 3 · Hexabstand zur Einheit, Ende sobald die Einheit oder ein Nachbar entnommen ist. Die Rückverfolgung des Originals (`GridPathCost_BacktrackBestHexRoute`) läuft unverändert. Vorbild MicroPather (zlib), kein Code daraus.
- **Gelände-Flächen** (ki.ini `regionen`): Zusammenhangskomponenten je Gelände-Bit (Bit 31 + Terrain-Bit der Fahrklasse), neu gezählt nach `GridScratch_RebuildTerrainAndRuntimeClassificationMasks`. Ziel in anderer Fläche als die Einheit: vor dem Linientest Ersatz durch die nächste Zelle der eigenen Fläche.
- **Test ohne Spiel:** `g++ -O2 -std=c++17 -I include tools/test/own_search_test.cpp` vergleicht A* mit einer Kopie der Original-Flut. 131er Raster, 160 Planungen: Wegkosten in allen Fällen gleich, 3- bis 6-mal schneller.
- **Bauplatz streng** (`construction.cpp`, ki.ini `bauplatz_streng`): `AiConstruction_DoorOpenness` auch bergab und bei Stufen über 0,45; im letzten Schritt mindestens 2 Einheiten freier Boden vor dem Tor statt nur des Torpunkts; `KeepsUnitsFree` auch in den Schritten 2 bis 5; der alte letzte Schritt als Schritt 6 erst nach 3 min (Fabriken) bzw. 1 min Warten.
- `AiArmyCandidate_AddIdleFactoryAssets` lässt unbewaffnete Fahrgestelle (`AiImproved_BuildVariantHidden`) aus; Spielerprotokoll nennt ARM 345 „Laserspule“.
- Im Spiel nicht getestet (in der Sitzung lief Wine nicht).

## Inhalt
| Datei | Was |
|---|---|
| `open-thandor-ki-v17u-eigen-1.0.8.patch` | der ganze KI-Stand gegen **v1.0.8** (100 Dateien, +24463 / −242) |
| `open-thandor-ki-v17t-bis-v17u-eigen.patch` | nur die Änderungen seit v17t-eigen (`bd1cd12e`, 16 Dateien, +1580 / −17) |
| `commits-auf-1.0.8.txt` | die Arbeitsschritte auf 1.0.8 (41) |
| `ki-plaetze-55-karten.zip` | die Kartendateien aller 55 Karten (unverändert seit v17n) |
| `ki.ini` | alle Schalter mit Standardwerten (Stufe 0), neu: `kurven`, `warten`, `ankommen`, `gleiter` |
| `ki-werte.ini` | unverändert |

SHA256:
- `open-thandor-ki-v17u-eigen-1.0.8.patch`: `7e15798d7f87f619193d75bda8d8cb2e671d4681ad17a79a3913b675af838ca2`
- `open-thandor-ki-v17t-bis-v17u-eigen.patch`: `b3879447c58ea85f26254e1fe6ffa3f16cd7f78a3baff868cd34ab5159605a10`

Anwenden (mit `git apply --check` gegen `v1.0.8` geprüft, der kleine Patch gegen v17t-eigen):
```
git checkout v1.0.8
git apply open-thandor-ki-v17u-eigen-1.0.8.patch
```

## Neu in v17u-eigen: eigener Fahrkern und die Seite „KI-Einstellungen“ (nur Einzelspiel, nie mit „Original Thandor“)
Wunsch des Users (25.11.): „greife im Kern des Spiels ein, möglichst tief“, eigener Code statt der verbesserten Wegfindung von 1.0.8 (die bleibt aus, `PATHING_IMPROVED_AVAILABLE = false`), erst nur im Einzelspiel; die Schalter der `ki.ini` in die Optionen. Grundlage sind die Ursachen und die Messarena aus `docs/plans/pathfinding.md` (P1–P8); der Code ist neu (`src/gameplay/army/drive_own.cpp`, `include/thandor/gameplay/army/drive_own.h`). Vier neue Schalter, Standard `an`: `kurven`, `warten`, `ankommen`, `gleiter` (`AiImproved_CurvesActive` …).

- **`kurven`** (`ArmyGroundMovement_SteerAndDrive`, Zweig ohne `Pathing_Improved()`): statt des Original-Tests (Fehler > Grenze → `movementAdvancePerTickQ12 = 0`, im Stand drehen; Grenze 45°, innerhalb `headingErrorInterpolationDistanceQ12` jedes Routenpunkts bis 1,4°):
  - `OwnDrive_CurveAllowsDriving`: am Endziel (Routenpunkt = `movementTarget` ± 0x40, keine Wegpunkte in der Warteschlange, keine Linie) gilt die Original-Grenze; sonst im Stand drehen erst über 60°.
  - `OwnDrive_CurveAdvance` nach `ArmyRuntime_UpdateActivationMetricAndPlayStartSound`: volle Geschwindigkeit bis 45°, bis 60° linear auf 60 %; Deckel gegen Kreisen: v ≤ Drehrate · Abstand · π/16 / sin(Fehler) (Winkel in 1/65536).
  - Gilt für die Klassen in `SteerAndDrive` (Rad, Kette, Wasser), nicht für Laufmaschinen (`walker.cpp` unverändert).
- **`warten`** (`OwnDrive_HoldForBlocker`, in `drive_ground.cpp` statt `PathingYield_HandleBlocked` und in `drive_banking.cpp`): Bei einem Zusammenstoß mit einer beweglichen eigenen oder verbündeten Einheit (Beziehung ≥ befreundet) wird `ARMY_MOVEMENT_ROUTE_POINT_REACHED` nicht gesetzt (keine Neuplanung).
  - Budget: gleiche Richtung (≤ 60°) 30 Takte, quer 15, stehend 20 (`ArmyEvade_RequestStepAside` bittet sie weg).
  - Gegenverkehr (≥ 120°, voraus): die Einheit ohne Vorrang (KI vor Mensch, sonst höherer Slot) bekommt einen Seitenschritt (`movementWorld` neben sich, `CanStandAt` am Punkt und in der Mitte; Flags, Rückfall und Endziel bleiben), die andere wartet 15 Takte; ohne Platz für den Schritt planen beide sofort wie im Original.
  - Budget aufgebraucht: `retryCountdown = 0`, also sofort neue Planung statt der 64 Takte des Originals.
  - Berichtigung: `ausweichen_verbuendete` (v17s) erweitert `PathingYield_*` von 1.0.8; das läuft nur mit `Pathing_Improved()` und war in v17s-eigen und v17t-eigen darum nur zum Teil wirksam (nur `evade.cpp`). `warten` bringt das Warten hinter dem Verbündeten und den Seitenschritt im Gegenverkehr in der eigenen Ausgabe zurück.
- **`ankommen`** (`OwnDrive_TestArrived` in `ArmyRuntime_UpdateMovementAndWaypoints`, vor der Neuplanung am Routenpunkt und vor `ArmyRuntime_StartDirectMoveCommand` am Routenende): innerhalb 3 Einheiten vom Endziel, nicht `LOCKED`/`TARGET_FOLLOWING`/mit Wegpunkten, keine Linie: angekommen, wenn eine stehende eigene oder verbündete Einheit das Ziel belegt (Radien + 0x400), oder nach 3 Planungen ohne 0x400 näher zu kommen. Dann wie die Ankunft des Originals (Flags gelöscht), Ziel, Routenpunkt und Rückfall = Position.
- **`gleiter`** (`drive_banking.cpp`, neuer Routenpunkt): `OwnDrive_GliderSpeedShareQ12` statt Geschwindigkeit und Drehrate auf 0: Winkel zwischen altem Weg (zum alten Punkt, steht er darauf: seine Blickrichtung) und neuem Weg ≤ 20° → Tempo bleibt, bis 90° → Anteil cos, darüber wie im Original.
- Protokoll alle 5 Minuten: „Fahrt: n Takte in der Kurve gefahren statt im Stand gedreht; gewartet …, … im Gegenverkehr ausgewichen; angekommen am besetzten Ziel …, nach Versuchen …; Gleiter behielten das Tempo …“.

**Seite „KI-Einstellungen“** (`src/ui/frontend/ai_settings_panel.cpp`, gebaut wie `key_bindings_panel.cpp`):
- In der eigenen Ausgabe wird das Häkchen `advancedPathingCheckbox` zum Knopf „KI-Einstellungen …“ (`TEXT_ID_AI_SETTINGS_BUTTON`, neuer Block `TEXT_ID_PROJECT_BASE + 0x400`). `FRONTEND_ACTION_ADVANCED_PATHING` öffnet die Seite statt umzuschalten.
- Die Seite nutzt `keyBindingsPage` (settingsSubPageStack Seite 1) als Wirt mit eigenem Titel (`keyBindingsTitle.text`); `FrontendKeyBindingsAction_OpenPage` gibt Titel und Platz zurück (`FrontendAiSettingsPage_ReleaseHost`).
- 54 Zeilen (4 Gruppen, 50 Schlüssel), Klick nächster Wert, Rechtsklick Wert davor; Knöpfe „Standard“ und „Zurück“ (Aktionsseite 0x31).
- `AiImproved_IniValue` / `AiImproved_IniDefaultValue` / `AiImproved_IniSetValue` in `improved.cpp`: lesen und ändern genau eine Zeile `schluessel = wert` der `ki.ini` (Kommentare bleiben, fehlender Schlüssel ans Ende), danach werden die Einstellungen beim nächsten Gebrauch neu gelesen.

Messung in der Wegfindungs-Arena (`tools/test/make_arena.py --scenario pathing`, Auswertung wie `run_pathing.py`, unter Wine; Original = `OPEN_THANDOR_ORIGINAL=1`, stimmt mit `pathing_baseline.json` überein):

| Fall | Original | 17u-eigen |
|---|---|---|
| Engstelle, Formation (Panzer) | 74,6 / 99,0 s, Drehen 14,1 s/E | 68,5 / 88,5 s, Drehen 7,4 s/E |
| Engstelle, Punktbefehl | 4 von 10 angekommen | 10 von 10 |
| Gleiter | 29,6 / 36,9 s | 26,3 / 31,5 s |
| freies Feld | 55,1 / 65,9 s | 55,6 / 68,6 s |
| Gegenverkehr | 46,7 / 58,3 s | 48,9 / 62,2 s |
| Jeeps an der Engstelle | 38,8 / 47,3 s | 42,0 / 52,4 s |
| Laufmaschinen | 52,5 / 62,1 s | gleich |

(Mittel / letzte Ankunft; 17u mit allen eigenen Regeln an, auch denen aus 17t.)

Verworfen nach Messung: weitere Kurven bis 100° (Wege länger als die gesparte Drehzeit); lange Wegstücke (Rückverfolgung ohne die Scheiben der Einheiten: halb so viele Neuplanungen, aber beim Punktbefehl nur 3–6 von 10 angekommen).

Im Spiel (Wine, Stufe 5, alle Parteien KI, je 60 min; die vier neuen Schalter an gegen aus, alles andere an):

| | an | aus |
|---|---|---|
| Massiver Angriff (Startwerte 1001, 2002), festgefahren 30–60 min | 8 % | 8 % |
| … „steht fest“ je 100 Einheiten-Proben | 105 | 107 |
| … Angriffe | 48 | 31 |
| Deja Vu (ein Lauf), festgefahren 30–60 min | 19 % | 50 % |
| … „steht fest“ | 204 | 332 |

- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17u-eigen“, Protokoll „KI-Patch 17u-eigen“.
- Nicht getestet: mit einem Menschen im Spiel; das Setup unter Windows.

## Neu in v17s-eigen: verbesserte Wegfindung von 1.0.8 fest aus
- `PATHING_IMPROVED_AVAILABLE = false` in `include/thandor/world/pathing/mode.h`: Einzelspiel, Netzwerk und geladene Spielstände laufen mit der Original-Wegfindung (`Pathing_Improved()` ist immer falsch), dazu Ausweichen/Aufstellung aus der `ki.ini`.
- Lobby meldet nur den Original-Modus, das Häkchen „Verbesserte Wegfindung“ ist immer ausgegraut (`lobby.cpp`, `display_settings.cpp`).
- `tools/installer-ki-eigen/ki-eigen.nsi`: Setup in einen vorhandenen Thandor-Ordner, sichert `thandor.exe`/`.sym`/`SDL3.dll`, eine vorhandene `ki.ini` bleibt.

## Neu in v17t-eigen: eigene Wegfindung über dein Wegenetz (nur Einzelspiel, nie mit „Original Thandor“)
Wunsch des Users (25.11.): die Wegfindung neu, dein Wegenetz nutzen, eine Gruppe einmal auf verschiedene Linien verteilen, wo es nur wenige gibt, Pflicht hintereinander zu fahren; dazu der in v17s nur gemessene Punkt (fremde Fahrpläne) und Einheiten, die zurücksetzen. Der lokale Planer bleibt der des Originals (`EntityPathing_*`); neu ist die Schicht darüber in `src/gameplay/army/lines.cpp` (`include/thandor/gameplay/army/lines.h`). Gilt für Rad-, Ketten- und Laufeinheiten aller Parteien auf jeder Stufe. Jeder Teil hat einen Schalter (`AiImproved_LinesActive`, `…SingleFileActive`, `…NoPushActive`, `…ReverseActive`); „Original Thandor“ schaltet alle ab.

- **Wegenetz** (`LoadNetwork`): die Zeilen `weg`, `wegalt` und `quellweg` aus `ki-plaetze/<karte>.txt` (Name über das neue `AiMapSites_LevelFileNameOf`) werden zu einem Graphen; Knoten sind die genauen Q12-Punkte deiner Linien (Eimer zu 2 Einheiten für die Suche). Fehlt die Datei noch (Editor-Karte, `ki_plaetze.exe` rechnet noch), versucht es das Spiel alle 20 s, höchstens zehnmal.
- **Engstellen** (`MeasureWidth`, `FindSections`): an jedem Knoten die Breite quer zur Linie (Achse = Mittel der verdoppelten Kantenwinkel, Schritte zu 0,2 Einheiten auf dem Scratch-Raster, Geländeklasse = die häufigste Bodenklasse der Karte). Engstelle = zusammenhängende Knoten unter 3,25 Einheiten Breite, mindestens 3 Knoten und 3 Einheiten zwischen den Enden. Protokoll „Linien: Wegenetz aus …“ und eine Zeile je Engstelle; Testhilfe `OPEN_THANDOR_LINES_DUMP=1` schreibt `linien_<karte>.ppm`.
- **`linien`** (`Lines_OnMoveStarted` am Ende von `ArmyRuntime_StartRoutedMoveCommand` und `…StartMoveCommandWithFallbackWaypoints`): Fahrten ab 12 Einheiten von Rad-, Ketten- und Laufeinheiten.
  - Dijkstra von allen Knoten bis 8 Einheiten um die Einheit zu allen Knoten bis 8 Einheiten um das Ziel. Kante = Länge × 2 in einer Engstelle × (1 + 3 · Nutzung).
  - Bis zu 3 Linien je Gruppe: höchstens beste · 1,35 + 6 Einheiten lang und höchstens 70 % gemeinsam. Ist die Luftlinie offenes Gelände, gilt eine Linie nur bis 1,25 · Luftlinie + 4.
  - Gruppe (`LineBatch`, 16 Plätze): dieselbe Partei, Ziele bis 8 und Starts bis 16 Einheiten auseinander, innerhalb von 15 s (die Wellen der KI). Jede Einheit bekommt einmal eine Linie (Kosten Einstieg + Rest + 3 Einheiten je schon zugeteilter Einheit) und behält sie.
  - Fahrt: Routenpunkte alle 10 Einheiten, an Kurven über 60° und an Ein- und Ausfahrt einer Engstelle. Je Punkt ein Abschnitt mit dem Original-Planer (`EntityPathing_ResolveDestinationAndRebuildRoutes`), `movementTarget` bleibt das Endziel. Ist der Abschnitt gerade offen (Probe alle 0,4), wird nur `fallbackPosition`/`movementWorld` gesetzt, ohne Neuplanung. Weiter in `Lines_UpdateLeg` (Anfang von `ArmyRuntime_UpdateMovementAndWaypoints`, 1,6 Einheiten am Punkt oder schon vorbei) und `Lines_ContinueRoute` (Routenende erreicht). Ändert sich der Befehl (anderes Ziel, gesperrt, direkte Folgefahrt), fällt die Linie weg.
- **`hintereinander`** (`UpdateSections`, `Lines_HoldThisTick` in `drive_ground.cpp`): In einer Engstelle fährt nur eine Richtung der eigenen und verbündeten Einheiten. Drin zählt, wer vorankommt oder vor weniger als 3 s eingelassen wurde.
  - Wer sich nähert (Proben 1,2/2,2/3,2 Einheiten voraus), wartet bei Gegenverkehr, solange die andere Seite schon 3 s wartet („die Gegenseite ist dran“, wie eine einspurige Brücke) oder solange der zuletzt Eingelassene noch keine 1,6 Einheiten drin ist.
  - Nach 12 s Warten wird er trotzdem eingelassen. Wer hinter einem Wartenden fährt, schiebt ihn nicht hinein (`Lines_IsQueued` in `ArmyEvade_RequestStepAside`).
- **`nicht_wegschieben`** (`route.cpp`, `EntityPathing_UpdateRouteSegment`): Der Befehl 'T' an eine andere Einheit (Start verlegt oder Abschnitt blockiert) entfällt für stehende Einheiten (`Lines_KeepInPlace`: nicht aktiv, nicht gesperrt). Fahrende behalten das Original; sie auf ihrer Linie zu lassen, brachte im Test mehr Zusammenstöße.
- **`zuruecksetzen`**:
  - Im Weg stehend (`ArmyEvade_StepAside`, braucht `ausweichen`): zuerst entlang der eigenen Achse weg vom Blockierten (`Lines_StepBackHeadings`: Blick bis 45° gleich → vorwärts, ab 135° → rückwärts ohne zu wenden, quer → erst rückwärts, dann vorwärts; je 1× und 2× Schrittlänge), danach die fünf alten Richtungen. Ohne eigenen Befehl fährt die Einheit nach 8 s auf ihren Platz zurück (höchstens 3-mal je Minute, nach 40 s aufgegeben).
  - Selbst festsitzend (`Lines_NoteBlocked` nach `ArmyEvade_RequestStepAside` in `drive_ground.cpp`, `UpdateReversing`): nach 4 s gegen eine Einheit, die nicht weicht, 2,5 Einheiten rückwärts (`StartReverse`: Punkt hinter dem Heck, in einer Engstelle hinaus bis 1,5 hinter ihr Ende, höchstens 10, `CanStandAt` am Punkt und in der Mitte), danach 1,5 s Pause und neuer Versuch. Hinter einer Einheit in gleicher Richtung wird gewartet; stehender Blocker 2× so lang, Feind 3×, Gebäude 2×. Bei Gegenverkehr setzt nur der ohne Vorrang zurück (`HasPriority`: in der Engstelle der früher Eingelassene, sonst Mensch vor KI, sonst niedrigerer Slot). Ein Wartender, der dem anderen entgegenschaut, macht nach 1 s Platz.
  - Rückwärts fahren: `Lines_ReverseThisTick` in `drive_ground.cpp` dreht das Wunschziel um 180°, halbe Geschwindigkeit, Prüfung der Bahn mit Drehung + 180°.
- **Protokoll** alle 5 Minuten (Zähler je 5 Minuten): „Linien: n Fahrten ueber das Wegenetz (g Gruppen auf zusammen l Linien verteilt, o ohne Weg im Netz); Engstellen: e eingelassen, w-mal gewartet (laengste s s, t nach Ablauf eingelassen)“ und „Linien: nicht weggeschoben n stehende; zurueckgesetzt: i im Weg (r rueckwaerts), s selbst (h bei Gegenverkehr), z zurueck auf den Platz; Linienabschnitte a gerade, b geplant“.
- Zustand nur im Modul, nicht im Spielstand: nach dem Laden fahren die Einheiten bis zum nächsten Befehl wie das Original.
- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17t-eigen“, Protokoll „KI-Patch 17t-eigen“.

Gemessen (Wine, Stufe 5, alle Parteien KI, je 60 min). Festgefahren = aktive Bewegung, kein Kampf, ≥ 15 s auf der Stelle; „steht fest“ = Meldungen „steht bei … fest“ je 100 Einheiten-Proben:

| Massiver Angriff, Startwert 1001 / 2002 | festgefahren 30–60 min | „steht fest“ | Angriffe |
|---|---|---|---|
| alles an | 13 % / 8 % | 170 / 85 | 16 / 11 |
| ohne Linien (`linien = aus`) | 9 % / 20 % | 92 / 257 | 18 / 33 |
| alles aus (die vier Schalter) | 24 % / 14 % | 220 / 167 | 24 / 15 |

- Zusammen: 11 % / 16 % / 19 %. Mit Linien weniger Angriffe (27 gegen 39 und 51) und etwas weniger Einheiten, Ursache nicht untersucht. Streuung groß.
- Deja Vu (Luke 2), ein Lauf je Einstellung: festgefahren 30–60 min 36 % an, 40 % aus; „steht fest“ 334 und 286. Kein klarer Unterschied.
- Erste Fassung mit Routenpunkten alle 2,5–4 Einheiten: spät (ab 60 min) 25–35 % festgefahren gegen 17–24 % ohne Linien. Darum die groben Punkte.
- Nicht wegschieben: ohne Regel 990–1180 stehende Einheiten weggeschickt (230–320 Verteidiger), mit Regel 280–300 (keine Verteidiger; das sind gesperrte Einheiten, die gerade aus der Fabrik fahren — `ARMY_MOVEMENT_LOCKED`, bewusst ausgenommen).
- „Original Thandor“ (`OPEN_THANDOR_ORIGINAL=1`, 4 min): Stufe 0, Ausweichen aus, kein Wegenetz geladen, keine Zeile „Linien:“.
- Nicht getestet: mit einem Menschen im Spiel.

## Neu in v17s: aus den Analysen „Original-KI“ und „Original-Wegfindung“ (nur Einzelspiel, nie mit „Original Thandor“)
Grundlage: die zwei Analysen vom 2.11.2026 (Stand dev 987181d6) und `docs/plans/pathfinding.md`. Nichts aus den Paketen P4–P8 übernommen; jede Regel hat einen eigenen Schalter.

- **Verbündete weichen aus** (`ausweichen_verbuendete`, an, braucht `ausweichen`): P2 von 1.0.8 (`yield.cpp`) kannte nur die eigene Partei.
  - `PathingYield_IsFriendlyMobileUnit` nimmt jetzt auch Parteien, die beidseitig befreundet sind (`AiImproved_YieldPartners`).
  - Eine stehende Einheit des Verbündeten bewegt weiter nur `ArmyEvade_RequestStepAside` (zwei Befehle an dieselbe Einheit ließen sie pendeln). Der Fahrer wartet sein Budget ab und plant dann um sie herum.
  - Gegenverkehr: Die Einheit mit der kleineren Slotnummer weicht nach rechts aus; zwischen Mensch und KI immer die der KI (`AiImproved_ComputerPlaysFaction`).
  - `evade.cpp`: Eine stehende Einheit einer vom Computer gespielten verbündeten Partei macht auch mit eigenem Befehl Platz (`ArmyRuntime_SetPendingMoveTarget`, der Befehl bleibt).
- **Nur Gesehenes** (Modul `nur_gesehenes`, an, ab Stufe 1): Die Liste 03 (feindliche Objekte, die die Partei gerade nicht sieht, auch nie gesehene) wird an fünf Stellen nicht mehr benutzt.
  - `AiImproved_SelectGroupTarget`: ohne Ziel in Liste 07 kein Ziel, die Gruppe bezieht Stellung zu Hause.
  - `units.cpp`: Zielwert einer freien Einheit.
  - `construction.cpp`: Turmplatz im Alarm ohne sichtbaren Gegner (nur der Anker).
  - `AiHostileWorkspace_GetNearestUnseenHostileDistance` gibt `INT32_MAX` zurück (Pionier, Minen und Pumpen).
- **Kaufliste** (Modul `kaufliste`, an): `planning.cpp` baut die Kandidatenliste in jedem Durchgang neu (`AiImproved_FreshCandidateList`). Das Original behielt nach einem Durchgang ohne Kauf seine drei obersten Kandidaten (`AiCandidateWorkspace_SaveToFactionImage`, `cacheReuseState = 16`) bis zum nächsten Kauf oder Alarm ≥ 50.
- **Alarm sofort** (Modul `alarm_sofort`, an): Beim Beginn eines Alarms wird `aiUnitState` der fahrenden Bodeneinheiten (Klassen 1, 2, 3, 17, 19, nicht gesperrt, Zustand 2–8) auf 1 gesetzt. Sonst kommt eine Einheit erst nach 8 Besuchen (bis 25,6 s) wieder an die Reihe.
- **Fahrpläne anderer Einheiten:** nur gemessen (`AiImproved_NotePlanMovesUnit` vor den Befehlen 'T' und 'S' in `EntityPathing_UpdateRouteSegment`), alle 5 Minuten eine Protokollzeile. Keine Regel.

Dabei gefunden und behoben:

- **Ausfahrt der Basis** (`base_reach.cpp`, Regel aus v17d):
  - Fehler: Ein Teil der offenen Fläche ab 3000 Rasterzellen galt als „hat die Ausfahrt“, auch ohne Berührung des Fensterrands. Schloss ein eigenes Gebäude die Basis und blieben innen mehr als 3000 Zellen, zählte nichts als eingeschlossen.
  - Jetzt: `FillNatural` flutet einmal ohne die eigenen Gebäude (ihre Ringe geöffnet, Gelände bleibt zu). Ein großer Teil ohne Rand zählt nur noch, wenn er auch so den Rand nicht erreicht (vom Gelände allein abgeschlossen). Das gilt für den Zustand, den Kandidatentest und die Rettung.
  - `AiBaseReach_NotePlaced`: Ein eben gesetztes Gebäude schließt seinen Ring im Fenster sofort. Das Raster nimmt es erst beim nächsten Auffrischen auf (jeder 16. Takt, `GridInfluence_ClearDistanceBandsAndRefreshEntities`).
  - Ein Platz, den die Rettung (`AiBaseReach_FreeShutIn`) freigemacht hat, bleibt für die Partei gesperrt (ein Feld Rand; Förderer und Lagerkette nur der Grundriss selbst).
- **Fabriktor** (`factory.cpp`, `ArmyEvade_FactoryExitRetry` in `evade.cpp`, mit `ausweichen = an`):
  - Fehler: Die neue Einheit ist gesperrt (`ARMY_MOVEMENT_LOCKED`) und an die Fabrik gebunden, bis sie außerhalb von Fabrikradius + Einheitenradius ist. Findet die Wegplanung vom Platz in der Fabrik keinen Weg zum Torpunkt (Protokoll: „Ziel … nicht erreichbar, sucht Ersatzziel“, der Zweig „start cut off“ in `EntityPathing_UpdateRouteSegment`), bleibt sie davor stehen. Die Fabrik bleibt dann in `ARMY_FACTORY_STATE_WAITING_EXIT`. Die Ursache ist nicht bewiesen; vermutet ist eine Einheit auf dem Torpunkt.
  - Jetzt: Steht die Einheit 3 s auf derselben Stelle, bekommt sie die Ausfahrt erneut, abwechselnd zum Torpunkt und 1,5 Einheiten weiter hinaus. Stehende eigene und verbündete Einheiten in Reichweite des Torpunkts bekommen eine Bitte, Platz zu machen. Im Test auf Inselkampf half der Torpunkt allein nicht, erst das Ziel weiter draußen; dort stand keine Einheit in Reichweite.
  - Protokoll: „Fabrikausfahrt: Einheit n (ARM a) der Partei p steht im Tor … und faehrt erneut hinaus“.

Gemessen (Wine, Stufe 5, alle Parteien KI, je rund 100 min; einzelne Läufe, die Streuung ist groß):

| | alles an | ohne die vier Schalter |
|---|---|---|
| Massiver Angriff, Angriffe | 41 und 60 | 43 und 34 |
| festgefahren bis 30 / 60 / 80 min | 2 / 11 / 22 % und 3 / 12 / 23 % | 5 / 9 / 20 % |
| festgefahren nach 80 min | 39 und 31 % | 22 % |
| Kaufliste nicht neu geplant | nie | 17 und 19 Phasen, 18 und 30 min |
| Gruppenziel aus ungesehenen Gegnern | 0 | 3 und 3 |

- Partei 5 auf Massiver Angriff: mit neuer Kaufliste und ohne die Reparatur der Ausfahrt 41–49 Einheiten eingeschlossen, mit der Reparatur in zwei Läufen keine.
- Fabriktor, Inselkampf (Luke 1): ohne die Reparatur hing die leichte Fabrik von Partei 1 ab Minute 15 (Xenitlager voll ab Minute 20, noch 1 Einheit); mit ihr fuhr die Einheit beim zweiten Versuch hinaus. Deja Vu: fünf Fälle gelöst. In alten Protokollen (17q, Sumpfland) hing es an sechs Stellen, einmal 145 Minuten.
- Festgefahrene Einheiten: keine Verbesserung messbar.
- Testhilfe: `OPEN_THANDOR_AI_REACH_DUMP=2` schreibt nach jedem Gebäude ein Bild `basis_<partei>_s<sekunde>.ppm` und eine Zeile „(Testhilfe) … eingeschlossen n, Tore m“.
- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17s“, Protokoll „KI-Patch 17s“.

## Neu in v17r: Land endet an den eigenen Mauern (Modul `mauergrenze`, ab Stufe 1, nur Einzelspiel)
- Wunsch des Users: „Die äußersten Mauern einer Partei sind ihre Basisgrenze.“
- `AiImproved_CutLandAtOwnWalls` in `improved.cpp`, aufgerufen in `AiImproved_RefreshTerritory` nach dem Land aus dem Gelände und vor dem Kernland.
- Mauern (ARM 380–382) und Türme (340, 345, 350–352, 360–366, 370–377) aller Parteien sammelt `AiImproved_BeginFactionPlanning`.
- Je Partei:
  - Reihen sind Mauerstücke bis 1,35 Einheiten Abstand (Union-Find).
  - Jede Reihe wird eine Linie von einem Feld Breite.
  - Türme an den Enden einer Reihe gehören dazu.
  - Das weiteste Paar der Reihe wird an beiden Enden bis 2,5 Einheiten verlängert, bis Wasser oder ein Schritt über 0,45 Einheiten kommt.
- Dann die Flut von den eigenen HQs und Pionierbasen mit dieser Sperre. Felder der Partei, die sie so nicht erreicht, werden frei (Besitzer 0).
- Protokoll: „Partei n: Land endet an den eigenen Mauern (m Mauerstuecke): k Felder dahinter frei …“.
- An den Sandkasten-Basen des Users geprüft:
  - Sumpfland P1: 3042 → 1257 Felder, kein Gebäude abgeschnitten.
  - Die anderen neun Karten: je Partei 0–3 % weniger.
  - Längere Verlängerung (8) schnitt auf s08 eine Basis mitten durch.
- Massiver Angriff, Stufe 4: 50–93 Felder je Partei hinter den eigenen Mauern frei, die KI baut so viel wie in 17q.

## Neu in v17q: Energie, Sammelplatz, Kernland, Startplatz (alles ab Stufe 1, nur Einzelspiel)
- **Energie** (Modul `energie`, an): `AiImproved_BalanceEnergy` in `improved.cpp`, aufgerufen in `planning.cpp` vor `AiImproved_FilterModuleCandidates`.
  - Fertig erforschte Labore (alle `researchTechnologyIds[1..28]` in `technologyMasks256Bits`) werden nie mehr vorgeschlagen.
  - „Kein Kraftwerk möglich“: Kraftwerk nicht erlaubt, keine Pumpe und kein Tritium, Tritium verbraucht, oder das gekaufte Kraftwerk steht seit 3 min in Liste 04. Dann fliegen Vorschläge für 301–306 und 320–323 aus Liste 13, deren `energyLoadQ4` nicht in die freie Energie passt (Kapazität − Bedarf − gekaufte, noch nicht stehende Verbraucher).
  - Bei `unpoweredEnergyDemandQ4 > 0` wird ein fertig erforschtes Labor ohne laufende Forschung abgerissen (`ARMY_MODEL_STATE_DISMANTLING`), höchstens eins alle 2 min.
- **Weitere Platzsuche je Gebäudeart:** Der 10-s-Zeitgeber der weiteren Suche (v17) gilt jetzt je Art (6 je Partei). Vorher verbrauchte ein Gebäude ohne Platz (das Reserve-HQ) jede Suche, und das Kraftwerk dahinter bekam eine Stunde keine.
- **Kernland** (Teil von `huegelketten`): Zum Land kommt der Abstand über den Boden vom eigenen Haupt-HQ und von der nächsten anderen Partei. Kernland: 3 · eigen ≤ 2 · fremd (40 % des Weges). Fabriken, Labore, Flughafen und HQ (`AiImproved_NeedsCoreLand`) nur ins Kernland, in der Liste und in der weiteren Suche (`construction.cpp`). An den Sandkasten-Basen gemessen: 90 % der Gebäude innerhalb 39 %, Mauern im Median bei 29 %.
- **Startplatz** (Teil von `huegelketten`): Eine Partei ohne je ein HQ, aber mit Einheiten, bekommt einen Landkeim im Mittelpunkt ihrer Einheiten beim ersten Blick (Todesstoß: der Spieler bei 37/-53).
- **Sammelplatz** (Modul `sammelplatz`, an): Kreis mit Radius 3, gewählt in `AiImproved_AfterWorkspacesRebuilt`, sobald eine schwere Fabrik zugeteilt ist (spätestens nach 30 min).
  - Bedingungen: 4–10 Einheiten vom Haupt-HQ, im Kernland, kein Gebäude näher als 4, kein Wasser und keine Quelle, Mitte und ≥ 70 % eben.
  - Wertung: 10 · Richtung zur nächsten Basis − |d − 7| − 6 · Abstand zum Weg der Kartendatei (`AiMapSites_RouteDistanceAt`, neu in `map_sites.cpp`) − 5 · Plätze der Liste 10 im Kreis.
  - Kein Gebäudemittelpunkt im Kreis (`AiImproved_BaseSiteInsideBase` für die Listen 09/10, dazu Liste und weitere Suche in `construction.cpp`).
  - Wartet eine gekaufte Fabrik, ein Labor oder der Flughafen 4 min und nahm der Kreis im letzten Durchgang Plätze der Liste 10 (`AiImproved_LargeBaseSiteInsideBase` in `workspaces.cpp`), gibt die Partei den Platz auf (`AiImproved_KeepGatheringPlace`). Nach 10 min wählt sie neu, wenn keiner davon wartet, höchstens 3 Plätze je HQ.
  - Gemessen (Stufe 4, Partei 1 Mensch ohne Befehle): Massiver Angriff ist rau, dort weicht der Platz fast immer den Fabriken (P2 ohne Ausweichen: 57 statt 67 Gebäude bei Minute 65, ohne Flughafen und zweites HQ). Mittelpunkt: P2 und P4 halten ihren Platz die ganze Zeit, schwere Fabrik und Flughafen stehen. Kometenhagel (Stufe 7, alle KI, 94 min): drei Plätze halten, Energie nie knapp, auch mit zwei schweren Fabriken. Sumpfland (Stufe 7, 195 min): kein ebener Platz, Energie einmal knapp. Todesstoß: kein ebener Platz im Lavaland.
- **Korrektur:** `-KARTE` findet nur Karten der Einzelspiel-Liste. Mein 17p-Test „Sumpfland“ lief so in Wahrheit auf Mittelpunkt. Die Kampagnenkarten starte ich jetzt über `OPEN_THANDOR_CAMPAIGN`/`OPEN_THANDOR_CAMPAIGN_LEVEL`.
- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17q“, Protokoll „KI-Patch 17q“.

## Neu in v17p: Hügelketten (Modul `huegelketten`, Standard an, ab Stufe 1)
- **Land je HQ:** Flutfüllung (Sechser-Nachbarschaft der Feldzellen) von allen HQs (ARM 300) und Pionierbasen (390/391) zugleich. Sie geht nicht über einen Höhenschritt von mehr als 0,45 Einheiten (1843 Q12) zum Nachbarfeld und nicht über Wasser (`waterSurfaceDelta > 0`).
  - Volles Land bekommt nur das älteste HQ einer Partei (niedrigster Armee-Slot).
  - Pionierbasen und weitere HQs bekommen höchstens 20 Feldschritte.
  - Neu gerechnet nach 60 s (wegen des Bodenstempels) oder wenn sich die HQs/Pionierbasen ändern.
  - Code: `AiImproved_RefreshTerritory` in `improved.cpp`.
- **Bauplätze:** `AiBaseSiteWorkspace_AddCellInsideBase`/`AddLargeCellInsideBase` (Arbeitsbereiche 09/10) nehmen mit dem Modul nur noch Felder im eigenen Land (`AiImproved_BaseSiteInsideBase`). Ohne Modul gilt genau der Original-Test.
  - Minen und Pumpen (eigene Suche) und die Lagerkette sind nicht betroffen.
- **Große Gebäude:** Die weitere Suche aus v17 (`AiConstructionPlanner_PlaceArmyAssetAtReachableCandidate`) läuft mit dem Modul auch bei leerer Liste 10, aber nur im eigenen Land.
  - Ein zweites HQ kommt nicht in das Land einer Pionierbasis oder eines weiteren HQs (`AiImproved_InOwnHeadquartersLand`).
- **Protokoll:** „Gebiete nach Gelaende …, Felder je Partei …; HQs und Pionierbasen …“ und alle 5 Minuten je Partei die gesperrten Bauplätze.
- **Gemessen:**
  - Die Basen, die Jandrenator im Sandkasten von Hand gebaut hat (10 Karten, 500 Gebäude): 489 im eigenen Land.
  - Massiver Angriff, Stufe 4, Partei 1 Mensch ohne Befehle, 110 min: ohne Regel stellte Partei 2 10 von 21 Gebäuden hinter die Hügelkette ins Land von Partei 1, mit Regel 0 (drei Läufe).
  - Sumpfland mit und ohne Regel: gleiche Entwicklung (lief in Wahrheit auf Mittelpunkt, siehe v17q).
- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17p“, Protokoll „KI-Patch 17p“.

## Neu in v17n
- **Große Karten bis 1027 × 1027** (4k+3): `CUSTOM_MAP_FIELD_MAX_SIDE_CELLS` 1027; Projektgrenzen 128 MiB Datei, 160 MiB Eintrag, 200 MiB entpackt; Gelände-Renderer mit Zeilentabelle für 1029 Zeilen (vorher 257); Speicher-Arena 640 MiB aus den Low-Memory-Pools (Rückfall 384/256/96 MiB, wächst nur am Ende, gleiche Adressen für gleiche Allokationen); Wege-Warteschlange mit großer Arena bis 128 Durchläufe (8,4 Mio. Einträge). Getestet mit `tools/data/big_map.py` (Asgard gespiegelt gekachelt): 259, 515, 1027 laufen, KI baut, Gelände sichtbar. Dein Editor begrenzt neue Karten noch auf 8n+3 ≤ 139 und Fläche ≤ 131².
- **KI-Plätze für Editor-Karten im Spiel:** Fehlt `ki-plaetze/<karte>.txt` (oder ist die `.thmap` neuer), startet das Spiel `ki_plaetze.exe` (deine Overlay Reference, `tools/ki-plaetze/ki_plaetze.cpp`) im Hintergrund und liest die Datei beim nächsten Planungsdurchgang. Gemessen: Asgard-Kopie 8,5 s, 259² 3,4 s, 515² 5,2 s, 1027² 36,5 s (Wine). `ki_plaetze` nimmt jetzt `.thmap`, `--spiel` schreibt nur die Zeilen des Spiels, geschrieben wird über `.tmp`. Zwei kleine Änderungen an deinem Vendor-Code für das Werkzeug: `map_name` darf in `map.ini` fehlen (dann Dateiname), Archivgrenzen 128/160/200 MiB (`tools/ki-plaetze/*.diff`).
- **Geteilte Wege** (`wege_teilen`, Standard **aus**): Wegenetz aus `weg` + `wegalt` als Graph; für Angriffsgruppen ab 4 Einheiten und 20 Feldern bis zu zwei Umwege (Dijkstra mit Strafe ×(1+4·Nutzung), höchstens 60 % + 12 Felder länger, mindestens 5 Felder 3 Felder abseits). Jede zweite/dritte Einheit fährt erst durch 1–2 Punkte ihres Umwegs, dann Angriff (nah am Punkt, angehalten, beschossen oder nach 150 s). Messung Stufe 7: keine Besserung beim Anteil festgefahrener Einheiten (Sumpfland 60–80 min 12/21 % und 19/14 %, Massiver Angriff 30–60 min 16/8 %), darum aus.
- **Tritium-Tempofehler** (`tritium_tempofix`): Abzug je Wirtschaftsschritt höchstens der Vorrat (vorher Unterlauf des `uint32_t` bei Tempo 2–5).
- Schonfrist-Zähler ab 10 min als Stunden:Minuten (`root_frame.cpp`), darunter Minuten:Sekunden.
- Spezial-Forschungslabor erst nach einem normalen Labor und, wenn erlaubt, einer schweren Fabrik (vorher schlugen Laserspulen-/Radar-Quoten es schon vor jedem Labor vor).
- Boden angleichen (`boden_angleichen`, an): Höhenband der Bauplatzprüfung für Gebäude mit Bodenstempel ±2048 statt ±1024 (`TerrainHeightBand_SetPlacementTolerance`); der Original-Bodenstempel (`FieldGrid_ApplyHeightAtWorldPointAndRefreshNeighbors`) ebnet ein. Lucas03: 50–90 % mehr Bauplätze.
- Sandkasten (nur Testbau): Kartenabbild in den Ordner `kartenabbilder`, auch über Speichern im Spielmenü; Strg+Alt+L lässt die KI ab dann spielen.
- Versionsmarke: Menü „Open Thandor 1.0.8 + KI 17n“, Protokoll „KI-Patch 17n“.

## Neu in v17h bis v17m (kurz)
- 17m: Mauern senken sich auch für befreundete/verbündete Einheiten (`mauern_oeffnen`); Einheit setzt an fremder Mauer 3 Felder zurück; Mauer-Tempofehler (`mauer_tempofix`): Heben/Senken klemmt am Endpunkt, weggeflogene Mauern fallen zurück.
- 17l: Zielwahl (`zielwahl`) für alle Einheiten: Stufen Schütze > bewaffnete Einheiten/Türme > unbewaffnete Einheiten > Gebäude; Gebäude ohne Waffe nur 32 Takte gehalten; Treffer löst Neuwahl aus; Ziel ohne Schaden in Reichweite nach 20 s aufgeben.
- 17k: Module in der ki.ini (`flugzeuge`, `spezial_labor`, `laserspulen`, `radar`, `reparaturfahrzeuge`, `mauern`, `tuerme_erneuern`, `panzerbonus`, `kartendatei`).
- 17j: Fabriktor zu freiem, ebenem Boden; Abstand in Engstellen (`abstand`, aus).
- 17i: kein Kraftwerk bei Tritiummangel; Türme nur auf Einheiten und Türme (`tuerme_nur_einheiten`); Schonfrist-Zähler in Parteifarben.
- 17h: zweite Pumpe, AR-R-Silo-Platz, Radarturm, eine Anlage je Quelle, Lager weg von Engstellen, Wegfindung von 1.0.8 und unsere kombiniert.
