# Übernahmen aus Open Thandor Rust (Jdnr) nach Open Thandor 1.0.8 Jdnr

Grundlage: Paket `jdnr-fuer-ed-2026-12-07` (72 Commits auf Eds open-thandor-rust, Stand 07.12.2026) und dieser Zweig (`main`, Stand 18o).
Viele Rust-Commits sind selbst Übernahmen aus 1.0.8 Jdnr. Sie sind hier schon da.

## Schon in 1.0.8 Jdnr (Ursprung der Rust-Fassung)

| Bereich | Teile |
|---|---|
| Wegfindung | zuruecksetzen, hintereinander, ausweichen_fahrend, linien, ankommen, mauern_oeffnen, abstand, vorausschau, astar, regionen |
| Gefecht | kein Eigenbeschuss, Zielwahl, Türme nur auf Einheiten; dazu mauer_tempofix in der Hauptmod |
| Spielhilfen | baumenue_alle, dicht_bauen, boden_angleichen, ausgleich, schadensklappe, zielplatz, friedensvertrag, gegenseite |
| Sandkasten | alles, auch Strg+Alt+P/L/K |
| Computergegner | Stufe 0–7, Förderung, Schonfrist, Panzerbonus, Grundarmee, Turmlimit, Flugzeuge, Laserspulen |
| Protokolle | protokoll, aufzeichnung, wege_protokoll |
| Bedienung | Mehrfachauswahl wie 1.0.8, Mauszeiger 7 (Hauptmenü) und 16 (rechte + linke Taste), Programm-Icon |

## Nur Fehler in Eds Rust-Fassung (entfällt hier, wird im Spiel gegengeprüft)

- Platzier-Zeiger 45/46 vertauscht, Neigen mit der Maus nicht gekoppelt, UI-Maßstab bei maximiertem 1440p-Fenster
- 1.0.8-Spielstände ohne Kampagnenordner (Laden in Rust)
- Marsch-Aufstellung blockiert im Pulk (Eds Aufstellung)
- Karte springt beim Rechtsklick (Eds Klick-/Zieh-Erkennung nach Roh-Mausschritten)
- Rahmen- und "Zurück"-Fehler auf Eds Einstellungsseiten, Auswahlfeld-Bilder

## Zu übernehmen

| Nr. | Teil | Rust-Commit(s) | Aufwand | Schalter |
|---|---|---|---|---|
| W1 | **Kolonne**: Fahrzeuge eines Marschbefehls halten sich nicht für Gegenverkehr; der Hintere wartet; vor Engstellen kein Warten auf die eigene Kolonne | 0051 | mittel | wegfindung.ini `kolonne`, ab Werk an |
| W2 | Kolonne: kein langer Umweg um eigene Fahrzeuge | 0052 | klein | gehört zu `kolonne` |
| W3 | **Linien**: eine Gruppe fährt versetzt an mehreren Punkten auf die Linie statt alle am selben | 0037 | klein | gehört zu `linien` |
| K1 | **Bündnis halten**: ein Treffer bricht kein Bündnis; Krieg mit Freunden nur bei ausdrücklichem Angriff (in 18n/18o nicht vorhanden) | 0027 | klein | gefecht.ini `buendnis_halten` |
| W4 | **Zurücksetzen**: mit dem Heck voraus höchstens 2 s am Stück, danach 2 s nur vorwärts | 0025 | klein (erst messen, ob 1.0.8 Jdnr länger rückwärts fährt) | gehört zu `zuruecksetzen` |
| B1 | **Punkte-Anzeige** in kleinem Fenster, helle Schrift mit Kontur, wächst mit der Oberfläche | 0057 | klein | spielhilfen.ini `punkte_fenster`, ab Werk an |
| B2 | **Maus im Fenster halten** in der Schlacht (Rand-Schieben bei mehreren Monitoren), frei bei Menü, Pause, Alt-Tab | 0060 | klein | spielhilfen.ini `maus_im_fenster`, ab Werk an |
| G1 | **Glättung** der Schlacht (MSAA bzw. Supersampling) | 0001–0003 | mittel (Renderer ist SDL_GPU, bisher 1 Abtastung) | neue Mod `grafik.ini`, `glaettung` |
| G2 | **Konturen** aus der Tiefe | 0001–0003 | mittel bis groß | `grafik.ini` `konturen` |
| G3 | **Texturdetail** 64/128/256 und hochaufgelöste Texturen aus Zusatzordner | 0006, 0008 | groß (Atlas mit 64er-Kacheln) | `grafik.ini` `texturdetail` |
| G4 | **Boden** ohne Spiegelmuster und Kachelraster, Stufen aus/weich/scharf | 0067 | mittel (Daten + Shader) | `grafik.ini` `boden` |
| G5 | **Räder drehen sich** (Weasel Jeep, ARV Dingo, AC Wolf, Pionierfahrzeug) | 0068, 0071 | mittel | `grafik.ini` `raeder` |
| G6 | **Umgebung**: Hänge ohne verzogene Textur, Wasser bewegt sich, Himmel statt Schwarz am Kartenrand, feinere Schatten | 0069 | mittel bis groß | `grafik.ini`, je ein Schalter |
| G7 | Icons im Forschungs- und Baumenü, Minikarte schärfer | 0061 | mittel | `grafik.ini` |
| W5 | **Fabriktor**: ein Fahrzeug, das aus der Fabrik kommt, hat Vorfahrt; das Fahrzeug davor tritt zur Seite; niemand setzt in eine Torgasse zurück oder kehrt dorthin zurück; `hintereinander` und `abstand` halten ein ausfahrendes Fahrzeug nicht | 8102a427 (13.12.2026) | mittel | gehört zu `ausweichen` |
| W6 | gebaut, im Spiel gemessen (26.12.) | Nicht aus Rust: Schalter `mauern_umfahren` (Gruppe „Wegsuche“). Im Original kostet eine gegnerische Mauer kaum mehr als freies Feld; Einheiten planen mitten hindurch und bleiben davor stehen. Jetzt sind Felder, auf denen die Einheit eine für sie geschlossene Mauer berührt, sehr teuer (own_search.cpp), und die gerade Strecke darf nicht durch sie führen (path_cost.cpp). Gilt nur für schon erkundete Felder; ist alles zu, fährt sie wie bisher an die Mauer heran. |
| W7 | gebaut, im Spiel gemessen (26.12.) | Nicht aus Rust: Schalter `mauern_durchfahrt` (Gruppe „Platz machen“, wall_gate.cpp). Im Original lässt eine eigene Mauer immer nur eine Einheit durch und geht dann wieder hoch, davor staut es sich. Jetzt senkt sie sich, kurz bevor eine Einheit ankommt, lässt alle durch und bleibt unten, bis die letzte durch ist. Mit `mauern_umfahren` zählen eigene Mauern in der Wegsuche auch nicht mehr als teuer, Einheiten fahren also nicht mehr um sie herum. |
| B9 | gebaut, im Spiel gemessen (26.12.) | Nicht aus Rust: Schalter `auswahl_einheiten` (Gruppe „Anzeigen und Bedienung“). Der Auswahlrahmen nimmt Mauern, Türme und Gebäude nicht mehr mit, wenn Einheiten darin stehen; sie belegten Plätze der 32 und Einheiten blieben zurück. |
| B10 | gebaut, im Spiel geprüft (28.12.) | Nicht aus Rust: Schalter `karte_aufdecken` (Gruppe „Anzeigen und Bedienung“, ab Werk aus), im Spiel Strg+Alt+A. Kein Nebel, die ganze Karte und alle Einheiten sind zu sehen, auch im normalen Spiel. Nur die Anzeige: Belegung, Erkundung und Spielstand bleiben gleich, die KI merkt nichts davon. |
| M1 | gebaut, im Spiel gemessen (26.12.) | `mauer_tempofix` prüft jetzt in jedem Schritt auch die Höhe der Mauer (Ruhehöhe + Weg, wie Eds `rest_height` in `barrier/state.rs`). Eine verirrte Mauer steht sofort wieder richtig, das Protokoll schreibt „Mauer … stand falsch“ mit den Werten. Auslöser von Jans Fall (26.12.) nicht gefunden. |

Regeln: Ohne Hauptmod Jdnr bleibt alles wie Open Thandor 1.0.8. Jeder Teil ein eigener Commit. Originaldaten werden nie verändert; Zusatzgrafik liegt in einem eigenen Ordner und fehlt sie, gilt die Originalgrafik.

## Stand der Übernahme

W1–W4, K1, B1, B2 sind in der Cloud für Windows gebaut, aber **nicht im Spiel getestet**. Seit 13.12.2026 läuft das Spiel in der Cloud mit Jans Spieldaten (wine, Vulkan auf dem Software-Treiber lavapipe, 1280x720): G1, G2, die Teile vom 13.12. (G3a, G4, G6, W5) sind dort in echten Gefechten angesehen bzw. gemessen. Nicht getestet sind: DirectX 12 (die HLSL-Texte sind nur mit zwei HLSL-Übersetzern geprüft, nie auf einer echten Grafikkarte gelaufen), das Tempo auf einer echten Grafikkarte und eine ganze gespielte Partie.

| Nr. | Stand | Was in 1.0.8 Jdnr anders ist als in Rust |
|---|---|---|
| W1 | gebaut | `Lines_SameMarch` (lines.cpp): Ziel = Endziel der Linienfahrt, sonst Bewegungsziel; Ziele ≤ 12 Felder, gleiche Richtung. Wirkt in Engstellen (`hintereinander`), beim Zurücksetzen und beim Warten (`warten`, drive_own.cpp). Crankerers Wegfindung bleibt unverändert. |
| W2 | gebaut, vereinfacht | 1.0.8 kennt keine ganze Route zum Vergleichen (der Planer liefert nur den nächsten Wegpunkt). Statt „Umweg höchstens 1,5-mal so lang“ wartet der Hintere 3 s statt 1,5 s auf die eigene Kolonne, bevor er neu plant. |
| W3 | gebaut | Gleich wie Rust: 2 bis 4 Schritte zu 4,5 Feldern hinter dem nächsten Linienpunkt auffahren (die Linien von 1.0.8 Jdnr kommen aus `ki-plaetze`, die von Rust aus der Karte). |
| W4 | gebaut | Gilt für beide Arten des Zurücksetzens (festgesessen und Platz machen). Nach 2 s fährt ein Fahrzeug auf einer Linie wieder zu seinem Linienpunkt, sonst plant das Spiel neu. Wie lange 1.0.8 Jdnr bisher rückwärts fuhr, ist nicht gemessen. |
| K1 | gebaut | In 18n/18o nicht vorhanden, darum neu: neue Gruppe „Bündnisse halten“ in gefecht.ini. Ein Treffer bei einem Verbündeten (Beziehung 8 und höher) bricht kein Bündnis; mit jeder anderen Partei gibt es Krieg nur nach ausdrücklichem Angriffsbefehl auf sie. |
| B1 | gebaut | Das Fenster zeichnet der Ziel-Knoten (objective_overlay.cpp) um den Punkte-Block (Taste O); die Originalzeichnung entfällt dann. Farben 35 % heller, schwarze Kontur. |
| B2 | gebaut | Nur im Fenstermodus nötig (im Vollbild fängt 1.0.8 die Maus schon). `SDL_SetWindowMouseGrab`, solange das Fenster vorn ist, kein Fenster des Spielmenüs offen, keine Pause, kein Schlussfilm. |
| G1 | gebaut | Neue Mod `grafik` (`mods\grafik.ini`, ab Werk an, Gruppe „Bild der Schlacht“), Schalter `glaettung`: jede 3D-Szene wird in eigene Farb- und Tiefenziele doppelter Breite und Höhe gezeichnet (`RecordGrafikScene`, gpu_renderer.cpp), ein Auflöse-Schritt mittelt je 2 x 2 Texel in das Bild. Was unter der Szene liegt, kommt vorher per Blit in das große Ziel. Gilt auch im Netzwerkspiel (nur Anzeige), nie mit „Original Thandor“, nicht im Vergleichsmodus und nicht mit dem Software-Renderer. |
| G2 | gebaut, im Spiel angesehen (13.12.) | Schalter `konturen` im selben Auflöse-Schritt: Laplace von 1/Tiefe, nur die vordere Seite dunkel, etwa 2 Bildpunkte breit (Schwellen wie in Rust). Die Tiefe ist hier die lineare Sichttiefe / 2^32 statt der perspektivischen; auf ebenem Boden bleibt der Wert praktisch 0. Vulkan: SPIR-V aus GLSL (`shaders/grafik_resolve.*`, `tools/grafik/compile_shaders.sh`, im Repo als Header). DirectX 12: das Spiel übersetzt den HLSL-Text beim Start mit `d3dcompiler_47.dll` (fxc gibt es unter Linux nicht). Der Auflöse-Schritt lief in der Cloud mit SDL 3.4.18 auf Vulkan (lavapipe) in einem Testbild richtig; Seit 13.12. nur noch in der Schlacht (Szene mit Gelände), wie in Rust: im Menü-Raum zeichnet das Spiel gespiegelte Modelle unter den Boden, deren Konturen standen als Linien auf dem Boden. |
| G3a | gebaut, im Spiel angesehen (13.12.) | Schalter `texturfilter` („Glatte Texturen“): Rust filtert seine Texturen mit dem Sampler der Grafikkarte; hier liegen alle Texturen in einem Atlas, darum filtert der Shader selbst (`shaders/grafik_scene.frag`): bilinear, 5 Stufen (2x2-Mittel auf der CPU, bei durchscheinenden Texturen nach Alpha gewichtet), bis 16 Abtastungen entlang der flachen Richtung. Eine Abtastung verlässt nie den Texturausschnitt ihres Dreiecks. Die hochskalierten Bilder aus Rust (G3) fehlen weiter. |
| G4 | gebaut, im Spiel angesehen (13.12.) | Schalter `boden` in der neuen Gruppe „Umgebung“. Ursache des Musters hier: Das Original legt das Bodenbild auf jedes Kartendreieck gedreht und gespiegelt (Koordinaten der Boden-Pakettabelle), weil das Bild nicht nahtlos ist. Jetzt bekommt jedes Bodenpaket die Weltkoordinaten seiner Ecken mit (`GraphicsPrimitivePacket.jdnrWorld`), der Renderer baut aus den Bodenzeilen des Originalbilds (ab Zeile 96 von 256) eine nahtlose Kachel (`QueueTileConversion`: große Helligkeitsunterschiede zu drei Vierteln heraus, Ränder überblendet, zwei versetzte Lagen) und der Shader legt sie über die Welt, mit zweiter gedrehter Lage und sanften Helligkeits- und Farbflecken wie `varied_soil` in Rust. Die Übergänge zwischen zwei Böden behalten ihre gezackte Kante aus dem Originalbild. Keine hochskalierten Bodenbilder (Rust: 512/1024), also keine Stufen weich/scharf. |
| G6 | gebaut, im Spiel angesehen (13.12.) | Schalter `wasser` (zwei Lagen der nahtlosen Wasserkachel treiben gegeneinander, leichtes Glitzern; die Zeit ist die Uhr, auch in der Pause) und `himmel` (dunkles Abendblau hinter dem Kartenrand; unerforschtes Gebiet zeichnet das Original schwarz darüber). „Feinere Schatten“ entfällt: 1.0.8 hat keine Schattenkarten, die Schatten sind Texturen und werden mit `glaettung` und `texturfilter` schon feiner. Der Boden läuft zum Kartenrand hin über 4 Felder in die Himmelsfarbe aus (die äußersten Felder zeigt das Original nie, ihr Boden endet schwarz; mit dem Himmel dahinter stand dort eine harte Kante); die Konturen zeichnen keine Linie gegen den Himmel. Schalter `haenge` (wirkt mit `boden`): Höhe und glatte Normale je Ecke liest der Renderer aus dem Kartengitter, das der Geländeschritt gerade zeichnet (`GroundAt`, gpu_renderer.cpp; die Pakete haben dafür keinen Platz), der Shader mischt das Bodenbild von oben und von den zwei Seiten nach der vierten Potenz der Normalen wie `terrain_color` in Rust und hält dabei den Kontrast (`SoilOnSlope`). |
| G8 | gebaut, im Spiel angesehen (13.12.) | Schalter `modelldetails` in der Gruppe „Bild der Schlacht“ („Volle Modelldetails in jeder Entfernung“ aus Rust): `ModelRuntime_ProjectAndDrawNode` (model_draw.cpp) nimmt immer die erste, feine Netzgruppe statt ab der Entfernung des Detail-Reglers die gröberen. Gilt mit jedem Renderer. Geprüft mit kurzem Detail-Abstand: 4961 statt 4636 Dreiecke im selben Bild. „Minikarte geglättet“ aus Rust braucht hier nichts: 1.0.8 zeichnet die Minikarte schon bilinear. |
| W5 | gebaut, im Spiel gemessen (13.12.) | 1.0.8 Jdnr hatte seit 17s schon `ArmyEvade_FactoryExitRetry` (das Fahrzeug auf dem Torpunkt wird gebeten). Neu aus Rust: Vorfahrt auch vor Fahrzeugen mit Befehl, deren Fahrt nicht vorankommt (`ArmyEvade_IsAdvancing`), und vor allen in der Torgasse (`ArmyEvade_InFactoryDoor`); zur Seite statt entlang der Gasse; kein Zurücksetzen in eine Gasse und keine Rückkehr dorthin (`lines.cpp`); `hintereinander`/`abstand` halten ein ausfahrendes Fahrzeug nicht (`drive_ground.cpp`). Messung mit der Testhilfe `OPEN_THANDOR_DOORTEST` (stellt beim Öffnen des Tors ein zweites Fahrzeug auf den Torpunkt) im Spielstand „Multi Massiver Angriff“, 4 Fabriken: mit alten und neuen Regeln kein Stau, alte Regeln 11,6 / 8,3 / 4,6 / 9,7 s bis draußen, neue 7,5 / 8,3 / 4,6 / 9,7 s; alle Folgefahrzeuge in 4,5 bis 8,3 s. |

Offen aus der Grafik-Mod von Rust: G3 (hochskalierte Texturen, Texturdetail), G5 (Räder), G7 (Icons), dazu Baumenü-Bilder mit doppelter Pixelzahl.

## 18o

18o ist übernommen (Git-Bündel aus Jans Übergabe vom 02.12.2026): `zweite_basis` (Pionier zur freien Quelle am alten HQ-Platz einer besiegten Partei, dann HQ dort) und `tropfenform_ausfahren` (stehende Einheiten fahren aus dem Fünfeck vor dem Fabriktor), beide in der Gruppe Basisbau ab Stufe 2, dazu die erweiterte Aufzeichnung.

Seit 08.12.2026 sind `tropfenform` (aus 18n), `tropfenform_ausfahren` und `zweite_basis` auch in der Rust-Fassung (Commit b81818cf auf `jdnr-mods`, Paket `jdnr-fuer-ed-2026-12-08`, Seite „Computergegner“, Gruppe „Basisbau“, ab Stufe 2). Die erweiterte Aufzeichnung war dort schon drin.

## Reihenfolge

1. W1–W4 (Wegfindung) und B1–B2 (Bedienung): erledigt
2. G1, G2, G3a, G4, G6, G8, W5: erledigt
3. G5 Räder (Renderer und Spiel)
4. G3, G7 (Texturen und Icons, braucht Zusatzdaten)
