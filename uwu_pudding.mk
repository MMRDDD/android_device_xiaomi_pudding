#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Inherit from products. Most specific first.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)

# Inherit some common Lineage stuff.
UWU_DEVICE_TYPE := phone
UWU_SUPPORTS_TELEPHONY := true
UWU_MAINTAINER := Mairen
UWU_BUILDTYPE := RELEASE
$(call inherit-product, vendor/uwu/config/common.mk)

# Inherit from pudding device.
$(call inherit-product, device/xiaomi/pudding/device.mk)

# Remove unwanted packages
PRODUCT_PACKAGES += \
    RemovePackages

## Device identifier
PRODUCT_DEVICE := pudding
PRODUCT_NAME := pudding
PRODUCT_BUILD_PROP_OVERRIDES += DeviceProduct=$(PRODUCT_NAME)
PRODUCT_BRAND := Xiaomi
PRODUCT_MODEL := 25113PN0EC
PRODUCT_MANUFACTURER := xiaomi

BUILD_FINGERPRINT := Xiaomi/pudding/pudding:17/CP2A.260605.016/OS4.0.6.0.XPCCNXM:user/release-keys

# GMS
PRODUCT_GMS_CLIENTID_BASE := android-xiaomi
