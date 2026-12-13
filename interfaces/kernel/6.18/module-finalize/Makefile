# SPDX-License-Identifier: Apache-2.0
# Last entry of TARGET_KERNEL_EXT_MODULES: kernel.mk runs it after the module
# stages have installed their modules. See tools/finalize_sheng_kernel_modules.py.
sheng_tools := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../../../tools)
sheng_python := $(abspath $(sheng_tools)/../../../../prebuilts/build-tools/path/linux-x86/python3)

.PHONY: all modules_install
all:
modules_install:
	$(sheng_python) $(sheng_tools)/finalize_sheng_kernel_modules.py \
	    --kernel-out $(O) --install-root $(INSTALL_MOD_PATH)
