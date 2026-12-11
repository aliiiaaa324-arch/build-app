#!/usr/bin/env python3
"""Validates the mission script (Resources/missions.json): structure, both languages, known objective types."""
import json
import sys
from pathlib import Path

TYPES = {"goTo", "enterVehicle", "driveTo", "loseWanted", "follow", "survive", "travel", "photo"}
CITIES = {"Miami", "NewYork"}


def main(path: Path) -> int:
    data = json.loads(path.read_text(encoding="utf-8"))
    errors = []
    missions = data.get("missions", [])
    if not missions:
        errors.append("no missions")
    for i, m in enumerate(missions, 1):
        for key in ("title", "intro", "outro"):
            v = m.get(key)
            if not (isinstance(v, list) and len(v) == 2):
                errors.append(f"mission {i}: '{key}' must be [english, arabic]")
            elif key == "title" and not all(v):
                errors.append(f"mission {i}: empty title")
        if not isinstance(m.get("reward"), int) or m["reward"] < 0:
            errors.append(f"mission {i}: bad reward")
        objs = m.get("objectives", [])
        if not objs:
            errors.append(f"mission {i}: no objectives")
        for j, o in enumerate(objs, 1):
            where = f"mission {i} objective {j}"
            if o.get("type") not in TYPES:
                errors.append(f"{where}: unknown type {o.get('type')!r}")
            if o.get("city") not in CITIES:
                errors.append(f"{where}: unknown city {o.get('city')!r}")
            if not o.get("en") or not o.get("ar"):
                errors.append(f"{where}: needs English and Arabic text")
            if o.get("type") in {"goTo", "driveTo", "photo"} and o.get("x") == 0 and o.get("y") == 0:
                errors.append(f"{where}: target missing")
    for e in errors:
        print("ERROR:", e)
    print(f"{len(missions)} missions, {sum(len(m.get('objectives', [])) for m in missions)} objectives, {len(errors)} errors")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1] if len(sys.argv) > 1 else "NeonLegacy/Resources/missions.json")))
