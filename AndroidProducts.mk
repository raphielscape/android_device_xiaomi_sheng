# SPDX-License-Identifier: Apache-2.0
PRODUCT_MAKEFILES := \
    $(LOCAL_DIR)/lineage_sheng.mk \
    $(LOCAL_DIR)/custom_sheng.mk \
    $(LOCAL_DIR)/aospa_sheng.mk

COMMON_LUNCH_CHOICES := \
    lineage_sheng-cp4a-user \
    lineage_sheng-cp4a-userdebug \
    lineage_sheng-cp4a-eng \
    custom_sheng-cp4a-user \
    custom_sheng-cp4a-userdebug \
    custom_sheng-cp4a-eng \
    aospa_sheng-cp4a-user \
    aospa_sheng-cp4a-userdebug \
    aospa_sheng-cp4a-eng
