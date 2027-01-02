#!/usr/bin/env python3
"""Builds the apps of the store for a board, and their catalog, in dist/<board>/store/.

    tools/store.py jc1060p470_rev3

The apps are those of store/apps.json: "boards" limits one to some boards, "needs": "display" to those with a display.
One whose folder is not there (another repository that was not fetched) is left out, with a notice. Run it after
tools/package.py, which empties dist/<board>.
"""
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    board = sys.argv[1]
    header = (ROOT / "components/eos_core/include/eos.h").read_text()
    version = re.search(r'#define EOS_VERSION "(.+?)"', header)[1]
    abi = int(re.search(r"#define EOS_ABI_VERSION (\d+)", header)[1])
    config = (ROOT / "build" / board / "os/sdkconfig").read_text()
    out = ROOT / "dist" / board / "store"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    catalog = []
    for app in json.loads((ROOT / "store/apps.json").read_text()):
        if "boards" in app and board not in app["boards"]:
            continue
        if app.get("needs") == "display" and "CONFIG_EOS_DISPLAY=y" not in config:
            continue
        folder = ROOT / app["dir"]
        if not folder.is_dir():
            print(f"::notice::store: {app['id']} left out, {app['dir']} is not there")
            continue
        subprocess.run([ROOT / "tools/build.sh", "elf", board, folder], check=True, cwd=ROOT)
        data = (ROOT / "build" / board / f"elf-{folder.name}" / f"{folder.name}.app.elf").read_bytes()
        (out / f"{app['id']}.elf").write_bytes(data)
        catalog.append({"id": app["id"], "name": app["name"], "about": {"en": app["en"], "fr": app["fr"]},
                        "size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                        "icon": app.get("icon", ""), "color": app.get("color", "")})
    (out / "catalog.json").write_text(json.dumps({"abi": abi, "version": version, "apps": catalog}, indent=1, ensure_ascii=False) + "\n")
    print(f"{out.relative_to(ROOT)}: {', '.join(a['id'] for a in catalog) or 'no app'}")


if __name__ == "__main__":
    main()
