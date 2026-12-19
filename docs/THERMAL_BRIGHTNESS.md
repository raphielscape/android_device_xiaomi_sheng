# Thermal brightness cap

The framework caps the panel brightness from the skin temperature. The caps are in
`configs/display/displayconfig/display_id_4630947038039379843.xml`, in the
`thermalThrottling` section. `tools/test_sheng_thermal_brightness.py` checks them.

| Skin severity (thermal HAL) | From | Cap |
| --- | --- | --- |
| light | 38 °C | 550 nits |
| moderate | 41 °C | 400 nits |
| severe | 45 °C | 330 nits |
| critical | 49 °C | 260 nits |
| emergency | 53 °C | 160 nits |

The framework (`BrightnessThermalModifier`) watches the skin temperature type of the thermal
HAL. It applies the cap of the highest level that the current status reaches. A cap is a
normalized brightness, so each value is the nit target mapped through `screenBrightnessMap`
with the framework's monotone cubic spline. The framework ignores the whole map unless the
statuses rise and the caps fall.

## Stock behavior

Stock does this in the MIUI framework (`ThermalBrightnessController`), not in the display
HAL. It reads `board_sensor_temp`, the ambient light and the thermal condition (`sconfig`),
and takes the cap from `multi_factor_thermal_brightness_control.xml`. For the default
condition the cap is 600 nits from 35 °C, 550 from 37 °C, 500 from 39 °C, 400 from 41 °C,
330 from 43 °C and 260 from 46 °C. The node `thermal_max_brightness` is a second cap in
nits. Stock takes the lower of the two. The thermal profile writes 160 above 51 °C. A value of
0 means no cap.

The thermal HAL writes that node, but nothing on this ROM reads it. The kernel clamp in
`sde_connector.c` works in raw panel units and has no nits curve, so it does not use the node.

## What differs from stock

- The table has 5 steps. Stock has 6, and each step starts at the severity threshold of the
  thermal HAL, up to 3 °C away from the stock temperature.
- The 160-nit cap starts at 53 °C (emergency). Stock starts it at 51 °C.
- There is no ambient light dependence and no per-condition table (video, game, camera).
- The cap is a framework cap: the brightness slider shows it, and the high brightness mode
  already ends at `critical`.

Change a value together with `screenBrightnessMap`: run the check after each edit. The
behavior on the tablet at high skin temperature is not verified.
