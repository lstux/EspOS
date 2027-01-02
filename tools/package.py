#!/usr/bin/env python3
"""Gathers what is needed to flash a board, in dist/<board>/.

    tools/package.py m5stack_core [revision]

Run it after `tools/build.sh` has built os, elf (apps/hello, apps/keys and apps/snake) and standalone (apps/hello) for the board. It writes:
  - manifest.json and the parts it lists, for the web flasher. The parts stay separate so that
    an update keeps the settings and /data;
  - device.json, the text of the web flasher about the board, from site/devices.json;
  - espos-<board>.bin, the full image to flash at address 0;
  - sd.zip, to unpack at the root of an SD card.
"""
import hashlib
import json
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FAMILIES = {"esp32": "ESP32", "esp32s3": "ESP32-S3", "esp32p4": "ESP32-P4"}


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    board = sys.argv[1]
    build = ROOT / "build" / board
    out = ROOT / "dist" / board
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)

    version = re.search(r'#define EOS_VERSION "(.+?)"', (ROOT / "components/eos_core/include/eos.h").read_text())[1]
    if len(sys.argv) == 3:
        version += "+" + sys.argv[2]

    flash = json.loads((build / "os/flasher_args.json").read_text())
    chip = flash["extra_esptool_args"]["chip"]
    parts = []
    for offset, file in sorted(flash["flash_files"].items(), key=lambda item: int(item[0], 0)):
        source = build / "os" / file
        shutil.copy(source, out / source.name)
        part = {"path": source.name, "offset": int(offset, 0)}
        if source.name == "espos.bin":          # what an update over the network checks (eos_update.c)
            data = source.read_bytes()
            part.update(size=len(data), sha256=hashlib.sha256(data).hexdigest())
        parts.append(part)
    manifest = {
        "name": f"EspOS ({board})",
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": FAMILIES[chip], "parts": parts}],
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")

    devices = json.loads((ROOT / "site/devices.json").read_text())["devices"]
    device = next((d for d in devices if d["id"] == board), {"id": board, "name": board, "needs": f"a {board} board."})
    (out / "device.json").write_text(json.dumps(device, indent=2) + "\n")

    subprocess.run([sys.executable, "-m", "esptool", "--chip", chip, "merge_bin",
                    "-o", str(out / f"espos-{board}.bin"), "@flash_args"], cwd=build / "os", check=True)

    with zipfile.ZipFile(out / "sd.zip", "w", zipfile.ZIP_DEFLATED) as sd:
        sd.write(build / "elf-hello/hello.app.elf", "bin/hello.elf")
        sd.write(build / "standalone-hello/hello.bin", "bin/hello.bin")
        sd.write(build / "elf-keys/keys.app.elf", "bin/keys.elf")
        sd.write(build / "elf-snake/snake.app.elf", "bin/snake.elf")
    print(f"{out.relative_to(ROOT)}: EspOS {version}")


if __name__ == "__main__":
    main()
