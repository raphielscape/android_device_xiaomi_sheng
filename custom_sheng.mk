# SPDX-License-Identifier: Apache-2.0
$(call inherit-product, device/xiaomi/sheng/dual-abi.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)

TARGET_EXCLUDES_AUDIOFX := true
TARGET_SCREEN_WIDTH := 3048
TARGET_SCREEN_HEIGHT := 2032
ifneq ($(wildcard vendor/custom/config/common_full_tablet_wifionly.mk),)
$(call soong_config_set, sheng, rom, pixelos)
$(call inherit-product, vendor/custom/config/common_full_tablet_wifionly.mk)
else ifneq ($(wildcard vendor/aospa/config/common_full_tablet_wifionly.mk),)
$(call soong_config_set, sheng, rom, aospa)
$(call inherit-product, vendor/aospa/config/common_full_tablet_wifionly.mk)
else
$(call soong_config_set, sheng, rom, aosp)
endif

# Install the headphone programs during post-fs-data, before class hal starts.
PRODUCT_PACKAGES += sheng-bose-import

PRODUCT_PACKAGES += \
    sheng_harman_speaker_forte \
    sheng_harman_speaker_bank \
    sheng_harman_headphone_bank

# DMS reads its speaker tuning from ODM on sheng.
PRODUCT_COPY_FILES += \
    device/xiaomi/sheng/configs/audio/dax-default.xml:$(TARGET_COPY_OUT_ODM)/etc/dolby/dax-default.xml

# Use the tested Android touch configuration before inheriting the ODM default.
PRODUCT_COPY_FILES += \
    device/xiaomi/sheng/configs/touch/n81a_nova_thp_config.ini:$(TARGET_COPY_OUT_ODM)/firmware/n81a_nova_thp_config.ini

$(call inherit-product, device/xiaomi/sheng/device.mk)

ifneq ($(wildcard vendor/custom/config/common_full_tablet_wifionly.mk),)
# Match the permissions requested by PixelOS's prebuilt product Clock.
PRODUCT_COPY_FILES += \
    device/xiaomi/sheng/configs/permissions/privapp-permissions-sheng-pixelos.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/permissions/privapp-permissions-sheng-pixelos.xml
endif

# Apply the board attention service after the product overlays.
PRODUCT_PACKAGES += ShengAttentionOverlay

ifneq ($(wildcard vendor/custom/config/common_full_tablet_wifionly.mk)$(wildcard vendor/aospa/config/common_full_tablet_wifionly.mk),)
# Match Sense enrollment's camera preview to this tablet's natural landscape.
PRODUCT_PACKAGES += ParanoidSenseResOverlaySheng
endif

ifneq ($(wildcard packages/apps/Aperture/Android.bp),)
# Use the standard CameraX controls and capture orientation.
PRODUCT_PACKAGES += ShengPixelAperture
endif

# Apply identity and policy to this product rather than inheriting base defaults.
include device/xiaomi/sheng/product-common.mk
PRODUCT_NAME := custom_sheng
