# SPDX-License-Identifier: Apache-2.0
# helluvaOS on sheng: the AOSP product, then the parts of helluvaOS.
SHENG_AOSP_SOUNDS := false
$(call inherit-product, device/xiaomi/sheng/aosp_sheng.mk)
# The subject search takes about 4 seconds on this processor.
HELLUVA_DEPTH_EFFECT := true
$(call inherit-product, vendor/helluva/products/helluva_tablet.mk)

PRODUCT_NAME := helluva_sheng
