# Desktop mode

Open Settings → System → Interactive → Desktop mode. The main switch controls the built-in display and defaults to off. The system stores the manual choice in `Settings.Global.sheng_desktop_enabled`. External displays use Android's existing external desktop policy.

`sheng_desktop_auto_keyboard` is a separate opt-in. When enabled, an active full physical keyboard requests desktop mode; detaching it restores the separately stored manual choice. With the option off, attaching or waking with a keyboard must keep the built-in display in its selected mode.

Add the Desktop mode and Dolby Atmos tiles from the Quick Settings editor. They show the current feature state and are not added automatically.

## Framework configuration

The tablet follows the AOSP profile "desktop windowing-first large screen" ([desktop windowing](https://source.android.com/docs/core/display/multi-window#desktop-windowing)). `overlay/FrameworkResOverlaySheng/res/values/tablet-mode.xml` sets these keys:

| Key | Value | Reason |
| --- | --- | --- |
| `config_isDesktopModeSupported` | `true` | Master switch. When it is off, the system ignores the other keys. |
| `config_canInternalDisplayHostDesktops` | `true` | The built-in display can host a desktop. |
| `config_enterDesktopByDefaultOnFreeformDisplay` | `true` | A display whose windowing mode is freeform enters desktop at once. The release flag `enable_desktop_first_based_default_to_desktop_bugfix` also forces this on. |
| `config_isDesktopModeDevOptionSupported` | `false` | The Settings switch is the only control. |
| `config_maxDesktopWindowingActiveTasks` | `6` | At most six desktop windows are visible. The system minimizes the oldest one when a seventh opens. This bounds the memory of visible apps on 8 GB. |

The ROM defaults stay: multi-window is on, the `android.software.freeform_window_management` feature is present and `config_maxDesktopWindowingDesks` is 4. The display is 956 dp wide (the minimum is 600 dp) and the device is not low-RAM. On build 20261219-0154 every `com.android.window.flags` desktop flag is enabled and read-only.

`properties/system.prop` also sets `persist.wm.debug.desktop_mode_enforce_device_restrictions=false`. It is a workaround for the bundled launcher, which reads the wrong resource ID. The override has a side effect: SystemUI and the launcher then treat every display as desktop capable and skip the per-display eligibility check of the window manager. Test an external monitor in mirror mode when one is available. `tools/test_sheng_desktop_config.py` checks that the overlay keys stay set, so the override never hides a missing key.

## Build and test

Device code lives in `interfaces/display/desktop`. The [build guide](../BUILD.md#build-pixelos) runs `prepare_sheng_desktop_settings.py` and `prepare_sheng_desktop_shell.py` before compilation. Rebuild Settings for pages and tiles, SystemUI for Shell changes, and the Sheng composer service for composition changes.

Test with Settings and SystemUI from the same build. Check manual mode, keyboard attach and detach, screen lock and wake, maximize and restore, and relaunch after leaving desktop mode. Compare the task and activity bounds to distinguish a freeform task from app letterboxing.

## Implementation details

- `display-mode-policy.patch` applies the saved mode on the built-in display when the Shell rechecks input devices. The launcher restriction override allows the bundled launcher to query desktop capability without using its mismatched private resource ID.
- `home-transition.patch` adds a 250 ms launcher fade for the specific built-in-display transition that exits Home and enters the wallpaper activity and a freeform app. It leaves other launch animations alone.
- The composer uses `vendor.display.translucent_client_fallback` for the range around client-composed layers, and `vendor.display.toast_client_fallback` for toast composition. Do not promote a range that contains protected content.
