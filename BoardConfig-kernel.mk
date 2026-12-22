# SPDX-License-Identifier: Apache-2.0
# Prebuilt kernel package, written by tools/package_sheng_kernel.py. device.mk sets SHENG_KERNEL_DIR.
TARGET_NO_KERNEL := false
BOARD_KERNEL_VERSION := $(strip $(shell cat $(SHENG_KERNEL_DIR)/kernel.release))
BOARD_KERNEL_CONFIG_FILE := $(SHENG_KERNEL_DIR)/kernel.config
ifeq ($(BOARD_KERNEL_VERSION),)
$(error $(SHENG_KERNEL_DIR) has no kernel package)
endif

BOARD_PREBUILT_DTBIMAGE_DIR := $(SHENG_KERNEL_DIR)/dtb
BOARD_PREBUILT_DTBOIMAGE := $(SHENG_KERNEL_DIR)/dtbo.img

sheng-kernel-list = $(strip $(shell cat $(SHENG_KERNEL_DIR)/$(1)))
sheng-kernel-modules = $(addprefix $(SHENG_KERNEL_DIR)/modules/,$(call sheng-kernel-list,$(1).modules))

BOARD_SYSTEM_KERNEL_MODULES := $(call sheng-kernel-modules,system_dlkm)
BOARD_SYSTEM_KERNEL_MODULES_LOAD := $(call sheng-kernel-list,system_dlkm.modules.load)
BOARD_VENDOR_KERNEL_MODULES := $(call sheng-kernel-modules,vendor_dlkm)
BOARD_VENDOR_KERNEL_MODULES_LOAD := $(call sheng-kernel-list,vendor_dlkm.modules.load)
BOARD_VENDOR_RAMDISK_KERNEL_MODULES := $(call sheng-kernel-modules,vendor_ramdisk)
BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD := $(call sheng-kernel-list,vendor_ramdisk.modules.load)
BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD := \
    $(call sheng-kernel-list,vendor_ramdisk.modules.load.recovery)
BOARD_RECOVERY_KERNEL_MODULES := $(BOARD_VENDOR_RAMDISK_KERNEL_MODULES)
BOARD_RECOVERY_KERNEL_MODULES_LOAD := $(BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD)

# SM8550 permits AArch32 EL0 only on some of its cores.
BOARD_KERNEL_CMDLINE += sched_proxy_exec=0 allow_mismatched_32bit_el0
# mkbootimg uses its last --cmdline. Recovery turns off the boot-only logger.
BOARD_RECOVERY_MKBOOTIMG_ARGS = $(BOARD_MKBOOTIMG_ARGS) --cmdline "$(INTERNAL_KERNEL_CMDLINE) sheng_bootlog.enable=0 sheng_bootlog.test_timeout=0"
