# SPDX-License-Identifier: Apache-2.0
SHENG_ROM := lineage
$(call soong_config_set, sheng, rom, lineage)
$(call inherit-product, device/xiaomi/sheng/dual-abi.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)
$(call inherit-product, device/xiaomi/sheng/device.mk)

# LineageOS has no Sense face provider, so FaceService uses the IFace HAL.
PRODUCT_PACKAGES += ShengFaceUnlock
TARGET_EXCLUDES_AUDIOFX := true
$(call inherit-product, vendor/lineage/config/common_full_tablet_wifionly.mk)

# Apply identity and policy to this product rather than inheriting base defaults.
include device/xiaomi/sheng/product-common.mk
PRODUCT_NAME := lineage_sheng
