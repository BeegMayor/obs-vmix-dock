# vMix Multiview Dock for OBS Studio

A dock that shows every scene as a live tile, like vMix inputs. Windows x64, for OBS Studio 31.1.1 and newer.

- **Click** a tile: Studio Mode on, the scene goes to Preview. Studio Mode off, it goes live.
- **Double-click** a tile: the scene goes to Program with the current transition.
- **Red** is Program, **green** is Preview, grey is idle.
- Tiles resize to fill the dock. With too many scenes to stay readable, the grid scrolls.

## Install

1. Close OBS.
2. Unzip into `C:\ProgramData\obs-studio\plugins` (paste that into the File Explorer address bar; create the `plugins`
   folder if it is missing). You should end up with
   `C:\ProgramData\obs-studio\plugins\obs-vmix-dock\bin\64bit\obs-vmix-dock.dll`.
3. Start OBS. The first time, the dock opens across the bottom. After that OBS remembers where you put it.

Closed it? `Docks > vMix Multiview` brings it back. If the dock does not reach the full width, untick
`Docks > Full-Height Docks`.

Portable OBS: put the `.dll` in `obs-plugins\64bit` and the contents of `data` in `data\obs-plugins\obs-vmix-dock`.

To uninstall, close OBS and delete the `obs-vmix-dock` folder.

## Right-click menu

| Item | What it does |
| --- | --- |
| Send to Preview / Program | The same as click and double-click |
| Keep videos playing while off air | See below |
| Hide this scene | Removes the tile. It is OBS's own "Show in Multiview" setting, so OBS's multiview hides it too |
| Hidden scenes | Brings tiles back |
| Preview frame rate | Half is the default. Use Quarter on a weak PC. Your stream and recording are not affected |

### A video tile is black

OBS stops a Media Source while it is off air when *Restart playback when source becomes active* is ticked, and it is
ticked by default. Right-click the tile and tick **Keep videos playing while off air**. The video then keeps running, so
it goes live from wherever it has got to and not from the start. Leave it off for intros and stings that must start at
the beginning. Unticking it puts the old setting back.

The setting belongs to the media source, so it applies in every scene that uses it.

## Build

Push to `main` and GitHub Actions builds the plugin: `Actions > the newest run > Artifacts`. Pushing a tag such as
`0.2.0` also creates a release with the zip.

| File | Job |
| --- | --- |
| `src/plugin-main.cpp` | Load and unload, frontend events |
| `src/vmix-dock.*` | Scene list, tally, actions, menu, settings |
| `src/multiview-display.*` | Drawing and mouse. All tiles share one native surface |
| `src/tile-layout.hpp` | Grid maths, checked by `tests/layout-test.cpp` |

Based on [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). Licensed under GPL-2.0-or-later.
