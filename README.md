# Submarine Titans Remaster

*[По-русски](README.ru.md)* · **[Download](../../releases/latest)** · **[Guide](docs/GUIDE.md)**: installing, all settings, problems

## Quick start

1. Install [Submarine Titans from GOG](https://www.gog.com/game/submarine_titans).
2. **[Download Setup.exe](../../releases/latest/download/Setup.exe)** (900 MB, everything in one file), start it and press **Install**.
3. Play with the shortcut **Submarine Titans Remaster** on the desktop.

Windows shows a warning? The file is not signed: press **More info**, then **Run anyway** ([is it safe?](#is-it-safe)). You need 2.4 GB of free space. [More about installing](#install) · [Linux](#linux)

## Is it safe?

You can check it yourself:

* **GitHub builds the installers**, not somebody's computer: from the code in this repository, [in public](../../actions/workflows/build.yml). Every release since 1.2.1 has a [signed build record](../../attestations). To compare your download with it: `gh attestation verify Setup.exe --repo Danpiel/submarine-titans-remaster`
* **Updates are signed:** the remaster only updates itself to a version whose checksums are signed with the key of its author. That key lies on a hardware token, so nobody can slip in other files, not even with access to the page of the project
* **The new graphics in `Setup.exe` are only data.** Each file is compared with a [list in this repository](installer/files/pictures.txt), and the build of every release checks that everything else is the same as in `Setup-small.exe`
* **An antivirus program may still object:** the programs are new and not signed by a company, which some of them distrust, Microsoft Defender among them. The build record tells you whether your file is the one GitHub has built from this code. [How to get a file out of quarantine](docs/GUIDE.md#a-file-is-in-quarantine)
* **VirusTotal** has about 70 antivirus programs look at every release. It takes files of up to 650 MB, so it gets `Setup-small.exe`, which holds the same programs as `Setup.exe`. Here is what they say:

<!-- virustotal: written by .github/virustotal.py -->
| File | Antivirus programs that object | |
| --- | --- | --- |
| `Setup-small.exe` | **5** of 67 (APEX, CrowdStrike, Malwarebytes, Symantec, Trapmine) | [report](https://www.virustotal.com/gui/file/9d1a913acfbe02870a6d71a5f6a75e3ac51fd994ab611a7b9362f46155f79d19) |
| `Setup-small.exe` → `Submarine Titans Remaster.exe` | **6** of 70 (APEX, Malwarebytes, MaxSecure, Microsoft, Trapmine, TrendMicro-HouseCall) | [report](https://www.virustotal.com/gui/file/94468f4913885345da961170df79beeb62c28c00725110a0373dd1649bd16e29) |
| `Setup-small.exe` → `subtitans.dll` | **2** of 70 (Cynet, Microsoft) | [report](https://www.virustotal.com/gui/file/1c5babca49f803ec167522e321044b3b426efdf35a3fd108aaf94e9f4da3e8e0) |
| `Setup-small.exe` → `d3drm.dll` | **3** of 70 (APEX, Cynet, Webroot) | [report](https://www.virustotal.com/gui/file/a42857d1bff48f67cdc0f38d7756d3d15fd8b119e232985d7b489c11ca5b023e) |
| `Setup-small.exe` → `Uninstall.exe` | **6** of 62 (APEX, Malwarebytes, MaxSecure, Microsoft, Sophos, Trapmine) | [report](https://www.virustotal.com/gui/file/1cd2d31181c3ce5d750c22b551dac2cb88aee8e6ec1be7629b5c8bb29b2a4780) |
| `Setup-linux-small.run` | **1** of 64 (Microsoft) | [report](https://www.virustotal.com/gui/file/77a53186c99366f1d3ba2cd270e5bdcd8c370df126e498f145aa897ffebb528e) |

*Files of [version 1.2.1](../../releases/tag/v1.2.1), checked on 2026-12-30 ([log](https://github.com/Danpiel/submarine-titans-remaster/actions/runs/52722531363)).*

Names with `ml` or `confidence` in the reports are guesses of machine learning. New programs without a signature get them easily.
<!-- /virustotal -->

## About the remaster

An unofficial remaster of **Submarine Titans** (Ellipse Studios, 2000): the game runs on today's computers, in wide screen and with new high resolution graphics.
It changes no rules, units or missions. It is made for the **GOG version 1.1.0** and needs your own copy of the game.

![A mission in wide screen with a larger interface](docs/images/game.jpg)

*2560×1440 with the interface at 150%, taken with the version from this page*

![The same place in the original and in the remaster](docs/images/compare.jpg)

*Left the original look, right the remaster, both at 1280×720 on a 2560×1440 screen and enlarged*

![Start page of the program](docs/images/start.jpg)

*`Submarine Titans Remaster.exe` starts the game and has the settings*

## What it does

* New graphics in four times the resolution: boats, buildings, terrain, effects, interface, portraits and briefings. The original ones can be switched back on
* Soft edge of the fog of war
* Starts on Windows 11 without a wrapper or a compatibility mode, and on Linux with Wine
* Wide screen in the resolution of your monitor. Screens wider than 16:9 show 16:9 with black bars
* Interface scale (panel, windows, text) set separately from the map, up to 300 % on a 4K screen
* Smooth motion: movement, turns, scrolling and animations are drawn between the steps of the game, at the rate of the monitor, in the menus too
* Menus and briefings fill a 16:9 screen without black bars
* Smooth scaling of the picture instead of hard pixels
* Alt+Tab: the game keeps showing its picture while you use another window. The mouse stays inside the game while it is in front
* Russian version: the installer takes the texts, voices and videos from your own disc of 1C, and the language can be switched
* Can skip the videos
* One program starts the game and has all settings, in English and Russian

## Before and after

Left the original graphics, right the remaster: the same moment of the game, 1280×720 drawn at 5120×2880, a piece of the picture in full size.

![A building of the White Sharks before and after](docs/images/compare-base.jpg)

*White Sharks: a building*

![Another building of the White Sharks before and after](docs/images/compare-dock.jpg)

*White Sharks: another building*

![Boats of the Black Octopi before and after](docs/images/compare-octopi.jpg)

*Black Octopi: boats*

![Boats of the Silicons before and after](docs/images/compare-silicons.jpg)

*Silicons: boats*

![An explosion before and after](docs/images/compare-explosion.jpg)

*A boat blows up*

![The edge of the fog of war before and after](docs/images/compare-fog.jpg)

*The edge of the fog of war (piece shown at half size)*

![The interface at 100 and at 150 percent](docs/images/compare-interface.jpg)

*Interface scale at 2560×1440: 100% on the left, 150% on the right, the map stays the same*

## Install

1. Install [Submarine Titans from GOG](https://www.gog.com/game/submarine_titans).
2. Download `Setup.exe` (about 900 MB, everything in one file) from the [latest release](../../releases/latest) and start it. Windows may warn about it, because the file is not signed.
3. Choose the folder of the game. By default the remaster goes into a **copy** of the game and the original stays as it is.
4. For the **Russian version** insert the 1C disc «Морские Титаны» or mount its image: the installer finds it. This can also be done later, see [the guide](docs/GUIDE.md#russian-version).
5. Start `Submarine Titans Remaster.exe` in the folder of the game: it has the buttons **Play** and **Settings**. The shortcut **Submarine Titans Remaster** on the desktop starts the game at once. Don't use `ST.exe`.

The installer can switch on DirectPlay, a part of Windows the game needs. That asks for administrator rights.

To remove the remaster, start the installer or the removal shortcut in the folder of the game. It puts the original files back and keeps your saved games.

### Linux

Download `Setup-linux.run` from the [latest release](../../releases/latest) instead, and start it in a terminal. It asks the same questions as text:

```
python3 Setup-linux.run
```

It needs Python 3.8 or later, Wine, and the files of the game from GOG, which [Heroic](https://heroicgameslauncher.com) can install. The game then has two entries in the menu of the desktop: one plays, the other has the settings. More in [the guide](docs/GUIDE.md#linux).

More in the [guide](docs/GUIDE.md): every setting, updating, removing and what to do when something doesn't work.

## What is not in here

The game itself and the Russian translation of 1C. The remaster doesn't run without the game from GOG, and the Russian files only come from your own disc.

The high resolution pictures are in the installer, not in the repository. They were made from the artwork of the game with the upscaling network [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)
and are of no use without the game. The rights to that artwork stay with its owners, and the MIT licence of the code doesn't cover the pictures.

`Setup-small.exe` in the release is the same installer without the high resolution pictures (0.9 MB): for a slow connection, or to update a remaster that has them already. `Setup-linux-small.run` is the same for Linux.

## Build

GitHub does this for every release, see [build.yml](.github/workflows/build.yml): a tag `v<version>` builds and publishes. To do it yourself you need Visual Studio 2022 or its Build Tools with C++ for x86, Python 3.11 and 7-Zip.

```
msbuild SubTitans.sln /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v143
python installer/pictures.py <a published Setup.exe> pictures
python installer/build.py Release out pictures --linux --small
```

`pictures.py` takes the high resolution pictures out of an installer and compares them with [a list](installer/files/pictures.txt): they are the only thing that isn't made from this repository. Without them and `pictures` in the last line, `out\Setup.exe` is the small installer. `--linux` makes the ones for Linux as well, `--small` the small ones.

`installer/test.py` (Windows) and `installer/test_linux.py` (Linux) check installing, updating, interrupting and removing on copies of the game.

## Thanks

This is built on [SubTitans](https://github.com/UnknownException/SubTitans) by Max Visser (UnknownException), whose history is kept here.
Its own description is in [docs/SubTitans.md](docs/SubTitans.md). The code of both is under the [MIT licence](LICENSE).

Submarine Titans belongs to its owners. This project is not connected with them.
