// Schreibt die KI-Platzdatei einer Karte (Wege, Quellwege, Mauerreihen, Turmplaetze) aus Eds Referenzplanung.
//   ki_plaetze AUSGABE.txt PCK_ROOT level/name.lev     (Karte aus den Spielpaketen)
//   ki_plaetze AUSGABE.txt PCK_ROOT maps/name.thmap    (eigene Karte aus dem Karten-Editor, v17n)
//   mit --spiel dahinter nur die Zeilen, die das Spiel liest (karte, raster, weg, wegalt, quellweg, mauer,
//   mauerwahl, turm), ohne Endpunkte der Wege (stich, quellstich), Sammelpunkte und Radarplaetze
// Das Spiel ruft das Werkzeug selbst auf, wenn zu einer Karte keine Datei in ki-plaetze liegt (v17n).
// Geschrieben wird zuerst AUSGABE.txt.tmp, am Ende umbenannt: eine halbe Datei liest das Spiel nie.
#include "overlay_reference/overlays.hpp"
#include "thandor/catalog.hpp"
#include "thandor/map_document.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace thandor;
using namespace overlay_reference;
namespace fs = std::filesystem;
int main(int argc, char** argv) try {
    if (argc != 4 && !(argc == 5 && std::string(argv[4]) == "--spiel")) {
        std::cerr << "ki_plaetze AUSGABE.txt PCK_ROOT level/name.lev|maps/name.thmap [--spiel]\n";
        return 2;
    }
    const bool game_only = argc == 5;
    const auto catalog = AssetCatalog::scan_game_root(argv[2]);
    const std::string name = argv[3];
    std::optional<MapDocument> map;
    if (fs::path(name).extension() == ".thmap") map.emplace(MapDocument::open_project(catalog, name));
    else
        for (const auto& group : catalog.map_groups())
            if (group.level_path == name) { map.emplace(MapDocument::open(catalog, group)); break; }
    if (!map) throw std::runtime_error("Could not find " + name);
    constexpr AccessRouteOptions all{true, true, true, true, true, true, true};
    const auto plan = analyze_map(catalog, *map, all);
    const auto& cs = map->field().cells();
    const std::string target = argv[1];
    const std::string temporary = target + ".tmp";
    std::ofstream f(temporary, std::ios::binary);
    const auto P = [&](std::size_t c) { return std::to_string(cs[c].world_x_q12) + " " + std::to_string(cs[c].world_y_q12); };
    f << "# Open Thandor KI-Plaetze 1 (aus Eds Terrain Overlay Reference)\n";
    f << "karte " << fs::path(name).stem().string() << "\n";
    f << "raster " << map->field().width() << " " << map->field().height() << "\n";
    for (const auto& e : plan.edges) f << "weg " << P(e.first) << " " << P(e.second) << " " << (e.kind == AccessRouteCell::Main ? 1 : 0) << "\n";
    for (const auto& e : plan.alternate_base_edges) f << "wegalt " << P(e.first) << " " << P(e.second) << "\n";
    if (!game_only) for (const auto& l : plan.leads) f << "stich " << P(l.cell) << " " << l.endpoint.x << " " << l.endpoint.y << " " << (l.kind == AccessRouteCell::Main ? 1 : 0) << "\n";
    for (const auto& e : plan.resource_edges) f << "quellweg " << P(e.first) << " " << P(e.second) << " " << int(e.factions) << " " << int(e.alternate_factions) << "\n";
    if (!game_only) for (const auto& l : plan.resource_leads) f << "quellstich " << l.first.x << " " << l.first.y << " " << l.second.x << " " << l.second.y << " " << int(l.faction) << " " << int(l.alternate) << "\n";
    for (const auto& w : plan.wall_sites) { f << "mauer " << P(w.crossing) << " " << w.cells.size(); for (auto c : w.cells) f << " " << P(c); f << "\n"; }
    for (std::size_t i = 0; i < plan.wall_variants.size(); ++i) { const auto& w = plan.wall_variants[i]; f << "mauerwahl " << plan.wall_variant_of[i] << " " << P(w.crossing) << " " << w.cells.size(); for (auto c : w.cells) f << " " << P(c); f << "\n"; }
    for (auto c : plan.defence_sites) f << "turm " << P(c) << "\n";
    if (!game_only) for (auto c : plan.rally_sites) f << "sammel " << P(c) << "\n";
    if (!game_only) for (const auto& s : plan.radar_sites) f << "radar " << P(s.cell) << " " << int(s.factions) << "\n";
    f.close();
    if (!f) throw std::runtime_error("Could not write " + temporary);
    std::error_code error;
    fs::remove(target, error);
    fs::rename(temporary, target);
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
