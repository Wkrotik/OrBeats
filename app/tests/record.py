"""record.py <folder of maps>...: check the converter against the recorded results in converted.json.

Every folder is one unpacked BeatSaver map, named by its BeatSaver key. The maps themselves are not part of this
repository. With --update the results are written instead, for a change that is meant to convert maps differently.

Also checks that the badges tell the truth: the quick check, which only sees the charts and BeatSaver's rounded length
(the third value in converted.json), must come to the same result as the conversion.
"""
import hashlib, json, os, subprocess, sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

APP = Path(__file__).resolve().parents[1]
RECORD = Path(__file__).with_name("converted.json")
TOOL = os.environ.get("ORBTOOL", APP / "build/host/orbtool")


def tool(*arguments):
    run = subprocess.run([TOOL, *map(str, arguments)], capture_output=True, text=True)
    assert run.returncode == 0 and not run.stderr, (arguments, run.stderr[-2000:])
    return json.loads(run.stdout)


def convert(folder, seconds):
    report = tool("convert", "-", "-", folder)
    kind = "refused" if "error" in report else "changed" if report["changes"] else "exact"
    quick = tool("check-files", folder, seconds)
    badge = quick["fit"] == kind and quick["notes"] == ([report["error"]] if "error" in report else report["changes"])
    # The fingerprint covers every chart, light and colour, and "fsb" the music.
    return folder.name, [kind, hashlib.sha256(json.dumps(report, sort_keys=True).encode()).hexdigest()[:16], seconds], report, badge, quick


def main():
    update = "--update" in sys.argv
    maps = sorted(d for a in sys.argv[1:] if a != "--update" for d in Path(a).iterdir() if d.is_dir())
    known = json.loads(RECORD.read_text()) if RECORD.exists() else {}
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(lambda d: convert(d, known.get(d.name, [0, 0, 0])[2]), maps))
    if update:
        known.update({name: row for name, row, *_ in results})
        RECORD.write_text("{\n" + ",\n".join(f"  {json.dumps(k)}: {json.dumps(v)}" for k, v in sorted(known.items())) + "\n}\n")
    wrong = [(name, known.get(name), row, report.get("error", report.get("changes"))) for name, row, report, *_ in results if known.get(name) != row]
    for line in wrong:
        print("DIFFERENT", *line)
    lies = [(name, row[0], report.get("error", report.get("changes")), quick) for name, row, report, badge, quick in results if not badge]
    for line in lies:
        print("WRONG BADGE", *line)
    print(len(results), "maps:", dict(Counter(row[0] for _, row, *_ in results)), "| badges that needed the music:", sum(quick["music"] for *_, quick in results))
    raise SystemExit(bool(wrong or lies) or not results)


if __name__ == "__main__":
    main()
