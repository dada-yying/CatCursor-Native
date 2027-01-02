# CatCursor for Ubuntu

[简体中文](README.md) | **English**

A desktop cat that chases your mouse. The system cursor becomes a catnip wand; the cat runs after it, pounces, plays with a yarn ball and falls asleep when you stop. Written in native C++20 without Electron, GTK or Qt; it uses about 10 MB of RAM and no video memory.

> This repository is a fork of [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native) that **maintains and releases the Ubuntu / Linux version only**.
> **The Windows and macOS versions are maintained by the original author**: get them from the [original repository](https://github.com/Nemo-TuTu/CatCursor-Native/releases/latest).

---

## Install

Requires Ubuntu 22.04 or newer (x64). Download `catcursor_*_amd64.deb` from [Releases](https://github.com/dada-yying/CatCursor-Native/releases/latest), then run this in the download folder:

```bash
sudo apt install ./catcursor_*_amd64.deb
```

Open **CatCursor** from the app grid or run `catcursor`. A cat icon appears in the top bar; click it for the menu.

**On Wayland (the Ubuntu default), log out and back in once after the first install** so GNOME loads the bundled extension.

- **Without root access**: unpack `CatCursor-Linux-amd64.tar.gz` and run `./install.sh` from it; `./install.sh --uninstall` removes it.
- **Updating**: choose **Settings → Check for and Install Updates** in the menu. It downloads and verifies the latest version, your system asks for your password, and the cat restarts by itself; no need to log out. Installing the new `.deb` with the same command works too. Versions up to 1.3.x do not have this yet and need one manual update.
- **Uninstalling**: `sudo apt remove catcursor`

## Supported desktops

| Session | Support |
| --- | --- |
| **GNOME on Wayland** (default on Ubuntu 24.04 / 26.04) | Supported, requires GNOME 45+. Wayland hides the global pointer from ordinary apps, so the package ships a tiny GNOME extension, `CatCursor Bridge`, which CatCursor enables automatically |
| **GNOME on Xorg** ("Ubuntu on Xorg" on the login screen) | Most complete, no extension needed. **Use this on Ubuntu 22.04** |
| Other X11 desktops (XFCE, KDE X11, ...) | Uses standard X11 interfaces, not individually tested; the tray icon needs StatusNotifierItem support |
| Other Wayland desktops (KDE, Sway, ...) | Not supported |

Not available on Wayland: scroll-wheel rolls, fading while typing and the paste animation. The compositor does not expose that information to ordinary apps.

## Interactions

| Action | Effect |
| --- | --- |
| Move the mouse | The cat follows the wand and sprints when it is far away; it sits, lies down and sleeps when you stop |
| Left / right / middle click | Swats with the left paw / right paw / both paws |
| Left-drag on an empty area | Pushes a yarn ball, which rolls away on release |
| Drag a file | Puts the ball away and pushes the file with both paws |
| Select text | The cat fades so the text stays readable |
| Shake or circle the mouse | Spins along and gets dizzy |
| Stroke gently back and forth | Purrs with little hearts |
| Triple click | Shows a `MEOW!` bubble |
| Copy | Picks up a tiny note |
| Scroll the wheel (X11 only) | Curls up and rolls |
| Drag a window border | Joins in with a tug-of-war |
| Hold the left button still | The cat nuzzles the pointer and purrs until you let go |
| Rest the wand / laser dot / black dot | Now and then the cat swats it twice: the feather swings; the dot cannot be caught, which puzzles the cat |
| Leave it alone | The cat keeps itself busy: yawns, scratches, waves, makes biscuits, rolls belly up, dances, chases a butterfly; after about 40 seconds it sleeps, dreams of fish and sometimes gets up to play. Over text it only does the quiet ones |

To see one right away, use **Play with the Cat** in the menu: feed a dried fish, release a butterfly, belly up, wave, dance, make biscuits. Move the pointer where you want it and stop; the cat starts once it sits. If you move early on, it waits and starts over when you stop again.

### Roaming

Tick **Roaming** in the menu and the cat stops following the pointer and lives on your desktop:

| Situation | What the cat does |
| --- | --- |
| Left alone | Strolls, dashes about, plays with a yarn ball, hunts a butterfly, and in between rests, plays its small acts and naps |
| There are windows | Sits on top of them. It rides along when you drag the window and drops when the window is closed, minimised or maximised |
| It feels like company | Walks over, follows the pointer for a while and leaves again; meanwhile everything works as usual |
| You click it or move the pointer next to it | A click always brings it over; moving the pointer mostly does, but sometimes it runs off to tease you |
| **Play with the Cat → Call the Cat** | Runs to the pointer at once |
| It sits on the text you read | Steps aside |

Clicks elsewhere, drags and the wheel do not disturb it. It stays on the screen it is on until it visits you on another one. A window needs some space above it for the cat to sit there.

### Play with the little mouse

Choose **Little Mouse** under **Cursor Style** and the pointer becomes a mouse; the tip of its nose is where you click, and it handles like an ordinary arrow:

| Action | Effect |
| --- | --- |
| Move the pointer | The mouse runs with the cat behind it |
| Stop | The cat swats it twice, then pins it down with both paws while it wriggles |
| Move while it is pinned | The mouse escapes and the chase goes on |
| Keep still while it is pinned | The cat lets go and they make friends |
| Click | The cat flattens the mouse with one paw |
| Leave it alone | The cat falls asleep, and so does the mouse |

The cat leaves the mouse alone while you are over text, selecting, typing (detected on X11 only) or dragging. With **Playful Animations** off, the mouse is just a pointer.

## Menu

- **Cat Coat**: Black / Orange / Calico (default) / Jianzhou
- **Cat Size** and **Opacity** (20%–100%)
- **Cursor Style**: Catnip Wand (default) / Little Mouse / Red Laser Dot / Black Dot / Native Cursor
  - Except with the native cursor, the pointer changes with its purpose: a text bar over text and input fields, double arrows for resizing windows and panes, a four-way arrow for moving, a prohibition sign where something is not allowed and a crosshair for precise selection, in the colour of the chosen style
- **Roaming**: the cat goes its own way instead of following the pointer (off by default)
- **Play with the Cat**: dried fish / butterfly / belly up / wave / dance / make biscuits
- **Behavior & Follow**: follow speed 0.5×–3.0× or Classic; follow distance 0.50×–3.00×; Avoid Cursor at Rest (on by default: the cat turns aside instead of stopping on top of the pointer); the yarn ball can hide on file drags, always show, or be off
- **Settings**:
  - Frame Rate Cap: Auto (up to 120 Hz) / 60 FPS / 30 FPS
  - Auto-Pause in Fullscreen, Playful Animations, Pink Paw Pads, Walking Pawprints, Auto-Fade on Text Select, Launch at Login
  - Language: Auto / 简体中文 / English
  - Check for and Install Updates: contacts this repository's Releases only when clicked
  - GitHub Repository: opens this repository in the browser

Settings live in `~/.config/catcursor/preferences.txt`; an existing `preferences.txt` beside the binary takes precedence.

## Command line

```bash
catcursor --toggle    # pause / resume, can be bound to a shortcut
catcursor --quit      # quit
catcursor --help      # list all options
CATCURSOR_SCALE=1.5 catcursor   # force a scale
```

## Troubleshooting

- **The cat does not follow the mouse on Wayland**: you have not logged out since installing it for the first time. Log out and back in, then start CatCursor again.
- **It does not follow the mouse on Ubuntu 22.04**: GNOME 42 cannot load the bundled extension. Choose "Ubuntu on Xorg" on the login screen.
- **The cat does not fade over text**: make sure Settings → Auto-Fade on Text Select is ticked.
- **Can I lose the system cursor?** If the app exits or crashes, the X server / GNOME extension restores it automatically.

## Building from source

```bash
sudo apt install g++ pkg-config libx11-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxcursor-dev libxcomposite-dev libsystemd-dev

# Creates the .deb and the portable .tar.gz in dist_linux/
./build_linux.sh

# Self-test, benchmark, export sample poses
./dist_linux/catcursor --self-test
./dist_linux/catcursor --bench 4
./dist_linux/catcursor --render-samples build_linux/samples
```

The version is in `linux/VERSION` and the changes in [`linux/CHANGELOG.md`](linux/CHANGELOG.md). The Ubuntu code lives in `linux/` and shares the rendering engine and animation logic in `src/` with the original project. The Windows / macOS sources kept here (`src/main.cpp`, `mac/`, ...) match the original and only make it easier to sync with it; this repository neither builds nor releases them.

## License & credits

- Original project and Windows / macOS versions: [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native)
- Materials & concept by @bitan_builds
- Architecture and interaction design inspired by [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor) (MIT License; see `LICENSE-upstream.txt`)
- Licensed under the [MIT License](LICENSE)
