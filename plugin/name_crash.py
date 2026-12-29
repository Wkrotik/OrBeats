#!/usr/bin/env python3
"""Names the functions in a crash of Beat Saber: `python3 name_crash.py <file> [<folder with the .elf files of mods>]`.

<file> is logs/crash.txt, or the PS4's kernel log (TCP port 3232 with GoldHEN), where each crash has "A user thread receives a fatal signal".
The game's names come from private/game-names.txt. For mods, build them with KEEP=<folder> python3 build.py --check in the repository of the mods.
"""
import bisect, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def game_functions():
    found, cls = [], ""
    names = ROOT / "private/game-names.txt"
    for line in names.read_text(errors="replace").splitlines() if names.exists() else []:
        if line.startswith("class "):
            cls = line.split()[1]
        elif m := re.match(r"  M (0x[0-9a-f]+) (.*)", line):
            found.append((int(m[1], 16), f"{cls} {m[2]}"))
    return sorted(found)


def elf_functions(path):
    if not path.exists():
        return []
    lines = subprocess.run(["llvm-nm", "-n", path], capture_output=True, text=True).stdout.splitlines()
    return sorted((int(p[0], 16), p[2]) for p in map(str.split, lines) if len(p) == 3 and p[1] in "tT")


def main(file, elves=None):
    known = {"Il2CppUserAssemblies.prx": game_functions(), "orbeats.prx": elf_functions(ROOT / "plugin/build/orbeats.elf")}

    def place(module, offset):
        if module not in known:
            known[module] = elf_functions(Path(elves) / (Path(module).stem + ".elf")) if elves else []
        at = bisect.bisect_right(known[module], (offset, "\x7f")) - 1
        name = f"   {known[module][at][1][:130]} +{offset - known[module][at][0]:#x}" if at >= 0 else ""
        return f"{module}+{offset:#x}{name}"

    text = Path(file).read_text(errors="replace")
    crashes = text.split("# A user thread receives a fatal signal")[1:]
    if not crashes:  # crash.txt has the modules and offsets already.
        print(re.sub(r"(\S+\.\w+)\+0x([0-9a-f]+)$", lambda m: place(m[1], int(m[2], 16)), text, flags=re.M), end="")
    for crash in crashes:
        modules = [(int(a, 16), int(b, 16), n.split("/")[-1]) for n, a, b in re.findall(r"^# (/\S+)\n#\s+text: ([0-9a-f]+):([0-9a-f]+)", crash, re.M)]

        def address(value):
            return next((place(name, value - start) for start, end, name in modules if start <= value < end), f"{value:#x}, in no module")

        print(*re.findall(r"^# (?:signal|reason|fault).*", crash, re.M), sep="\n")
        print("at", address(int(re.search(r"# rip: ([0-9a-f]+)", crash)[1], 16)))
        for value in re.findall(r"^# ([0-9a-f]{16})$", crash[crash.index("# backtrace"):crash.index("# dynamic libraries")], re.M):
            print("from", address(int(value, 16)))
        print()


if __name__ == "__main__":
    main(*sys.argv[1:])
