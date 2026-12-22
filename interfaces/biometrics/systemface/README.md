# FaceUnlock

`ShengFaceUnlock` is the code and model payload of `sheng-face`, a source-owned Face
AIDL V5 HAL (`IFace/default`, CONVENIENCE). It has no activity and no trust agent. Only
`lineage_sheng.mk` installs it. PixelOS uses its Sense provider. See the
[HAL protocol](native/README.md).

The modern product module targets API 30 and newer, uses the platform certificate
and system UID for the platform-supported lock-screen camera path, and packages
the pinned OpenCV runtime and YuNet/SFace models. `prepare_sheng_face_engine.py`
validates the reviewed dependencies and stages their complete license notices.
`ShengFaceUnlockLegacy` is a separately built API 1 compatibility artifact: it
provides a disabled-feature Settings entry without camera, native libraries,
trust service, shared UID or privileged permissions. It is not installed on sheng.
It compiles against the current SDK with a minimum of API 1. It was not tested on an old
device.

Templates are encrypted in `/data/system_ce/<user>/sheng_face`; no photographs, video or
frame data are saved. Recognition needs three frames with mean cosine similarity
strictly greater than 0.5. The user selected that boundary; identity separation,
distance, lighting and presentation attacks still require real user validation. This is
a convenience method, not a strong biometric.

The `retired/` payloads replace the init services and VINTF entries of the stock face
services. `native/permissions.xml` supplies the face feature XML. Existing camera
libraries and photographic face-detection models are separate dependencies and
are retained.
The old native modules are disabled, so their init/VINTF install rules cannot
collide with the formally assembled empty retirement fragments.

Normal validation:

```
bash device/xiaomi/sheng/tools/build_hardware.sh ShengFaceUnlock ShengFaceUnlockLegacy \
  sheng-face-retired-fragment sheng-miface-retired-fragment \
  out/target/product/sheng/odm/etc/init/android.hardware.biometrics.face-aidl-service.rc \
  out/target/product/sheng/odm/etc/init/vendor.xiaomi.hardware.miface@1.0-service.rc \
  out/target/product/sheng/vendor/etc/permissions/android.hardware.biometrics.face.xml
```

A complete product build, installed runtime checks and human lock-screen trials
are separate acceptance conditions.
Agents must not open a camera or collect personal images; human trials remain
user-operated.
