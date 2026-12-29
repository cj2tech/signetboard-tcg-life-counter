#!/usr/bin/env python3
"""Puts a release into the web installer (web/), see .github/workflows/web.yml.

Usage: make_installer.py files web
"files" holds firmware.bin and update.txt from the release, and bootloader.bin,
partitions.bin and boot_app0.bin from a build of the same version. Copies the
parts to web/firmware and writes web/manifest.json, which tells the page what
goes where on the board. Stops if a file is not what the board needs.
"""
import hashlib
import json
import pathlib
import shutil
import struct
import sys

# default_16MB.csv. Saved games and settings are at 0x9000 to 0xDFFF, which no
# part may touch.
PARTS = {"bootloader.bin": 0x0, "partitions.bin": 0x8000, "boot_app0.bin": 0xE000, "firmware.bin": 0x10000}
ROOM = {"bootloader.bin": 0x8000, "partitions.bin": 0x1000, "boot_app0.bin": 0x2000, "firmware.bin": 0x640000}

files, web = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
data = {name: (files / name).read_bytes() for name in PARTS}
for name, content in data.items():
    if not 0 < len(content) <= ROOM[name]:
        sys.exit(f"{name} has the wrong size: {len(content)}")

version, size, sha256 = (files / "update.txt").read_text("utf-8").splitlines()[:3]
firmware = data["firmware.bin"]
if len(firmware) != int(size) or hashlib.sha256(firmware).hexdigest() != sha256:
    sys.exit("firmware.bin does not match update.txt")

boot = data["bootloader.bin"]
if boot[0] != 0xE9 or boot[3] >> 4 != 4 or boot[12] != 9:
    sys.exit("bootloader.bin is not for an ESP32-S3 with 16 MB flash")

table = {}
for at in range(0, len(data["partitions.bin"]), 32):
    magic, _, _, offset, length, label = struct.unpack_from("<HBBII16s", data["partitions.bin"], at)
    if magic == 0x50AA:
        table[label.rstrip(b"\0").decode()] = (offset, length)
if (table.get("nvs"), table.get("otadata"), table.get("app0")) != ((0x9000, 0x5000), (0xE000, 0x2000), (0x10000, 0x640000)):
    sys.exit(f"partitions.bin has another layout: {table}")

(web / "firmware").mkdir(exist_ok=True)
for name in PARTS:
    shutil.copyfile(files / name, web / "firmware" / name)
manifest = {
    "name": "SignetBoard",
    "version": version,
    "new_install_prompt_erase": True,     # ask, instead of always erasing
    "new_install_improv_wait_time": 0,    # the firmware has no Wi-Fi setup over USB
    "builds": [{
        "chipFamily": "ESP32-S3",
        "parts": [{"path": f"firmware/{name}?v={version}", "offset": offset} for name, offset in PARTS.items()],
    }],
}
(web / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", "utf-8")
print(f"Web installer for {version}")
