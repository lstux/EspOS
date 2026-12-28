#!/usr/bin/env python3
"""Prints as JSON the boards to build, among those of site/devices.json.

    tools/boards.py quick           one board per chip, to validate a change
    tools/boards.py all
    tools/boards.py t_hmi esp32s3
"""
import json
import sys
from pathlib import Path

devices = json.loads((Path(__file__).resolve().parent.parent / "site/devices.json").read_text())["devices"]
known = [d["id"] for d in devices]
wanted = sys.argv[1:]
if not wanted:
    sys.exit(__doc__)
if wanted == ["quick"]:
    wanted = [d["id"] for d in devices if d.get("quick")]
elif wanted == ["all"]:
    wanted = known
elif unknown := set(wanted) - set(known):
    sys.exit(f"Unknown board: {', '.join(sorted(unknown))}. Known: {', '.join(known)}")
print(json.dumps(list(dict.fromkeys(wanted))))
