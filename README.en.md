<p align="center">
  <img width="300" height="80" alt="RushLauncher" src="https://github.com/user-attachments/assets/60723459-9d94-48f2-b413-8f5a5d927254" />
</p>

<h2 align="center">RushLauncher — ONRUSH™ PC Port</h2>

<p align="center"><a href="README.md">Português</a> · <b>English</b></p>

<p align="center">
  <b>An unofficial PC port of ONRUSH™ (Xbox One, final version 1.80.100.100).</b><br>
  Runs the game natively on Windows x64 using Direct3D 12, from your own copy of the game.
</p>

<p align="center">
  <a href="https://github.com/defaultdotcfg/rushlauncher/releases/latest">Download</a> ·
  <a href="#quick-start">Quick Start</a> ·
  <a href="CHANGELOG.md">What's New</a> ·
  <a href="https://github.com/defaultdotcfg/rushlauncher/issues">Report a Bug</a>
</p>

> [!IMPORTANT]
> RushLauncher **does not include any game files**. To play, you must provide **your own copy** of the game package. Shaders are read and translated locally on your machine from that copy.

> [!NOTE]
> This is a **hobby project**, developed in my spare time, with **no active maintenance** and **no release schedule**: new versions will be released whenever (and if) time allows. Pull requests are welcome, but **they are unlikely to be reviewed**.

**Contents:** [What is RushLauncher?](#what-is-rushlauncher) · [Features](#features) · [Download](#download) · [Quick Start](#quick-start) · [Controls](#controls) · [Settings](#settings) · [Tips](#tips) · [FAQ & Troubleshooting](#faq--troubleshooting) · [Roadmap](#roadmap) · [For Developers](#for-developers) · [Credits](#credits) · [License](#license) · [Legal Notice](#legal-notice)

## What is RushLauncher?

RushLauncher runs the Xbox One version of the game directly on Windows, without an emulator. It replaces the console's system libraries with custom implementations and translates the Xbox GPU's (GCN) graphics calls and shaders into Direct3D 12 for PC.

The launcher handles everything: preparing the game from your copy, applying the required patch, translating the shaders, and launching the game. See [How It Works](#how-it-works).

## Features

- **Native Windows support.** The game's code runs directly on the CPU. Graphics are rendered using Direct3D 12.
- **Shaders compiled ahead of time.** On the first run, the launcher reads shaders directly from the game packages, translates them, and compiles everything in one go, with a progress bar. You don't need to launch the game to do this.
- **No duplicate game files.** Large packages (`dat\`, approximately 34 GB) remain in your original copy and are linked using directory junctions. Only about 60 MB of data is copied.
- **Final game version.** If your copy is version 1.0.64980.34, the launcher automatically applies the 1.80.100.100 patch.
- **Controller or keyboard.** Xbox controllers work out of the box. The keyboard can also be used as a controller, with configurable keys in the **Controls** tab.
- **Multiple profiles.** Multiple players can have their own saves and playtime.
- **Custom playlist.** Your own music plays instead of the game's soundtrack, at the same level, and follows the game's state (pausing during loading screens and when the game is paused). Create playlists in the **Playlist** tab. In-game, go to **Settings > Playlist** to switch between the original soundtrack, your playlist or Spotify, choose the playback order, and select which tracks to play.
- **Spotify (experimental).** In the **Playlist** tab, **Use Spotify** makes the Spotify app open on your PC play instead of the soundtrack; the game plays, pauses and skips tracks, with no sign-in in the launcher.
- **Photo mode.** Press **F12** to capture screenshots without the HUD, in PNG or JPG format. The **Photos** tab provides access to your gallery.
- **Automatic updates.** The launcher checks GitHub for new releases and updates itself automatically, preserving your settings, saves, and shaders.
- **Discord Rich Presence**, support for the game's text and voice languages, and a launcher interface available in Portuguese, English, and Spanish.

## Download

| Platform | How to get it | Tested on |
|---|---|---|
| Windows 10/11 x64 | Download the `rushlauncher-vX.Y.Z.zip` archive from the [latest release](https://github.com/defaultdotcfg/rushlauncher/releases/latest) | Windows 11, Ryzen 7 5700, RTX 3060 12 GB |

To verify the downloaded archive, compare its SHA-256 hash with the one listed next to the file on the release page:

```powershell
Get-FileHash .\rushlauncher-vX.Y.Z.zip -Algorithm SHA256
```

See the [CHANGELOG](CHANGELOG.md) for details about each release.

### System Requirements

- Windows 10 or 11, 64-bit.
- A GPU supporting Direct3D 12 (feature level 12_0) with up-to-date drivers.
- Your own copy of the game: the extracted ONRUSH Xbox One game package (the folder containing `Mount\` and `EmbeddedXvd\`). If your copy is version 1.0.64980.34, you will also need the 1.80.100.100 update package.
- Storage: approximately 36 GB for the prepared game, including the patch and translated shaders.

## Quick Start

1. Extract the ZIP archive to any folder.
2. Launch `RushLauncher.exe` and select the folder containing your game copy (the extracted package with `Mount\` and `EmbeddedXvd\`).
3. If your copy isn't already on the final version, the launcher will ask you to select the 1.80.100.100 update folder and apply the patch. New packages are **moved** from the update folder into your game copy. If both folders are on the same drive, this is instantaneous and requires no additional storage.
4. The launcher prepares the game in its own directory: it copies the executable and smaller files, links `dat\` and `EmbeddedXvd\` to your original copy, and creates `onrush-pc.exe`. Your original game copy remains untouched.
5. Click **PLAY**. The first time, a **Preparing shaders** screen will appear. The launcher reads the shaders from the game packages, translates and compiles them, and only then starts the game. This takes a few minutes (approximately 3 minutes on an 8-core, 16-thread CPU, plus package reading time) and normally only happens once. It will run again only if the game packages change or a new translator version is required.
6. The **Skip** button launches the game immediately. Any unfinished preparation will be completed the next time you click **PLAY**.

You can also prepare the game without opening the interface using the command line:

```powershell
RushLauncher.exe -setup "D:\path\to\package"
```

### Updating

The launcher checks for updates on startup and through the **Check for Updates** button. If you accept an update, it downloads the ZIP archive, verifies its SHA-256 hash, closes itself, installs the update, and restarts.

Your settings, profiles, saves, photos, shaders, and game files are preserved.

To update manually, simply extract the new ZIP archive over the existing launcher folder.

## Controls

Xbox controllers (XInput) work out of the box.

The keyboard also works as an Xbox controller, alongside a physical controller. Keyboard input is only registered while the game window is focused.

### Default Keyboard Mapping

| In-game Action | Controller Button | Key 1 | Key 2 |
|---|---|---|---|
| Accelerate | RT | W | ↑ |
| Brake / Reverse | LT | S | ↓ |
| Steer left / right | Left Stick | A / D | ← / → |
| Navigate menus (up / down) | Left Stick | W / S | ↑ / ↓ |
| Taunts | D-pad ↑ / ↓ / ← / → | 1 / 2 / 3 / 4 | — |
| Confirm | A | Enter | Space |
| Back | B | Esc | Backspace |
| — | X | X | — |
| — | Y | Y | — |
| — | LB / RB | Q / E | — |
| — | View | Tab | — |
| Pause | Menu | F1 | — |
| — | L3 / R3 (stick clicks) | No key assigned | — |
| — | Right Stick (← → ↑ ↓) | J / L / I / K | — |

W and S are intentionally assigned to two different actions: they accelerate and brake during races, but also navigate menus.

The D-pad has its own dedicated keys because it opens the taunt menu during races.

### Changing Key Bindings

In the launcher's **Controls** tab:

1. Select the action you want to rebind from the list.
2. Click **Change Key 1** or **Change Key 2** (or double-click the row), then press the new key. Click **Cancel** to abort.
3. **Clear Action Keys** removes all key bindings for that action. **Restore Defaults** resets everything to the mappings listed above.

Each action supports two key bindings, and the same key can be assigned to multiple actions.

Changes are saved immediately to `onrush.ini` (in the `[Keyboard]` section) and take effect the next time you click **PLAY**.

F11 and F12 cannot be assigned because they are reserved for in-game shortcuts.

### Shortcuts

| Shortcut | Action |
|---|---|
| **F12** | Takes a screenshot without the HUD (saved in the `photos\` folder) |
| **F11** | Saves the next 12 frames as BMP images (useful for reporting visual glitches) |
| **Alt+Enter** | Switches between windowed mode and borderless fullscreen |
| **Alt+F4** | Closes the game |

## Settings

<details>
<summary>Launcher Options (<b>Settings</b> tab)</summary>

| Option | Available Choices | Default |
|---|---|---|
| Resolution | 1280 × 720, 1920 × 1080, 2560 × 1440, 3840 × 2160 | 1920 × 1080 |
| Display Mode | Borderless, Windowed, Fullscreen | Borderless |
| Vertical Sync (VSync) | Enabled or disabled | Enabled |
| Text Language | Automatic (system language) or any supported in-game language | Automatic |
| Voice Language | Same as text or any supported in-game language | Same as text |
| Skip Intro | Skips the legal screen and logos | Disabled |
| Photo Mode Image Format (F12) | PNG (higher quality) or JPG (smaller files) | PNG |
| Discord Rich Presence | Shows that you're playing ONRUSH | Enabled |
| Game Folder / Save Folder | Any folder | Launcher folder |
| Launcher Language | Português, English, Español | Português |
| Launcher Theme | Dark or Light (applies immediately) | Dark |
| Minimize Launcher While Playing | Minimizes the launcher when the game starts and restores it when the game closes | Disabled |

| Advanced Option | Description |
|---|---|
| Direct3D 12 Debug Layer | Helps diagnose graphics issues (may reduce performance) |
| Debug Mode | Full logging and BMP frame captures for reporting issues | |

The **Profiles** tab lets you create, rename, and delete profiles (the profile name is used as the player name).

Each profile has two toggles that are applied only while the game is running and do not modify the save file:

- **Unlock Cosmetics**
- **Unlock Everything (Cosmetics and Events)**

</details>

## Tips

- Let the initial shader preparation finish. Using **Skip** launches the game sooner, but some visual effects may be missing until the next time you click **PLAY**.
- Keep your game copy on the same drive as the launcher. This makes junction creation and patching much faster.
- After updating your graphics drivers, the first launch rebuilds the pipeline cache (this takes a few seconds).
- Borderless fullscreen is the most stable display mode. Use **Alt+Enter** to switch modes without closing the game.

## FAQ & Troubleshooting

**Does the game come bundled with the launcher?**

No. You must provide your own copy of the Xbox One game package. The project does not distribute any game files.

**Does it work with version 1.0.64980.34?**

Yes, after applying the 1.80.100.100 patch. The launcher handles this automatically if you provide the update folder.

**Will shader preparation run every time I launch the game?**

No. It runs the first time, whenever the game packages change, or when a new launcher version includes a corrected translator. Otherwise, clicking **PLAY** launches the game in about one second.

**AMD graphics card: flashing, corrupted image or crash.**

v0.4.1 fixes the flickering image at 1920x1080 and the graphics card hang during races; update and let shader preparation finish. Shadow problems are still being investigated. If something still happens, open an [issue](https://github.com/defaultdotcfg/rushlauncher/issues) with the report from **View log > Generate report**.

**Some visual elements are missing or rendered incorrectly.**

Some graphical effects are not yet translated correctly (see the [Roadmap](#roadmap)). If you encounter a visual issue, press **F11** to save 12 consecutive frames.

| File | Location (Launcher Folder) |
|---|---|
| Launcher log | `onrush_launcher.log` |
| Game and graphics bridge log | `onrush_d3d12_x.log` (previous session: `*.prev.log`) |
| Settings | `onrush.ini` |
| Saves | `save\<player>\` (or your selected save folder) |
| Photos | `photos\` |
| Translated shaders | `shaders\translated\` |

### Reporting a Bug

1. Enable **Debug Mode** in the advanced settings and reproduce the issue.
2. If the problem is graphical, press **F11** when it occurs.
3. Open an [issue](https://github.com/defaultdotcfg/rushlauncher/issues) and include a description of what happened, the `onrush_launcher.log` and `onrush_d3d12_x.log` files, any `frame_*_backbuffer.bmp` captures, and your GPU model.

## Roadmap

- Fix visual effects that are still missing or incorrectly rendered (particles, Rush aura, water effects).
- Improve performance and shader preparation times.

No release dates are planned. New versions will be released when they're ready.

## For Developers

### How It Works

| Directory | Contents |
|---|---|
| `src/launcher` | `RushLauncher.exe`: prepares the game, applies patches, extracts and translates shaders, manages profiles, photos, settings, Discord integration, and automatic updates |
| `src/d3d12_x` | D3D12.X (Xbox) → PC D3D12 graphics bridge: PSOs, descriptors, shader translation, ESRAM, photo mode, and music |
| `src/kernelx`, `src/combase`, `src/EtwPlus`, `src/MMDevAPI` | Custom implementations of the console's system libraries |
| `scripts/translator` | GCN → HLSL translator (`gcn2hlsl.py`), tessellation bypass, and DXC compilation; `translate_all.py` is the entry point |
| `scripts/build_translator.ps1` | Packages the translator as `translator\launcher-translator.exe` using PyInstaller and the DXC included with the Windows SDK |
| `scripts/build.ps1` | Builds everything into `bin\` |
| `scripts/fetch_upscalers.ps1` | Downloads fixed, hash-verified versions of the AMD FidelityFX SDK (FSR 3.1/4) and NVIDIA DLSS SDK into `deps\upscalers\`; automatically called by `build.ps1` |
| `src/rl_dlss` | `rl_dlss.dll`: DLSS is kept in a separate module because NVIDIA's SDK is not open source (see `THIRD_PARTY.md`) |
| `scripts/stage.ps1` | Builds the playable directory by combining your game copy with the required binaries |

Shader preparation consists of three stages:

1. **Extraction.** The launcher reads the `dat\*.dat` packages (LZ4 streams) and extracts each shader (VS, PS, CS, and tessellation pairs) into `shaders\`, using the same names expected by the graphics bridge.
2. **Translation.** The translator converts GCN shader microcode into HLSL and compiles it into DXIL using DXC, with parallel processing.
3. **Pipelines.** The launcher builds the pipeline cache for your GPU.

### Building

Requirements:

- Visual Studio 2022 or newer, with **Desktop development with C++** installed.
- Windows SDK 10.0.22621 or newer.
- **Python 3.10+** with `pyinstaller`, required to package the translator.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1             # generates bin\
powershell -ExecutionPolicy Bypass -File scripts\build_translator.ps1  # generates bin\translator\ (Python + PyInstaller)

# Optional: without the launcher, stage dist_game\ from your game copy
powershell -ExecutionPolicy Bypass -File scripts\stage.ps1 -GameRoot "D:\path\to\package"
```

To translate shaders without using the launcher (requires Python and the Windows SDK):

```powershell
python scripts\translator\translate_all.py <game folder>
```

### Diagnostic Environment Variables

| Variable | Effect |
|---|---|
| `ONRUSH_SKIP_INTRO=1` | Skips the legal screen and logos |
| `ONRUSH_NO_AUDIO=1` | Runs without audio |
| `ONRUSH_VERBOSE_LOG=1` | Enables full logging (no per-message line limit) |
| `ONRUSH_FRAME_DUMPS=1` | Periodically captures `frame_*_backbuffer.bmp` |
| `ONRUSH_NO_TESS_BYPASS=1` | Disables the tessellation bypass |
| `ONRUSH_SKIP_DRAW_PS=h1,h2` | Skips draw calls based on PS/VS hashes |
| `HLSLC_DXC_EXE=1` | Makes the translator use `dxc.exe` instead of the in-process DXC |

## Credits

| Project | Used For | License |
|---|---|---|
| [WinDurango](https://github.com/WinDurango/WinDurango) | Base for `src/d3d12_x` and `src/MMDevAPI` | LGPL-3.0 |
| SlimEra (XWine1) | Base for `src/kernelx`, `src/combase`, and `src/EtwPlus` | MIT |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | Compiles translated shaders (included in the ZIP under `translator\`) | NCSA + MIT; `dxil.dll` is covered by the Microsoft license distributed with DXC |
| [Python](https://www.python.org) and [PyInstaller](https://pyinstaller.org) | Run the packaged translator | PSF; GPL bootloader exception |

Thanks to **Daemon**, **fabioap-cpu** and **Radec** for testing on AMD cards and for the logs that helped track down the problems.

License texts are located in `licenses\` and, in the ZIP archive, in `translator\licenses\`.

See [THIRD_PARTY.md](THIRD_PARTY.md) for more details.

## License

Distributed under the **GPL-3.0** license (`LICENSE`), compatible with the third-party code listed above.

## Legal Notice

ONRUSH is a registered trademark of Codemasters and Electronic Arts. Xbox and Direct3D are trademarks of Microsoft.

This project is not affiliated with, sponsored by, or endorsed by any of these companies.

No Xbox One game files or system software files are included. The source code contains only what is necessary for interoperability (function and structure layouts, mappings, and shader hashes).

## Notes

The port is currently being developed and tested on the following hardware:

- Ryzen 7 5700
- NVIDIA RTX 3060 (12 GB)
- 40 GB RAM (DDR4)

Further performance optimizations and improvements to shader compilation are expected in future releases.
