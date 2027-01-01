# Submarine Titans Remaster: guide

*[По-русски](GUIDE.ru.md)*

* [What you need](#what-you-need)
* [Installing](#installing)
* [Russian version](#russian-version)
* [Playing](#playing)
* [Settings](#settings)
* [Linux](#linux)
* [Updating and removing](#updating-and-removing)
* [Problems](#problems)
* [A file is in quarantine](#a-file-is-in-quarantine)
* [Settings file](#settings-file)
* [Without a window](#without-a-window)
* [Known limits](#known-limits)

## What you need

* **Submarine Titans from GOG, version 1.1.0**: [page of the game](https://www.gog.com/game/submarine_titans). Other releases (disc, Steam, demo) are refused by the installer
* **Windows 11**. Windows 10 should work too, but was not tried. For Linux see [below](#linux)
* A screen of at least 1280×720 for the wide screen
* About 2.4 GB of free space for a separate copy of the game with the new graphics, 3.1 GB with Russian. Without the new graphics about 700 MB
* For the Russian version: the 1C disc «Морские Титаны» or its image

## Installing

1. Install the game from GOG.
2. Download `Setup.exe` (about 900 MB) from the [latest release](https://github.com/Danpiel/submarine-titans-remaster/releases/latest) and start it.
   The window may take half a minute to appear the first time, because Windows checks the whole file.
   The file is not signed, so Windows may show "Windows protected your PC". If you got it from the release page, choose **More info** and **Run anyway**.
3. Check the folder of the game. The installer usually finds it by itself and tells you whether the version fits.
4. Choose where to install:
   * **Into a copy of the game** (recommended): the original stays exactly as it is
   * **Into the game itself**: the files that change are saved first and can be put back
5. Choose what to install. The new graphics are checked already, for Russian see [below](#russian-version).
6. Press **Install**, then **Play** or **Settings**.

![Window of the installer](images/setup-en.png)

**DirectPlay** is an old part of Windows the game needs. If it is off, the installer can switch it on and asks for administrator rights for that. Windows may want a restart afterwards.

## Russian version

The Russian texts, voices and videos are not in the download. The installer takes them from your own disc «Морские Титаны» of 1C:

1. Insert the disc. If you have an image of it (`.iso`), open it with a double click: Windows shows it as a drive.
2. Start `Setup.exe`. It finds the disc by itself and checks **Russian language from the 1C disc**.
   If the files are somewhere else, for example copied into a folder, choose that folder with **Browse…**.
3. Press **Install**. The disc isn't needed any more after that.

**Adding it later:** insert the disc and start `Setup.exe` again. Check that the folder is the one with the remaster, the installer usually finds it. The button is then called **Update**. Settings and saved games stay.

**Back to English:** the settings have **Language of the game**, both languages stay installed. The new graphics fit both.

The installer compares every file with the known release of the disc. Another release is refused, the game then stays as it was.

## Playing

Start the game with the shortcut **Submarine Titans Remaster** on the desktop, or open `Submarine Titans Remaster.exe` in the folder of the game and press **Play**.

![Start page](images/start.jpg)

Don't start `ST.exe` directly: the game reads its folders from the registry, and only `Submarine Titans Remaster.exe` points them to the right copy.

* **Alt+Tab** works. The picture goes on while you use another window, and so does the mission: the original doesn't pause either
* **The mouse** stays inside the game while it is in front
* **Saved games** are in the folder `savegame` of the copy you play. A new copy takes along the ones that were there when it was made, after that the two are separate

## Settings

Open `Submarine Titans Remaster.exe` in the folder of the game and press **Settings**, or use the shortcut **Submarine Titans settings** on the desktop.
**Save** keeps the changes and goes back to the start page, **Play** keeps them and starts the game, **Cancel** drops them. They take effect the next time the game starts.

![Window of the settings](images/settings-en.png)

| Setting | What it does |
| --- | --- |
| RU / EN | Language of this window, not of the game |
| Graphics | Original or new graphics. `Setup-small.exe` doesn't contain the new ones |
| Wide screen | On: missions fill the screen. Off: the game uses the resolution chosen in its own menu |
| Resolution | How much of the map you see. "Same as the screen" shows the most, a lower one makes everything larger |
| Interface scale | Size of the panel, the windows, the text and the pointer in missions. The map keeps its size |
| Language of the game | English or Russian, if the [Russian version](#russian-version) is installed |
| Smooth motion and animation | Draws movement, turns, scrolling and animations between the steps of the game. The game keeps its speed |
| Menus across the whole screen | Menus and briefings fill a wide screen. Off: they are 4:3 with black bars, as in the original |
| Smooth the picture | Soft edges instead of hard pixels |
| Soft fog of war | A gradual edge of the unexplored map. Only with the new graphics |
| Skip the videos | Leaves out all videos |

**New graphics and resolution:** the new graphics show most when the resolution is lower than that of the screen, for example 1280×720 on a 2560×1440 screen: everything is larger then and has more detail.
With "Same as the screen" one pixel of the original is one pixel of the screen, so boats and buildings look almost the same as before.

**Interface scale:** how large it can be depends on the resolution, because the panel needs room.

| Resolution | Largest scale |
| --- | --- |
| 1280×720 | 100% |
| 1920×1080 | 150% |
| 2560×1440 | 200% |
| 3840×2160 | 300% |

**Screens wider than 16:9** show a 16:9 picture with black bars at the sides.

## Linux

`Setup-linux.run` installs the same remaster on Linux, over the same GOG version 1.1.0. The game stays a Windows program and runs with **Wine**.

**What you need:** Python 3.8 or later, which most distributions have, Wine that runs 32-bit programs, and a driver with OpenGL. If Wine is missing, the installer names the command that installs it. It also finds the Wine or Proton that Steam, Heroic or Lutris have brought along.

1. Install the game from GOG, with [Heroic Games Launcher](https://heroicgameslauncher.com) or by starting the installer of GOG with Wine. A folder copied from Windows works too.
2. Download `Setup-linux.run` (about 900 MB) from the [latest release](https://github.com/Danpiel/submarine-titans-remaster/releases/latest) and start it in a terminal:

   ```
   python3 Setup-linux.run
   ```
3. Answer the questions. The installer looks for the game in the folders of Heroic, Wine, Lutris and Bottles, and offers to put the remaster into a copy.
4. For **Russian** mount the 1C disc or its image first, or give the folder with its files. The files are checked as on Windows.

**Playing:** the menu of the desktop has **Submarine Titans Remaster** and **Submarine Titans Remaster: settings**. In a terminal, `Submarine Titans Remaster.sh` in the folder of the game starts the game, with `--settings` it changes the settings and with `--remove` it takes the remaster back out. The settings are the same as in the table above, as a list in the terminal.

The first start takes longer, because Wine prepares a folder for the game: `~/.local/share/submarine-titans-remaster`. Your other Wine programs are not touched. That folder stays when you remove the remaster and can be deleted then.

**Updating and removing:** start `Setup-linux.run` again and choose the folder with the remaster. `Setup-linux-small.run` is enough to update if the new graphics are there already.

Without questions:

```
python3 Setup-linux.run --install <game folder> [--copy <new folder>] [--no-hd] [--no-ru] [--disc <1C disc or folder>] [--no-shortcuts]
python3 Setup-linux.run --remove <game folder>
```

**The game says "Internal error" at the start:** its videos need a sound device. Check that the system has one, or switch on **Skip the videos**.

**Another Wine:** set `WINE` to its program, for example `WINE=/opt/wine/bin/wine`.

**What was tried:** installing, updating and removing on Arch Linux, and the game with Wine 11.23: videos, menus, a briefing and the beginning of a mission, in Russian, and the menus in English. That was on a virtual screen without a video card and without real sound. **Not tried:** a real desktop with a video card, Alt+Tab there, Proton, the Wine of Heroic or Lutris, Steam Deck, other distributions.

## Updating and removing

**New versions:** when the launcher starts, it asks GitHub for the number of the latest version, and shows a button **Update** if there is a newer one. The button opens the list of changes. If you agree, the remaster fetches the new installer, checks the signature of its author and updates itself. Without a valid signature nothing is installed. Nothing is downloaded without your consent. The installer tells you about a newer version too. Without internet everything works as usual. `CheckUpdates=false` in `subtitans.ini` turns the check in the launcher off.

**Update:** start the new `Setup.exe` and check that the folder is the one with the remaster. `Setup-small.exe` is enough if the new graphics are there already. The button is then called **Update**. Settings and saved games stay.
Up to version 1.1.0 the game was started by scripts (`Play.ps1`, `Settings.ps1`). The update removes them, and shortcuts on the desktop lead to the new program.

**Remove:** start **Remove the remaster** in the folder of the game, or `Setup.exe` and choose **Remove**. The original files come back and the saved games stay.
If you installed into a copy, you can also delete its folder. Save the folder `savegame` first if you want to keep your games.

If an installation was interrupted, start it again: it goes on, or takes everything back.

## Problems

#### An antivirus program has taken a file away
See [A file is in quarantine](#a-file-is-in-quarantine).

#### "This is not the GOG version 1.1.0"
The installer checks `ST.exe`. It has to be the unchanged file from GOG: install the game again from there.

#### "SubTitans is in this folder already"
SubTitans or another version of this patch was put there by hand. Choose an unchanged game.

#### Windows asks whether the game may use the network
The game opens its multiplayer part when it starts. You can cancel this for campaigns and single missions.

#### The game asks for DirectPlay or doesn't start
Start the installer again with DirectPlay checked. By hand: "Turn Windows features on or off" → **Legacy Components** → **DirectPlay**, then restart Windows.

#### The interface scale can't be changed
The chosen resolution has no room for a larger panel. Choose a higher one, best "Same as the screen".

#### Mouse or keyboard don't work as they should
Set `CustomInput=false` in `subtitans.ini`. The interface scale doesn't work then.

#### A black or broken picture
Update the driver of the video card. If that doesn't help, set `Renderer=3` in `subtitans.ini`: the picture is then drawn without the video card. Smoothing, the new graphics and the interface scale don't work that way.

#### A mission can't be finished because of a bug
Type `orbiton` into the chat of the mission, leave to the menu and start a new campaign: it begins with the next mission. This comes from SubTitans.

#### Something else
Write an [issue](https://github.com/Danpiel/submarine-titans-remaster/issues) and attach `subtitans.log` from the folder of the game. It is written anew at every start.

#### "This is not the 1C disc of the game" or "This is another release of the disc"
The installer looks for the files of the disc «Морские Титаны» of 1C from 2000. Choose the drive or folder that contains `data`, `install`, `sound` and `video`. Other Russian releases have other files and don't fit.

#### The new graphics are missing
Start `Setup.exe` again, not `Setup-small.exe`, and check **New graphics HD 4K**. In the settings **Graphics** has to be set to the new ones.

## A file is in quarantine

The programs are new and not signed by a company, so an antivirus program can take them for malware. Microsoft Defender then moves a file to quarantine, for example `subtitans.dll` or `Setup.exe`, and the game starts without the remaster or not at all.

1. **Check the file first.** With the [GitHub CLI](https://cli.github.com) and `Setup.exe` at hand: `gh attestation verify Setup.exe --repo Danpiel/submarine-titans-remaster`. If it isn't confirmed, restore nothing and download `Setup.exe` anew from the [release page](https://github.com/Danpiel/submarine-titans-remaster/releases/latest). Releases before 1.2.1 have no such record.
2. **Exclude the folder of the game**, otherwise Defender takes the file again: **Windows Security** → **Virus & threat protection** → **Manage settings** → **Add or remove exclusions** → **Add an exclusion** → **Folder**. Choose only the folder of the game, not the whole drive and not the downloads: Defender doesn't watch what happens in an excluded folder.
3. **Get the file back.** Start `Setup.exe` again: it puts back what is missing and keeps your settings. Or by hand: **Windows Security** → **Virus & threat protection** → **Protection history** → the entry with the file → **Actions** → **Restore**.

If `Setup.exe` itself is in quarantine, restore it the same way. When Defender reports it again, choose **Allow on device** in the new entry. The history only goes back two weeks, after that download the file again.

Other antivirus programs have a quarantine and exclusions too, look for them in their settings.

## Settings file

Everything in the settings window, and some more, is in `subtitans.ini` in the folder of the game. Every line is explained there. The most useful ones:

| Line | Meaning |
| --- | --- |
| `Width`, `Height` | Resolution in missions, `0` is the size of the screen |
| `NativeResolution` | Wide screen |
| `InterfaceScale` | Interface scale in percent |
| `Renderer` | `0` automatic, `1` DirectDraw, `2` OpenGL, `3` without the video card |
| `RetroShader` | Smoothing of the picture |
| `SmoothMotion`, `SmoothMotionRate` | Smooth motion and its pictures per second, `0` follows the monitor |
| `WideMenus` | Menus across the whole screen |
| `HdSprites`, `SmoothFog` | New graphics and the soft fog of war |
| `SkipVideos` | Leaves out the videos |
| `CustomInput` | Own handling of mouse and keyboard |
| `TextCodePage` | Code page of the texts, `1251` for the Russian release |

## Without a window

`"Submarine Titans Remaster.exe" --play` starts the game at once, for example from another launcher. The installer works without a window too:

```
Setup.exe --install <game folder> [--copy <new folder>] [--no-hd] [--no-ru] [--disc <1C disc or folder>] [--no-directplay] [--no-shortcuts]
Setup.exe --remove <game folder>
```

Without `--disc` the installer looks for the disc in the drives and leaves the game English if there is none.

## Known limits

* Not tried: multiplayer, Windows 10. For Linux see [what was tried](#linux)
* Ultra-wide and 4K screens were only simulated
* While the menu of the game is open, the soft fog of war has its old edge
