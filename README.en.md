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

![ONRUSH race running on PC](docs/images/race.jpg)

> [!IMPORTANT]
> RushLauncher **does not include any game files**. To play, you must provide **your own copy** of the game package. Shaders are read and translated locally on your machine from that copy.

> [!NOTE]
> This is a **hobby project**, developed in my spare time, with **no active maintenance** and **no release schedule**: new versions will be released whenever (and if) time allows. Pull requests are welcome, but **they are unlikely to be reviewed**.

**Contents:** [What is RushLauncher?](#what-is-rushlauncher) · [Features](#features) · [In Game](#in-game) · [The Launcher](#the-launcher) · [Download](#download) · [Quick Start](#quick-start) · [Controls](#controls) · [Settings](#settings) · [Tips](#tips) · [FAQ & Troubleshooting](#faq--troubleshooting) · [Roadmap](#roadmap) · [For Developers](#for-developers) · [Support the project](#support-the-project) · [Credits](#credits) · [License](#license) · [Legal Notice](#legal-notice)

## What is RushLauncher?

RushLauncher runs the Xbox One version of the game directly on Windows, without an emulator. It replaces the console's system libraries with custom implementations and translates the Xbox GPU's (GCN) graphics calls and shaders into Direct3D 12 for PC.

The launcher handles everything: preparing the game from your copy, applying the required patch, translating the shaders, and launching the game. See [How It Works](#how-it-works).

## Features

- **Native Windows support.** The game's code runs directly on the CPU. Graphics are rendered using Direct3D 12.
- **Automatic setup.** Shaders are read from the game packages, translated and compiled once, with a progress bar. The large packages (`dat\`, ~34 GB) are not duplicated, and version 1.0.64980.34 gets the 1.80.100.100 patch.
- **PC graphics options.** Quality levels from Very Low to Ultra plus the console ones, a 30 to 240 FPS limit, 16:10, 21:9 and 32:9 aspect ratios, FSR 3.1/4 and NVIDIA DLSS.
- **Controller, keyboard and mouse.** Xbox, DualSense and DualShock 4 (USB) controllers, rebindable keyboard, and mouse in menus and for the camera.
- **Play with friends.** PC-to-PC rooms, over your local network or the internet.
- **Your music.** Your own playlist or Spotify (experimental) instead of the game's soundtrack.
- **On-screen cards** for achievements and for the song that starts playing.
- **Profiles**, each with its own save, and an offline economy (experimental).
- **Photo mode** (**F12**) with a gallery in the launcher, **automatic updates**, Discord Rich Presence, and a launcher in Portuguese, English and Spanish.

## In Game

<p>
  <img src="docs/images/race-rush.jpg" width="49%" alt="Rush triggered on a dirt track">
  <img src="docs/images/race-water.jpg" width="49%" alt="Buggy driving through the water on a beach">
</p>
<p>
  <img src="docs/images/race-loop.jpg" width="49%" alt="Car coming out of a metal tunnel">
  <img src="docs/images/race-beach.jpg" width="49%" alt="Bike on a beach with other riders ahead">
</p>

![The game's main menu](docs/images/menu.jpg)

The screenshots show the game in Brazilian Portuguese; it runs in any of its languages.

### Graphics Options

**Settings > Graphics**, in the game itself and in the pause menu:

- **Graphics quality:** Very Low to Ultra, or the console settings (Xbox One, Xbox One X, PS4 and PS4 Pro).
- **Upscaler:** TAA (the original), AMD FSR 3.1 / FSR 4 or NVIDIA DLSS (RTX cards).
- **Display:** borderless, windowed or fullscreen; 16:9, 16:10, 21:9 and 32:9; V-Sync and frame rate limit.
- **Detailed settings:** internal resolution, shadows, world, vehicles, tessellation, fog, light effects and debris.

![In-game graphics options](docs/images/ingame-graphics.jpg)

The game also gains **hood** and **cockpit** cameras, **Voices and text**, **Playlist** and **Switch user** pages in its settings, and an **Exit** option in the main menu.

### Music and On-Screen Cards

- A card shows the song that starts playing, whether it comes from the licensed soundtrack, your playlist or Spotify. Unlocked achievements appear the same way.
- **Custom playlist:** build it in the **Playlist** tab. Songs play at the level of the game's soundtrack and stop during loading screens and pauses.
- **Spotify (experimental):** turn on **Use Spotify** and keep the app open on this PC. The game plays, pauses and skips tracks, with no sign-in in the launcher.
- **L3** (left stick click) or **F8** skips to the next song.

!["Now playing" card showing a soundtrack song](docs/images/now-playing.jpg)

### Playing with Friends

> **Note:** online play is **experimental**, and hosting straight through your router can be unstable: every provider and country has its own port restrictions. For most players the easiest way is **Radmin VPN** (free, no player limit): everyone joins the same Radmin network and the room shows up as a local network. Once connected to Radmin, **you do not need to turn on "Open the port on the router"**; that option is only for players who host by themselves and know their provider blocks nothing. Expect crashes and disconnections while the problems are fixed one by one.

In the launcher's **Online** tab, turn on **Play online**. In the game, the **Quick Match** card on the Play screen creates a room or joins one on your network; the host waits for the friends and starts the race. Over the internet, the host picks **Copy my IP** in the room menu and sends it to friends, who copy it and pick **Join by the copied IP** in the Quick Match menu (the host's UDP port 1337 must be open). Each player picks a team with **R3** or **F7**.

Over the internet, the host's router must forward **UDP port 1337**: tick **Open the port on the router** (UPnP) or forward it there. If the room does not work through your router, use **Radmin VPN** (or another virtual network such as ZeroTier): everyone joins the same network and the room shows up as a local one. The connection goes straight between the PCs, so players can see each other's IP address.

## The Launcher

<p>
  <img src="docs/images/launcher-settings-en.png" width="49%" alt="Settings tab with the graphics options">
  <img src="docs/images/launcher-playlist-en.png" width="49%" alt="Playlist tab">
</p>
<p>
  <img src="docs/images/launcher-controls-en.png" width="49%" alt="Controls tab">
  <img src="docs/images/launcher-profiles-en.png" width="49%" alt="Profiles tab">
</p>

It also shows whether the base game and the final update were found, and **View log > Generate report** packs the logs, settings and captures into a `.zip` for bug reports.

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
5. Click **PLAY**. The first time, a **Preparing shaders** screen will appear. The launcher reads the shaders from the game packages, translates and compiles them, and only then starts the game. This takes a few minutes and normally only happens once. It will run again only if the game packages change or a new translator version is required.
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

- **Xbox (XInput):** works out of the box.
- **DualShock 4 (PS4) over USB:** read the same way as the DualSense (not yet tested on a physical controller).
- **DualSense (PS5) over USB:** the game reads the controller without Steam Input or DS4Windows and shows the ✕ ○ □ △ buttons. In the **Controls** tab you can lock the icons (Xbox or PlayStation) and choose how the controller is read.
- **Mouse:** in menus, hovering selects, left click confirms, right click goes back and the wheel scrolls. During races it turns the camera.
- **Keyboard:** works as an Xbox controller, alongside a physical one, and is only read while the game window is focused.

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
| Change camera (RB) | LB / RB | Q / E | — |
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
| **F8** or **L3** | Next song (playlist or Spotify) |
| **F7** or **R3** | Change team in the online room |
| **F12** | Takes a screenshot without the HUD (saved in the `fotos\` folder) |
| **F11** | Saves the next 12 frames as BMP images in the `capturas` folder (useful for reporting visual glitches; delete them from the launcher with **Show log** › **Delete captures**) |
| **Alt+Enter** | Switches between windowed mode and borderless fullscreen |
| **Alt+F4** | Closes the game |

## Settings

<details>
<summary>Launcher Options (<b>Settings</b> tab)</summary>

| Option | Available Choices | Default |
|---|---|---|
| Display Mode | Borderless, Windowed, Fullscreen | Borderless |
| Aspect Ratio and Resolution | 16:9, 16:10, 21:9 or 32:9, each with its resolutions | 1920 × 1080 |
| Vertical Sync (VSync) | Enabled or disabled | Enabled |
| Text Language | Automatic (system language) or any supported in-game language | Automatic |
| Voice Language | Same as text or any supported in-game language | Same as text |
| Skip Intro | Skips the legal screen and logos | Disabled |
| Photo Mode Image Format (F12) | PNG (higher quality) or JPG (smaller files) | PNG |
| Discord Rich Presence | Shows that you're playing ONRUSH | Enabled |
| Game Folder / Save Folder | Any folder | Launcher folder |
| Launcher Language | Português, English, Español | Português |
| Launcher Theme | Dark or Light (applies immediately) | Dark |
| Minimize Launcher While Playing | Minimizes the launcher when the game starts and restores it when the game closes | Enabled |

The **Graphics** options (the same as in the game) are on this tab too: a change in one place shows up in the other.

| Advanced Option | Description |
|---|---|
| Direct3D 12 Debug Layer | Helps diagnose graphics issues (may reduce performance) |
| Debug Mode | Full logging and BMP frame captures for reporting issues |
| Graphics Diagnostics | Logs which drawing step a visual defect appears in |

</details>

<details>
<summary>Profiles (<b>Profiles</b> tab)</summary>

The tab creates, renames and deletes profiles (the profile name is the player name). Each profile has its own save and playtime, plus:

- **Unlock Cosmetics** and **Unlock Everything (Cosmetics and Events)**, applied only while the game is running (the save is not modified).
- **Offline economy (experimental):** replaces both unlocks; the items you earn stay in the profile. It does not change saves from earlier versions.

The console-exclusive liveries (Xbox and PlayStation) are always unlocked.

</details>

## Tips

- Let the initial shader preparation finish. Using **Skip** launches the game sooner, but some visual effects may be missing until the next time you click **PLAY**.
- Keep your game copy on the same drive as the launcher. This makes junction creation and patching much faster.
- After updating your graphics drivers, the first launch rebuilds the pipeline cache (this takes a few seconds).
- Borderless fullscreen is the most stable display mode. Use **Alt+Enter** to switch modes without closing the game.
- With Spotify, keep the volume inside Spotify at 100% with "Normalize volume" on.

## FAQ & Troubleshooting

**Does the game come bundled with the launcher?**

No. You must provide your own copy of the Xbox One game package. The project does not distribute any game files.

**Does it work with version 1.0.64980.34?**

Yes, after applying the 1.80.100.100 patch. The launcher handles this automatically if you provide the update folder.

**Will shader preparation run every time I launch the game?**

No. It runs the first time, whenever the game packages change, or when a new launcher version includes a corrected translator.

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
| Photos | `fotos\` |
| Translated shaders | `shaders\translated\` |

### Reporting a Bug

1. Enable **Debug Mode** in the advanced settings and reproduce the issue.
2. If the problem is graphical, press **F11** when it occurs.
3. Click **View log > Generate report** and open an [issue](https://github.com/defaultdotcfg/rushlauncher/issues) with the generated `.zip`, a description of what happened and your GPU model.

## Roadmap

- Fix visual effects that are still missing or incorrectly rendered, such as shadows on AMD cards ([issue #16](https://github.com/defaultdotcfg/rushlauncher/issues/16)).
- Fix the hang on first launch on some PCs ([issue #17](https://github.com/defaultdotcfg/rushlauncher/issues/17)).
- Bring back trigger vibration (DualSense and Xbox).
- Improve performance and shader preparation times.

No release dates are planned. New versions will be released when they're ready.

## For Developers

### How It Works

| Directory | Contents |
|---|---|
| `src/launcher` | `RushLauncher.exe`: prepares the game, applies patches, extracts and translates shaders, manages profiles, photos, settings, Discord integration, and automatic updates |
| `src/d3d12_x` | D3D12.X (Xbox) → PC D3D12 graphics bridge: PSOs, descriptors, shader translation, ESRAM, photo mode, music, on-screen cards and network play |
| `src/kernelx`, `src/combase`, `src/EtwPlus`, `src/MMDevAPI` | Custom implementations of the console's system libraries |
| `scripts/translator` | GCN → HLSL translator (`gcn2hlsl.py`), tessellation bypass, and DXC compilation; `translate_all.py` is the entry point |
| `scripts/build_translator.ps1` | Packages the translator as `translator\olauncher-translator.exe` using PyInstaller and the DXC included with the Windows SDK |
| `scripts/build.ps1` | Builds everything into `bin\` |
| `scripts/fetch_upscalers.ps1` | Downloads fixed, hash-verified versions of the AMD FidelityFX SDK (FSR 3.1/4) and NVIDIA DLSS SDK into `deps\upscalers\`; automatically called by `build.ps1` |
| `src/rl_dlss` | `rl_dlss.dll`: DLSS is kept in a separate module because NVIDIA's SDK is not open source (see `THIRD_PARTY.md`) |
| `scripts/stage.ps1` | Builds the playable directory by combining your game copy with the required binaries |
| `tools/onrush_viewer` | [OnRush Viewer](tools/onrush_viewer/README.md): views the vehicles straight from the game files, swaps parts and paints |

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

## Support the project

RushLauncher is free and will stay that way. If you'd like to help its development:

<a href="https://ko-fi.com/F5F12BF674"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support me on Ko-fi"></a>

## Credits

| Project | Used For | License |
|---|---|---|
| [WinDurango](https://github.com/WinDurango/WinDurango) | Base for `src/d3d12_x` and `src/MMDevAPI` | LGPL-3.0 |
| SlimEra (XWine1) | Base for `src/kernelx`, `src/combase`, and `src/EtwPlus` | MIT |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | Compiles translated shaders (included in the ZIP under `translator\`) | NCSA + MIT; `dxil.dll` is covered by the Microsoft license distributed with DXC |
| [Python](https://www.python.org) and [PyInstaller](https://pyinstaller.org) | Run the packaged translator | PSF; GPL bootloader exception |

Thanks to **Daemon**, **fabioap-cpu** and **Radec** for testing on AMD cards and for the logs that helped track down the problems. Thanks also to the **Project Rusher** team (**Daemon**, **Nanza** and **MakaMi3rda**).

License texts are located in `licenses\` and, in the ZIP archive, in `translator\licenses\`.

See [THIRD_PARTY.md](THIRD_PARTY.md) for more details.

## License

Distributed under the **GPL-3.0** license (`LICENSE`), compatible with the third-party code listed above.

## Legal Notice

ONRUSH is a registered trademark of Codemasters and Electronic Arts. Xbox and Direct3D are trademarks of Microsoft.

This project is not affiliated with, sponsored by, or endorsed by any of these companies.

No Xbox One game files or system software files are included. The source code contains only what is necessary for interoperability (function and structure layouts, mappings, and shader hashes). The screenshots show the game, which belongs to its rights holders.

## Notes

The port is currently being developed and tested on the following hardware:

- Ryzen 7 5700
- NVIDIA RTX 3060 (12 GB)
- 40 GB RAM (DDR4)

Further performance optimizations and improvements to shader compilation are expected in future releases.
