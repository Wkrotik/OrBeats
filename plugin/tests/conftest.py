"""Builds the C and C++ test programs in native/, each once and side by side, with memory and undefined-behaviour checks."""
import os
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

PLUGIN = Path(__file__).resolve().parents[1]
NATIVE = PLUGIN / "tests/native"
VERSION = (PLUGIN.parent / "VERSION").read_text().strip()
CHECKS = [f'-DPLUGIN_VERSION="v{VERSION}"', "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-pthread"]
HDE = PLUGIN.parent / ".tools/goldhen-sdk/source/HDE64.c"  # Reads machine code. From setup-tools.sh.
ADDON_FLAGS = ["-I" + str(NATIVE / "sdk-addons"), "-I" + str(HDE.parent.parent / "include"), "-Wno-missing-braces", "-Wno-missing-field-initializers", "-Wno-unused-function"]
ADDON_TESTS = ["addon_base", "addon_files", "addon_crash", "addon_fx", "addon_motion", "addon_bsm", "addon_body"]
MODS = Path(os.environ.get("ORBEATS_MODS", PLUGIN.parent.parent / "orbeats-mods"))  # The mod repository. Its larger mods run in the simulated game, too.
MODELS = MODS / "mods/custom-models"
GAME_MODS = {"mod-settings": "mod_settings", "custom-models": "mod_models", "replays": "mod_replays", "tv-camera": "mod_tv_camera", "leaderboards": "mod_leaderboards", "songcore": "mod_songs"}
SONGS = MODS / "mods/songcore"  # The code that adds songs. It was a part of the plugin until 0.23.0.
ENV = {**os.environ, "ASAN_OPTIONS": "detect_leaks=1:halt_on_error=1:handle_abort=1", "UBSAN_OPTIONS": "halt_on_error=1"}


def function(source, signature):
    """The full text of one function."""
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += {"{": 1, "}": -1}.get(source[end], 0)
        end += 1
    return source[start:end] + "\n"


def programs():
    plugin, main = (PLUGIN / "src/main.cpp").read_text(), (SONGS / "songs.cpp").read_text()
    logo = function(main, "static int additive_read_menu(") + function(plugin, "static bool prepare_notification_icon(")
    # name -> (extra source files, functions from songs.cpp and main.cpp that the test includes as extracted.h)
    out = {name: ([], "") for name in (
        "additive_menu_files", "additive_menu_media", "additive_media_loader", "additive_module_symbols", "additive_song_packs",
        "playlists", "verified_files", "song_tab", "start", "read_library")}
    out["library_load"] = ([], function(main, "struct WholeFile {") + ";" + function(main, "static int additive_load_library(")
        + "template <typename Keep>\n" + function(main, "static void keep_songs(") + function(main, "static bool among(") + function(main, "static bool read_songs_again("))
    out["bundle_check"] = ([], function(main, "static int additive_one_file_state(") + "template <typename Keep>\n" + function(main, "static void keep_songs(") + function(main, "static void leave_out_damaged_songs("))
    out["routes"] = ([], function(main, "static void* additive_probe_load(") + function(main, "static void* additive_probe_check("))
    out["logo"] = ([], logo)
    return out


class Programs:
    def __init__(self, folder):
        self.folder, self.env = folder, dict(ENV)
        if HDE.exists():  # Not our code: without the checks.
            subprocess.run(["clang", "-w", "-I" + str(HDE.parent.parent / "include"), "-c", HDE, "-o", folder / "hde.o"], check=True)
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            c = [pool.submit(self.build_mods), pool.submit(self.build_game), *(pool.submit(self.build_addon, x) for x in ADDON_TESTS)]
            list(pool.map(lambda item: self.build(item[0], *item[1]), programs().items()))
            for one in c:
                one.result()

    def build_mods(self):  # Link the same freestanding Quest source units as the PRX.
        objects = []
        for unit in ('legacy', 'gradient', 'mapping'):
            source = MODS / f'quest/{unit}.cpp'
            if source.exists():  # Also support older sibling checkouts.
                objects.append(self.folder / f'{unit}.o')
                subprocess.run(['clang++', '-std=c++17', *CHECKS, '-fno-exceptions', '-fno-rtti', '-c', source, '-o', objects[-1]], check=True)
        subprocess.run(["clang", "-std=gnu11", *(x for x in CHECKS if x != "-Wextra"), "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
                        "-I" + str(NATIVE / "sdk-c"), "-I" + str(PLUGIN / "include"), MODS / "map-mods/engine_test.c", *objects, "-lm", "-o", self.folder / "mods"], check=True)

    # What starts the mods is in C, too, and so are the mods. C++ calls their functions through other types than C knows, so that one check is off.
    def build_addon(self, name):
        needs_tools = name == "addon_base"
        if needs_tools and not HDE.exists():
            return
        subprocess.run(["clang", "-std=gnu11", *CHECKS, *ADDON_FLAGS, "-I" + str(MODELS), "-I" + str(MODS / "sdk"), "-I" + str(PLUGIN / "include"), NATIVE / f"{name}_test.c", *([self.folder / "hde.o"] if needs_tools else []), "-lm", "-o", self.folder / name], check=True)

    def build_game(self):
        if not HDE.exists() or not (MODS / "mods/replays").exists():
            return
        folder = self.folder / "game"
        folder.mkdir()
        checks = [*CHECKS, *ADDON_FLAGS, "-fno-sanitize=function"]
        jobs = [["clang", "-std=gnu11", *checks, "-c", x, "-o", folder / (x.stem + ".o")] for x in sorted((PLUGIN / "addons").glob("*.c"))]
        for mod, name in GAME_MODS.items():  # In one program, their exported names have to differ.
            names = [f"-D{x}={name}_{x}" for x in ("module_start", "module_stop", "orbeats_mod_v1", "orbeats_defaults_v1", "orbeats_more_v1", "orbeats_order_v1", "bsmod_settings_v3", "orbeats_songs_v1", "orbeats_live_songs_v1")]
            jobs.append(["clang", "-std=gnu11", *checks, *names, "-I" + str(PLUGIN / "include"), "-I" + str(MODS / "sdk"), "--embed-dir=" + str(MODS / "mods" / mod), f'-DMOD_ID="{mod}"', '-DMOD_VERSION="1.0.0"', "-c", MODS / f"mods/{mod}/mod.c", "-o", folder / (mod + ".o")])
        jobs.append(["clang++", "-std=c++20", *checks, "-c", NATIVE / "addons_game.cpp", "-o", folder / "game.o"])
        with ThreadPoolExecutor(len(jobs)) as pool:
            list(pool.map(lambda job: subprocess.run(job, check=True), jobs))
        subprocess.run(["clang++", *checks, *(job[-1] for job in jobs), self.folder / "hde.o", "-lm", "-lpthread", "-o", self.folder / "addons_game"], check=True)

    def build(self, name, extra, extracted, include=()):
        folder = self.folder / (name + "-src")
        folder.mkdir()
        (folder / "extracted.h").write_text(extracted.replace("ORB_ICON", f'"{self.folder / "logo.png"}"'))
        source = NATIVE / (name + ("_test.cpp" if name != "read_library" else ".cpp"))
        extra = [self.folder / x if x == "json.o" else x for x in extra]
        subprocess.run(["clang++", "-std=c++17", *CHECKS, *["-I" + str(x) for x in (*include, folder, SONGS / "songs", SONGS, PLUGIN / "include", NATIVE, NATIVE / "sdk")],
                        source, *extra, "-o", self.folder / name], check=True)

    def __call__(self, name, *arguments, check=True, leaks=True, **options):
        if not (self.folder / name).exists():
            pytest.skip("needs the tools from setup-tools.sh")
        done = subprocess.run([self.folder / name, *arguments], timeout=60, env=self.env if leaks else {**self.env, "ASAN_OPTIONS": "detect_leaks=0:handle_abort=1"}, capture_output=True, **options)
        if check and done.returncode:
            text = done.stderr if isinstance(done.stderr, str) else done.stderr.decode(errors="replace")
            print(text[-4000:])  # pytest shows it for a test that failed.
            done.check_returncode()
        return done


@pytest.fixture(scope="session")
def run(tmp_path_factory):
    if not shutil.which("clang++"):
        pytest.skip("the plugin's tests need clang")
    return Programs(tmp_path_factory.mktemp("programs"))
