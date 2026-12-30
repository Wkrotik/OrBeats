"""Wraps the linked program into a .pkg and reads the result back. No network and no console access."""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

from elf_check import verify_oelf

APP = Path(__file__).resolve().parents[1]
TITLE, TITLE_ID, CONTENT_ID = "OrBeats Manager", "ORBT00001", "IV0000-ORBT00001_00-ORBEATSPS4APP000"
# The values of the toolkit's own samples.
PAID = "0x3800000000000011"
AUTHINFO = "000000000000000000000000001C004000FF000000000080000000000000000000000000000000000000008000400040000000000000008000000000000000080040FFFF000000F0".ljust(272, "0")


def read_sfo(data):
    magic, _, keys, values, count = struct.unpack_from("<5I", data)
    assert magic == 0x46535000
    out = {}
    for i in range(count):
        key, kind, size, _, offset = struct.unpack_from("<HHIII", data, 20 + i * 16)
        raw = data[values + offset:values + offset + size]
        out[data[keys + key:data.index(0, keys + key)].decode()] = raw.rstrip(b"\0").decode() if kind == 0x204 else int.from_bytes(raw, "little")
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("sdk", "elf", "version", "out"):
        p.add_argument("--" + name, required=True)
    p.add_argument("assets", nargs="+", type=Path)
    a = p.parse_args()
    sdk, out, work = Path(a.sdk).resolve(), Path(a.out).resolve(), APP / "build/package"
    major, minor, patch = map(int, a.version.split("."))
    assert major < 18 and minor < 50 and patch < 10
    number = 100 + major * 500 + minor * 10 + patch  # The PS4 wants NN.NN, starting at 01.00, and only installs a higher one over an older app.
    version = f"{number // 100:02}.{number % 100:02}"
    shutil.rmtree(work, ignore_errors=True)
    stage = work / "files"
    for folder in ("assets", "assets/licenses", "sce_sys/about", "sce_module"):
        (stage / folder).mkdir(parents=True)
    env = os.environ | {"OO_PS4_TOOLCHAIN": str(sdk), "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT": "1",
                        "DOTNET_BUNDLE_EXTRACT_BASE_DIR": str(APP.parent / ".tools/dotnet-extract"),
                        # PkgTool.Core needs OpenSSL 1.1, which current systems no longer have.
                        "LD_LIBRARY_PATH": str(APP.parent / ".tools/openssl-1.1")}

    def run(tool, *args, cwd=stage):
        r = subprocess.run([sdk / "bin/linux" / tool, *map(str, args)], cwd=cwd, env=env, capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(f"{tool} {args[0]} failed:\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
        return r.stdout

    stripped = work / "orbeats.elf"
    subprocess.run(["llvm-strip", "--strip-debug", "-o", stripped, a.elf], check=True)
    run("create-fself", f"-in={stripped}", f"-out={work / 'orbeats.oelf'}", "--eboot", "eboot.bin", "--paid", PAID, "--authinfo", AUTHINFO)
    verify_oelf(work / "orbeats.oelf")

    sample = sdk / "samples/SDL2"
    for source, target in ((sample / "sce_sys/about/right.sprx", "sce_sys/about/right.sprx"), (sample / "sce_module/libc.prx", "sce_module/libc.prx"),
                           (sample / "sce_module/libSceFios2.prx", "sce_module/libSceFios2.prx"), (APP / "assets/icon.png", "sce_sys/icon0.png"),
                           (APP / "assets/splash.png", "sce_sys/pic0.png"), (APP / "assets/background.png", "sce_sys/pic1.png"),
                           (APP.parent / "LICENSE", "assets/licenses/OrBeats.txt"), *((f, f"assets/licenses/{f.name}") for f in sorted((APP / "licenses").iterdir())),
                           *((f, f"assets/{f.name}") for f in a.assets)):
        shutil.copyfile(source, stage / target)

    # ATTRIBUTE 2: Cross confirms in the system's own windows, such as the keyboard. With 0 it is Circle, as in Japan.
    sfo = {"APP_TYPE": 1, "APP_VER": (version, 8), "ATTRIBUTE": 2, "CATEGORY": ("gd", 4), "CONTENT_ID": (CONTENT_ID, 48), "DOWNLOAD_DATA_SIZE": 0,
           "SYSTEM_VER": 0, "TITLE": (TITLE, 128), "TITLE_ID": (TITLE_ID, 12), "VERSION": (version, 8)}
    run("PkgTool.Core", "sfo_new", "sce_sys/param.sfo")
    for key, value in sfo.items():
        kind, (value, size) = ("Utf8", value) if isinstance(value, tuple) else ("Integer", (value, 4))
        run("PkgTool.Core", "sfo_setentry", "sce_sys/param.sfo", key, "--type", kind, "--maxsize", size, "--value", value)

    names = sorted(str(f.relative_to(stage)) for f in stage.rglob("*") if f.is_file())
    run("create-gp4", "-out", "project.gp4", f"--content-id={CONTENT_ID}", "--files", " ".join(names))
    # create-gp4 always writes the sample's folders. List the real ones instead.
    tree = ET.parse(stage / "project.gp4")
    root = tree.getroot()
    root.remove(root.find("rootdir"))
    nodes = {Path("."): ET.SubElement(root, "rootdir")}
    for folder in sorted({parent for n in names for parent in Path(n).parents if parent != Path(".")}, key=lambda f: (len(f.parts), f)):
        nodes[folder] = ET.SubElement(nodes[folder.parent], "dir", {"targ_name": folder.name})
    tree.write(stage / "project.gp4", encoding="utf-8", xml_declaration=True)
    run("PkgTool.Core", "pkg_build", "project.gp4", work)
    built = work / f"{CONTENT_ID}.pkg"

    # Read everything back from the finished package.
    checks = run("PkgTool.Core", "pkg_validate", built)
    if "FAIL" in checks.upper():
        raise SystemExit("The package is not valid:\n" + checks)
    run("PkgTool.Core", "pkg_extract", "--passcode", "0" * 32, built, work / "readback")
    entries = {line.split()[-1]: line.split()[3] for line in run("PkgTool.Core", "pkg_listentries", built).splitlines() if len(line.split()) > 4}
    system = {"sce_sys/param.sfo": "PARAM_SFO", "sce_sys/icon0.png": "ICON0_PNG", "sce_sys/pic0.png": "PIC0_PNG", "sce_sys/pic1.png": "PIC1_PNG"}
    for name in names:
        back = work / "readback/uroot" / name
        if name in system:
            back = work / system[name]
            run("PkgTool.Core", "pkg_extractentry", "--passcode", "0" * 32, built, entries[system[name]], back)
        if name == "sce_sys/param.sfo":
            found = read_sfo(back.read_bytes())
            wrong = {k: found.get(k) for k, v in sfo.items() if found.get(k) != (v[0] if isinstance(v, tuple) else v)}
            assert not wrong, wrong
        else:
            assert back.read_bytes() == (stage / name).read_bytes(), f"{name} differs in the package"
    for old in out.parent.glob("OrBeats-*.pkg"):
        old.unlink()
    built.replace(out)
    shutil.rmtree(work)

    # What a release says about itself. The installed app reads this to find updates, see core/setup.cpp.
    plugin = next(f for f in a.assets if f.name == "orbeats.prx").read_bytes()
    number = re.search(rb"=== OrBeats v([\d.]+) ", plugin).group(1).decode()
    assert number == a.version, f"the plugin is {number}"
    (out.parent / "release-manifest.json").write_text(json.dumps({
        "schema": 2, "app": {"version": a.version, "bytes": out.stat().st_size, "sha256": hashlib.sha256(out.read_bytes()).hexdigest()}, "plugin": {"version": number, "bytes": len(plugin), "sha256": hashlib.sha256(plugin).hexdigest()}}, indent=1) + "\n")
    print(f"{out}\n{out.stat().st_size / 1e6:.1f} MB, {len(names)} files checked, version {version}\nSHA-256 {hashlib.sha256(out.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
