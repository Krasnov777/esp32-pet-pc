#!/usr/bin/env python3
"""Assemble installer/site/ from a finished public builds.

    cd firmware && pio run -e public -e public-s3 && python3 ../installer/build.py

The result is a static site: index.html, manifest.json and the firmware parts.
Serve it over HTTPS (Web Serial also accepts http://localhost).
"""
import json
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
BUILDS = ROOT / "firmware/.pio/build"
SITE = HERE / "site"
SECRETS = ROOT / "firmware/src/secrets.h"

# PlatformIO env, ESP Web Tools chipFamily, chip id in the image header.
# Both chips boot from flash offset 0; the original ESP32 and the S2 do not.
CHIPS = [
    ("public", "ESP32-C6", 13),
    ("public-s3", "ESP32-S3", 9),
]


def collect(env, chip, chip_id, version):
    """Check one build and return {file name: (flash offset, bytes)}."""
    build = BUILDS / env
    app = (build / "firmware.bin").read_bytes()
    factory = (build / "firmware.factory.bin").read_bytes()

    if int.from_bytes(app[12:14], "little") != chip_id:
        sys.exit(f"{env}: firmware.bin is not for the {chip}")
    if f"PET-PC-FW:{version}\0".encode() not in app:
        sys.exit(f"{env}: firmware.bin is not version {version}: run `pio run -e {env}` again")
    if factory[0x10000:] != app:
        sys.exit(f"{env}: firmware.factory.bin and firmware.bin come from different builds")
    # A second lock on the door: the public build ignores secrets.h, check that it did.
    if SECRETS.exists():
        for name, value in re.findall(r'^\s*#define\s+(\w+)\s+"([^"]+)"', SECRETS.read_text(), re.M):
            if name != "WEB_USER" and value.encode() in factory:
                sys.exit(f"REFUSED: the {env} image contains {name} from secrets.h")

    # Separate parts rather than the factory image, whose padding would wipe
    # the settings (NVS, 0x9000-0xdfff) of a board that is being reinstalled.
    parts = {
        "bootloader.bin": (0x0, factory[0x0:0x8000].rstrip(b"\xff")),
        "partitions.bin": (0x8000, factory[0x8000:0x9000]),
        "boot_app0.bin": (0xE000, factory[0xE000:0x10000]),
        f"pet-pc-{version}-{chip.lower()}.bin": (0x10000, app),
    }
    if parts["bootloader.bin"][1] != (build / "bootloader.bin").read_bytes().rstrip(b"\xff"):
        sys.exit(f"{env}: unexpected layout: bootloader.bin is not at 0x0 of the factory image")
    return parts


def main():
    ini = (ROOT / "firmware/platformio.ini").read_text()
    version = re.search(r'FW_VERSION=\\"([^\\]+)\\"', ini)[1]
    images = {chip: collect(env, chip, chip_id, version) for env, chip, chip_id in CHIPS}

    if SITE.exists():
        shutil.rmtree(SITE)
    builds = []
    for chip, parts in images.items():
        folder = f"{version}/{chip.lower()}"  # versioned paths: no stale caches
        (SITE / folder).mkdir(parents=True)
        for name, (_, data) in parts.items():
            (SITE / folder / name).write_bytes(data)
        builds.append({
            "chipFamily": chip,
            "parts": [{"path": f"{folder}/{n}", "offset": o} for n, (o, _) in parts.items()],
        })
    (SITE / "manifest.json").write_text(json.dumps({
        "name": "PET-PC",
        "version": version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,    # WiFi is set up over the hotspot
        "builds": builds,
    }, indent=2) + "\n")
    shutil.copy(HERE / "index.html", SITE)
    print(f"{SITE}: PET-PC {version} for {', '.join(images)}")


if __name__ == "__main__":
    main()
