"""Package Enclave Xbox Recompiled locally. Publish nothing and never start the host."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import ROOT, CONFIG, digest, inventory, recipe, require, run

TITLE = "Enclave Xbox Recompiled"
ARCHIVE = "Enclave-Xbox-Recompiled-Release.zip"
PROFILE = "5444df191d6a4c4b1c6bd7b70a5548b2a06804d25a6078ea4aeeb17187b5e38b"
HEADERS = ["cpu/x86_ops.h", "cpu/x86_context.h", "freestanding/cmath",
           "freestanding/cstdint", "freestanding/cstring", "freestanding/limits", "freestanding/type_traits"]


def cache_paths(game, records):
    profile = game / "sbz1/p3.xrg"
    require(digest(profile) == PROFILE, "Unexpected cache profile")
    groups = re.findall(r"\*Files_(\d+)\s*\{([^}]+)\}", profile.read_text(encoding="ascii"))
    require([key for key, _ in groups] == ["0", "1", "2"], "Wrong cache groups")
    lookup = {name.casefold(): name for _, _, name in records}
    paths = {}
    for (_, group), count in zip(groups, [76, 1, 5], strict=True):
        names = re.findall(r'\*File "([^"]+)"', group)
        require(len(names) == count, "Wrong cache group size")
        for raw in names:
            rel = raw.replace("\\\\", "/")
            require(rel.startswith("Sbz1/"), "Unknown cache path")
            paths[lookup[rel.casefold()]] = rel
    require(len(paths) == 82, "Incomplete cache")
    return paths


def inputs(work):
    win = work / "win"
    kit = {"Enclave.exe": win/"Enclave.exe"}
    for name in ["Enclave.lib", "config/game.toml", "xbe_recomp.exe", "clang.exe", "lld-link.exe",
                 "LLVM-LICENSE.txt", "xdk/4531/layout.toml", *["include/" + n for n in HEADERS]]:
        kit["compiler/" + name] = win/"compiler"/name
    require(digest(kit["compiler/config/game.toml"]) == CONFIG, "Wrong title profile")
    require((work/"recipe.sha256").read_text() == recipe(), "Rebuild with the current recipe")
    for path in [*sorted((ROOT/"src").glob("*.h")), ROOT/"src/common/game_info.cpp"]:
        require(digest(work/"port"/path.relative_to(ROOT)) == digest(path), "Refresh the host first")
    return kit


def installer(staging, game, kit, records):
    cache = cache_paths(game, records)
    rows = [[TITLE, str(len(records))]]
    rows.extend(["kit", str(src.stat().st_size), digest(src), path, ""] for path, src in sorted(kit.items()))
    rows.extend(["game", size, sha, path, cache.get(path, "")] for sha, size, path in records)
    (staging/"checks.tsv").write_bytes("".join("\t".join(row) + "\n" for row in rows).encode("ascii"))
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    run(csc, "/nologo", "/target:exe", "/platform:x64", "/optimize+", "/debug-", "/out:Prepare.exe",
        "/reference:System.Windows.Forms.dll", "/resource:checks.tsv,checks.tsv",
        ROOT/"installer/Prepare.cs", cwd=staging)
    return staging/"Prepare.exe"


def notices(work):
    sdk = work/"port/sdk"
    deps = work/"deps"
    sources = {
        "XboxXBERecomp": sdk/"LICENSE",
        "SDK-dependencies": sdk/"THIRD_PARTY.txt",
        "SDL": deps/"sdl3/LICENSE.txt",
        "ImGui": deps/"imgui/LICENSE.txt",
        "tomlplusplus": deps/"tomlplusplus/LICENSE",
        "Zydis": deps/"zydis/LICENSE",
        "Zycore": deps/"zydis/dependencies/zycore/LICENSE",
        "Vulkan-Headers": deps/"vulkan_headers/LICENSE.md",
        "Vulkan-Apache": deps/"vulkan_headers/LICENSES/Apache-2.0.txt",
        "Vulkan-MIT": deps/"vulkan_headers/LICENSES/MIT.txt",
    }
    return {"Notices/" + name + ".txt": path for name, path in sources.items()}


def screen(name, data, game_hashes, markers):
    require(not re.search(r"(?i)(^|/)(assets|hdd|play|logs|captures|shadercache|work|generated)/"
                          r"|\.(dll|xbe|bik|xtc|xwc|xrg|xcr|xdf|pdb|dmp|rgba|cpp|obj|key|iso|bin)$", name), name)
    require(hashlib.sha256(data).hexdigest() not in game_hashes, "Original game file in kit")
    blob = data.lower()
    require(not any(m in blob for m in markers), "Private path or reference in " + name)


def package(work, game, output):
    require(not any(output.is_relative_to(d) for d in (game, work, ROOT)), "Use an independent new output directory")
    records = inventory(game)
    kit = inputs(work)
    files = {"Kit/" + k: p for k, p in kit.items()}
    files.update(notices(work))
    output.mkdir(parents=True, exist_ok=False)
    staging = output/"private"
    staging.mkdir()
    files["Prepare.exe"] = installer(staging, game, kit, records)
    files["START HERE.txt"] = ROOT/"installer/START HERE.txt"
    private = [str(d) for d in (work, ROOT, Path.home(), game)]
    private += [p.replace("\\", "/") for p in private]
    private += ["name-entry.rgba", "menu-marks.rgba", "xb08_lines.h"]
    markers = [s.lower().encode(enc) for s in private for enc in ("utf-8", "utf-16le")]
    game_hashes = {sha for sha, _, _ in records}
    expected = {TITLE + "/" + k: digest(p) for k, p in files.items()}
    archive = output / ARCHIVE
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as z:
        for name, path in sorted(files.items()):
            data = path.read_bytes()
            screen(name, data, game_hashes, markers)
            info = zipfile.ZipInfo(TITLE + "/" + name, (2026, 1, 1, 0, 0, 0))
            info.create_system = 0
            info.external_attr = 0x20
            z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=5)
    with zipfile.ZipFile(archive) as z:
        require(sorted(z.namelist()) == sorted(expected), "Archive inventory mismatch")
        for entry in z.infolist():
            require(not entry.extra and not entry.comment, "Unexpected metadata")
            require(hashlib.sha256(z.read(entry)).hexdigest() == expected[entry.filename], "Bad ZIP entry")
    (staging/"contents.json").write_text(json.dumps(expected, indent=2) + "\n")
    sha = digest(archive)
    (output/(archive.name + ".sha256")).write_text(sha + "  " + archive.name + "\n", encoding="ascii")
    print(f"Verified {len(files)} entries in {archive.name}, SHA-256 {sha}")
    print("Keep private/ local. No game DLL, game files or PC assets belong in the release.")
    return archive


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("work", "game", "output"):
        parser.add_argument("--" + field, required=True, type=Path)
    args = parser.parse_args()
    package(args.work.resolve(), args.game.resolve(), args.output.resolve())
