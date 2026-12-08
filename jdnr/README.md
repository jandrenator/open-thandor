# Open Thandor 1.0.8 Jdnr

Eigene Fassung von Jandrenator auf Grundlage von **Open Thandor 1.0.8** (Tag `v1.0.8`, Commit `a99dbd18`).

- **Hauptmod Jdnr**: Ohne sie verhält sich das Spiel wie Open Thandor 1.0.8. Mit ihr gibt es in den Optionen den Knopf **Jdnr** mit den Mods und den Computergegnern.
- **Mods** liegen als eigene Dateien im Ordner [`mods`](mods): `jdnr.ini` (Hauptmod), `wegfindung.ini`, `gefecht.ini`, `spielhilfen.ini`, `sandkasten.ini`. Das Spiel liest sie aus dem Ordner `mods` neben der `thandor.exe`.
- **Computergegner** (Stufe 0 bis 7, Stufe 0 = Original): Einstellungen in `thandor.ini`, Abschnitt `[ki]`; Werte in [`ki.ini`](ki.ini) und [`ki-werte.ini`](ki-werte.ini).
- **KI-Plätze** der 55 Karten: [`ki-plaetze`](ki-plaetze), erzeugt mit `tools/ki-plaetze`.
- Beschreibung aller Mods und Schalter: [`LIESMICH.md`](LIESMICH.md) und [`Jdnr-Erklaerungen.txt`](Jdnr-Erklaerungen.txt).
- Ursprüngliche Einzelschritte bis 18n: [`commits-auf-1.0.8.txt`](commits-auf-1.0.8.txt).

## Stand

| Stand | Inhalt |
|---|---|
| 18n (01.12.2026) | Dieser erste Commit: Patch `open-thandor-ki-v18n-eigen-1.0.8.patch` unverändert auf 1.0.8 angewendet |
| 18o | folgt |
| Übernahmen aus der Rust-Fassung | folgen (Neuerungen, die für Open Thandor Rust gebaut wurden) |

## Bauen

Wie Open Thandor 1.0.8, siehe die Hauptdatei [`README.md`](../README.md) und `CMakePresets.json` (MinGW).
