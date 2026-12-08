"""Builds a large test map (maps\\NAME.thmap) from an original level: its terrain mirror-tiled to SIZE x SIZE cells
and its factions spread over the tiles, for testing maps far larger than the stock 131 x 131 (v17n).

usage:
  python tools/data/big_map.py GAME_DIR ORIGINAL NAME SIZE OUTDIR [--title T]

SIZE: 4k + 3, from 59 up (Open Thandor v17n loads up to 1027). The terrain repeats the original's interior,
every second tile mirrored, so the copies meet without a cliff. Faction n's placements (HQ, units, ...) and camera
start go into tile n - 1 of the unmirrored tiles (row by row); neutral placements (trees, rocks) stay in the first
tile. Start resources and everything else come from the original. Only reads GAME_DIR.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import custom_map  # noqa: E402
import fld  # noqa: E402
import lev  # noqa: E402

HEADER = 0x200
CELL = 0x80
COLUMN_X = 0x901
ROW_X = 0x480
ROW_Y = -1999
EDGE_BITS = 0x2000 | 0x4000 | 0x08000000 | 0x80000000
VARIANT_AND_RUNTIME = 0x700 | 0x8000


def tiled_index(index, length):
    """Mirror tiling of 0..length-1 over the whole axis: 0 1 .. L-1 L-2 .. 0 1 .."""
    period = length - 1
    tile, offset = divmod(index, period)
    return offset if tile % 2 == 0 else period - offset


def build_field(grid, size):
    width, height = struct.unpack_from('<2I', grid, 0xB8)
    out = bytearray(HEADER + size * size * CELL)
    out[:HEADER] = grid[:HEADER]
    struct.pack_into('<I', out, 0x04, len(out))
    struct.pack_into('<2I', out, 0xB8, size, size)
    struct.pack_into('<I', out, 0xB4, 0)
    for row in range(size):
        source_row = tiled_index(row, height)
        for column in range(size):
            source_column = tiled_index(column, width)
            source = HEADER + (source_row * width + source_column) * CELL
            target = HEADER + (row * size + column) * CELL
            height_q12, water, flags = struct.unpack_from('<iiI', grid, source + 0x48)
            flags &= ~(EDGE_BITS | VARIANT_AND_RUNTIME) & 0xFFFFFFFF
            struct.pack_into('<ii', out, target + 0x40, column * COLUMN_X + row * ROW_X, row * ROW_Y)
            struct.pack_into('<iiI', out, target + 0x48, height_q12, water, flags)
            struct.pack_into('<I', out, target + 0x08, 0x40000000)
    return bytes(out)


def tile_offset(slot, width, height, size):
    """World offset (dx, dy) of the slot-th unmirrored tile, row by row (tiles of an even index on both axes)."""
    period_columns = width - 1
    period_rows = height - 1
    columns = [c for c in range(0, size - width + 1, 2 * period_columns)]
    rows = [r for r in range(0, size - height + 1, 2 * period_rows)]
    places = [(r, c) for r in rows for c in columns]
    if not places:
        return 0, 0
    row, column = places[slot % len(places)]
    return column * COLUMN_X + row * ROW_X, row * ROW_Y


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('game_dir')
    parser.add_argument('original')
    parser.add_argument('name')
    parser.add_argument('size', type=int)
    parser.add_argument('outdir')
    parser.add_argument('--title')
    args = parser.parse_args()
    if args.size < 59 or args.size % 4 != 3:
        raise SystemExit('SIZE must be 4k+3, at least 59')
    if not custom_map.NAME_PATTERN.match(args.name):
        raise SystemExit('NAME must be 1..30 characters A-Z a-z 0-9 _ -')
    levels = custom_map.original_levels(args.game_dir)
    key = custom_map.find_original(levels, args.original)
    source = levels[key]()
    source_level = lev.parse(source)
    fld_rel = source_level['paths']['field'] + '.fld'
    grid = custom_map.load_entries(args.game_dir, [fld_rel]).get(fld_rel.lower())
    if grid is None or grid[:4] != fld.MAGIC:
        raise SystemExit('%s: missing or not an expanded field grid' % fld_rel)
    width, height = struct.unpack_from('<2I', grid, 0xB8)
    field = build_field(grid, args.size)
    data = bytearray(custom_map.retarget_level(source, args.name))
    level = lev.parse(bytes(data))
    prefix = level['prefixSize']
    moved = 0
    for index, placement in enumerate(level['placements']):
        faction = placement['faction']
        if faction == 0:
            continue
        dx, dy = tile_offset(faction - 1, width, height, args.size)
        position = prefix + index * lev.PLACEMENT_SIZE
        struct.pack_into('<ii', data, position + 8, placement['x08'] + dx, placement['y0C'] + dy)
        moved += 1
    for faction in range(7):
        dx, dy = tile_offset(faction, width, height, args.size)
        slot = 0x200 + faction * 0x20
        x, y = struct.unpack_from('<ii', data, slot)
        struct.pack_into('<ii', data, slot, x + dx, y + dy)
    title = args.title or args.name
    blocks = [(custom_map.COUNTRY_GERMAN, [' ' + title, 'Grosse Testkarte %dx%d aus %s' % (args.size, args.size, key)])]
    stem = 'level/' + args.name.lower()
    entries = [(stem + '.lev', bytes(data)), (stem + '.fld', field), (stem + '.str', custom_map.build_str(blocks))]
    values = {'level_entry': stem + '.lev', 'field_entry': stem + '.fld', 'string_entry': stem + '.str',
              'display_name': title, 'author': 'big_map.py'}
    blob = custom_map.write_zip([(custom_map.ZIP_MANIFEST, custom_map.zip_manifest(values))] + entries)
    os.makedirs(os.path.join(args.outdir, 'maps'), exist_ok=True)
    target = os.path.join(args.outdir, 'maps', args.name + '.thmap')
    with open(target, 'wb') as handle:
        handle.write(blob)
    print('built %s %dx%d -> %s (%d bytes, field %d bytes, %d placements moved)' %
          (key, args.size, args.size, target, len(blob), len(field), moved))


if __name__ == '__main__':
    main()
