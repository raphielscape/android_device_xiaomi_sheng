# SPDX-License-Identifier: Apache-2.0
# helluvaOS on sheng: the AOSP product, then the parts of helluvaOS.
SHENG_AOSP_SOUNDS := false
$(call inherit-product, device/xiaomi/sheng/aosp_sheng.mk)
# The subject search takes about 4 seconds on this processor.
HELLUVA_DEPTH_EFFECT := true
$(call inherit-product, vendor/helluva/products/helluva_tablet.mk)

# The modules of Google have other package names, so these overlays replace the ones in device.mk.
ifneq ($(HELLUVA_GOOGLE_MODULES),false)
ifneq ($(wildcard vendor/google_modules/google_modules.mk),)
PRODUCT_PACKAGES += \
    NetworkStackGoogleResOverlaySheng \
    WifiGoogleResOverlaySheng
endif
endif

PRODUCT_NAME := helluva_sheng
