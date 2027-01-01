"""Check a trusted, just-built local kit without launching Enclave or loading any DLL."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import ROOT, digest, inventory, require, run
from package import ARCHIVE, TITLE, inputs, cache_paths


def extract(work, output, test):
    # Only for the maintainer's own build. Never run this on a downloaded ZIP.
    expected = json.loads((output/"private/contents.json").read_text())
    for name, path in {**{"Kit/"+k: p for k, p in inputs(work).items()},
                       "Prepare.exe": output/"private/Prepare.exe"}.items():
        require(expected[TITLE+"/"+name] == digest(path), "Different tool " + name)
    require(expected[TITLE+"/START HERE.txt"] == digest(ROOT/"installer/START HERE.txt"), "Wrong player guide")
    archive = output/ARCHIVE
    require(digest(archive) == (output/(archive.name+".sha256")).read_text().split()[0], "Changed archive")
    test.mkdir(parents=True, exist_ok=False)
    with zipfile.ZipFile(archive) as z:
        require(sorted(z.namelist()) == sorted(expected), "Unrecognized payload")
        for entry in z.infolist():
            path = test / entry.filename
            require(path.resolve().is_relative_to(test/TITLE), "Bad path")
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("xb") as stream:
                stream.write(z.read(entry))
            require(digest(path) == expected[entry.filename], "Damaged archive member")
    return test/TITLE


def setup_test(root, game, test, records):
    setup = root/"Prepare.exe"
    play = root/"Play"
    def reject(path, expected, program=setup):
        result = subprocess.run([program, path], capture_output=True, cwd=program.parent)
        require(result.returncode == 1 and expected in result.stderr, "Unexpected rejection result")
    loose = test/"unpacked-alone"/"Prepare.exe"
    loose.parent.mkdir()
    shutil.copyfile(setup, loose)
    reject(game/"Default.xbe", b"Extract All", loose)
    require(not (loose.parent/"Play").exists(), "Incomplete installer created an install")
    bad = test/"wrong"/"Default.xbe"
    bad.parent.mkdir()
    bad.write_bytes(bytes((game/"Default.xbe").stat().st_size))
    reject(bad, b"Unsupported Default.xbe")
    bad.write_bytes((game/"Default.xbe").read_bytes())
    reject(bad, b"Missing or different game file")
    run(setup, "--check", game/"Default.xbe", cwd=root)
    require(not play.exists() and not list(root.glob("Incomplete-*")), "Check wrote installation files")
    run(setup, game/"Default.xbe", cwd=root)
    reject(game/"Default.xbe", b"Play already exists")
    require(not (play/"Enclave.dll").exists(), "Game DLL must be built by the recipient")
    for sha, _, name in records:
        dest = play/"assets"/name
        require(digest(dest) == sha and not dest.samefile(game/name), "Invalid asset copy")
    for name, rel in cache_paths(game, records).items():
        a, b = play/"assets"/name, play/"hdd/Z/FileCache"/rel
        require(digest(a) == digest(b) and not a.samefile(b) and
                a.stat().st_mtime_ns == b.stat().st_mtime_ns, "Cache copy mismatch")
    print("PASS loose installer, bad executable, missing assets, check only, installation, no overwrite and independent cache", flush=True)
    return play


def compile_test(work, play, test, jobs):
    compiler = play/"compiler"
    gen = test/"Local Translation"
    gen.mkdir()
    with (test/"translate.log").open("wb") as log:
        run(compiler/"xbe_recomp.exe", compiler/"config/game.toml", play/"assets/default.xbe",
            gen, "--xdk", compiler/"xdk", cwd=gen, stdout=log, stderr=subprocess.STDOUT)
    require(b"Verified all ten Enclave hook units" in (test/"translate.log").read_bytes(), "Hook pass missing")
    units = ["x86_func_mapping"] + [f"x86_recomp.{i}" for i in range(64)]
    outputs = [name+".cpp" for name in units] + ["x86_recomp_shared.h", "image_symbols.h", "hook_exports.h",
                                                 "imports.def", "exports.def", "x86_recomp_stats.txt"]
    reference = work/"port/generated/game"
    require(len(outputs) == 71 and all(digest(gen/f) == digest(reference/f) for f in outputs),
            "Generated source differs from the maintainer build")
    app = (work/"port/sdk/runtime/app/game_code.cpp").read_text()
    def flags(name):
        text = app.split("constexpr wchar_t " + name + "[] =", 1)[1].split(";", 1)[0]
        return "".join(re.findall(r'L"([^"]+)"', text)).split()
    def compile_one(name):
        inc = compiler/"include"
        run(compiler/"clang.exe", *flags("kClangFlags"), "-isystem", inc/"freestanding", "-I"+str(inc),
            "-c", name+".cpp", "-o", name+".obj", cwd=gen)
        return name+".obj"
    with ThreadPoolExecutor(max_workers=jobs) as executor:
        objects = list(executor.map(compile_one, units))
    # Keep Play exactly as setup left it. A real first launch must still compile.
    run(compiler/"lld-link.exe", *flags("kLinkFlags"), "/def:exports.def", "/implib:code.lib",
        "/out:Enclave.dll", compiler/"Enclave.lib", *objects, cwd=gen)
    require((gen/"Enclave.dll").stat().st_size > 1_000_000, "Missing game DLL")
    print("PASS translated sources, hooks, 65 compiled objects and offline link. No game was started.", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("work", "game", "output", "test"):
        parser.add_argument("--"+field, type=Path, required=True)
    parser.add_argument("--jobs", type=int, choices=range(1,25), default=8)
    args = parser.parse_args()
    work, game, output, test = [p.resolve() for p in (args.work, args.game, args.output, args.test)]
    require(not any(test.is_relative_to(p) for p in [game, work, output, ROOT]), "Test outside other folders")
    records = inventory(game)
    root = extract(work, output, test)
    play = setup_test(root, game, test, records)
    compile_test(work, play, test, args.jobs)
