# Power-button and SFPS unlock animations

`sheng` mounts its power button and FPC fingerprint sensor on the upper-left edge in natural `3048×2032` landscape (`(0, 201)` px, clear of the `66px` rounded corner).

- **Fingerprint unlock ripple (`AuthRippleController` / `CircleReveal`)**: Configured via RRO without modifying `SystemUI.apk`. `overlay/SystemUIResOverlaySheng/res/values/dimens.xml` sets `physical_fingerprint_sensor_center_screen_location_x=0px`, `physical_fingerprint_sensor_center_screen_location_y=201px`, and `physical_power_button_center_screen_location_y=201px`; `overlay/FrameworkResOverlaySheng/res/values/config.xml` sets `config_is_powerbutton_fps=true`.
- **Power-button screen-on/off reveal (`PowerButtonReveal` / `WakefulnessLifecycle`)**: Unmodified upstream `SystemUI` hardcodes right/bottom edges in `LightRevealScrim.kt` and `WakefulnessLifecycle.getPowerButtonOrigin()`. Do not replace `SystemUI.apk` via `ShengSystemUI` or APK transforms; `interfaces/systemui/src/com/android/systemui/sheng/ShengPowerButtonGeometry.java` stays unbuilt reference code unless adopted upstream in `frameworks/base`.
