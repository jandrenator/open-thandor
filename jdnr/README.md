# Open Thandor 1.0.8 Jdnr

Eigene Fassung von Jandrenator auf Grundlage von **Open Thandor 1.0.8** (Tag `v1.0.8`, Commit `a99dbd18`).

- **Hauptmod Jdnr**: Ohne sie verhält sich das Spiel wie Open Thandor 1.0.8. Mit ihr gibt es in den Optionen den Knopf **Jdnr** mit den Mods und den Computergegnern.
- **Mods** liegen als eigene Dateien im Ordner [`mods`](mods): `jdnr.ini` (Hauptmod), `wegfindung.ini`, `gefecht.ini`, `spielhilfen.ini`, `sandkasten.ini`, `grafik.ini` (Glättung und Konturen, nur Vulkan und DirectX 12). Das Spiel liest sie aus dem Ordner `mods` neben der `thandor.exe`.
- **Computergegner** (Stufe 0 bis 10, Stufe 0 = Original): Einstellungen in `thandor.ini`, Abschnitt `[ki]`; Werte in [`ki.ini`](ki.ini) und [`ki-werte.ini`](ki-werte.ini).
- **KI-Plätze** der 55 Karten: [`ki-plaetze`](ki-plaetze), erzeugt mit `tools/ki-plaetze`.
- Beschreibung aller Mods und Schalter: [`LIESMICH.md`](LIESMICH.md) (Stand 18n, für Entwickler), [`LIESMICH-KI-eigen.txt`](LIESMICH-KI-eigen.txt) (Stand 18o, für Spieler) und [`Jdnr-Erklaerungen.txt`](Jdnr-Erklaerungen.txt) (aktuell, aus `mod_catalog.h` erzeugt).
- Ursprüngliche Einzelschritte bis 18o: [`commits-auf-1.0.8.txt`](commits-auf-1.0.8.txt).

## Stand

| Stand | Inhalt |
|---|---|
| 18n (01.12.2026) | Patch `open-thandor-ki-v18n-eigen-1.0.8.patch` unverändert auf 1.0.8 angewendet |
| 18o (02.12.2026) | die zwei Commits von 18o aus Jans Übergabe (Git-Bündel) übernommen: zweite Basis nach einem Sieg, Einheiten fahren aus der Tropfenform; Aufzeichnung mit neuen, verlorenen und zerstörten Einheiten |
| Übernahmen aus der Rust-Fassung | laufen, siehe [`UEBERNAHMEN.md`](UEBERNAHMEN.md) |

## Bauen

Wie Open Thandor 1.0.8, siehe die Hauptdatei [`README.md`](../README.md) und `CMakePresets.json` (MinGW).
