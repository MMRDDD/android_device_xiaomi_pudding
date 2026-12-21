#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/xiaomi/pudding
TARGET_OPT_IN_OSS_KERNEL := true

# Inherit from sm8650-common
include device/xiaomi/sm8850-common/BoardConfigCommon.mk

# Camera
include device/xiaomi/pudding-miuicamera/BoardConfig.mk

# Display
TARGET_SCREEN_DENSITY := 420

# Memory
BOARD_KERNEL_CMDLINE += workqueue.power_efficient=1 memcomp.compressor=qpace-lzq

# Kernel modules
BOARD_VENDOR_KERNEL_MODULES_LOAD := $(filter-out zram.ko zsmalloc.ko,$(BOARD_VENDOR_KERNEL_MODULES_LOAD))
BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD := $(filter-out zram.ko zsmalloc.ko,$(BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD))
BOOT_KERNEL_MODULES := $(filter-out zram.ko zsmalloc.ko,$(BOOT_KERNEL_MODULES))

# 在启动第一阶段注册 memcomp 压缩后端。
BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD += crypto_zstdp.ko qpace_lzq.ko

BOARD_VENDOR_KERNEL_MODULES_LOAD += \
	crypto_zstdp.ko \
	qpace_lzq.ko \
	cs35l43_dlkm.ko \
	synaptics_tcm2.ko \
	stm_nfc_i2c.ko \
	stm_st54se_gpio.ko \
	sc96281_comp.ko

BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD += \
    crypto_zstdp.ko \
    qpace_lzq.ko \
    synaptics_tcm2.ko \
    sc96281_comp.ko

BOOT_KERNEL_MODULES += \
    crypto_zstdp.ko \
    qpace_lzq.ko \
    synaptics_tcm2.ko \
    sc96281_comp.ko

# Init property overrides
$(call soong_config_set,libinit,vendor_init_lib,//device/xiaomi/pudding/init:libinit_pudding)

# Properties
TARGET_ODM_PROP += $(DEVICE_PATH)/configs/properties/odm.prop
TARGET_VENDOR_PROP += $(DEVICE_PATH)/configs/properties/vendor.prop

# Sepolicy
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor
# 复用公共设备树实际选用的 PowerShare 域，兼容不同的 HAL 命名空间。
BOARD_SEPOLICY_M4DEFS += pudding_powershare_domain=$(basename $(notdir $(wildcard device/xiaomi/sm8850-common/sepolicy/vendor/hal_*_powershare_default.te)))

# Inherit from the proprietary version
include vendor/xiaomi/pudding/BoardConfigVendor.mk
