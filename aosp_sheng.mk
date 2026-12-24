# SPDX-License-Identifier: Apache-2.0
# AOSP on sheng: the platform layers in the order of the Pixel products, then the device.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/generic_system.mk)

# The device and vendor makefiles must not add files to the generic system image.
PRODUCT_ENFORCE_ARTIFACT_PATH_REQUIREMENTS := relaxed

$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_system_ext.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_product.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_vendor.mk)

# The parts of aosp_product.mk for a tablet. sheng has no modem, so it does not need the telephony
# product with the phone and message apps.
# A product with its own sounds sets SHENG_AOSP_SOUNDS to false. The first copy of a file wins, so the AOSP
# sounds would otherwise replace sounds with the same name.
ifneq ($(SHENG_AOSP_SOUNDS),false)
$(call inherit-product-if-exists, frameworks/base/data/sounds/AllAudio.mk)
PRODUCT_PRODUCT_PROPERTIES += \
    ro.config.ringtone?=Ring_Synth_04.ogg \
    ro.config.notification_sound?=pixiedust.ogg
endif
PRODUCT_PACKAGES += \
    initial-package-stopped-states-aosp.xml \
    PhotoTable \
    preinstalled-packages-platform-aosp-product.xml \
    ThemePicker

PRODUCT_PACKAGES += \
    sheng_framework_manifest.xml \
    sheng_framework_matrix.xml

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

# Apply the board attention service after the product overlays.
PRODUCT_PACKAGES += ShengAttentionOverlay

include device/xiaomi/sheng/product-common.mk
PRODUCT_NAME := aosp_sheng
