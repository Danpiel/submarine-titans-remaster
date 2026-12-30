# Submarine Titans Remaster

*[По-русски](README.ru.md)* · **[Download](../../releases/latest)** · **[Guide](docs/GUIDE.md)**: installing, all settings, problems

## Quick start

1. Install [Submarine Titans from GOG](https://www.gog.com/game/submarine_titans).
2. **[Download Setup.exe](../../releases/latest/download/Setup.exe)** (900 MB, everything in one file), start it and press **Install**.
3. Play with the shortcut **Submarine Titans Remaster** on the desktop.

Windows shows a warning? The file is not signed: press **More info**, then **Run anyway**. You need 2.4 GB of free space. [More about installing](#install) · [Linux](#linux)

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

`Setup-small.exe` in the release is the same installer without the high resolution pictures (0.5 MB): for a slow connection, or to update a remaster that has them already. `Setup-linux-small.run` is the same for Linux.

## Build

Needs Visual Studio 2022 or its Build Tools with C++ for x86, Python 3.11 and 7-Zip.

```
msbuild SubTitans.sln /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v143
python installer/build.py Release out
```

`out\Setup.exe` is the installer without the high resolution pictures. With a third folder that contains `hd\{sprites,land,interface,pictures}.hdp` they are packed too, and with them the pictures of the start program, `hd\launcher\{title-en,cockpit}.jpg`. `--linux` makes `out\Setup-linux.run` as well.

`installer/test.py` (Windows) and `installer/test_linux.py` (Linux) check installing, updating, interrupting and removing on copies of the game.

## Thanks

This is built on [SubTitans](https://github.com/UnknownException/SubTitans) by Max Visser (UnknownException), whose history is kept here.
Its own description is in [docs/SubTitans.md](docs/SubTitans.md). The code of both is under the [MIT licence](LICENSE).

Submarine Titans belongs to its owners. This project is not connected with them.
