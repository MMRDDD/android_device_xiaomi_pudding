#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Inherit from sm8650-common
$(call inherit-product, device/xiaomi/sm8850-common/common.mk)

# Get non-open-source specific aspects
$(call inherit-product, vendor/xiaomi/pudding/pudding-vendor.mk)

# ART
PRODUCT_SYSTEM_PROPERTIES += \
    dalvik.vm.foreground-heap-growth-multiplier=2.5 \
    dalvik.vm.jitinitialsize=64m \
    dalvik.vm.jitmaxsize=256m \
    dalvik.vm.jitthreshold=1000 \
    dalvik.vm.usap_pool_enabled=true \
    dalvik.vm.pr_dexopt_async_for_ota=true \
    dalvik.vm.systemservercompilerfilter=everything \
    dalvik.vm.dex2oat-cpu-set=0,1,2,3,4,5,6,7 \
    dalvik.vm.dex2oat-threads=8 \
    dalvik.vm.boot-dex2oat-cpu-set=0,1,2,3,4,5,6,7 \
    dalvik.vm.boot-dex2oat-threads=8 \
    dalvik.vm.image-dex2oat-cpu-set=0,1,2,3,4,5,6,7 \
    dalvik.vm.image-dex2oat-threads=8

# 系统和供应商分区已固定这些属性，产品分区在两者之后加载。
PRODUCT_PRODUCT_PROPERTIES += \
    dalvik.vm.isa.arm64.features=runtime \
    dalvik.vm.dex2oat-minidebuginfo=false \
    dalvik.vm.minidebuginfo=false \
    dalvik.vm.madvise.odexfile.size=2147483647 \
    dalvik.vm.madvise.vdexfile.size=2147483647

PRODUCT_SYSTEM_PROPERTIES += \
    pm.dexopt.ab-ota=assume-verified \
    pm.dexopt.ab-ota.concurrency=6 \
    pm.dexopt.bg-dexopt=everything \
    pm.dexopt.bg-dexopt.concurrency=2 \
    pm.dexopt.boot-after-ota=assume-verified \
    pm.dexopt.boot-after-ota.concurrency=6 \
    pm.dexopt.boot-after-mainline-update=assume-verified \
    pm.dexopt.boot-after-mainline-update.concurrency=6 \
    pm.dexopt.cmdline=everything \
    pm.dexopt.downgrade_after_inactive_days=30 \
    pm.dexopt.first-boot=everything \
    pm.dexopt.first-boot.concurrency=2 \
    pm.dexopt.inactive=everything \
    pm.dexopt.install=everything \
    pm.dexopt.install-bulk=everything \
    pm.dexopt.install-bulk-downgraded=everything \
    pm.dexopt.install-bulk-secondary=everything \
    pm.dexopt.install-bulk-secondary-downgraded=everything \
    pm.dexopt.install-fast=everything

# Audio
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/audio/audio_module_config_primary.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio/audio_module_config_primary.xml

# Camera
$(call inherit-product, device/xiaomi/pudding-miuicamera/device.mk)

PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator-V1-ndk.vendor \
    vendor.qti.hardware.camera.offlinecamera-V2-ndk.vendor

# Euicc
PRODUCT_PACKAGES += \
    XiaomiEuicc \
    XiaomiEsimSwitcher

$(call inherit-product-if-exists, vendor/xiaomi/location/location.mk)

# Xiaomi transit
ifneq ($(wildcard vendor/xiaomi/mi-transit/mi-transit.mk),)
$(call inherit-product, vendor/xiaomi/mi-transit/mi-transit.mk)
PRODUCT_ODM_PROPERTIES += \
    ro.vendor.se.chip.model=ST54L \
    ro.vendor.se.type=eSE,HCE,UICC
endif

# Memory
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/init/init.pudding.memory.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.pudding.memory.rc

PRODUCT_SYSTEM_PROPERTIES += \
    ro.lmk.delay_monitors_until_boot=true \
    ro.lmk.swap_compression_ratio=4 \
    ro.lmk.swap_free_low_percentage=0

PRODUCT_VENDOR_PROPERTIES += \
    dalvik.vm.heapstartsize=8m \
    dalvik.vm.heapgrowthlimit=512m \
    dalvik.vm.heapminfree=512k

# NT synchronization
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/ueventd/ntsync.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.d/ntsync.rc

# Overlays
PRODUCT_PACKAGES += \
    FrameworksResPudding \
    NfcOverlayPudding \
    PuddingEuiccOverlay \
    SettingsOverlayPudding \
    SettingsProviderOverlayPudding \
    SystemUIResPudding \
    WifiOverlayPudding

# Scheduling policies
PRODUCT_PACKAGES += \
    SchedulingSettings \
    uwu-scheduling-service

PRODUCT_SYSTEM_SERVER_JARS_EXTRA += system_ext:uwu-scheduling-service

# Sensors
PRODUCT_PACKAGES += \
    pudding-flash-monitor \
    pudding-touch-cover \
    sensors.qsh_wrapper

PRODUCT_SYSTEM_SERVER_JARS_EXTRA += system_ext:pudding-touch-cover

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH)
