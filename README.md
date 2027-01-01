![Enclave Xbox Recompiled](enclave-banner.png)
# Enclave Xbox Recompiled

Play the **original 2002 Xbox release of Enclave** natively on Windows. Your extracted Xbox disc (default.xbe) supplies the worlds, characters, textures, sound and gameplay logic. You don't need the PC edition.

- **Keyboard and Mouse Support** You can hot swap between controller and keyboard and mouse mid-game, the interface will adjust to what you're using. The File entry from the PC release was also recreated for this recompilation. Press **F10** to change bindings and sensitivity.
- **Explore with the Dev Console.** The console that you might be familiar with on PC was actually available on XBox, and is now accessible! Press **F9** or backtick **\`** to open.

![Enclave Xbox Recompiled – Keyboard and Mouse vs Controller](controls-comparison.png)

## How to play

Download **Enclave-Xbox-Recompiled-Release.zip** under **Releases**. If you see `Prepare.cs`, you have downloaded the source code, not the release. The Release ZIP includes the installer.

1. Right-click the downloaded ZIP and choose **Extract All**. Open the **Enclave Xbox Recompiled** folder inside.
2. Double-click **Prepare.exe**. Select **Default.xbe** in your extracted Enclave Xbox game folder, next to **sbz1**. Setup checks your files automatically.
3. Open the new **Play** folder and double-click **Enclave.exe**. The first time, wait for the game to get ready and click **Start**.

Next time, just open **Enclave.exe** in **Play**.

## Where to find Default.xbe

Use the complete folder you extracted from your **North American Xbox disc (NTSC)**. Look for **Default.xbe** beside **sbz1**. Windows may show it as **Default**. Keep all the files together.

This release supports one North American version. Other disc versions, including PAL, are unverified. You’ll need Windows 10 or 11 (64-bit) and 6 GB free.

[Controls, saves and setup help](RELEASE.md) · [Build from source](BUILD.md)

**NOTE:** I also worked with an Xbox Prototype build as well for another project. I'll see if there's some way I can get this working universally for the different Xbox releases.

## Testing and feedback

We found no remaining gameplay issues in the sections we tested.

**Test setup** · Windows 11 Pro · Intel Core Ultra 7 270K Plus · GeForce RTX 5080 · 64 GB RAM · Direct3D 12 · Keyboard, mouse and USB DualShock 4

Found a problem? Send Landon a report in the [Enclave Discord](https://discord.gg/PP5f3F5QNf) with your PC specs and what happened. Please keep game files and dumps private.

## Credits

- **Starbreeze Studios** created Enclave.
- **TGP482** created [XboxXBERecomp](https://github.com/TGP482/XboxXBERecomp). We [adapted the XBE recompiler](compiler/) for Enclave.
- **Landon Rivers** led the project and handled hands-on gameplay and controller QA.
- **OpenAI Codex (GPT-6.3 Astra)** helped recompile the game, implement seamless input switching and run offline build and regression tests.

Unofficial fan project. [XboxXBERecomp license](licenses/XboxXBERecomp.txt)
