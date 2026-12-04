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

# Kernel modules
BOARD_VENDOR_KERNEL_MODULES_LOAD += \
	cs35l43_dlkm.ko \
	stm_st54se_gpio.ko \
	stm_nfc_i2c.ko \
	synaptics_tcm2.ko

BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD += \
    synaptics_tcm2.ko

BOOT_KERNEL_MODULES += \
    synaptics_tcm2.ko

# Init property overrides
$(call soong_config_set,libinit,vendor_init_lib,//device/xiaomi/pudding/init:libinit_pudding)

# Properties
TARGET_ODM_PROP += $(DEVICE_PATH)/configs/properties/odm.prop
TARGET_VENDOR_PROP += $(DEVICE_PATH)/configs/properties/vendor.prop

# 安全元件
TARGET_FS_CONFIG_GEN += $(DEVICE_PATH)/configs/config.fs
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor

# Inherit from the proprietary version
include vendor/xiaomi/pudding/BoardConfigVendor.mk
