# SPDX-License-Identifier: Apache-2.0
# Shared rules for the sheng 6.18 external module stages. vendor/lineage
# kernel.mk runs each stage in TARGET_KERNEL_EXT_MODULES order: the default
# goal, then modules_install. A generated stage Makefile sets:
#   SHENG_STAGE          output directory name under $(O)/sheng-modules
#   SHENG_STAGE_SRC      module source directory, relative to the k618 tree
#   SHENG_STAGE_TARGET   Kbuild goal (default: modules)
#   SHENG_STAGE_SYMBOLS  earlier stages whose Module.symvers this stage uses
#   SHENG_STAGE_ARGS     exact Kbuild variables of the stage
#   SHENG_STAGE_SHIP     modules of this stage that the product installs
# Paths come from KERNEL_SRC at make time, so the rules do not depend on the
# location of the ROM tree. MO= keeps objects out of the source tree.

SHENG_ACK := $(realpath $(KERNEL_SRC))
SHENG_K618 := $(patsubst %/ws/common,%,$(SHENG_ACK))
SHENG_TP := $(SHENG_K618)/vendor/qcom/opensource
SHENG_SOC := $(SHENG_K618)/soc
SHENG_MO_ROOT := $(abspath $(O))/sheng-modules

ifeq ($(SHENG_K618),$(SHENG_ACK))
$(error KERNEL_SRC must resolve to <k618>/ws/common, not '$(SHENG_ACK)')
endif

SHENG_STAGE_TARGET ?= modules
sheng_src := $(realpath $(SHENG_K618)/$(SHENG_STAGE_SRC))
sheng_mo := $(SHENG_MO_ROOT)/$(SHENG_STAGE)
sheng_symbols := $(foreach s,$(SHENG_STAGE_SYMBOLS),$(SHENG_MO_ROOT)/$(s)/Module.symvers)

ifeq ($(sheng_src),)
$(error $(SHENG_STAGE): missing source $(SHENG_K618)/$(SHENG_STAGE_SRC))
endif

# The recipes name $(MAKE) directly: GNU make gives its jobserver only to recipe
# lines that reference $(MAKE), and runs other sub-makes with -j1.
sheng_kbuild = -C $(SHENG_ACK) O=$(abspath $(O)) M=$(sheng_src) MO=$(sheng_mo) \
    $(if $(sheng_symbols),"KBUILD_EXTRA_SYMBOLS=$(sheng_symbols)") $(SHENG_STAGE_ARGS)

# Each module carries split BTF based on vmlinux. Kbuild relinks a module when
# vmlinux changes only in kernel builds (KBUILD_BUILTIN), not for M= stages, so
# remove the stage's linked modules when vmlinux is newer than their last link.
sheng_vmlinux := $(abspath $(O))/vmlinux
sheng_linked := $(sheng_mo)/.sheng-vmlinux-linked

.PHONY: all modules_install
all:
	mkdir -p $(sheng_mo)
	if [ ! $(sheng_linked) -nt $(sheng_vmlinux) ]; then \
		find $(sheng_mo) -path $(sheng_mo)/.install -prune -o -name '*.ko' -type f -exec rm -f {} +; \
	fi
	$(MAKE) $(sheng_kbuild) $(SHENG_STAGE_TARGET)
	touch $(sheng_linked)

# Kbuild installs (strips and signs) every module of the stage into a scratch
# tree; only the shipped modules go to INSTALL_MOD_PATH. Some stages build
# modules that another stage provides, or that the product does not use.
sheng_scratch := $(sheng_mo)/.install
modules_install:
ifneq ($(SHENG_STAGE_SHIP),)
	rm -rf $(sheng_scratch)
	$(MAKE) $(sheng_kbuild) modules_install INSTALL_MOD_PATH=$(sheng_scratch)
	release=$$(cat $(abspath $(O))/include/config/kernel.release) && \
	dest=$(abspath $(INSTALL_MOD_PATH))/lib/modules/$$release/updates && mkdir -p $$dest && \
	for module in $(SHENG_STAGE_SHIP); do \
		found=$$(find $(sheng_scratch)/lib/modules/$$release -name $$module -type f); \
		[ $$(echo "$$found" | grep -c .) = 1 ] || { echo "$(SHENG_STAGE): expected one $$module, found: $$found" >&2; exit 1; }; \
		cp $$found $$dest/; \
	done
endif
