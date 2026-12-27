#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
"""Writes the notices of the Wayland protocols whose code the build makes
into LICENSES/Wayland-protocols.txt, from the protocols' own files.

    gen_wayland_notices.py           writes it, on a machine with the packages
    gen_wayland_notices.py --check   names a protocol of cmake/Wayland.cmake
                                     that the file lacks, or one too many

The check reads no protocol, so it runs everywhere; a distribution's files
may be of another release than those the text was made from.
"""

import os
import re
import subprocess
import sys
import textwrap
import xml.etree.ElementTree as ElementTree

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOTICES = os.path.join(ROOT, "LICENSES", "Wayland-protocols.txt")
CALL = re.compile(r"^mwin_wayland_protocol\((\S+)\s+(\S+\.xml)", re.MULTILINE)
RULE = "-" * 72
HEAD = """\
Wayland protocols
https://gitlab.freedesktop.org/wayland/wayland
https://gitlab.freedesktop.org/wayland/wayland-protocols

On Linux, a Maul Window built with its Wayland backend holds code that
wayland-scanner makes from the protocols below. Each protocol's notice
follows its name, as its file has it.
"""


def protocols():
    """The name and XML path of each protocol the build makes code from."""
    with open(os.path.join(ROOT, "cmake", "Wayland.cmake"), encoding="utf-8") as file:
        return CALL.findall(file.read())


def package_folder(package):
    return subprocess.run(["pkg-config", "--variable=pkgdatadir", package], check=True,
                          capture_output=True, text=True).stdout.strip()


def notice(path):
    text = ElementTree.parse(path).getroot().findtext("copyright")
    if text is None:
        raise SystemExit("gen_wayland_notices.py: no copyright element in " + path)
    lines = textwrap.dedent(text.expandtabs()).strip().split("\n")
    return "\n".join(line.strip() for line in lines)


def write():
    folders = {"${MWIN_PROTOCOLS_DIR}": package_folder("wayland-protocols"),
               "${MWIN_WAYLAND_DATA_DIR}": package_folder("wayland-scanner"),
               "${PROJECT_SOURCE_DIR}": ROOT}
    parts = [HEAD]
    for name, path in protocols():
        for variable, folder in folders.items():
            path = path.replace(variable, folder)
        parts.append("\n%s\n%s\n\n%s\n" % (RULE, name, notice(path)))
    with open(NOTICES, "w", encoding="utf-8", newline="\n") as file:
        file.write("".join(parts))


def check():
    with open(NOTICES, encoding="utf-8") as file:
        held = re.findall(r"^" + RULE + r"\n(\S+)$", file.read(), re.MULTILINE)
    made = [name for name, _ in protocols()]
    wrong = ["no notice of " + name for name in made if name not in held]
    wrong += ["a notice of %s, which the build does not use" % name
              for name in held if name not in made]
    for line in wrong:
        print("LICENSES/Wayland-protocols.txt: " + line)
    if not wrong:
        print("Wayland notices: all %d protocols" % len(made))
    return 1 if wrong or not made else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--check"]:
        sys.exit(check())
    write()
