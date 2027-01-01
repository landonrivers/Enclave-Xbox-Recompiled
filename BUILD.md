# Building Enclave Xbox Recompiled

Players can follow the [setup guide](RELEASE.md) and skip the development tools. Maintainers build locally with their own matching Xbox folder. Keep game inputs and all build outputs outside this repository. The scripts never publish a release or start the game.

## Requirements

- Windows x64, Git for Windows, Python 3.11 or newer, and 7-Zip installed in its default Program Files location.
- Visual Studio Build Tools with x64 C++ tools **14.44.35207** and Windows SDK **10.0.26100.0**. The build selects the latest installation with the C++ component via vswhere and expects these versions there.
- The .NET Framework 4.x x64 C# compiler under the Windows directory.
- The complete North American Xbox extraction, with original paths and no extra files. The maintainer manifest covers the whole folder. The player installer checks required entries only.

The supported NTSC executable has Xbox title ID `5655000E`, size 4,612,096 bytes and SHA-256 `25f7669fb77848405d182c0777d6ded682047914aa9f3ea5a2afb5316cf4c82f`. The installer checks this automatically. To check without copying files, run `.\Prepare.exe --check "D:\Games\Enclave Xbox\Default.xbe"` from the extracted release. The player host targets x86-64-v2, Direct3D 11 or 12 and .NET Framework 4.x for setup.

## Reproduce a build

Run from the source root in PowerShell. Adjust the paths. Use short local paths on a writable drive with ample room for a second copy of the game and intermediate files. Pick new, separate work, output and test directories. Only the downloads cache should be reused between clean builds.

```powershell
$game = 'D:\Games\Enclave Xbox'
$cache = 'D:\BuildCache\Enclave'
$work = 'D:\Build\Enclave1'
$output = 'D:\Releases\Enclave1'
$test = 'D:\Checks\Enclave1'

python.exe -I -B build.py --game $game --cache $cache --work $work --fetch
python.exe -I -B tests/ui.py --game $game --work $work
python.exe -I -B package.py --game $game --work $work --output $output
python.exe -I -B check.py --game $game --work $work --output $output --test $test
```

Stop on any error. The build downloads missing archives only with `--fetch`. To work offline, populate the cache with the filenames and SHA-256 values in [dependencies.json](dependencies.json) and omit that switch. The 11 archives include LLVM, CMake, Ninja, DXC, the SDK and its dependencies. A digest mismatch stops the build. Recheck the source and revision before updating any pins.

Use `--jobs 4` on build.py and check.py to reduce parallelism. For an incremental host build, repeat build.py with `--resume` using your own previous work directory. Start fresh after changing the SDK patch, compiler, recipe or dependencies. Never use work or test folders supplied by someone else.

## How it works

1. **build.py** verifies the source inventory, extracts the pinned tools, applies [the SDK patch](compiler/sdk.patch) and scans the XBE. It checks the generated title profile and builds the host, import library and modified translator. Generated code and the developer’s game DLL remain local.
2. **compiler/** contains discovery and exception-handling changes. The translator checks the fingerprints of ten generated source units before and after inserting the input, console and UI calls. Unexpected code generation stops translation. A new executable revision needs independent validation of the profile, hook sites and host assumptions.
3. **src/** implements Windows input and the menu changes. The host recognizes specific English tutorial cues by length and fingerprint. It uses its own particles and vector icons. The headless **tests/ui.py** fixture exercises recognition against the local Xbox files and checks the ImGui drawing functions without opening a window or running game code.
4. **package.py** compiles the [installer source](installer/Prepare.cs) into Prepare.exe with an embedded file inventory and verifies an explicit list of ZIP members. The release includes the host, compiler, import library, metadata, plain-text instructions and notices. Setup copies the verified Xbox files and prepares 82 cache files. The host compiles the game DLL locally on first use.
5. **check.py** is for your trusted build only. It checks the ZIP and runs the command-line installer, including rejection of a loose installer, the wrong executable, missing game data and an existing installation. It verifies independent copies, translates the local executable, compares 71 generated files to the maintainer build and links 65 object files in a separate test directory. It leaves the new Play folder ready for a real first launch by a tester.

## Before publishing

- Test a fresh extraction through the graphical file picker, first launch and relaunch. Check name entry, prompts, controller switching, menu icons, a mission and save/load with a fresh profile.
- Review the source tree, commit history, notices, project license and release contents. Verify the archive checksum independently with `Get-FileHash`. Keep the compiler notices intact.
- Attach **Enclave-Xbox-Recompiled-Release.zip** as the only player download. Keep the generated checksum for maintainer verification. Keep the sibling `private` directory, cache, work directory, test tree, Play, generated files and all game data off GitHub. A release built on another machine may have different timestamps and a different archive hash.
