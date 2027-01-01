# CatCursor Native (Ultra-Lightweight Windows, macOS & Ubuntu Desktop Pet & Animated Cat Cursor)

[简体中文](README.md) | **English**

> Ultra-lightweight (~3–4 MB RAM on Windows / ~10 MB on macOS Retina, 0 MiB VRAM) native C++20 desktop pet & animated cat cursor for Windows, macOS and Ubuntu — zero .NET, zero WebView2, zero Electron.

> 🐧 This repository is a fork of [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native) that adds an **Ubuntu / Linux version** to the original Windows / macOS app. Maintained by [dada-yying](https://github.com/dada-yying).

Inspired by [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor) (MIT License), **CatCursor Native** is a complete ground-up rewrite in **pure C++20 + Win32 / Cocoa APIs** with a custom analytic anti-aliased 2D vector rasterizer — completely removing .NET 8, WPF, WebView2 (Chromium), and Electron.

📦 **Downloads**: Get the file for your platform from [**Releases**](https://github.com/dada-yying/CatCursor-Native/releases/latest). On Windows / macOS, unzip and double-click to run; on Ubuntu, install the `.deb`:
- **Windows (x64)**: `CatCursor-Windows-x64.zip` (includes `CatCursor.exe` and `恢复系统指针.bat`)
- **macOS Universal (Intel & Apple Silicon)**: `CatCursor-macOS-Universal.zip` (single `CatCursor.app` bundle for macOS 12+, running natively on both Intel and M1/M2/M3/M4 Macs with zero Rosetta translation)
- **Ubuntu / Linux (x64)**: `catcursor_*_amd64.deb` (recommended, Ubuntu 22.04+) or the portable `CatCursor-Linux-amd64.tar.gz` — see [Ubuntu / Linux](#ubuntu--linux)

> 🍎 **First Launch on macOS**: Because the app is ad-hoc signed rather than notarized with a paid Apple Developer ID, run this once in Terminal if macOS Gatekeeper blocks the downloaded app:
> ```bash
> xattr -dr com.apple.quarantine CatCursor.app
> ```

---

## Architecture & Performance Comparison

Windows and macOS share the exact same **pure C++20 software rendering pipeline and 22-clip state machine** (`canvas2d.h`, `cat_pose.h`, `cat_clips.h`, `cat_rig.h`, `cat_controller.h`, `yarn.h`, `laser.h`, `hotkey.h`, `cursor_shape.h`):

| Metric | Original (C# WPF + WebView2) | CatCursor Native · Windows (Win32) | CatCursor Native · macOS Universal (Cocoa) |
| --- | --- | --- | --- |
| **Memory Footprint** | ~200–350 MB (Chromium + .NET) | **~3.5–4.5 MB** (main) + **~0.15 MB** (guard) | **~10 MB** (`physFootprint` at 2x Retina) |
| **Dedicated GPU (VRAM)** | ~80–180 MB | **0 MiB** (pure CPU raster; no D3D/Vulkan/GL) | **0 MiB** (no Metal/WebKit; never wakes dGPU) |
| **Window Composition** | Full-screen overlay (3840×2160) | Tiny click-through layered sprite (240×240 DIP) | Tiny click-through floating `NSPanel` (2x Retina) |
| **System Disk Writes** | ~100+ MB (WebView2 cache) | **0 bytes** (portable config beside exe) | **0 bytes** (portable config beside `.app`) |
| **Frame Time** | Depends on WebView2 | **~1.8 ms/frame** (4K 150% DPI; 30 Hz calm) | **~4.2 ms/frame** (2x Retina; up to 120 Hz ProMotion / 30 Hz calm) |
| **Package Size** | ~65 MB+ (+ WebView2 runtime) | **~450 KB** ZIP (portable) | **~670 KB** ZIP (single Intel + Apple Silicon bundle) |

---

## Quick Start & Tray / Menu Bar

1. **Windows**: Unzip `CatCursor-Windows-x64.zip` and double-click `CatCursor.exe`. A minimalist cat icon appears in the system tray (double-click to pause/resume, right-click for the menu).
2. **macOS**: Unzip `CatCursor-macOS-Universal.zip` and double-click `CatCursor.app` (or move it to `/Applications`). A template cat icon appears in the top menu bar — works out of the box with **zero extra macOS permissions required**.
3. **Ubuntu**: Install the `.deb`, then open **CatCursor** from the app grid. See [Ubuntu / Linux](#ubuntu--linux).
4. **Tray / Menu Bar Settings** (compact 9-row main menu with clean 2-level cascades: native Windows 11 DWM Acrylic flyout with Win10/7 frosted fallback; native macOS `NSStatusBar` `NSMenu`; releases buffers on close for **0 MiB VRAM**):
   - **Cat Coat (submenu)**: **Black / Orange / Calico / Jianzhou** (default: Calico).
   - **Cat Size (submenu)**: **Small / Medium / Large**.
   - **Opacity (submenu)**: Continuous **20%–100% live-preview slider** + `Reset to 100%` action, acting as a global ceiling for both the cat and yarn ball (automatically persisted).
   - **Cursor Style (submenu)**: `Catnip Wand` (elastic green wand, default) / `Red Laser Dot` / `Black Dot` (minimal sticker dot) / `Native Cursor` (keeps system cursor; automatically shows matching sticker resize arrows on window borders).
   - **Behavior & Follow (grouped submenu)**:
     - **Follow Speed**: Continuous **`0.5×–3.0×`** live slider + `Reset to 1.0×` and `Classic` (tight instant-leash tracking; may jump on sharp flicks). Applies immediately without changing OS pointer speed or frame rate cap.
     - **Drag Yarn Ball**: `Hide on File Drag` (default — hides the yarn ball during Explorer/Finder/desktop file drags while keeping the cursor visible and showing a cute front-paw push pose) / `Always Show` / `Off (Push Pose Only)` (no yarn ball on any drag, `Stretch` push animation only).
   - **Settings (grouped submenu)**:
     - **Frame Rate Cap**: `Auto (Adaptive)` (up to 120 Hz with CPU headroom) / `60 FPS` / `30 FPS`.
     - **Auto-Pause in Fullscreen** (default on): Automatically hides the cat, restores the system cursor, and pauses high-rate polling (0% CPU) during fullscreen games or fullscreen video players (on macOS, fullscreen browsers/IDEs keep showing the cat normally).
     - **Playful Animations** (default on): Enables all zero-overhead easter-egg animations (loading spinner, triple-click/wake meow, pounce butt-wiggle, big stretch, screen-edge upright wall stretch, head shake, paw grooming & tail chase, Copy note carry / Paste toss, taskbar/Dock edge perch, head-boop startle).
     - **Pink Paw Pads** (default on): Displays coat-matched 3D pink paw pads when lifting paws, swatting, or rolling belly-up; toggle off anytime for minimalist solid paws.
     - **Walking Pawprints** (default off): Leaves delicate translucent pink blossom pawprints on the desktop at each real footstep touchdown and softly fades them out (zero overhead when off).
     - **Auto-Fade on Text Select** (default on): Gently fades the cat to ~49% over I-beam text areas, **spreadsheet cell crosshairs (WPS, Excel, Numbers, LibreOffice Calc)**, and custom app-drawn text cursors; **~31% while actively typing (zero keyboard hook, compatible with Windows "Hide pointer while typing")**; ~23% while drag-selecting text or spreadsheet cells (hiding the yarn ball); and dynamically **yields behind IME candidate bars** (macOS Apple Pinyin/SCIM, Sogou, WeType, Squirrel; Windows Sogou, WeType, Weasel, iFlyIME, QQ/Baidu, TSF) while fading to ~12% on overlap.
     - **Hide from Screen Capture** (default off): Uses Windows `WDA_EXCLUDEFROMCAPTURE` / macOS `NSWindowSharingNone` so the cat, yarn ball, and menu stay visible to your eyes but invisible in screenshots, OBS recordings, and screen sharing.
     - **Launch at Startup / Login** (default off): Registers a per-user entry (`HKCU\...\CurrentVersion\Run\CatCursor` on Windows; `~/Library/LaunchAgents/com.catcursor.native.plist` on macOS) and cleans it up when toggled off.
     - **Language / 语言**: `Auto (System)` (Simplified Chinese on Chinese OS, English on all others) / `简体中文` / `English`.
     - **Check for Updates**: Displays the current version and checks [this repository's Releases](https://github.com/dada-yying/CatCursor-Native/releases) on demand with zero background network activity or idle memory overhead.
     - **GitHub Repository**: Opens the project's GitHub repository in your browser.
   - **Bottom Actions**: **Pause Cat / Resume Cat** (shows active shortcut on the right when enabled), **Pause Shortcut** submenu (off by default — toggle, native frosted/Acrylic custom key recorder, and reset to default; zero keyboard hooks, zero macOS permissions, Windows IME-friendly), and **Exit / Quit**.
5. **Portable Persistence**: Settings are saved atomically (`.tmp` + flush + replace) to `preferences.txt` beside the app, with an automatic OS-native fallback (`HKCU\Software\CatCursor` on Windows / `NSUserDefaults` on macOS) so preferences persist even from read-only folders.

---

### Interactions

| Action | Cat Behavior |
| --- | --- |
| Move mouse | Cat chases the wand (walks nearby, sprints when far); sits, lies down, and naps (`Zzz`) when idle, automatically parking sideways near the top screen edge so it doesn't cover the cursor |
| Left / Right / Middle click | Swats the wand tip with left paw, right paw, or both paws (with comic impact lines) |
| Left-drag on empty space | Wand hides while the cat pushes a 3D rolling yarn ball (rolls away with inertia on release); file drags or "Push Pose Only" keep the cursor visible with a `Stretch` push animation |
| Scroll wheel | Curls into a ball and rolls forward/backward |
| Resize a window border | Shows matching centered sticker resize arrows while the cat braces both paws and helps tug |
| Fast shake or circle swirl | Spins in the matching CW/CCW direction, gets dizzy with swirling eyes and orbiting stars, and tumbles |
| Gentle back-and-forth petting | Purrs in a happy 360° circle with floating hearts |
| Rapid triple-click / wake-up | Opens mouth with tiny fangs and a hand-drawn `MEOW!` comic bubble |
| Flick far away from rest | Crouches low, wiggles its rump in anticipation, then dashes across the screen |
| Idle sitting / waking / after sprint | Occasionally grooms its paw, chases its tail, stretches after waking, or shakes out its fur |
| Copy / Paste (`Ctrl/Cmd+C` / `V`) | Hops happily carrying a tiny sticker note in its mouth on copy, and shoves it forward on paste (zero keyboard hook); sits with a head spinner when the OS cursor is busy |
| Rest near taskbar / Dock, or brisk head poke | Perches along the taskbar/Dock swinging its tail; a brisk poke right onto an awake resting cat's head triggers a quick startle hop and arched-back hiss |
| Hover tray / Open menu bar | Shows live frame rate and worst frame time (`fps ... worstMs ...`) |

---

## Cursor Safety & Recovery

- **Windows**: System cursors are replaced in-memory for the current session only — **no Windows cursor registry keys are modified**. Exiting or pausing restores native cursors automatically, backed by a tiny crash-recovery guard (`CatCursor.exe --guard`, ~0.15 MB RAM, 0% CPU). If both processes are force-killed, double-click `恢复系统指针.bat` or run `.\CatCursor.exe --restore`.
- **macOS**: System cursors are hidden in-memory without touching any OS files, paired with an O(1) `CGCursorIsVisible()` self-healing watchdog. macOS WindowServer automatically restores the system cursor on normal or unexpected exit, or you can run `./CatCursor.app/Contents/MacOS/CatCursor --restore`.

---

## Ubuntu / Linux

Download `catcursor_*_amd64.deb` from [Releases](https://github.com/dada-yying/CatCursor-Native/releases/latest) (Ubuntu 22.04 or newer, x64), then run this in the download folder:

```bash
sudo apt install ./catcursor_*_amd64.deb
```

Open **CatCursor** from the app grid or run `catcursor`. A cat icon appears in the top bar; click it for the menu.

Without root access, unpack `CatCursor-Linux-amd64.tar.gz` and run `./install.sh` from it (`./install.sh --uninstall` removes it).

**Updating**: quit CatCursor from the tray menu, then install the new `.deb` with the same command. On Wayland, log out and back in once afterwards so GNOME loads the new extension.

| Session | Support |
| --- | --- |
| **GNOME on Wayland** (default on Ubuntu 24.04 / 26.04) | Supported. Wayland hides the global pointer from ordinary apps, so the package ships a tiny GNOME extension, `CatCursor Bridge`. **Log out and back in once after installing**; CatCursor then enables it automatically. Requires GNOME 45+ |
| **GNOME on Xorg** ("Ubuntu on Xorg" on the login screen) | Fully supported, no extension needed. Use this on Ubuntu 22.04 |
| Other X11 desktops (XFCE, KDE X11, ...) | Uses standard X11 interfaces, not individually tested; the tray icon needs StatusNotifierItem support |
| Other Wayland desktops (KDE, Sway, ...) | Global following is not supported |

Differences from Windows / macOS:

- Opacity and follow speed are preset steps (the Linux tray protocol has no slider).
- No "Hide from Screen Capture" (no such X11 / Wayland interface), no IME candidate-bar yielding and no fading over spreadsheet cell cursors.
- Not available on Wayland: scroll-wheel rolls, auto-fade while typing (fading over text and while selecting text does work), the paste animation, the window-resize tug-of-war and the busy spinner (the compositor does not expose that information).

Handy commands: `catcursor --toggle` (pause/resume, bindable to a shortcut), `catcursor --quit`, `CATCURSOR_SCALE=1.5 catcursor` (force a scale).
Settings live in `~/.config/catcursor/preferences.txt`; an existing `preferences.txt` beside the binary takes precedence.
If the app exits or crashes, the X server / GNOME extension restores the system cursor automatically. Uninstall with `sudo apt remove catcursor`.

---

## Building & Verifying Locally

### Windows (requires Visual Studio MSVC toolchain)

All build artifacts stay inside `build\` under the project folder (zero `%TEMP%` / C: writes):

```powershell
# Build single-file native CatCursor.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Run full automated self-test (writes test.log)
.\CatCursor.exe --self-test

# Export offline pose samples & dark/light tray menu previews
.\CatCursor.exe --render-samples build\samples
.\CatCursor.exe --render-menu build\menu_preview

# Run frame-time & memory benchmark (default 4s, writes bench.log)
.\CatCursor.exe --bench 4
```

### macOS (requires Xcode Command Line Tools)

Builds, signs, and packages a single **Universal (`x86_64` + `arm64`)** `dist_mac/CatCursor.app` and `dist_mac/CatCursor-macOS-Universal.zip`:

```bash
# Compile both Intel and Apple Silicon slices, merge, sign & zip
./build_mac.sh

# Run full automated self-test
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --self-test

# Run Retina frame-time & memory benchmark (default 4s)
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --bench 4

# Export offline pose samples & elastic cursor bend sheet
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --render-samples build_mac/samples
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --render-cursors build_mac/cursors.png
```

### Ubuntu / Linux

```bash
sudo apt install g++ pkg-config libx11-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxcursor-dev libxcomposite-dev libsystemd-dev

# Build dist_linux/: .deb and portable .tar.gz
./build_linux.sh

./dist_linux/catcursor --self-test
./dist_linux/catcursor --bench 4
./dist_linux/catcursor --render-samples build_linux/samples
```

---

## License & Credits
- Materials & concept by @bitan_builds
- Architecture and interaction design inspired by [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor) (MIT License; see `LICENSE-upstream.txt`).
- The native Windows / macOS app is developed in [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native); this fork adds the Ubuntu / Linux version.
- Licensed under the [MIT License](LICENSE).
