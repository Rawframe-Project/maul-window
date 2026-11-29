#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
"""Picks the devices of the comparison's lookup case (devices.c).

    tools/compare/pick_devices.py src/generated/pad_linux.c \\
        out/compare/build/_deps/sdl3-src/src/joystick/SDL_gamepad_db.h

Prints the devices in both Maul Window's Linux database and SDL3's own,
with the same bus, vendor, product and version, whose SDL mapping SDL
hands out for the GUID alone: no hint, no CRC of the device's name. SDL
adds its entries in order, a later one for a GUID replacing an earlier,
so the last entry of each GUID counts. Then 48 of them taken evenly
through SDL's list, as devices.c lists them.
"""

import re
import sys

PICKED = 48


def Word(guid, at):
    """The little-endian 16-bit word of a GUID's hex digits at a place."""
    return int(guid[at + 2:at + 4] + guid[at:at + 2], 16)


def main():
    maul = open(sys.argv[1], encoding='utf-8').read()
    sdl = open(sys.argv[2], encoding='utf-8').read()
    entries = set()
    for m in re.finditer(r'\{0x([0-9A-F]{4}), 0x([0-9A-F]{4}), 0x([0-9A-F]{4}), 0x([0-9A-F]{4}), \d+\}',
                         maul):
        entries.add(tuple(int(g, 16) for g in m.groups()))
    start = sdl.index('#if defined(SDL_JOYSTICK_LINUX)')
    section = sdl[start:sdl.index('#endif', start)]
    last = {}
    for m in re.finditer(r'"([0-9a-f]{32}),([^,]*),([^"]*)"', section):
        last[m.group(1)] = (m.group(2).strip(), m.group(3), m.start())
    both = []
    for guid, (name, rest, _) in sorted(last.items(), key=lambda item: item[1][2]):
        if 'hint:' in rest or 'crc:' in rest:
            continue
        bus, crc, vendor, zero1, product, zero2, version = (Word(guid, 4 * i) for i in range(7))
        key = (bus, vendor, product, version)
        if crc == 0 and zero1 == 0 and zero2 == 0 and key in entries and key not in [b[0] for b in both]:
            both.append((key, name))
    print('// %d in both' % len(both))
    for key, name in (both[i * len(both) // PICKED] for i in range(PICKED)):
        print('    {0x%04X, 0x%04X, 0x%04X, 0x%04X}, // %s' % (key + (name,)))


if __name__ == '__main__':
    main()
