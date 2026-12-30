# vMix Multiview Dock for OBS Studio

A native OBS Studio dock that shows every scene as a live tile, similar to vMix inputs. Supports OBS Studio 31.1.1 and newer on Windows 10/11 x64 and macOS 12.0 or newer.

## Features

- **Click** a tile: with Studio Mode enabled, the scene goes to Preview; with Studio Mode disabled, it goes live.
- **Double-click** a tile: sends the scene to Program using the current transition.
- **Red** indicates Program, **green** indicates Preview, and grey indicates idle.
- Tiles resize to fill the dock. When there are too many scenes to remain readable, the grid scrolls.
- Right-click a tile for scene actions, hidden-scene controls, media playback behavior, and preview frame-rate options.
- macOS builds are universal binaries for Apple Silicon (arm64) and Intel (x86_64).

## Install on Windows

1. Close OBS Studio.
2. Download the latest Windows x64 build from the repository's **Actions** tab (or the Windows ZIP attached to a GitHub release).
3. Extract the plugin folder into `C:\ProgramData\obs-studio\plugins`. The resulting DLL should be at:

   `C:\ProgramData\obs-studio\plugins\obs-vmix-dock\bin\64bit\obs-vmix-dock.dll`

4. Start OBS Studio. The dock is added automatically.

For portable OBS, place the DLL in `obs-plugins\64bit` and the contents of `data` in `data\obs-plugins\obs-vmix-dock`.

## Install on macOS

1. Close OBS Studio.
2. Download the macOS `.pkg` installer from the latest GitHub release (or the macOS build artifact in the **Actions** tab).
3. Open the installer and follow the prompts.
4. Start OBS Studio. The dock is added automatically.

The universal plugin supports both Apple Silicon and Intel Macs. For manual installation, place `obs-vmix-dock.plugin` in:

`~/Library/Application Support/obs-studio/plugins/`

## Open or reposition the dock

If the dock is closed, open it from **Docks > vMix Multiview**. You can move, resize, float, or tab it like other OBS docks.

## Right-click menu

| Item | What it does |
| --- | --- |
| Send to Preview / Program | Sends the selected scene to Preview or Program |
| Keep videos playing while off air | Keeps supported media sources running while their scene is not live |
| Hide this scene | Hides the tile using OBS's own "Show in Multiview" setting |
| Hidden scenes | Restores hidden tiles |
| Preview frame rate | Full, Half, or Quarter preview rendering rate |

### A video tile is black

OBS can stop a Media Source while it is off air when **Restart playback when source becomes active** is enabled. Right-click the tile and enable **Keep videos playing while off air** to keep the media running. Disable it for intros and stings that must restart from the beginning.

The setting belongs to the media source, so it applies in every scene that uses it.

## Build and CI

GitHub Actions builds both platforms:

- **Windows:** Windows x64 plugin package.
- **macOS:** universal Apple Silicon + Intel plugin bundle and installer.

Pushes to `main`, pull requests, and manual workflow runs build and upload platform artifacts. Pushing a version tag also creates a GitHub release with the Windows ZIP and macOS installer.

## Source layout

| File | Job |
| --- | --- |
| `src/plugin-main.cpp` | Plugin load/unload and OBS frontend events |
| `src/vmix-dock.*` | Scene list, tally, actions, menu, and settings |
| `src/multiview-display.*` | Scene thumbnails, drawing, mouse input, and native display surface |
| `src/tile-layout.hpp` | Grid layout calculations |
| `tests/layout-test.cpp` | Platform-independent layout tests |

Based on the OBS plugin template. Licensed under GPL-2.0-or-later.
