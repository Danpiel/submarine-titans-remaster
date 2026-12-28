# Submarine Titans Remaster

An unofficial patch for **Submarine Titans** (Ellipse Studios, 2000) that makes the game run and look right on today's computers.
It changes no rules, units or missions. It is made for the **GOG version 1.1.0** and needs your own copy of the game.

*[По-русски](README.ru.md)*

## What it does

* Starts on Windows 11 without a wrapper or a compatibility mode
* Wide screen in the resolution of your monitor. Screens wider than 16:9 show 16:9 with black bars
* Interface scale (panel, windows, text) set separately from the map, up to 300 % on a 4K screen
* Smooth motion: movement, turns, scrolling and animations are drawn between the steps of the game, at the rate of the monitor
* Smooth scaling of the picture instead of hard pixels
* Alt+Tab: the game keeps showing its picture while you use another window. The mouse stays inside the game while it is in front
* Shows Russian texts right on any Windows
* Can skip the videos
* A settings window in English and Russian

## Install

1. Download `Setup.exe` from the [releases](../../releases) and start it. Windows may warn about it, because the file is not signed.
2. Choose the folder of the game. By default the patch goes into a **copy** of the game and the original stays as it is.
3. Start the game with the shortcut **Submarine Titans Remaster**, not with `ST.exe`. The other shortcut opens the settings.

The installer can switch on DirectPlay, a part of Windows the game needs. That asks for administrator rights.

To remove the patch, start the installer or the removal shortcut in the folder of the game. It puts the original files back and keeps your saved games.

## What is not in here

No files of the game, no translation and no high resolution pictures. The patch can show such pictures (`hd\*.hdp`, `HdSprites` in `subtitans.ini`),
but they are made from the artwork of the game, so they are not part of this repository. The soft fog of war (`SmoothFog`) only works together with them.

## Build

Needs Visual Studio 2022 or its Build Tools with C++ for x86, Python 3.11 and 7-Zip.

```
msbuild SubTitans.sln /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v143
python installer/build.py Release out
```

`out\Setup.exe` is the installer. `installer/test.py` checks installing, updating, interrupting and removing on copies of the game.

## Thanks

This is built on [SubTitans](https://github.com/UnknownException/SubTitans) by Max Visser (UnknownException), whose history is kept here.
Its own description is in [docs/SubTitans.md](docs/SubTitans.md). Both are under the [MIT licence](LICENSE).

Submarine Titans belongs to its owners. This project is not connected with them.
