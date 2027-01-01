<p align="center"><strong>English</strong> · <a href="guide.ko.md">한국어</a> · <a href="guide.zh-CN.md">简体中文</a></p>

# 2wist user guide

For version 0.1.8 · [Install](../README.md#install) · [Release notes](releases/v0.1.8.md)

[First start](#first-start) · [Game list](#game-list) · [During a game](#during-a-game) · [Settings](#settings) · [Sticks and buttons](#sticks-and-buttons) · [Covers](#covers) · [Saves and backup](#saves-and-backup) · [Troubleshooting](#troubleshooting)

## First start

1. Open **Apps → 2wist**. If it is missing, restart the handheld.
2. Games are found in `roms/ps2` on both cards: CHD, ISO, CSO, BIN and IMG.
3. Start a game. Without a BIOS, 2wist shows where to put it: `roms/ps2/bios`, as a `.bin` file from your own console. It looks for the file by itself and then starts your game.

The BIOS is copied to `2wist/system` once, so the card it came from may be removed. A file that is not a PS2 BIOS is refused by name.

<p align="center"><a href="../assets/screenshots/v0.1.0/en/bios.png"><img src="../assets/screenshots/v0.1.0/en/bios.png" width="46%" alt="BIOS guide"></a></p>

## Game list

| Button | What it does |
| --- | --- |
| **Up** · **Down** | Choose a game |
| **Left** · **Right** | Previous or next page |
| **A** | Play |
| **X** | Settings |
| **Y** | Add to favorites or remove |
| **L** · **R** | Library, Recent, Favorites |
| **SELECT** | Search |
| **START** | Change between the list and the covers |
| **B** | Back |

You can also touch the list and the tabs.

**Covers.** Two rows of five covers on one screen. **Left**, **Right**, **Up** and **Down** choose a game. A game without a cover shows its name. **Settings → Game view** changes it too.

**Search** works in the language you choose with **L** and **R**. Korean finds games by initial consonants, Chinese by pinyin or zhuyin.

**Saves.** If a game has saves, a choice appears before it starts. **Left** and **Right** change the slot, **Up** and **Down** choose between resuming and a normal start.

**Names and files.** **X → Manage game** changes the name shown in the list, or deletes the game file or the cover. Changing the name does not touch the file. Deleting is permanent; saves, covers and settings stay.

## During a game

| Button | What it does |
| --- | --- |
| **F** (short press) or **F + X** | Open the dashboard menu |
| **F + START** | Quit and go back to the list |
| **F + SELECT** | Screenshot, saved in `screenshots` on card 1 |
| **F + Y** | Speed numbers on the upper screen |
| **F + R2** | Fast-forward on or off |

The dashboard on the lower screen shows:

- **Speed** in percent of the game's own speed. 100% is full speed, also for games that draw 30 pictures a second. The small number below is the count of new pictures.
- **CPU and GPU** temperature and clock, and memory in use.
- **Play time**, this session and in total.
- **Save, Load, Settings and Exit.** There are ten slots. Load and Exit ask for a second press.

**Turn off lower screen** in the settings makes it dark; a touch brings it back.

## Settings

**X → Game settings** in the list, or **Settings** in the dashboard. **Y** changes between this game and all games. **X** clears the value of this game.

| Setting | What it does |
| --- | --- |
| **Half drawing** | Leaves out some pictures for speed. Less smooth, but heavy games run closer to their speed. **When slow** leaves out only as many as needed, and none while a game is at full speed. **Always** draws every second picture, **Off** draws all of them. Default: when slow |
| **New pixel method** | Faster drawing with a very small change in color. Default: on |
| **Internal resolution** | 1x to 4x, in Advanced. 1x is right for the RG DS; higher values cost a lot of speed |
| **Widescreen patches** | For games that have one. Restart the game |
| **Cheats** | For games with a cheat file |
| **EE cycle rate**, **EE cycle skip** | Can make a heavy game faster and can break it. Only for one game at a time |
| **Per-game speed** | In System. Extra help for a few heavy games that 2wist knows: the game moves faster, partly by drawing fewer pictures. Other games are not touched. Restart the game. Default: on |
| **Fast-forward speed** | 1.5x, 2x, 3x or no limit |
| **Memory use** | In System. Automatic, normal or saving. Saving uses about 45 MB less and may be a little slower. Automatic chooses saving on handhelds with 1 GB of memory and normal on the RG DS. Restart the game. Default: automatic |
| **Screen off when idle** | Turns off only the light of the screens after 1 to 30 minutes without input. The game goes on. The first press only turns the light on. Default: 5 minutes |

<p align="center"><a href="../assets/screenshots/v0.1.0/en/half.png"><img src="../assets/screenshots/v0.1.0/en/half.png" width="46%" alt="Half drawing in the settings"></a></p>

The upper screen explains the selected setting. Themes, the language, **Menu sounds** and the game view are on the first page of **X**. Menu sounds are only the button sounds of the list, not the sound of the games: off, or 10 to 100 %. Default: 50 %.

## Sticks and buttons

- **Calibrate sticks:** **X → Game settings → Controls → Calibrate sticks → A**. Leave the sticks alone first, then turn both in full circles. **X** clears the calibration.
- **Stick dead zone:** raise it if the picture moves by itself.
- **Camera on buttons:** hold L2 or R2 and use X, B, Y and A as the right stick.
- **Button layout:** choose a button for each button of the PS2 pad.
- **Extra pads:** the buttons of the handheld are always player 1, a USB or Bluetooth pad is player 2. During a game **F** works only on the handheld.

## Covers

No covers are included.

- **Your own:** put a PNG or JPG into `2wist/covers` and name it after the number of the game, for example `SLUS-00000.png`.
- **Download:** **X → Get covers**. 2wist sends only the numbers of your games to `raw.githubusercontent.com`, where the project [ps2-covers](https://github.com/xlenore/ps2-covers) keeps its pictures. Automatic download is off unless you turn it on.
- **Delete:** **X → Manage game → Delete cover**. Only the cover you see goes; the game and its saves stay. A deleted cover does not come back by itself, but **Get covers** fetches it again.

## Saves and backup

| On card 1 | What is in it |
| --- | --- |
| `2wist/save` | Save slots |
| `2wist/system` | Memory cards and the BIOS |
| `2wist/covers` | Covers |
| `screenshots` | Screenshots |

Copy the whole `2wist` folder to keep everything. Save in the game itself as well, not only in slots: slots may stop working with a later version, memory cards are the safer place.

**Update:** open **Settings → Update** and press A on the new version. It installs only signed releases, keeps saves and settings, and can go back to the previous version. The list looks for a new version on GitHub by itself when Wi-Fi is on; this can be switched off there. Version 0.1.0 does not have this. From 0.1.0, or to update by hand: copy the new `2wist` and `store` folders over the old ones. Do not delete the old `2wist` folder.

<p align="center"><img src="../assets/screenshots/v0.1.1/en/update.png" width="46%" alt="Update page: the installed and the new version, and going back to the previous one"></p>

**Uninstall:** back up your saves, then delete `2wist`, `store/tiles/2wist.sh` and `2wist.png` in `store/tiles/media/box` and `store/tiles/media/label`.

## Troubleshooting

| Problem | Try this |
| --- | --- |
| 2wist is not in Apps | Restart the handheld. Check that `store/tiles/2wist.sh` and `2wist/app/2wist` exist on card 1 |
| The list is empty | Put the games into `roms/ps2`, not beside it |
| The BIOS is not accepted | Dump it again from your console as one `.bin` file of 4 to 8 MB |
| A game is slow | Leave **Half drawing** on **When slow** and the internal resolution at 1x. **Always** may help a little more |
| A game is not smooth enough | Set **Half drawing** to **Off**. Heavy games then run slower |
| The picture is wrong | Turn off **New pixel method** for this game, then raise **Blending accuracy** |
| The camera moves by itself | Calibrate the sticks or raise the dead zone |
| The screens went dark | Press any button. Change **Screen off when idle** if it is too early |

Still a problem? Write an [issue](https://github.com/ievy3/2wist/issues) with your handheld, the BananaOS version, the version of 2wist, the file format, the settings you changed and what you saw. Do not attach games or BIOS files.
