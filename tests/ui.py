"""Compile an isolated ImGui fixture and check English cue matching against your disc."""
import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build import ROOT, environment, inventory, require, run


def cues(game):
    folder = game / "sbz1"
    for name, ids in (("lm01", [10, 11, 13, 14, 15, 16, 18, 19, 51]), ("lm02", [10, 11])):
        data = (folder / "Dialogues" / (name + ".xrg")).read_text(encoding="utf-16")
        records = dict(re.findall(r"^\s*\*(\d+)\s*\{([^{}]*)\}", data, re.M))
        for index in ids:
            yield re.search(r'\*TEXT\s+"([^"]+)"', records[str(index)])[1].encode("ascii")
    table = (folder / "registry/stringtable_eng.xcr").read_bytes()
    for number in range(1, 4):
        key = f"REG_LM01_TURITORIAL{number}".encode() + b"\0\0d\0"
        require(table.count(key) == 1, "Expected one legacy entry")
        yield table.split(key)[1].split(b"\0", 1)[0]


def fixture(work, game):
    inventory(game)
    environment(work)
    directory = work / "ui-tests"
    directory.mkdir(exist_ok=True)
    imgui = work / "deps/imgui"
    # Compile only the actual pure functions. No runtime, guest code, graphics device or game DLL.
    def section(name, start, end):
        data = (ROOT / "src" / (name + ".h")).read_text(encoding="utf-8")
        require(data.count(start) == 1, "Check fixture boundary in " + name)
        return data[data.index(start):data.index(end, data.index(start))]
    pieces = [
        section("menu_input", "struct NameLights {", " lights;") + ";\nusing Lights = NameLights;",
        "namespace decisions { " + section("decisions", "constexpr uint8_t inactive=", "\n") + " }",
        section("name_effects", "struct Layout {", "void draw()"),
        section("menu_art", "void mark(ImDrawList&", "void draw()"),
        section("tutorials", "enum class Cue {", "std::string instruction(")
    ]
    (directory / "parts.inc").write_text("\n".join(pieces), encoding="utf-8")
    files = ["imgui.cpp", "imgui_draw.cpp", "imgui_widgets.cpp", "imgui_tables.cpp"]
    run(work/"llvm/bin/clang++.exe", "-std=c++20", "-Wno-nontrivial-memcall",
        "-I", imgui, "-I", ROOT/"src", "-I", directory,
        ROOT/"tests/ui.cpp", *(imgui/f for f in files), "-luser32", "-lkernel32", "-lgdi32", "-limm32",
        "-o", "ui.exe", cwd=directory)
    run(directory/"ui.exe", cwd=directory, input=b"".join(line + b"\n" for line in cues(game)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True, help="Your trusted local build")
    parser.add_argument("--game", type=Path, required=True)
    args = parser.parse_args()
    work, game = args.work.resolve(), args.game.resolve()
    require(not work.is_relative_to(game) and not work.is_relative_to(ROOT), "Use a separate build directory")
    fixture(work, game)
