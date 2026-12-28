# Submarine Titans Remaster: guide

*[По-русски](GUIDE.ru.md)*

* [What you need](#what-you-need)
* [Installing](#installing)
* [Playing](#playing)
* [Settings](#settings)
* [Updating and removing](#updating-and-removing)
* [Problems](#problems)
* [Settings file](#settings-file)
* [Without a window](#without-a-window)
* [Known limits](#known-limits)

## What you need

* **Submarine Titans from GOG, version 1.1.0**: [page of the game](https://www.gog.com/game/submarine_titans). Other releases (disc, Steam, demo) are refused by the installer
* **Windows 11**. Windows 10 should work too, but was not tried
* A screen of at least 1280×720 for the wide screen
* About 700 MB of free space for a separate copy of the game

## Installing

1. Install the game from GOG.
2. Download `Setup.exe` from the [latest release](https://github.com/Danpiel/submarine-titans-remaster/releases/latest) and start it.
   The file is not signed, so Windows may show "Windows protected your PC". If you got it from the release page, choose **More info** and **Run anyway**.
3. Check the folder of the game. The installer usually finds it by itself and tells you whether the version fits.
4. Choose where to install:
   * **Into a copy of the game** (recommended): the original stays exactly as it is
   * **Into the game itself**: the files that change are saved first and can be put back
5. Press **Install**, then **Play** or **Settings**.

![Window of the installer](images/setup-en.png)

**DirectPlay** is an old part of Windows the game needs. If it is off, the installer can switch it on and asks for administrator rights for that. Windows may want a restart afterwards.

## Playing

Start the game with the shortcut **Submarine Titans Remaster** on the desktop or in the folder of the game, or with the button **Play** in the settings.
Don't start `ST.exe` directly: the game reads its folders from the registry, and only the shortcut points them to the right copy.

* **Alt+Tab** works. The picture goes on while you use another window, and so does the mission: the original doesn't pause either
* **The mouse** stays inside the game while it is in front
* **Saved games** are in the folder `savegame` of the copy you play. A new copy takes along the ones that were there when it was made, after that the two are separate

## Settings

Open them with the shortcut **Submarine Titans settings**. They take effect the next time the game starts.

![Window of the settings](images/settings-en.png)

| Setting | What it does |
| --- | --- |
| Русский / English | Language of this window, not of the game |
| Graphics | Original or new graphics. The new ones are [not part of the download](#where-are-the-hd-graphics-and-the-russian-language) |
| Wide screen | On: missions fill the screen. Off: the game uses the resolution chosen in its own menu |
| Resolution | How much of the map you see. "Same as the screen" shows the most, a lower one makes everything larger |
| Interface scale | Size of the panel, the windows, the text and the pointer in missions. The map keeps its size |
| Language of the game | Only with a second language installed |
| Smooth motion and animation | Draws movement, turns, scrolling and animations between the steps of the game. The game keeps its speed |
| Smooth the picture | Soft edges instead of hard pixels |
| Soft fog of war | A gradual edge of the unexplored map. Only with the new graphics |
| Skip the videos | Leaves out all videos |

**Interface scale:** how large it can be depends on the resolution, because the panel needs room.

| Resolution | Largest scale |
| --- | --- |
| 1280×720 | 100% |
| 1920×1080 | 150% |
| 2560×1440 | 200% |
| 3840×2160 | 300% |

**Screens wider than 16:9** show a 16:9 picture with black bars at the sides.

## Updating and removing

**Update:** start the new `Setup.exe` and choose the folder with the remaster. The button is then called **Update**. Settings and saved games stay.

**Remove:** start **Remove the remaster** in the folder of the game, or `Setup.exe` and choose **Remove**. The original files come back and the saved games stay.
If you installed into a copy, you can also delete its folder. Save the folder `savegame` first if you want to keep your games.

If an installation was interrupted, start it again: it goes on, or takes everything back.

## Problems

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

#### Where are the HD graphics and the Russian language?
They are not here. The high resolution pictures are made from the artwork of the game, and the Russian texts, voices and videos come from the disc of 1C. Both belong to their owners, so only the patch itself can be shared.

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
| `HdSprites`, `SmoothFog` | New graphics and the soft fog of war |
| `SkipVideos` | Leaves out the videos |
| `CustomInput` | Own handling of mouse and keyboard |
| `TextCodePage` | Code page of the texts, `1251` for the Russian release |

## Without a window

```
Setup.exe --install <game folder> [--copy <new folder>] [--no-directplay] [--no-shortcuts]
Setup.exe --remove <game folder>
```

## Known limits

* Not tried: multiplayer, Windows 10, Linux with Wine or Proton
* Ultra-wide and 4K screens were only simulated
* While the menu of the game is open, the soft fog of war has its old edge
