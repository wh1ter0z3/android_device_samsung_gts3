# Copyright (C) 2026 The gts3lwifi-mainline project
# SPDX-License-Identifier: Apache-2.0
#
# The parts of the vendor image for gsi-init's standalone mode (no pmOS on the
# tablet): it loads the kernel's modules and the firmware from here, and runs
# busybox and gsi-login from here. What this tree doesn't hold
# comes from standalone/out/, filled before the build by:
#   standalone/fetch.sh                          open firmware, busybox (lock.txt)
#   standalone/import-modules.sh <kernel .apk>   the kernel's modules
# Nothing from Samsung or Qualcomm: the tablet's own firmware is read from its
# partitions at boot, through the links in links/ (gen-links.py).

GTS3_SO := $(DEVICE_PATH)/standalone/out

ifeq ($(wildcard $(GTS3_SO)/busybox),)
$(error $(GTS3_SO)/busybox missing: run device/samsung/gts3/standalone/fetch.sh)
endif
GTS3_KVER := $(notdir $(patsubst %/,%,$(dir $(firstword $(wildcard $(GTS3_SO)/modules/*/modules.dep)))))
ifeq ($(GTS3_KVER),)
$(error no kernel modules in $(GTS3_SO)/modules: run device/samsung/gts3/standalone/import-modules.sh <kernel .apk>)
endif

PRODUCT_PACKAGES += \
    gsi-login \
    gts3-modprobe.conf \
    gts3-busybox \
    gts3-part-apnhlos \
    gts3-part-modem \
    gts3-part-system \
    gts3-part-efs \
    gts3-standalone-links

# The firmware Linux distributions ship (linux-firmware, wireless-regdb):
# Wi-Fi and Bluetooth firmware, the GPU's microcode; Samsung's parts are links
GTS3_FW := \
    ath10k/QCA6174/hw3.0/firmware-6.bin \
    ath10k/QCA6174/hw3.0/board-2.bin \
    ath10k/QCA6174/hw3.0/board.bin.zst \
    ath10k/QCA6174/hw3.0/notice_ath10k_firmware-6.txt \
    qca/rampatch_00440302.bin \
    qca/nvm_00440302.bin \
    qcom/a530_pfp.fw \
    qcom/a530_pm4.fw \
    qcom/a530v3_gpmu.fw2 \
    regulatory.db \
    regulatory.db.p7s \
    WHENCE.linux-firmware
PRODUCT_COPY_FILES += \
    $(foreach f,$(GTS3_FW),$(GTS3_SO)/firmware/$(f):$(TARGET_COPY_OUT_VENDOR)/firmware/$(f))

# ueventd's index (modalias_handling: it reads /vendor/lib/modules itself) and
# the list gsi-init loads before Android starts
PRODUCT_COPY_FILES += \
    $(GTS3_SO)/modules-index/modules.dep:$(TARGET_COPY_OUT_VENDOR)/lib/modules/modules.dep \
    $(GTS3_SO)/modules-index/modules.alias:$(TARGET_COPY_OUT_VENDOR)/lib/modules/modules.alias \
    $(GTS3_SO)/modules-index/modules.softdep:$(TARGET_COPY_OUT_VENDOR)/lib/modules/modules.softdep \
    $(DEVICE_PATH)/standalone/modules.load:$(TARGET_COPY_OUT_VENDOR)/lib/modules/modules.load.gts3

# The kernel's modules, as depmod laid them out (busybox's modprobe reads
# /lib/modules/<version>/). Kernel modules are ELF files, hence
# BUILD_BROKEN_ELF_PREBUILT_PRODUCT_COPY_FILES in BoardConfig.mk.
PRODUCT_COPY_FILES += \
    $(foreach f,$(shell cd $(GTS3_SO)/modules/$(GTS3_KVER) && find . -type f | sed 's|^\./||' | sort), \
        $(GTS3_SO)/modules/$(GTS3_KVER)/$(f):$(TARGET_COPY_OUT_VENDOR)/lib/modules/$(GTS3_KVER)/$(f))
