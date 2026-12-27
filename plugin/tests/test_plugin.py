"""The plugin's code on this computer, against stand-ins for the console and for the game's objects. No console, no network."""
import collections
import copy
import hashlib
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

from conftest import NATIVE, PLUGIN

DATA = Path(__file__).parent / "data"


# ---- Songs -------------------------------------------------------------------------------------------
@pytest.mark.parametrize("name", ["additive_menu_files", "additive_menu_media", "additive_media_loader", "additive_module_symbols", "additive_song_packs", "bundle_check", "routes", "song_tab", "playlists", "verified_files"])
def test_songs(run, name):
    assert b"pass" in run(name).stdout


def test_a_pack_must_be_published_as_an_object_and_not_as_a_pointer_to_it(tmp_path):
    """This mistake once crashed the real game. The stand-in must refuse it."""
    good = "a.field_set_value(model, mf[i], prepared[i]);"
    for header in (PLUGIN / "include").glob("additive_*.h"):
        text = header.read_text()
        assert header.name != "additive_song_packs.h" or text.count(good) == 1
        (tmp_path / header.name).write_text(text.replace(good, good.replace("prepared", "&prepared")))
    subprocess.run(["clang++", "-std=c++17", "-I" + str(tmp_path), "-I" + str(PLUGIN / "include"), "-I" + str(NATIVE), NATIVE / "additive_song_packs_test.cpp", "-o", tmp_path / "test"], check=True)
    result = subprocess.run(["sh", "-c", "ulimit -c 0; exec ./test"], cwd=tmp_path, capture_output=True, text=True)
    assert result.returncode and "reference field requires managed object" in result.stderr


def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value


def test_song_list(run, tmp_path):
    raw = (DATA / "library.bin").read_bytes()
    run("library_load", DATA / "library.bin")

    def read(data, valid):
        (tmp_path / "library.bin").write_bytes(data)
        return run("read_library", tmp_path / "library.bin", "1" if valid else "0").stdout.decode()

    text = read(raw, True)
    assert text.count(".bundle") == 3 and "Café 🎵" in text and "environment=TimbalandEnvironment" in text and "modes=" in text
    for bad in (raw[:-1], raw + b"x", raw[:16] + b"BAD!" + raw[20:], bytes(30), raw[:8]):
        read(bad, False)

    def resealed(body):
        return raw[:8] + struct.pack("<IQ", len(body), fnv(body)) + body

    read(resealed(raw[20:]), True)
    read(resealed(struct.pack("<I", 9) + raw[24:]), False)  # Right checksum, wrong content.
    read(resealed(raw[20:].replace("Café".encode(), b"Caf\xc0\x80")), False)


# ---- Start and settings ---------------------------------------------------------------------------------
@pytest.mark.parametrize("scenario", ["settings", "usual", "no-space"])
def test_start(run, tmp_path, scenario):
    run("start", scenario, tmp_path)


def plugin_runner(tmp_path_factory):
    program = tmp_path_factory.getbasetemp() / "run_plugin"
    if not program.exists():
        subprocess.run(["clang++", "-std=c++17", "-O1", "-g", "-Wall", "-Werror", "-mstackrealign", f"-I{PLUGIN}/include", f"-I{NATIVE}/sdk",
                        PLUGIN / "tests/run_plugin.cpp", "-o", program, "-lpthread", "-ldl"], check=True)
    return program


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("songs", [False, True], ids=["empty", "songs"])
def test_finished_plugin(tmp_path, tmp_path_factory, songs, stack):
    """What the compiler and the linker made of it, started as on the PS4. Needs the toolkit, and the app's command-line tool to install a song."""
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or songs and not tool.exists():
        pytest.skip("not built")
    program = plugin_runner(tmp_path_factory)
    (tmp_path / "data/orbeats/songs").mkdir(parents=True)  # The app's setup creates it.
    if songs:
        subprocess.run([tool, "install", PLUGIN.parent / "app/tests/sample-map"], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path)})
    done = subprocess.run([program, plugin, tmp_path, stack], capture_output=True, text=True, timeout=30)
    assert done.returncode == 0, done.stderr
    if songs:
        log = (tmp_path / "data/orbeats/logs/game.txt").read_text()
        assert "post-LoadAll hook armed" in log, log
    assert done.stderr.count(" hooked") == (4 if songs else 1) and "no stand-in" not in done.stderr, done.stderr
    game = tmp_path / "data/orbeats"
    if songs:  # Every song file is read once. After that, only the ones that changed.
        assert "[game] song files read: 1\n" in done.stderr
        reads = lambda: re.search(r"song files read: (\d+)", subprocess.run([program, plugin, tmp_path, stack], capture_output=True, text=True, timeout=30, check=True).stderr)[1]
        assert reads() == "0"
        bundle = next((game / "songs").glob("*.bundle"))
        os.utime(bundle)
        assert reads() == "1" and reads() == "0"
        (game / "songs/verified.bin").write_bytes(b"ORBSEEN1 damaged")
        assert reads() == "1"
        bundle.write_bytes(bundle.read_bytes()[:-1] + b"x")
        refused = subprocess.run([program, plugin, tmp_path, stack], capture_output=True, text=True, timeout=30)
        assert "is damaged and left out" in refused.stderr and "is damaged and left out" in (game / "logs/game.txt").read_text() and refused.stderr.count(" hooked") == 1  # For the add-ons.
        return
    log = (game / "logs/game.txt").read_text()
    assert "no songs installed" in log and "[TAB]" not in log


def song_list(folder, count):
    """The files of many songs, as the app writes them, with a few bytes in place of each song."""
    folder.mkdir(parents=True)
    text = lambda s: struct.pack("<I", len(s)) + s.encode()
    body = struct.pack("<I", count)
    for n in range(count):
        song, name = b"song %d" % n, f"bsd_additive_{n:024x}"
        (folder / f"{name}.bundle").write_bytes(song)
        body += text(name) + text("T" * 255) + text("A" * 255) + text(hashlib.sha256(song).hexdigest()) + struct.pack("<IQfffI", len(song), fnv(song), 120, 100, 10, 31)
        body += struct.pack("<IIIff", 10, 0, 0, 10, 0) * 5 + struct.pack("<IQIQ", 1000, 1, 1000, 1) + text("BigMirrorEnvironment")
        body += struct.pack("<ff", -14, 0) + (struct.pack("<I", 511) + struct.pack("<ffff", 1, 0, 0, 1) * 9) * 5
        body += struct.pack("<I", 15) + (struct.pack("<I", 31) + struct.pack("<IIIff", 10, 0, 0, 10, 0) * 5) * 4 + struct.pack("<I", 0)
    (folder / "library.bin").write_bytes(b"BSDALIB5" + struct.pack("<IQ", len(body), fnv(body)) + body)


def test_finished_plugin_with_a_full_library(tmp_path, tmp_path_factory):
    """As many and as large entries as the format allows. Then one song is damaged and one is missing."""
    plugin, game = PLUGIN / "build/orbeats.elf", tmp_path / "data/orbeats"
    if not plugin.exists():
        pytest.skip("not built")

    def start():
        done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, "shifted"], capture_output=True, text=True, timeout=30)
        assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr
        return int(re.search(r"song files read: (\d+)", done.stderr)[1]), done.stderr.count(" hooked"), done.stderr

    song_list(game / "songs", 500)
    assert start()[:2] == (500, 4)
    assert start()[:2] == (0, 4)
    (game / f"songs/bsd_additive_{7:024x}.bundle").write_bytes(b"x")
    (game / f"songs/bsd_additive_{499:024x}.bundle").unlink()
    read, hooked, said = start()
    assert (read, hooked) == (2, 4) and "2 songs are damaged and left out" in said
    shutil.rmtree(game / "songs")
    song_list(game / "songs", 501)  # No app writes that.
    assert start()[:2] == (0, 1) and "invalid/unreadable manifest" in (game / "logs/game.txt").read_text()


# ---- Mods -----------------------------------------------------------------------------------------------
def modded_map(folder):
    """The sample map, with an Expert+ that needs the plugin's mods and an Easy that does not."""
    shutil.copytree(PLUGIN.parent / "app/tests/sample-map", folder)
    info = json.loads((folder / "Info.dat").read_text())
    info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"][1]["_customData"] = {"_requirements": ["Noodle Extensions", "Mapping Extensions"], "_suggestions": ["Chroma"]}
    (folder / "Info.dat").write_text(json.dumps(info))
    shutil.copyfile(DATA / "mods-v3.dat", folder / "ExpertPlus.dat")
    return folder


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("case", ["on", "off", "other game", "no songs that need them"])
def test_finished_plugin_with_mods(tmp_path, tmp_path_factory, case, stack):
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or not tool.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "songs").mkdir(parents=True)
    (game / "settings.json").write_text(json.dumps({"mods": case != "off"}))
    maps = [PLUGIN.parent / "app/tests/sample-map"] + ([modded_map(tmp_path / "modded")] if case != "no songs that need them" else [])
    subprocess.run([tool, "install", *maps], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path), "ORBEATS_MODS": "1"})
    source = (PLUGIN / "mods/mods.c").read_text() + (PLUGIN / "mods/customdata_targets.h").read_text()
    known = re.findall(r'\[T_\w+\] = \{ "[^"]*", 0x([0-9A-F]+),[\s\\]*"((?:\\x[0-9a-f]{2})+)"', source)
    assert len(known) == 43
    if case == "other game":
        known[-1] = (known[-1][0], known[-1][1].replace("\\x55", "\\x54", 1))
    (tmp_path / "functions").write_text("".join(f"{rva} {code.replace(chr(92) + 'x', '')}\n" for rva, code in known))
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, stack, tmp_path / "functions"], capture_output=True, text=True, timeout=30)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr
    hooks = 41 if case == "on" else 0
    assert f"mods: {hooks} functions, {hooks} of them reached" in done.stderr, done.stderr
    assert "post-LoadAll hook armed" in log and done.stderr.count(" hooked") == 4, log
    assert (game / "logs/mods.txt").exists() == (case in ("on", "other game"))
    assert ("41 functions hooked" in log) == (case == "on") and ("1 song needs mods and was left out" in done.stderr) == (case in ("off", "other game")), done.stderr


def test_mods(run, tmp_path):
    """Everything that the mod code reads from a chart, also with random damage."""
    charts = []
    for version in ("2", "3"):
        text = (DATA / f"mods-v{version}.dat").read_text()
        mark = '{"_version":"2.2.0","orbeatsMods":"NMC",' if version == "2" else '{"version":"3.2.0","orbeatsMods":"NMC",'
        charts.append(tmp_path / f"v{version}.dat")
        charts[-1].write_text(mark + text.split(",", 1)[1])
    lines = run("mods", "1000", *charts).stdout.decode().splitlines()
    assert [line.split("\t")[1:3] + line.split("\t")[4:] for line in lines[:2]] == [["v2", "13", "read"], ["v3", "17", "read"]] and lines[2].startswith("pass"), lines


def addon_names(path):
    """The game's methods that the add-ons look up, for run_plugin."""
    lines = set()
    for file in (PLUGIN / "addons").glob("*.c"):
        lines |= set(re.findall(r'(?:X\(\w+, |bs_hook\(|bs_method\()"([^"]+)", "([^"]+)", (\d+)', file.read_text()))
    path.write_text("".join(" ".join(line) + "\n" for line in sorted(lines)))
    return path


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("case", ["no songs", "songs", "songs off", "camera", "all off", "other game"])
def test_finished_plugin_with_addons(tmp_path, tmp_path_factory, case, stack):
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or not tool.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "songs").mkdir(parents=True)
    switches = {"songs off": {"songs": False}, "camera": {"camera": True, "songs": False, "mods_page": False}, "all off": {"mods_page": False, "custom_models": False, "replays": False}}
    (game / "settings.json").write_text(json.dumps(switches.get(case, {})))
    if case.startswith("songs"):
        subprocess.run([tool, "install", PLUGIN.parent / "app/tests/sample-map"], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path)})
    (tmp_path / "functions").write_text("")
    names = addon_names(tmp_path / "names")
    if case == "other game":  # Only what the add-on for replays needs is missing.
        names.write_text(names.read_text().replace("SaberManager Update 0\n", ""))
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, stack, tmp_path / "functions", names], capture_output=True, text=True, timeout=30)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr + log
    hooks, screen = {"camera": (13, 1), "all off": (0, 0), "other game": (8, 0)}.get(case, (14, 0))
    assert f"add-ons: {hooks} functions, TV screen {screen}\n" in done.stderr, done.stderr + log
    assert ("Turned off: Replays." in done.stderr) == (case == "other game") and (tmp_path / "data/orbeats/replays").exists() == (case != "all off")


def build_mod(folder, number):
    """A mod as the mod repository builds it. Its .elf file."""
    sdk, obj, elf = PLUGIN.parent / ".tools/openorbis/OpenOrbis/PS4Toolchain", folder / f"mod{number}.o", folder / f"mod{number}.elf"
    if not sdk.exists():
        pytest.skip("needs the toolkit")
    subprocess.run(["clang", "--target=x86_64-pc-freebsd12-elf", "-mstackrealign", "-fPIC", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fvisibility=hidden", "-isysroot", sdk, "-isystem",
                    sdk / "include", "-I", PLUGIN / "include", f"-DNUMBER={number}", '-DMOD_VERSION="1.2.3"', "-c", DATA / "sample_mod.c", "-o", obj], check=True)
    subprocess.run(["ld.lld", "-m", "elf_x86_64", "-pie", "-e", "_init", "--script", PLUGIN / "link.x", "--eh-frame-hdr", f"-L{sdk}/lib", sdk / "lib/crtprx.o", obj, "-lSceLibcInternal", "-lkernel",
                    "-o", elf], check=True)
    return elf


@pytest.mark.parametrize("addons", [True, False], ids=["with add-ons", "nothing else"])
def test_finished_plugin_with_separate_mods(tmp_path, tmp_path_factory, addons):
    """Three mods hook the same method: two run one after the other, and the third one, which does not fit, leaves no trace."""
    plugin = PLUGIN / "build/orbeats.elf"
    if not plugin.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "mods").mkdir(parents=True), (game / "chosen").mkdir()
    (game / "mods/sample-1.prx").write_text("")  # GoldHEN has loaded it. OrBeats only looks whether there are any.
    (game / "settings.json").write_text(json.dumps({} if addons else {"mods_page": False, "custom_models": False, "replays": False, "songs": False}))
    (game / "chosen/mod-sample-1.txt").write_text("loud 1\nsize 2\n")
    (game / "chosen/mod-sample-2.txt").write_text("size 7\nloud -1\nnothing 1\n\n1\nloud")  # Damaged: the defaults stay.
    (tmp_path / "functions").write_text("")
    names = addon_names(tmp_path / "names")
    with names.open("a") as file:
        file.write("BombExplosionEffect SpawnExplosion 1\n")
    mods = [build_mod(tmp_path, n) for n in (1, 2, 3)]
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, "shifted", tmp_path / "functions", names, *mods], capture_output=True, text=True, timeout=30)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr + log
    assert "[game] hooks of mods: 1\n" in done.stderr and "Turned off: Sample 3." in done.stderr, done.stderr + log
    said = [line.split("] ", 1)[1] for line in log.splitlines() if "explosion" in line]
    assert said == ["[sample-2] explosion at 1 0 1, loud 0, size Medium", "[sample-1] explosion at 1 0 1, loud 1, size Large"] * 3, log


# ---- Add-ons inside the game ------------------------------------------------------------------------------
@pytest.fixture(scope="session")
def models(tmp_path_factory):
    """A small stage, a saber with effects and a character."""
    folder = tmp_path_factory.mktemp("models")
    return [Path(shutil.copy(DATA / f"models/{kind}.bsm", folder / f"{name}.bsm")) for kind, name in (("stage", "test"), ("saber", "test-fx"), ("character", "test-body"))]


@pytest.mark.parametrize("name", ["camera", "replay", "fx"])
def test_addon_parts(run, name):
    assert b"all good" in run("addon_" + name).stdout


def test_addon_files_and_hooks(run, tmp_path):
    assert b"pass" in run("addon_base", tmp_path).stdout


def test_models(run, models):
    """Also cut off at every place, and with thousands of kinds of damage."""
    assert b"all good" in run("addon_bsm", *models).stdout and b"all good" in run("addon_body", models[2]).stdout


@pytest.mark.parametrize("case", ["1500 7", "1500 8", "1500 9", "other-game", "taken"])
def test_addons_in_the_game(run, models, tmp_path, case):
    for file, folder in zip(models, ("stages", "sabers", "characters")):
        (tmp_path / "data/orbeats/models" / folder).mkdir(parents=True)
        shutil.copy(file, tmp_path / "data/orbeats/models" / folder)
    assert b"pass" in run("addons_game", tmp_path, *case.split(), leaks=False).stdout


def test_addons_with_damaged_files(run, models, tmp_path):
    """Models, replays, camera files and choices that a crash or a bad copy left behind."""
    good = tmp_path / "good"
    for file, folder in zip(models, ("stages", "sabers", "characters")):
        (good / "data/orbeats/models" / folder).mkdir(parents=True)
        shutil.copy(file, good / "data/orbeats/models" / folder)
    run("addons_game", good, "300", "3", leaks=False)  # Writes the others.
    assert len([p for p in good.rglob("*") if p.is_file()]) > 10
    for seed in range(8):
        r, root = random.Random(seed), tmp_path / str(seed)
        shutil.copytree(good, root)
        for path in sorted(p for p in root.rglob("*") if p.is_file()):
            data = bytearray(path.read_bytes())
            if r.random() < .3:
                del data[r.randrange(len(data) + 1):]
            for _ in range(r.randrange(6) if data else 0):
                data[r.randrange(min(len(data), 400) if r.random() < .7 else len(data))] = r.randrange(256)
            path.write_bytes(data)
        assert b"pass" in run("addons_game", root, "600", str(seed), "damaged", leaks=False).stdout


def test_the_game_has_every_name():
    """What the add-ons look up. The list of the game's names is made from the game, so it is not part of this repository."""
    names = PLUGIN.parent / "private/game-names.txt"
    if not names.exists():
        pytest.skip("no list of the game's names")
    have, fields, c = collections.Counter(), set(), None
    for line in names.read_text(errors="replace").splitlines():
        if line.startswith("class "):
            c = line.split()[1]
            fields.add(c)
        elif m := re.match(r"  M (0x\w+) .*?([\w.<>|]+)\((.*)\)", line):
            depth, n = 0, 1 if m[3] else 0
            for x in m[3]:
                depth += (x in "<[") - (x in ">]")
                n += x == "," and not depth
            if not re.search(r"\bT\b", line):  # The add-ons skip generic methods, too.
                have[c, m[2], n] += 1
        elif m := re.match(r"  F \w+ .* (\S+?)( static)?$", line):
            fields.add((c, m[1]))
    count = 0
    for file in (PLUGIN / "addons").glob("*.c"):
        text = re.sub(r'\bSETUP\b(?!")', '"StandardLevelScenesTransitionSetupDataSO"', file.read_text())
        methods = re.findall(r'(?:X\(\w+, |bs_hook\(|bs_method\()"([^"]+)", "([^"]+)", (\d+)', text)
        wanted = re.findall(r'(?:X\(\w+, |bs_field\()"([^"]+)", "([^"]+)"\)', text)
        count += len(methods) + len(wanted)
        assert [x for x in methods if have[x[0], x[1], int(x[2])] != 1] == [] and [x for x in wanted if x not in fields] == []
        assert [x for x in re.findall(r'(?:X\(\w+, |bs_class\()"([^"]+)"\)', text) if x not in fields and not x.startswith("System.")] == []
    assert count > 180


def test_logo(run):
    run("logo", run.folder / "logo.png", run.folder / "logo.png.new")
    header = (PLUGIN / "include/orbeats_branding.h").read_text()
    png = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", header))
    assert png.startswith(b"\x89PNG\r\n\x1a\n") and png.endswith(b"IEND\xaeB`\x82")


def test_version_is_in_the_changelog():
    version = (PLUGIN.parent / "VERSION").read_text().strip()
    changelogs = [(folder / "CHANGELOG.md").read_text() for folder in (PLUGIN, PLUGIN.parent / "app")]
    assert any(re.search(rf"^## {re.escape(version)}\b", text, re.M) for text in changelogs)


# ---- Extras ---------------------------------------------------------------------------------------------
SCENARIOS = {
    "extras_startup": "late immediate timeout duplicate list-error count-bound info-error name-invalid segments-zero segments-bound rx sleep-error "
    "create-error cancel join-error health-guard health-callback health-callback-disabled health-callback-class health-callback-coroutine "
    "promo-only promo-refused all-off only-promo only-scores camera camera-cancel",
    "extras_promo": "normal repeat shared wrong-view wrong-banner derived-button cyclic-button wrong-button null-banner null-button field-missing "
    "field-offset menu-alias bad-gameobject getter-missing getter-throws setter-missing setter-throws null-class null-name root-1 root-2 root-3 "
    "root-4 root-5 root-6 profile-range profile-overflow",
    "extras_worker": "latest cancel stop ttl rate missing bound",
    "extras_transport": "normal modules-present send-error ssl-error diagnostic-error no-logger unsupported-retry tls-policy-error "
    "resolve-timeout-error ten fifty empty chunks faults identity cancel-before cancel-read cancel-second send-deadline read-deadline "
    "time-backwards 404 429 redirect 500 oversize json changed invalid-count",
}


@pytest.mark.parametrize("name,scenario", [(name, s) for name, all in SCENARIOS.items() for s in all.split()])
def test_extras(run, name, scenario):
    run(name, scenario)


@pytest.mark.parametrize("name", ["extras_health_activation", "extras_ui", "extras_lifecycle", "health_guard"])
def test_extras_with_the_games_objects(run, name):
    run(name)


def test_score_identity(run):
    run("score_source", DATA / "score-source.bin")


# ---- ScoreSaber's answers are untrusted input --------------------------------------------------------------
def page():
    row = {"modifiedScore": 99999, "fullCombo": True, "leaderboardPlayerInfo": {"name": "<b>Player</b>\u202e\n\t"}}
    return {"metadata": {"total": 108, "page": 1, "itemsPerPage": 12}, "scores": [{"rank": n + 1, **copy.deepcopy(row)} for n in range(12)]}


def decode(run, value, *mode):
    return run("extras_scores", *mode, input=value if isinstance(value, bytes) else json.dumps(value, ensure_ascii=False).encode()).stdout


def test_scores(run):
    decode(run, page())
    for name, expected in (("日本語 🎵", "日本語 🎵"), ("🙂" * 100, "🙂" * 64), ("\u2066\u202e\n", "Unknown player")):
        value = page()
        value["scores"][0]["leaderboardPlayerInfo"]["name"] = name
        assert decode(run, value, "name").decode().rstrip("\n") == expected


@pytest.mark.parametrize("where,key,value", [
    ("metadata", "page", 2), ("metadata", "itemsPerPage", 100), ("metadata", "total", -1), ("metadata", "total", True), ("metadata", "total", 11),
    ("row", "rank", 2), ("row", "modifiedScore", -1), ("row", "modifiedScore", 2**31), ("row", "modifiedScore", 1.5), ("row", "modifiedScore", True),
    ("row", "modifiedScore", "99999"), ("row", "fullCombo", 1), ("player", "name", None), ("player", "name", {}), ("player", "name", "x" * 4097),
    ("rows", "add", None), ("rows", "remove", None),
])
def test_unexpected_scores_are_refused(run, where, key, value):
    data = page()
    rows = data["scores"]
    if where == "rows":
        rows.append(copy.deepcopy(rows[0])) if key == "add" else rows.pop()
    else:
        {"metadata": data["metadata"], "row": rows[0], "player": rows[0]["leaderboardPlayerInfo"]}[where][key] = value
    decode(run, data, "bad")


@pytest.mark.parametrize("change", [
    lambda raw: raw[:-4], lambda raw: raw + b"evil", lambda raw: raw.replace(b'"rank": 1,', b'"rank": 1,"rank": 1,', 1),
    lambda raw: raw.replace(b"Player", b"\xff", 1), lambda raw: raw.replace(b"Player", b"\x00", 1), lambda raw: raw + b" " * (512 * 1024),
    lambda raw: b"[" * 32 + b"0" + b"]" * 32, lambda raw: b"", lambda raw: raw.replace(b"Player", b"\\ud800", 1),
    lambda raw: raw.replace(b'"rank"', b'"rank\\u0000extra"', 1), lambda raw: raw.replace(b"Player", b"Pla\\u0000yer", 1),
], ids=["truncated", "trailing", "duplicate-key", "invalid-utf8", "nul", "oversized", "deep", "empty", "surrogate", "nul-key", "nul-name"])
def test_damaged_answers_are_refused(run, change):
    decode(run, change(json.dumps(page()).encode()), "bad")


def test_third_party_json_parser_is_unmodified():
    vendor = PLUGIN / "third_party/cjson"
    for name, checksum in json.loads((vendor / "source.json").read_text())["files"].items():
        assert hashlib.sha256((vendor / name).read_bytes()).hexdigest() == checksum
