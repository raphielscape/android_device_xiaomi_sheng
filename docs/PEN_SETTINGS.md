# Pen settings

`ShengPenSettings` is installed on system_ext and opens under **Settings → Connected devices**. It shows the pen model, icon, connection, battery, charging, and firmware, with controls to refresh status and open Bluetooth settings.

The page updates asynchronously without rebuilding its layout. Battery readings belong to the current device; unknown readings show "Not available". A known undocked pen is shown as not charging and undocked.

`ShengStylus` displays the dock card with the pen model, picture, and battery percentage. Swipe up to dismiss it. Dismissal leaves charging and connectivity unchanged.

Older Android API levels use a fallback page. Modern features load through a separate entry point, and shrinker rules retain the reflective constructors and methods.

See [integration](FOCUS_PEN_INTEGRATION.md) and [controls](../PEN_CONTROLS.md).
