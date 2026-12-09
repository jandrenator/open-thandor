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

Regeln: Ohne Hauptmod Jdnr bleibt alles wie Open Thandor 1.0.8. Jeder Teil ein eigener Commit. Originaldaten werden nie verändert; Zusatzgrafik liegt in einem eigenen Ordner und fehlt sie, gilt die Originalgrafik.

## Stand der Übernahme

Alles hier ist in der Cloud für Windows gebaut, aber **nicht im Spiel getestet** (dafür braucht es die Spieldaten).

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
| G2 | gebaut | Schalter `konturen` im selben Auflöse-Schritt: Laplace von 1/Tiefe, nur die vordere Seite dunkel, etwa 2 Bildpunkte breit (Schwellen wie in Rust). Die Tiefe ist hier die lineare Sichttiefe / 2^32 statt der perspektivischen; auf ebenem Boden bleibt der Wert praktisch 0. Vulkan: SPIR-V aus GLSL (`shaders/grafik_resolve.*`, `tools/grafik/compile_shaders.sh`, im Repo als Header). DirectX 12: das Spiel übersetzt den HLSL-Text beim Start mit `d3dcompiler_47.dll` (fxc gibt es unter Linux nicht). Der Auflöse-Schritt lief in der Cloud mit SDL 3.4.18 auf Vulkan (lavapipe) in einem Testbild richtig; im Spiel nicht getestet. |

## 18o

18o ist übernommen (Git-Bündel aus Jans Übergabe vom 02.12.2026): `zweite_basis` (Pionier zur freien Quelle am alten HQ-Platz einer besiegten Partei, dann HQ dort) und `tropfenform_ausfahren` (stehende Einheiten fahren aus dem Fünfeck vor dem Fabriktor), beide in der Gruppe Basisbau ab Stufe 2, dazu die erweiterte Aufzeichnung.

Seit 08.12.2026 sind `tropfenform` (aus 18n), `tropfenform_ausfahren` und `zweite_basis` auch in der Rust-Fassung (Commit b81818cf auf `jdnr-mods`, Paket `jdnr-fuer-ed-2026-12-08`, Seite „Computergegner“, Gruppe „Basisbau“, ab Stufe 2). Die erweiterte Aufzeichnung war dort schon drin.

## Reihenfolge

1. W1–W4 (Wegfindung) und B1–B2 (Bedienung)
2. G1, G2, G4, G5, G6 (Renderer und Spiel)
3. G3, G7 (Texturen, braucht Zusatzdaten)
