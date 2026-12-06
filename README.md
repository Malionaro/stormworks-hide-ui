# Hide UI without Photo Mode - 0.1.0-beta

A Stormworks mod for the [SWML](https://github.com/kiVts/swml) mod loader: one key hides the in-game HUD while you keep playing.
No photo mode, no frozen camera - walk, drive, fly and film without the interface in the way.

## What it does

| Key | Effect |
|---|---|
| **F6** | hides / shows the whole HUD: clock and calendar, status bars, tool bar, notifications, money, minimap icon |
| **Ctrl+F6** | hides / shows only the elements switched on in the settings |

* The key can be changed in the mod settings (`key=`: f1 .. f12, a .. z, 0 .. 9, insert, delete, home, end, pageup, pagedown,
  pause, scrolllock, tab, backquote). Changes apply at the next key press.
* Client only - nobody else on a server needs the mod.

**Beta - not hidden yet:** the crosshair and the key hints. They are drawn outside the HUD tree; finding them is work in progress
(the settings section `[probe]` holds two measuring switches for that - leave them at 0).

## Install

1. Download `hide_ui-0.1.0-beta.zip`.
2. In the SWML window: **Add mod...** and choose the zip.
3. Start the game through SWML, load a world, press F6.

Game build: Stormworks v1.15.27 (64-bit). On another game build the mod does not start (it checks the game first) and writes why
into `%TEMP%\stormworks_mods.log`.

## Source

* `src/mod.cpp` - the mod. It exports `swml_mod_init` for SWML and uses our own runtime (hooks, game build check, HUD access)
  from the DeltaLoader SDK (`sw/hud.hpp`, `sw/input.hpp`, `sw/mod.hpp`); it does not use SWML's API table.
* `swml/` - `mod.ini`, `settings.default.ini`, `README.md`: the files next to `hide_ui.dll` in the zip.

Built with MSVC x64 as a mod of the DeltaLoader SDK. SWML is a separate project by kiVts; this mod contains no part of it.
