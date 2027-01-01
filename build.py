"""Build the Windows host and patched translator in a private directory.
Only the maintainers need this script. It never loads the game or its DLL.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parent
LOCK = json.loads((ROOT / "dependencies.json").read_text())
XBE = "25f7669fb77848405d182c0777d6ded682047914aa9f3ea5a2afb5316cf4c82f"
CONFIG = "9a22481beb5efff0b733c999ddb90c2b7400316066e03da3d17a81ffbb44ecae"
MANIFEST = "19e773dd43573a2a3320fbc9494f0a6e79289822e8fb58afc4c7c18181e7f71a"
ARCHIVES = {
    "ninja-win.zip": "ninja",
    "cmake-3.31.8-windows-x86_64.zip": "cmake",
    "dxc_2025_07_14.zip": "deps/dxc",
    "XboxXBERecomp.zip": "port/sdk",
    "zydis.zip": "deps/zydis",
    "zycore.zip": "deps/zydis/dependencies/zycore",
    "tomlplusplus.zip": "deps/tomlplusplus",
    "imgui.zip": "deps/imgui",
    "sdl.zip": "deps/sdl3",
    "vulkan.zip": "deps/vulkan_headers",
}


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def run(*args, **opts):
    return subprocess.run(list(args), check=True, **opts)


def inventory(game):
    xbe = game / "Default.xbe"
    require(xbe.is_file() and digest(xbe) == XBE, "Unsupported Default.xbe. See README.md.")
    rows = []
    for p in sorted(game.rglob("*"), key=lambda f: str(f).casefold()):
        require(not p.is_symlink() and p.resolve().is_relative_to(game), "Linked input " + p.name)
        if p.is_file():
            rel = p.relative_to(game).as_posix()
            if rel.lower() == "default.xbe":
                rel = "default.xbe"
            rows.append((digest(p), str(p.stat().st_size), rel))
    raw = "sha256\tbytes\tpath\n" + "".join("\t".join(r) + "\n" for r in rows)
    require(len(rows) == 1236 and hashlib.sha256(raw.encode()).hexdigest() == MANIFEST,
            "Expected the complete matching 1,236 files with original names, no extras or modifications.")
    return rows


def tools(work, cache, fetch):
    for name, meta in LOCK.items():
        file = cache / name
        if not file.exists() and fetch:
            cache.mkdir(parents=True, exist_ok=True)
            print("Downloading", name, flush=True)
            with urllib.request.urlopen(meta["url"], timeout=120) as src, file.open("xb") as dest:
                shutil.copyfileobj(src, dest)
        require(file.is_file() and digest(file) == meta["sha256"], "Missing or mismatched tool " + name)
    seven = Path(os.environ["ProgramFiles"]) / "7-Zip/7z.exe"
    names = ["clang", "clang++", "lld-link", "llvm-ar", "llvm-ranlib", "llvm-rc",
             "llvm-readobj", "llvm-lib", "llvm-mt"]
    run(seven, "x", "-y", "-o" + str(work / "llvm"), cache / "LLVM-20.1.8-win64.exe",
        *["bin\\" + tool + ".exe" for tool in names], "lib\\clang\\*", "LICENSE.TXT")
    for archive, subdir in ARCHIVES.items():
        output = work / subdir
        with zipfile.ZipFile(cache / archive) as z:
            for item in z.infolist():
                if item.is_dir():
                    continue
                path = Path(item.filename)
                if subdir not in ("ninja", "deps/dxc"):
                    path = path.relative_to(path.parts[0])
                dest = output / path
                require(dest.resolve().is_relative_to(output), "Invalid archive member")
                dest.parent.mkdir(exist_ok=True, parents=True)
                with dest.open("xb") as sink:
                    sink.write(z.read(item))


def environment(work):
    kit = Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10"
    vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = run(vswhere, "-products", "*", "-latest", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
             "-property", "installationPath", stdout=subprocess.PIPE, text=True).stdout.strip()
    vc = Path(vs) / "VC/Tools/MSVC/14.44.35207"
    version = "10.0.26100.0"
    require(vs and vc.is_dir() and (kit / "Include" / version).is_dir(), "See the MSVC and SDK versions in BUILD.md")
    llvm = work / "llvm/bin"
    paths = [llvm, work/"ninja", work/"cmake/bin", vc/"bin/Hostx64/x64", kit/"bin"/version/"x64"]
    includes = [vc/"include", *(kit/"Include"/version/k for k in ("ucrt", "um", "shared", "winrt"))]
    libs = [vc/"lib/x64", *(kit/"Lib"/version/k/"x64" for k in ("ucrt", "um"))]
    tmp = work / "tmp"
    tmp.mkdir(exist_ok=True)
    os.environ.update(PATH=os.pathsep.join([*map(str, paths), os.environ["PATH"]]),
                      INCLUDE=os.pathsep.join(map(str, includes)), LIB=os.pathsep.join(map(str, libs)),
                      VCToolsInstallDir=str(vc)+"\\", WindowsSdkDir=str(kit)+"\\", WindowsSDKVersion=version+"\\",
                      VSCMD_ARG_TGT_ARCH="x64", VSCMD_ARG_HOST_ARCH="x64", TEMP=str(tmp), TMP=str(tmp))


def configure(work, game):
    port = work / "port"
    sdk = port / "sdk"
    run("git.exe", "apply", "--no-index", "--whitespace=nowarn", ROOT/"compiler/sdk.patch", cwd=sdk,
        env={**os.environ, "GIT_CEILING_DIRECTORIES": str(port)})
    require("ApplyMenuHooks" in (sdk/"tools/recomp/main.cpp").read_text(), "SDK patch did not apply")
    for name in ["seh3.h", "menu_hooks.cpp", "menu_hooks.h", "hook_plan.inc"]:
        shutil.copyfile(ROOT/"compiler"/name, sdk/"tools/recomp"/name)
    for name in ["CMakeLists.txt", "src/game/hooks.cpp"]:
        (port / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(sdk/"templates/game"/name, port/name)
    (port/"assets").mkdir()
    (port/"config").mkdir()
    shutil.copyfile(game/"Default.xbe", port/"assets/default.xbe")
    require(digest(port/"assets/default.xbe") == XBE, "Executable changed during copy")


def build(work, jobs):
    environment(work)
    port = work / "port"
    win = work / "win"
    for src in [*sorted((ROOT/"src").glob("*.h")), ROOT/"src/common/game_info.cpp"]:
        dest = port / src.relative_to(ROOT)
        dest.parent.mkdir(exist_ok=True, parents=True)
        if not dest.exists() or digest(dest) != digest(src):
            shutil.copyfile(src, dest)
    cmake = work / "cmake/bin/cmake.exe"
    options = [
        "-G", "Ninja", "-S", port, "-B", win,
        f"-DCMAKE_MAKE_PROGRAM={work/'ninja/ninja.exe'}", f"-DCMAKE_C_COMPILER={work/'llvm/bin/clang.exe'}",
        f"-DCMAKE_CXX_COMPILER={work/'llvm/bin/clang++.exe'}", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_FLAGS=-march=x86-64-v2", "-DCMAKE_CXX_FLAGS=-march=x86-64-v2",
        "-DFETCHCONTENT_FULLY_DISCONNECTED=ON", "-DFETCHCONTENT_UPDATES_DISCONNECTED=ON",
        "-DSDL_TESTS=OFF", "-DSDL_EXAMPLES=OFF",
        *(f"-DFETCHCONTENT_SOURCE_DIR_{dep.name.upper()}={dep}" for dep in sorted((work/"deps").iterdir()))
    ]
    def target(name):
        run(cmake, "--build", win, "--target", name, "--parallel", str(jobs), cwd=work)
    config = port/"config/game.toml"
    if not config.exists():
        run(cmake, *options, cwd=work)
        target("xbe_symbols")
        result = run(win/"xbe_symbols.exe", "assets/default.xbe", port/"sdk/xdk",
                     cwd=port, stdout=subprocess.PIPE)
        config.write_bytes(result.stdout)
    require(digest(config) == CONFIG, "The scanner profile differs from the supported revision")
    run(cmake, *options, cwd=work)
    target("Enclave")
    require(digest(win/"compiler/config/game.toml") == CONFIG, "Wrong release profile")
    print("Built host, translator and profile. No game was launched.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True, help="Extracted game root containing Default.xbe")
    parser.add_argument("--work", type=Path, required=True, help="New private work directory outside the checkout")
    parser.add_argument("--cache", type=Path, required=True, help="Directory for the pinned tool downloads")
    parser.add_argument("--fetch", action="store_true", help="Download any missing build dependencies")
    parser.add_argument("--jobs", type=int, default=8, choices=range(1,25))
    parser.add_argument("--resume", action="store_true", help="Resume your own build with the same SDK and compiler")
    opts = parser.parse_args()
    game, work, cache = (p.resolve() for p in (opts.game, opts.work, opts.cache))
    for path in (work, cache):
        require(not path.is_relative_to(game) and not game.is_relative_to(path) and
                not path.is_relative_to(ROOT) and not ROOT.is_relative_to(path), "Keep inputs and outputs separate")
    require(not cache.is_relative_to(work) and not work.is_relative_to(cache), "Use separate cache and work paths")
    inventory(game)
    if not opts.resume:
        work.mkdir(parents=True, exist_ok=False)
        tools(work, cache, opts.fetch)
        configure(work, game)
        (work/"recipe.sha256").write_text(recipe(), encoding="ascii")
    else:
        require((work/"recipe.sha256").read_text() == recipe() and digest(work/"port/assets/default.xbe") == XBE,
                "Use an empty new work path after changing the recipe or compiler")
    build(work, opts.jobs)


def recipe():
    files = [ROOT/"build.py", ROOT/"dependencies.json", *sorted((ROOT/"compiler").glob("*"))]
    return hashlib.sha256("".join(digest(f) for f in files).encode()).hexdigest()


if __name__ == "__main__":
    main()
