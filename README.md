<div align="center">

<img src="docs/sts3ds-logo.gif" alt="STS3DS" width="400">

**Slay the Spire, rebuilt in C++ and running natively on 3DS**

![Console](https://img.shields.io/badge/console-3DS%20%C2%B7%202DS%20%C2%B7%20New%203DS-c2185b)
![3D](https://img.shields.io/badge/3D%20slider-supported-7b1fa2)
![Toolchain](https://img.shields.io/badge/toolchain-devkitARM%20%2B%20citro3d-00897b)
![Game files](https://img.shields.io/badge/game%20files-not%20included-555555)

<img src="docs/screenshots/gameplay.gif" alt="A fight with Hexaghost" width="260">
<img src="docs/screenshots/map.gif" alt="Picking a room on the map, which spans both screens" width="260">
<img src="docs/screenshots/shop.gif" alt="Buying relics from the Merchant" width="260">

</div>

> **Bring your own game.** This repo ships no game files. Art, sounds, music, text and card data are extracted from your copy at build time, so the builds you make are yours alone.

All four characters, all four acts, Ascension, Daily Climb, Custom and Endless runs.

In English, French, German, Italian, Spanish, Brazilian Portuguese, Polish, Turkish, Russian, Ukrainian and Greek. It starts in your console's language; change it in Settings on the main menu.

## Install

1. Make `sts3ds.cia` with the [builder](#builder), or [from source](#build-from-source).
2. Put it on the SD card.
3. Install with FBI or <a href="https://github.com/ankushKun/3dsDL">3dsdl</a>. Runs best on the New 3DS, New 3DS XL and New 2DS XL. The older 3DS, 3DS XL and 2DS are supported but not yet tried on a real one: there the game keeps its speed but draws at 30 frames a second when it is busy, and some art is more compressed.

## Controls

| | |
| --- | --- |
| Choose · Confirm · Back | D-Pad · A · B |
| Play a card | Drag it, or pick it with A |
| Inspect a card | L |
| Potions, deck and map · Look at enemies | X · Y |
| End turn · Proceed | SELECT |
| Settings | START |

Remap the buttons in Settings → Input Settings.

## Builder

`STS3DS-Builder.exe` makes the 3DS files from your own copy of the game. Windows only, nothing else to install.

1. Download `STS3DS-Builder.exe` from the [releases page](https://github.com/saucekid/STS3DS/releases) (not *Source code*, which needs Python and more set up) and open it. It looks for your Steam or GOG copy of Slay the Spire (version 2.3.4); press Browse if it misses it.
2. Choose where to save the files.
3. Press **Build** and wait about ten minutes. It needs around 1.5 GB of free space while it works.

You get `sts3ds.cia` to install, and `sts3ds.3dsx` for the Homebrew Launcher (goes in `/3ds/sts3ds/`). Your game is only read, never changed.

The exe isn't signed, so Windows may warn about an unknown publisher. It contains no game files, but the files it makes do: keep those to yourself.

To make the exe itself, [build from source](#build-from-source) first and set `PYCGFX` to a copy of pycgfx (it makes the HOME Menu logo):

```
pip install -r tools/builder/requirements.txt
make dev=0 && python tools/builder/make_exe.py sts3ds.elf
```

## Updates

The game looks for a new version when it starts and offers to install it. An update holds only the port's own program, a few MB, and goes over the full game you built: your saves stay. It needs the `.cia` build of version 1.1.0 or newer, so build once more with the current builder if yours is older. Now and then an update changes art or sound; then the game says that a new full build is needed.

You can also install `sts3ds-update.cia` from the [releases page](https://github.com/saucekid/STS3DS/releases) with FBI. It doesn't run on its own. Players of the `.3dsx` build again instead.

## PC mods

The easy way is in the game: **Mods** in the main menu, then **Workshop**. It lists the mods in the [workshop repository](https://github.com/saucekid/STS3DS-Workshop) and installs them. Turn mods on or off in the same place; X or the gear opens a mod's options.

To convert one yourself you need the [source setup](#build-from-source):

1. Drag the mod's `.jar` onto `tools/modconv/convert.cmd`.
2. Copy the folder it makes in `build/mods/` to `/3ds/sts3ds/mods/` on the SD card.

It converts cards, relics, potions, keywords, and the powers and actions they use, with BaseMod's event hooks, live card numbers, card modifiers, starting deck and relic changes, and saved relic data. New characters, monsters, events, orbs and screens, and patches to the PC game's own code, are not converted. Cards from a mod's own character go to the Ironclad (`--class green`, `blue` or `purple` for another). Anything it has to leave out is listed in the folder's `report.txt`, with the reason. Runs with such mods keep their own save and earn no achievements.

Three mods that only patch the PC game are built into the port instead, and their files switch them on. They use your normal saves, and achievements stay on.

| Mod | By | What it does here |
| --- | --- | --- |
| [Minty Spire](https://github.com/erasels/mintySpire) | erasels | Summed damage, boss health marks, shop and card hints, and more |
| [Ragdoll Physics](https://github.com/Cany0udance/RagdollPhysics) | Cany0udance | The dead are thrown, tumble and fall apart |
| [SuperFastMode](https://github.com/Skrelpoid/SuperFastMode) | Skrelpoid | Fights run two or three times as fast |

Libraries such as BaseMod and StSLib aren't needed. A folder made by the converter can hold code from the mod and from the game, so keep it to yourself. To share a mod, see the [workshop's page](https://github.com/saucekid/STS3DS-Workshop#sharing-a-mod).

## Build from source

Needs devkitPro (3DS), makerom, bannertool, Python 3, ffmpeg, and your own copy's extracted assets in `sts-assets/` and decompiled source in `sts/`.

```
python -m venv tools/.venv && tools/.venv/Scripts/pip install -r tools/requirements.txt
make assets && make dev=0 cia
```

`make` alone builds a `.3dsx` with the developer tools. `make test` runs the rules' tests on the PC (needs MSVC Build Tools).

---

Built with devkitPro, citro3d, citro2d, curl, Mbed TLS, makerom and [3ds-bannertool](https://github.com/carstene1ns/3ds-bannertool).
Slay the Spire is © Mega Crit. Unofficial fan project; not affiliated.

*Made with a lot of help from AI (Claude). I'm a college student and didn't have the time to write all of it by hand.*
