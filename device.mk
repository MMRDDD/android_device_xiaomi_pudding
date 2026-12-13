#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Inherit from sm8650-common
$(call inherit-product, device/xiaomi/sm8850-common/common.mk)

# Get non-open-source specific aspects
$(call inherit-product, vendor/xiaomi/pudding/pudding-vendor.mk)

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

# Xiaomi transit
ifneq ($(wildcard vendor/xiaomi/mi-transit/mi-transit.mk),)
$(call inherit-product, vendor/xiaomi/mi-transit/mi-transit.mk)
PRODUCT_ODM_PROPERTIES += \
    ro.vendor.se.chip.model=ST54L \
    ro.vendor.se.type=eSE,HCE,UICC
endif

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

# Sensors
PRODUCT_PACKAGES += \
    pudding-flash-monitor \
    sensors.qsh_wrapper

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH)
