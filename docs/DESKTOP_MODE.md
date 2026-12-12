# Desktop mode

Open Settings → System → Interactive → Desktop mode. The main switch controls the built-in display and defaults to off. The system stores the manual choice in `Settings.Global.sheng_desktop_enabled`. External displays use Android's existing external desktop policy.

`sheng_desktop_auto_keyboard` is a separate opt-in. When enabled, an active full physical keyboard requests desktop mode; detaching it restores the separately stored manual choice. With the option off, attaching or waking with a keyboard must keep the built-in display in its selected mode.

Add the Desktop mode and Dolby Atmos tiles from the Quick Settings editor. They show the current feature state and are not added automatically.

## Build and test

Device code lives in `interfaces/display/desktop`. The [build guide](../BUILD.md#build-pixelos) runs `prepare_sheng_desktop_settings.py` and `prepare_sheng_desktop_shell.py` before compilation. Rebuild Settings for pages and tiles, SystemUI for Shell changes, and the Sheng composer service for composition changes.

Test with Settings and SystemUI from the same build. Check manual mode, keyboard attach and detach, screen lock and wake, maximize and restore, and relaunch after leaving desktop mode. Compare the task and activity bounds to distinguish a freeform task from app letterboxing.

## Implementation details

- `display-mode-policy.patch` applies the saved mode on the built-in display when the Shell rechecks input devices. The launcher restriction override allows the bundled launcher to query desktop capability without using its mismatched private resource ID.
- `home-transition.patch` adds a 250 ms launcher fade for the specific built-in-display transition that exits Home and enters the wallpaper activity and a freeform app. It leaves other launch animations alone.
- The composer uses `vendor.display.translucent_client_fallback` for the range around client-composed layers, and `vendor.display.toast_client_fallback` for toast composition. Do not promote a range that contains protected content.
