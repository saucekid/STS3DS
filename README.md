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

## Install

1. Build `sts3ds.cia` (below).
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

## Build

**The easy way:** `STS3DS-Builder.exe` (Windows). Open it, check that it found your Slay the Spire folder (Steam or GOG, version 2.3.4), and press Build. About ten minutes later you have `sts3ds.cia` and `sts3ds.3dsx`. It needs nothing else installed and contains no game files. To make the exe itself: `make dev=0`, then `python tools/builder/make_exe.py sts3ds.elf` (its packages are in `tools/builder/requirements.txt`).

**From source:** needs devkitPro (3DS), makerom, bannertool, Python 3, ffmpeg, and your own copy's extracted assets in `sts-assets/` and decompiled source in `sts/`.

```
python -m venv tools/.venv && tools/.venv/Scripts/pip install -r tools/requirements.txt
make assets && make dev=0 cia
```

`make` alone builds a `.3dsx` with the developer tools. `make test` runs the rules' tests on the PC (needs MSVC Build Tools).

---

Built with devkitPro, citro3d, citro2d, makerom and [3ds-bannertool](https://github.com/carstene1ns/3ds-bannertool).
Slay the Spire is © Mega Crit. Unofficial fan project; not affiliated.

*Made with a lot of help from AI (Claude). I'm a college student and didn't have the time to write all of it by hand.*
