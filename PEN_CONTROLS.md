# Pen controls

- **Focus Pen:** button 1 takes a screenshot; button 2 opens the shortcut menu; hold button 3 to use the mouse pointer, then release to exit.
- **Focus Pen Pro:** enable the mouse pointer in the shortcut menu. Squeeze to click, hold the squeeze to drag, release to let go, and double-tap the barrel to exit. Barrel swipes scroll up or down.
- The pen and a connected mouse or trackpad share Android's system cursor. Exiting pen mouse mode leaves the other devices active.

## Per-app shortcuts

Add an app to the shortcut exclusion list in Pen Settings to send these keys to that app while it has focus:

| Pen input | Key sent |
| --- | --- |
| Standard buttons 1 / 2 / 3 | F2 / F1 / F3 |
| Pro squeeze / barrel double-tap | F1 / F2 |
| Pro barrel swipe up / down | PageUp / PageDown |

Bind the keys in the drawing app. The list starts empty; apps outside it use the global actions. Focus changes, screen lock, and disconnection release held keys. Delivery is scoped to the focused app's UID.

APK upgrades require a matching system-app signature. The ROM supplies the paired vendor service, key layouts, permissions, and SELinux policy.
