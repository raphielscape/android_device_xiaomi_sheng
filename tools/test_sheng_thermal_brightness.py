#!/usr/bin/env python3
"""Check the thermal brightness throttling table of the display config.

Stock caps the panel in nits by skin temperature. The framework caps normalized brightness, so
each configured value must equal the nit target mapped through screenBrightnessMap with the
framework's monotone cubic spline (android.util.Spline). Host check of the file only.
"""
import math
import xml.etree.ElementTree as ET
from pathlib import Path

CONFIG = Path(__file__).resolve().parents[1] / 'configs/display/displayconfig/display_id_4630947038039379843.xml'
# Skin severity thresholds of interfaces/thermal/ThermalCore.cpp (light, moderate, severe, critical,
# emergency) and the stock default-condition table in nits (multi_factor_thermal_brightness_control.xml,
# product/etc/displayconfig; the profile caps 160 nits above 51 C).
STATUS_ORDER = ['none', 'light', 'moderate', 'severe', 'critical', 'emergency', 'shutdown']
TARGET_NITS = {'light': 550, 'moderate': 400, 'severe': 330, 'critical': 260, 'emergency': 160}


def spline(points):
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    n = len(xs)
    d = [(ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]) for i in range(n - 1)]
    m = [d[0]] + [(d[i - 1] + d[i]) / 2 for i in range(1, n - 1)] + [d[-1]]
    for i in range(n - 1):
        if d[i] == 0:
            m[i] = m[i + 1] = 0.0
            continue
        a, b = m[i] / d[i], m[i + 1] / d[i]
        h = math.hypot(a, b)
        if h > 3:
            t = 3 / h
            m[i], m[i + 1] = t * a * d[i], t * b * d[i]

    def value(x):
        for i in range(n - 1):
            if x <= xs[i + 1]:
                h = xs[i + 1] - xs[i]
                t = (x - xs[i]) / h
                return ((2 * t**3 - 3 * t**2 + 1) * ys[i] + (t**3 - 2 * t**2 + t) * h * m[i]
                        + (-2 * t**3 + 3 * t**2) * ys[i + 1] + (t**3 - t**2) * h * m[i + 1])
        raise ValueError(x)

    return value


root = ET.parse(CONFIG).getroot()
curve = spline([(float(p.findtext('value')), float(p.findtext('nits')))
                for p in root.find('screenBrightnessMap').findall('point')])
levels = [(p.findtext('thermalStatus'), float(p.findtext('brightness')))
          for p in root.find('thermalThrottling').find('brightnessThrottlingMap').findall('brightnessThrottlingPoint')]

# The framework ignores the whole map unless the status rises and the brightness falls strictly.
statuses = [STATUS_ORDER.index(s) for s, _ in levels]
assert statuses == sorted(set(statuses)), 'thermal statuses must be strictly increasing'
caps = [b for _, b in levels]
assert all(a > b for a, b in zip(caps, caps[1:])), 'brightness must be strictly decreasing'
assert all(0 < c <= 1 for c in caps)
assert [s for s, _ in levels] == list(TARGET_NITS), 'the statuses differ from the stock table'
for status, brightness in levels:
    nits = curve(brightness)
    assert abs(nits - TARGET_NITS[status]) < 0.5, (status, brightness, nits)
print('PASS: %d throttling levels match the stock nit table through the display curve' % len(levels))
