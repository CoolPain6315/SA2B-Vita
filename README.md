<p align="center">
  <img src="assets/logo.png" alt="Sonic Adventure 2: Battle — PS Vita" width="540" />
</p>

<h1 align="center">Sonic Adventure 2: Battle — PS Vita</h1>

<p align="center">
  <strong>Native 960×544 • 60 FPS • No Overclock Required • Open Source</strong>
</p>

An open-source native PlayStation Vita port of **Sonic Adventure 2: Battle**, built via static binary translation and a custom Vita GXM / CRI audio runtime. Runs at native Vita resolution (`960×544`) and 60 FPS on stock clocks without requiring an overclock, with PlayStation button prompts, precompiled Vita shaders, and an optional in-game **Game Settings** menu.

> **Important:** This repository and its release builders contain **no SEGA game files or copyrighted assets**. You must supply your own legal **Steam** copy of *Sonic Adventure 2* (with the *Battle* DLC) to build the data folder for your PS Vita.

---

## Highlights

- **Native Resolution & 60 FPS** — Runs at native `960×544` and 60 FPS with no overclock required.
- **Complete Game** — Full Hero, Dark, and Last Story campaigns, cutscenes, Boss Attack, Kart Racing, and full **Chao World** (Gardens, Chao Race, Chao Karate, Kindergarten & Black Market).
- **PlayStation Vita Controls & Prompts** — Native Vita button icons and control mappings.
- **Optional Game Settings** — Customize graphics, gameplay, interface, audio, and Chao World tweaks at any time.
- **Cross-Platform Data Builder** — One-click builders for **macOS**, **Windows**, and **Linux** that convert your Steam install and pre-transcode cutscenes for smooth Vita hardware playback.

---

## Optional Tweaks in Game Settings

Open **Game Settings** from the LiveArea settings button or from inside the game to enable or adjust any of the following optional tweaks (or use **Restore Defaults** to reset all settings):

### Graphics
| Setting | Options | Description |
| --- | --- | --- |
| **Graphics Profile** | `Original` / `Optimised` / `Performance` | *Original*: default visuals. *Optimised*: subtle visual tweaks for speed. *Performance*: fewer particles and distant updates for maximum frame rate. |
| **Frame Rate** | `Unlocked` / `30 FPS` | *Unlocked*: up to 60 FPS. *30 FPS*: locked 30 FPS everywhere for even pacing while keeping normal game speed. |
| **Resolution** | `Full` / `Dynamic` / `Lower` | *Full*: native `960×544`. *Dynamic*: scales to `720×408` only when GPU-bound. *Lower*: always `720×408` for maximum headroom. |

### Gameplay
| Setting | Options | Description |
| --- | --- | --- |
| **Light Dash on Triangle** | `Off` / `On` | Press **Triangle** near a trail of rings to Light Speed Dash (Sonic & Shadow), keeping the action button free for other moves. |
| **No Delayed Rail Grinding** | `Off` / `On` | Stay balanced on rails with no side-hanging delay, no unwanted speed loss, and no falling off sharp curves. |
| **Consistent Homing Bounce** | `Off` / `On` | Holding jump after a homing attack consistently gives the high bounce. |
| **Analog Stick Calibration Fix** | `Off` / `On` | Fixes the over-sensitive analog stick curve from the GameCube-era port for smoother rail grinding and precision steering. |
| **Bumper Rail Switching** | `Off` / `Default + Bumper` / `Default only` / `Bumper only` | Reliable high-speed rail switching with the analog stick and/or `L` / `R` bumpers. |
| **Shadow Homing Warp** | `Off` / `On` | Shadow vanishes in a cross of light with a fading afterimage when homing onto an enemy and reappears on impact. |
| **Warp Effect Colour** | `Green` / `Blue` / `Yellow` / `Red` | Chooses the colour of Shadow's Homing Warp light streaks and afterimage (enable *Homing Reticle* to draw effect sprites). |
| **Homing Reticle** | `Off` / `On` + Lock-on Sound + per-character colours | Displays a spinning lock-on reticle on your mid-air homing target for Sonic, Shadow, Amy, and Metal Sonic (7 selectable colours each + optional lock-on beep). |
| **Somersault Colour** | `Original` / `Blue` / `Yellow` / `Pink` / `Dark Purple` / `Green` / `Light Blue` | Per-character colour customization for the somersault flame and Flame Ring (Sonic, Shadow, Amy, Metal Sonic). |
| **Ancient Light Colour** | `Original` / `Blue` / `Red` / `Pink` / `Purple` / `Yellow` / `Green` / `Orange` | Per-character colour customization for the Ancient Light charge glow (Sonic, Shadow, Amy, Metal Sonic). |
| **Chao Walker Mech Speed** | `Off` / `On` | Gives Tails, Eggman, and Dark Chao Walker the Chao Walker's faster mech running speed and acceleration. |
| **Infinite Lives** | `Off` / `On` | Lives never run out; the life icon stays on screen without the counter. |

### Interface
| Setting | Options | Description |
| --- | --- | --- |
| **Hide Loading Screen** | `Off` / `On` / `Hybrid` | *Off*: shows Now Loading everywhere. *On*: hides Omochao tips and Now Loading. *Hybrid*: hides loading screens right before stage title cards while keeping them elsewhere. |
| **Main Menu Chao World Button** | `Off` / `On` | Adds a direct **CHAO WORLD** shortcut button to the main menu. |

### Audio
| Setting | Options | Description |
| --- | --- | --- |
| **Music Volume** | `0% – 100%` | Independent background music volume control. |
| **Sound Effects Volume** | `0% – 100%` | Independent in-game SFX volume control (cutscenes keep their own balance). |
| **Voice Volume** | `0% – 100%` | Independent character voice volume control. |

### Chao World
| Setting | Options | Description |
| --- | --- | --- |
| **Chao Race Prizes** | `Off` / `On` | Every Chao Race awards Chaos Drives and Rings when you return to the garden (capped to available garden space). |
| **Chao Karate Prizes** | `Off` / `On` | Winning a Chao Karate tournament awards Chaos Drives and Rings (+100 Rings per round won). |
| **Prizes When Losing** | `Off` / `On` | A Chao that doesn't finish first still earns a third of the prize. |
| **Prize Preview** | `Off` / `On` | Displays each race's and tournament's rewards directly on the select menus. |
| **Chaos Drive Power** | `Normal` / `x2` / `x3` | Multiplier for how much a Chaos Drive raises its stat. |
| **Lucky Chaos Drives** | `Off` / `On` | Gives a 25% chance for a Chao to leave its Chaos Drive behind to be reused. |
| **Magnetic Chaos Drives** | `Off` / `On` | Chaos Drives dropped by enemies fly straight toward your character. |
| **Immortal Chao** | `Off` / `On` | Chao never die of old age or reincarnate, staying at their current life stage. |
| **Chao World HUD** | `Off` / `On` | Shows your Ring total while inside Chao World. |

---

## Installation

> **No precompiled `.vpk` is distributed.** Because `eboot.bin` statically links code translated from the original game executable, you must build the `.vpk` locally from your own Steam copy of `sonic2app.exe` using [BUILD.md](BUILD.md).

1. **Build the `.vpk` from your own Steam `sonic2app.exe`:**
   - Follow [BUILD.md](BUILD.md) to lift your unpacked Steam `sonic2app.exe` with Remill and compile `sa2v_game.vpk` with VitaSDK & CMake.
2. **Download the Data Builder from [Releases](../../releases):**
   - Grab the **SA2B-Vita Builder** archive for your OS (**Mac**, **Windows**, or **Linux**).
3. **Build the PS Vita data folder from your Steam copy:**
   - Extract the builder archive (keep `SA2V-ModPack-0.9.zip` in the same folder as the builder).
   - **Windows:** Double-click `SA2V Builder (Windows).exe` *(if SmartScreen prompts, click More info → Run anyway)*.
   - **macOS:** Right-click `Start on Mac.command` → **Open** → **Open**.
   - **Linux:** Run `./Start on Linux.sh` *(requires `python3` and `ffmpeg` on `PATH`)*.
   - Point the builder at your Steam `Sonic Adventure 2` folder when prompted.
   - Answer `Y` for a fresh install (or `N` when updating an existing install so your saves/config are untouched).
4. **Copy data & install on your PS Vita:**
   - Copy the generated `sa2v` folder from `OUTPUT - copy this sa2v folder to ux0-data` onto your Vita at `ux0:data/sa2v/` (so `ux0:data/sa2v/sonic2app.exe` exists).
   - Copy your compiled `.vpk` to your PS Vita, install it with **VitaShell**, and launch **Sonic Adventure 2: Battle** from the LiveArea!

---

## Building from Source

Full instructions for setting up the Remill 5.0.7 Docker lifter, translating your own Steam `sonic2app.exe`, and compiling `eboot.bin` / `.vpk` with VitaSDK & CMake are documented in [BUILD.md](BUILD.md).

---

## Reporting Issues

Please open a [GitHub Issue](../../issues) with:
- Your Vita model (1000/2000) and any enabled Game Settings toggles
- Stage/area and steps to reproduce
- Any screenshots or `.psp2dmp` crash dumps from `ux0:data/`

---

## License & Third-Party Notices

This project is licensed under the **GNU General Public License v3.0 (`GPL-3.0-only`)** — see [LICENSE](LICENSE).

Portions of the runtime (`runtime/crt/opensa2/`) and post-lift x87 IR passes (`research/OpenSA2/tools/`) are derived from **[OpenSA2](research/OpenSA2/NOTICE)** (`Copyright (C) 2026 kittycache`, `GPL-3.0-only`). Full attribution for OpenSA2 and third-party components (`pl_mpeg`, DejaVu/Bitstream Vera Fonts, Wine/Unicode/CLDR locale tables, Remill, and FFmpeg) is provided in [NOTICE](NOTICE) and [research/OpenSA2/THIRD_PARTY_NOTICES.md](research/OpenSA2/THIRD_PARTY_NOTICES.md).

---

## Legal Disclaimer

*Sonic Adventure 2* and *Sonic Adventure 2: Battle* are trademarks and © SEGA. This project is an unofficial, non-commercial fan port and is not affiliated with or endorsed by SEGA or Sony Interactive Entertainment. No original game assets, textures, or audio files are distributed in this repository.
