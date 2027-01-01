<p align="center"><strong>English</strong> · <a href="README.ko.md">한국어</a> · <a href="README.zh-CN.md">简体中文</a></p>

<p align="center"><img src="assets/banner.svg" width="100%" alt="2wist, a PS2 emulator for the RG DS series, in development"></p>

<p align="center">
  <a href="https://github.com/ievy3/2wist/releases/tag/v0.1.8"><img src="https://img.shields.io/badge/release-0.1.8-FF4562" alt="release: 0.1.8"></a>
  <a href="https://github.com/ievy3/2wist/releases"><img src="https://img.shields.io/github/downloads/ievy3/2wist/total?label=downloads&amp;color=7C62BE&amp;cacheSeconds=3600" alt="downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-2A1A52" alt="license: GPL-3.0-or-later"></a>
</p>

<p align="center"><strong>A PS2 emulator for the Anbernic RG DS series on BananaOS, made for its two screens.</strong></p>

<p align="center"><sub>Independent project, not affiliated with Sony Interactive Entertainment, Anbernic or Retroid. No games and no BIOS are included.</sub></p>

<p align="center"><strong>0.1.8</strong> · test version for the RG DS · tested on BananaOS 0.8.3</p>

<p align="center"><a href="https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip"><strong>Download</strong></a> · <a href="#install">Install</a> · <a href="docs/guide.md">User guide</a> · <a href="docs/releases/v0.1.8.md">Release notes</a></p>

<p align="center"><strong>Retroid Pocket Duo Lite</strong> · first test version, 0.1.6 · <a href="https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip"><strong>Download</strong></a> · <a href="#retroid-pocket-duo-lite">Install</a></p>

<p align="center">
  <a href="assets/screenshots/v0.1.0/en/list.png"><img src="assets/screenshots/v0.1.0/en/list.png" width="46%" alt="Game library with the cover on the upper screen"></a>
  <a href="assets/screenshots/v0.1.0/en/resume.png"><img src="assets/screenshots/v0.1.0/en/resume.png" width="46%" alt="Choosing a save slot before starting"></a>
  <a href="assets/screenshots/v0.1.0/en/dashboard.png"><img src="assets/screenshots/v0.1.0/en/dashboard.png" width="46%" alt="Dashboard on the lower screen during play"></a>
  <a href="assets/screenshots/v0.1.0/en/sticks.png"><img src="assets/screenshots/v0.1.0/en/sticks.png" width="46%" alt="Stick calibration"></a>
</p>

<p align="center"><sub>Each picture shows the upper screen above the lower screen. The games are made up. The pictures were drawn on a PC with 2wist's own interface code; the numbers on the dashboard are examples, not measurements.</sub></p>

<details>
<summary>More screens: themes, search, half drawing, BIOS guide</summary>

<p align="center">
  <a href="assets/screenshots/v0.1.0/en/light.png"><img src="assets/screenshots/v0.1.0/en/light.png" width="31%" alt="Light theme"></a>
  <a href="assets/screenshots/v0.1.0/en/black.png"><img src="assets/screenshots/v0.1.0/en/black.png" width="31%" alt="Black theme"></a>
  <a href="assets/screenshots/v0.1.0/en/search.png"><img src="assets/screenshots/v0.1.0/en/search.png" width="31%" alt="Search"></a>
  <a href="assets/screenshots/v0.1.0/en/half.png"><img src="assets/screenshots/v0.1.0/en/half.png" width="31%" alt="Half drawing"></a>
  <a href="assets/screenshots/v0.1.0/en/bios.png"><img src="assets/screenshots/v0.1.0/en/bios.png" width="31%" alt="BIOS guide"></a>
</p>

</details>

## Before you start

- **This is an early test version.** PS2 is a heavy system for this handheld, mostly because of the processor. Heavy games run below full speed, and full speed in every game is not a realistic aim.
- **Tested only on the RG DS.** The RG DS Plus has not been tested with this version. The Retroid Pocket Duo Lite has [a version of its own](#retroid-pocket-duo-lite).
- You need a BIOS and games dumped from your own console and discs.

## Features

- **A library over both screens.** The upper screen shows the cover, disc, play time, last played date and save slots of the selected game; the list is below. **START** turns the list into a wall of ten covers. Tabs for all games, recent games and favorites.
- **Pick up where you left off.** Ten save slots per game. If a game has saves, you choose one by its picture before the game starts.
- **A dashboard while you play.** Speed, processor and graphics temperatures, memory, play time, save slots and settings on the lower screen. The lower screen can be turned off.
- **Settings for all games or for one.** Graphics, controls and system options, with a picture that explains the selected one. Internal resolution 1x to 4x, widescreen patches, cheats and fast-forward.
- **Controls that fit the handheld.** Button layout, stick calibration, dead zone, right stick sensitivity and a camera on the buttons.
- **Search in your own script.** Korean initial consonants, Chinese pinyin and zhuyin included.
- **Ten languages and three themes.** Navy, light and black. The language follows BananaOS or is set by hand.
- **Updates from the settings.** 2wist tells you when there is a new version. It installs only signed files and only when you start it, keeps saves and settings, and brings the old version back if the new one does not start.
- **Easy on the battery and the panels.** The screens go dark after 5 minutes without input while the game goes on. The time can be changed or turned off.
- **A core and a graphics driver tuned for the RG DS.** The core is based on [ARMSX2](https://github.com/ARMSX2/ARMSX2), an ARM64 port of [PCSX2](https://github.com/PCSX2/pcsx2). The driver is [Mesa](https://mesa3d.org) Panfrost with our changes, used only by 2wist. The driver of the system stays as it is.

## Install

1. Download [`2wist-v0.1.8-BananaOS-RG-DS.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip). Turn the handheld off and take out SD card 1.
2. Open the **data partition** of card 1 on a PC. It is the one with the folders `roms` and `banana`. Copy the folders `2wist` and `store` from the ZIP to the top of it and merge them with what is there.
3. Put your BIOS (`.bin`) into `roms/ps2/bios` and your games into `roms/ps2`, on card 1 or 2. CHD, ISO, CSO, BIN and IMG work.
4. Put the card back, turn the handheld on and open **Apps → 2wist**. If it is not there, restart the handheld.

> **Already have a `2wist` folder?** Do not delete it, your saves are in it. Back it up and copy over it.

<details><summary>Check the file · SHA-256</summary><code>95d065fed1592f4d382af6bd5bf08aa98cea08991211c2f83a9f1bd7f61a7de3</code></details>

### Retroid Pocket Duo Lite

This handheld has a ZIP of its own, for the Duo Lite with BananaOS only. The first test version is 0.1.6, with the same fixes for settings and save slots as the RG DS version. It uses the graphics driver of the system.

1. Download [`2wist-v0.1.6-BananaOS-Duo-Lite.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip). Turn the handheld off and take out SD card 1.
2. Open the **data partition** of card 1 on a PC. Back up the folder `2wist` if there is one: your saves are in it. Copy only the folder `store` from the ZIP and merge it with what is there.
3. Put your BIOS and games into the same folders as above, put the card back and open **Apps → 2wist**. If it is not there, restart the handheld.

> **Do not mix the two ZIPs.** The ZIP of one handheld on the card of the other replaces the menu entry, and 2wist does not open until you copy the right ZIP again.

It was tried on one Duo Lite with BananaOS 0.8.0.42-beta33, with automatic input. Buttons, touch and the speakers have not been checked by hand yet, so please [tell us](https://github.com/ievy3/2wist/issues) what does not work. There is no update from the settings: install a new version from its Duo Lite ZIP.

[Duo Lite release notes](https://github.com/ievy3/2wist/releases/tag/v0.1.6) · [SHA-256 of the Duo Lite files](https://github.com/ievy3/2wist/releases/download/v0.1.6/SHA256SUMS-Duo-Lite) · [Source overlay for the Duo Lite](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite-source.tar.xz)

## Controls

| Where | Button | What it does |
| --- | --- | --- |
| Game list | **A** / **X** / **Y** | Play / settings / favorite |
| Game list | **L** · **R** / **SELECT** | Change tab / search |
| Game list | **Left** · **Right** / **START** | Previous or next page / covers |
| In a game | **F** | Open the dashboard menu |
| In a game | **F + SELECT** / **F + Y** | Screenshot / speed numbers |
| In a game | **F + R2** | Fast-forward on or off |
| In a game | **F + START** | Quit and go back to the list |

[User guide](docs/guide.md) · [Covers](docs/guide.md#covers) · [Settings](docs/guide.md#settings) · [Saves and backup](docs/guide.md#saves-and-backup) · [Troubleshooting](docs/guide.md#troubleshooting)

## Credits and license

| What | Who |
| --- | --- |
| 2wist | [Noctil Patchworks (@ievy3)](https://github.com/ievy3): interface design and logo, the launcher for two screens, and the changes to the core and the graphics driver |
| PS2 emulation | The [PCSX2](https://github.com/PCSX2/pcsx2) team and contributors, whose years of work are the base of everything here |
| ARM64 core | The [ARMSX2](https://github.com/ARMSX2/ARMSX2) team and contributors, who brought PCSX2 to ARM64 with recompilers of their own |
| Core interface | The [libretro](https://www.libretro.com) team, for the API between the core and the launcher |
| Graphics driver | The [Mesa](https://mesa3d.org) and Panfrost contributors |
| Launcher base | [Peel](https://github.com/ievy3/Peel), by the same author |
| Duo Lite display | The [Duo Lite port](https://github.com/rzrbld/bananaos_duo) by [@rzrbld](https://github.com/rzrbld), which our display code for the Duo Lite builds on |
| Duo Lite system | [BananaLinux-Duo](https://github.com/dj5927/BananaLinux-Duo) by [@dj5927](https://github.com/dj5927), BananaOS for the Retroid Pocket Duo family. The Duo Lite version of 2wist is built for it and was tested on it |
| System | The [BananaLinux](https://github.com/Bananalinux/BananaLinux) project, the makers of BananaOS |
| Game patches and titles | The contributors to [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches) and to the game index of PCSX2 |
| Covers (optional download) | [ps2-covers](https://github.com/xlenore/ps2-covers) by xlenore and contributors. No cover is included in 2wist |
| Fonts | [Nunito](https://github.com/googlefonts/nunito) by The Nunito Project Authors and [Pretendard](https://github.com/orioncactus/pretendard) by Kil Hyung-jin and others |
| Libraries | SDL, FreeType, HarfBuzz, libchdr, Zstandard, LZ4, cubeb, SoundTouch, VIXL, Dear ImGui and more. [All of them, with versions and licenses](THIRD_PARTY.md#libraries-in-the-core) |

Thank you to everyone above. Please report problems with 2wist [here](https://github.com/ievy3/2wist/issues), not to those projects.

2wist is free software under the [GNU GPL, version 3 or later](LICENSE). Parts by others keep their own licenses: [Parts by others](THIRD_PARTY.md).

[Build](docs/build.md) · [Core changes](core) · [Driver changes](drivers/mesa) · [Launcher](launcher) · [Source archive](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-source.tar.xz) · [Parts by others](THIRD_PARTY.md)

<sub>PlayStation and PS2 are trademarks of Sony Interactive Entertainment.</sub>
