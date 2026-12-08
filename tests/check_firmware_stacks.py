#!/usr/bin/env python3
"""Check actual Xtensa entry-frame sizes for project handlers and YAML lambdas.

This complements host tests: host ASan does not model ESPHome's small HTTP task
stack. It measures target instructions, not host-compiler frame estimates.
"""

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys


def find_objdump():
    name = "xtensa-esp32s3-elf-objdump"
    found = shutil.which(name)
    if found:
        return found
    for root in (Path.home() / "Library/Caches/esphome/idf/tools",
                 Path.home() / ".cache/esphome/idf/tools",
                 Path.home() / ".platformio/packages"):
        if root.exists():
            found = sorted(root.glob(f"**/bin/{name}"))
            if found:
                return str(found[-1])
    raise SystemExit("Xtensa objdump not found; pass --objdump /path/to/xtensa-esp32s3-elf-objdump")


def frames(disassembly):
    address, name = None, ""
    for line in disassembly.splitlines():
        header = re.match(r"([0-9a-f]+) <(.*)>:", line)
        if header:
            address, name = int(header[1], 16), header[2]
        entry = re.match(r"\s*([0-9a-f]+):.*\bentry\s+a1,\s*(0x[0-9a-f]+|\d+)", line)
        # Later bytes can be literal pools decoded as spurious instructions.
        if entry and int(entry[1], 16) == address:
            yield name, int(entry[2], 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--objdump")
    args = parser.parse_args()
    dump = subprocess.check_output([args.objdump or find_objdump(), "-dC", str(args.elf)], text=True)
    selected = [(name, size) for name, size in frames(dump)
                if name.startswith("water::") or name.startswith("_ZZ5setupv")
                or name.startswith("bool water::") or name.startswith("char const* water::")]
    if not any("parse_consumption" in name for name, _ in selected):
        raise SystemExit("Backup parser symbol missing; use an unstripped project firmware.elf")
    failed = False
    for name, size in sorted(selected, key=lambda item: item[1], reverse=True):
        if size > 1024:
            print(f"FAIL: {size} bytes: {name}")
            failed = True
    for token in ("parse_consumption", "handle_restore_", "handleRequest"):
        for name, size in selected:
            if token in name:
                print(f"{size} bytes: {name}")
    print(f"Checked {len(selected)} project functions against a 1024-byte entry-frame budget.")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
