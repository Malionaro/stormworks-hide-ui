# Hide UI without Photo Mode

A Stormworks mod for the SWML loader: one key hides the in-game HUD while you keep playing - no photo mode.

* **F6** hides / shows the whole HUD (clock and calendar, status bars, tool bar, notifications, money, minimap icon).
* **Ctrl+F6** hides / shows only the elements switched on in the settings.
* The key is a setting (`key=` in `settings.default.ini`); changes apply at the next key press.

Not hidden yet: the crosshair and the key hints (they are drawn outside the HUD tree; work in progress).

## Layout

* `src/mod.cpp` - the mod. It exports `swml_mod_init` (returns 1) for SWML and uses the `sw/` runtime and `sw/hud.hpp` of the
  stormworks-engine-mapping SDK for the hooks; it does not use the SWML API table.
* `swml/` - `mod.ini`, `settings.default.ini`, `README.md`: the files that go next to `hide_ui.dll` in the zip.

## Build

Built inside the mods folder of stormworks-engine-mapping (`mods/hide_ui`), MSVC x64:
`cmake --build native/build --config Release --target hide_ui`. The zip for SWML's "Add mod..." holds a folder `hide_ui/` with
`hide_ui.dll`, `mod.ini`, `settings.default.ini` and `README.md`.

Game build: Stormworks 1.15.27, build 26998475. The mod refuses to start on another build.
