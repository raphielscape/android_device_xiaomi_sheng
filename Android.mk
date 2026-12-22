# SPDX-License-Identifier: Apache-2.0
LOCAL_PATH := $(call my-dir)

ifeq ($(TARGET_DEVICE),sheng)
include $(call all-makefiles-under,$(LOCAL_PATH))
include device/xiaomi/sheng/configs/audio/harman/Android.mk
endif
