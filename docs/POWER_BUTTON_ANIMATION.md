# Power-button and SFPS unlock animations

`sheng` mounts its power button and FPC fingerprint sensor on the upper-left edge when the tablet is held in landscape.

Open item: rotation 0 is portrait (`2032×3048`), but the overlay values below (`(0, 201)` px) assume a landscape rotation 0. By the `RotationUtils` mapping, the ripple then starts at the bottom edge in landscape. Check it on the tablet before you change the values.

- **Fingerprint unlock ripple (`AuthRippleController` / `CircleReveal`)**: Configured via RRO without modifying `SystemUI.apk`. `overlay/SystemUIResOverlaySheng/res/values/dimens.xml` sets `physical_fingerprint_sensor_center_screen_location_x=0px`, `physical_fingerprint_sensor_center_screen_location_y=201px`, and `physical_power_button_center_screen_location_y=201px`; `overlay/FrameworkResOverlaySheng/res/values/config.xml` sets `config_is_powerbutton_fps=true`.
- **Power-button screen-on/off reveal (`PowerButtonReveal` / `WakefulnessLifecycle`)**: Unmodified upstream `SystemUI` hardcodes right/bottom edges in `LightRevealScrim.kt` and `WakefulnessLifecycle.getPowerButtonOrigin()`. Do not replace `SystemUI.apk` via `ShengSystemUI` or APK transforms; `interfaces/systemui/src/com/android/systemui/sheng/ShengPowerButtonGeometry.java` stays unbuilt reference code unless adopted upstream in `frameworks/base`.
