#!/bin/bash
# compare_builds.sh <folder of maps>...: the PS4 build must convert every map exactly like the host build. With MODS=1, as if mods were turned on.
set -e
cd "$(dirname "$0")/.."
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
python3 - "$work" "$@" <<'PY'
import os, sys, zipfile
from pathlib import Path
work, *roots = map(Path, sys.argv[1:])
maps = [m for r in roots for m in sorted(r.iterdir()) if m.is_dir()]
for n in range(10):
    (work / f"{n}/data/maps").mkdir(parents=True)
    if os.environ.get("MODS"): (work / f"{n}/data/maps/mods").write_text("1")
for i, m in enumerate(maps):
    with zipfile.ZipFile(work / f"{i % 10}/data/maps/{m.name}.zip", "w") as z:
        for f in m.rglob("*"):
            if f.is_file(): z.write(f, f.relative_to(m))
PY
for n in 0 1 2 3 4 5 6 7 8 9; do
  (./build/run_ps4_program build/ps4/convert_all.elf "$work/$n" 2>&1 | grep -aE "result|signal|  0x|no stand-in" | sed 's/^\[[A-Za-z]*\] //' > "$work/$n.ps4"
   ORBEATS_ROOT="$work/$n" ./build/fast/convert_all 2>&1 | grep -a result | sed 's/^\[[a-z]*\] //' > "$work/$n.host") &
done
wait
cat "$work"/?.ps4 > "$work/ps4"; cat "$work"/?.host > "$work/host"
echo "PS4 build: $(grep -c result "$work/ps4") maps, host build: $(grep -c result "$work/host") maps, refused: $(grep -c refused: "$work/host")"
diff "$work/ps4" "$work/host" | cut -c1-260 | head -${LINES_SHOWN:-16} && echo done
