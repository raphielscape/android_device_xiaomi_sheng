# SPDX-License-Identifier: Apache-2.0
# Keep hidden-API clients on system_ext and enforce SDK boundaries on product.
PRODUCT_ENFORCE_PRODUCT_PARTITION_INTERFACE := true
# The source kernel embeds its build configuration for releasetools to extract.
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := true
PRODUCT_NOT_DEBUGGABLE_IN_USERDEBUG := false

# Enable USB debugging (and optional persist.debug.sheng.adb_tcp=1) in
# userdebug/eng builds while keeping RSA authorization and user USB choices.
ifneq ($(filter userdebug eng,$(TARGET_BUILD_VARIANT)),)
PRODUCT_COPY_FILES += \
    device/xiaomi/sheng/rootdir/etc/init.sheng.debug-adb.rc:$(TARGET_COPY_OUT_SYSTEM)/etc/init/init.sheng.debug-adb.rc
endif

PRODUCT_DEVICE := sheng
PRODUCT_BRAND := Xiaomi
PRODUCT_MANUFACTURER := Xiaomi
# Keep the supplied firmware's CN hardware identifier in both products.
PRODUCT_MODEL := 24018RPACC
PRODUCT_MARKETNAME := Xiaomi Pad 6S Pro 12.4
PRODUCT_GMS_CLIENTID_BASE := android-xiaomi
