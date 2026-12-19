// SPDX-License-Identifier: Apache-2.0

#include <cstring>
#include <sys/sysinfo.h>
#include <unistd.h>

#define _REALLY_INCLUDE_SYS__SYSTEM_PROPERTIES_H_
#include <sys/_system_properties.h>

#include <android-base/logging.h>
#include <android-base/properties.h>

#include "vendor_init.h"

static void OverrideProperty(const char* name, const char* value) {
    auto* property = const_cast<prop_info*>(__system_property_find(name));
    const auto value_length = std::strlen(value);
    const int result = property != nullptr
            ? __system_property_update(property, value, value_length)
            : __system_property_add(name, std::strlen(name), value, value_length);
    if (result != 0) {
        LOG(ERROR) << "Failed to override property " << name;
    }
}

void vendor_load_properties() {
    if (access("/system/bin/recovery", F_OK) == 0 ||
        android::base::GetProperty("ro.bootmode", "") == "charger") {
        return;
    }

    // 通用产品配置在最后加载的 product 分区固定了 SystemUI 编译过滤器。
    OverrideProperty("dalvik.vm.systemuicompilerfilter", "everything");

    struct sysinfo info;
    if (sysinfo(&info) != 0) {
        PLOG(ERROR) << "无法读取内存容量，沿用默认堆目标利用率";
    } else if (info.totalram * info.mem_unit < (13ULL << 30)) {
        OverrideProperty("dalvik.vm.heaptargetutilization", "0.8");
    }

    OverrideProperty("ro.product.brand", "Xiaomi");
    OverrideProperty("ro.product.manufacturer", "Xiaomi");

    OverrideProperty("ro.build.flavor", "missi-user");
    OverrideProperty("ro.build.product", "missi");

    OverrideProperty("ro.product.system.brand", "Xiaomi");
    OverrideProperty("ro.product.system.device", "missi");
    OverrideProperty("ro.product.system.model", "missi");
    OverrideProperty("ro.product.system.name", "missi");

    OverrideProperty("ro.product.system_ext.device", "missi");
    OverrideProperty("ro.product.system_ext.manufacturer", "QUALCOMM");
    OverrideProperty("ro.product.system_ext.model", "missi");
    OverrideProperty("ro.product.system_ext.name", "missi");

    OverrideProperty("ro.product.vendor.device", "mivendor");
    OverrideProperty("ro.product.vendor.model", "Xiaomi for arm64");
    OverrideProperty("ro.product.vendor.name", "mivendor_sm8850");
    OverrideProperty("ro.vendor.build.version.sdk", "36");
}
