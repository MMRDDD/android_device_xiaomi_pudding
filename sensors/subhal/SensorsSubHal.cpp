/*
 * Copyright (C) 2025 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "SensorsSubHal.h"

#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/stringprintf.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>

using ::android::base::StringPrintf;
using ::android::hardware::sensors::V1_0::AdditionalInfoType;
using ::android::hardware::sensors::V1_0::SensorFlagBits;
using ::android::hardware::sensors::V2_0::implementation::ScopedWakelock;
using ::android::hardware::sensors::V2_1::SensorInfo;
using ::android::hardware::sensors::V2_1::SensorType;
using ::android::hardware::sensors::V2_1::implementation::ISensorsSubHal;

namespace android {
namespace hardware {
namespace sensors {
namespace V2_1 {
namespace subhal {
namespace implementation {
namespace qsh_wrapper {

namespace {
constexpr auto kLibName = "sensors.qsh.so";
constexpr auto kRearLightType = "xiaomi.sensor.back_lux";
constexpr auto kTorchProp = "vendor.sensors.torch";
constexpr int64_t kTorchHoldoffNs = 1800 * kMillisecond;
constexpr auto kTouchCover = static_cast<AdditionalInfoType>(
        static_cast<uint32_t>(AdditionalInfoType::AINFO_CUSTOM_START) + 0x5044);

int64_t NowNs() {
    timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
};  // anonymous namespace

SensorsSubHal::SensorsSubHal()
    : lib_handle_(dlopen(kLibName, RTLD_NOW), [](void* p) {
          if (p) dlclose(p);
      }) {
    if (!lib_handle_) {
        LOG(FATAL) << __func__ << ": dlopen " << kLibName << " failed, exiting";
    }

    auto get_sub_hal = reinterpret_cast<ISensorsSubHal* (*)(uint32_t*)>(
            dlsym(lib_handle_.get(), "sensorsHalGetSubHal_2_1"));
    if (get_sub_hal == nullptr) {
        LOG(FATAL) << "Missing sensorsHalGetSubHal_2_1 in " << kLibName;
    }
    uint32_t version = 0;
    impl_ = get_sub_hal(&version);
    if (impl_ == nullptr || version != SUB_HAL_2_1_VERSION) {
        LOG(FATAL) << "Invalid sensors Sub-HAL from " << kLibName << ", version " << version;
    }
}

SensorsSubHal::~SensorsSubHal() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        timer_changed_.notify_one();
    }
    if (timer_.joinable()) {
        timer_.join();
    }
}

Return<Result> SensorsSubHal::setOperationMode(OperationMode mode) {
    return impl_->setOperationMode(mode);
}

Return<Result> SensorsSubHal::activate(int32_t sensor_handle, bool enabled) {
    std::lock_guard<std::mutex> control_lock(control_mutex_);
    if (IsRearLight(sensor_handle)) {
        bool was_active;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            was_active = fw_rear_.active;
            fw_rear_.active = enabled;
        }
        Result result = UpdateRearLight();
        if (result != Result::OK) {
            std::lock_guard<std::mutex> lock(mutex_);
            fw_rear_.active = was_active;
        }
        return result;
    }

    // QSH 可能在 activate 返回前同步发送首个事件。
    bool previous = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = front_lights_.find(sensor_handle);
        if (it != front_lights_.end()) {
            previous = it->second.active;
            it->second.active = enabled;
        }
    }
    auto result = impl_->activate(sensor_handle, enabled);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = front_lights_.find(sensor_handle);
        if (it == front_lights_.end()) {
            return result;
        }
        if (!result.isOk() || result != Result::OK) {
            it->second.active = previous;
        }
        if (!it->second.active) {
            it->second.samples.Clear();
            it->second.selection = {};
        }
    }
    if (!result.isOk() || result != Result::OK) {
        return result;
    }
    if (UpdateRearLight() != Result::OK) {
        LOG(ERROR) << "Cannot update rear light for front handle " << sensor_handle;
    }
    return Result::OK;
}

Return<Result> SensorsSubHal::batch(int32_t sensor_handle, int64_t sampling_period_ns,
                                    int64_t max_report_latency_ns) {
    std::lock_guard<std::mutex> control_lock(control_mutex_);
    if (IsRearLight(sensor_handle)) {
        FrameworkRear previous;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            previous = fw_rear_;
            fw_rear_.sampling_period_ns = sampling_period_ns;
            fw_rear_.max_report_latency_ns = max_report_latency_ns;
        }
        Result result = UpdateRearLight();
        if (result != Result::OK) {
            std::lock_guard<std::mutex> lock(mutex_);
            fw_rear_ = previous;
        }
        return result;
    }

    Result ret = impl_->batch(sensor_handle, sampling_period_ns, max_report_latency_ns);
    bool front = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = front_lights_.find(sensor_handle);
        if (it != front_lights_.end() && ret == Result::OK) {
            it->second.sampling_period_ns = sampling_period_ns;
            front = true;
        }
    }
    if (front && UpdateRearLight() != Result::OK) {
        LOG(ERROR) << "Cannot batch rear light for front handle " << sensor_handle;
    }
    return ret;
}

Return<Result> SensorsSubHal::flush(int32_t sensor_handle) {
    return impl_->flush(sensor_handle);
}

Return<void> SensorsSubHal::registerDirectChannel(const SharedMemInfo& mem,
                                                  ISensors::registerDirectChannel_cb _hidl_cb) {
    return impl_->registerDirectChannel(mem, _hidl_cb);
}

Return<Result> SensorsSubHal::unregisterDirectChannel(int32_t channel_handle) {
    return impl_->unregisterDirectChannel(channel_handle);
}

Return<void> SensorsSubHal::configDirectReport(int32_t sensor_handle, int32_t channel_handle,
                                               RateLevel rate,
                                               ISensors::configDirectReport_cb _hidl_cb) {
    return impl_->configDirectReport(sensor_handle, channel_handle, rate, _hidl_cb);
}

Return<void> SensorsSubHal::getSensorsList_2_1(ISensors::getSensorsList_2_1_cb _hidl_cb) {
    std::vector<SensorInfo> sensors;
    impl_->getSensorsList_2_1([&](const auto& list) { sensors = list; });

    std::lock_guard<std::mutex> lock(mutex_);
    float rear_max_range = 0;
    for (const auto& sensor : sensors) {
        if (sensor.flags & SensorFlagBits::WAKE_UP) {
            wake_handles_.insert(sensor.sensorHandle);
        }
        if (sensor.typeAsString == kRearLightType && !(sensor.flags & SensorFlagBits::WAKE_UP)) {
            rear_handle_ = sensor.sensorHandle;
            rear_type_ = sensor.type;
            rear_max_range = sensor.maxRange;
        }
    }
    if (rear_handle_ < 0) {
        LOG(WARNING) << "no " << kRearLightType << ", passing through";
    }
    for (auto& sensor : sensors) {
        if (sensor.type != SensorType::LIGHT || rear_handle_ < 0) continue;
        front_lights_[sensor.sensorHandle].wake_up = sensor.flags & SensorFlagBits::WAKE_UP;
        sensor.maxRange = std::max(sensor.maxRange, rear_max_range);
        LOG(INFO) << "fusing " << sensor.name << " with rear light sensor";
    }

    _hidl_cb(sensors);
    return Void();
}

Return<Result> SensorsSubHal::injectSensorData_2_1(const Event& event) {
    if (event.sensorType == SensorType::ADDITIONAL_INFO) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (front_lights_.count(event.sensorHandle)) {
            const auto& info = event.u.additional;
            if (info.type == AdditionalInfoType::AINFO_BEGIN ||
                info.type == AdditionalInfoType::AINFO_END) {
                return Result::OK;
            }
            if (info.type == kTouchCover) {
                touch_.Set(info.u.data_float[0] != 0, event.timestamp);
                return Result::OK;
            }
        }
    }
    return impl_->injectSensorData_2_1(event);
}

Return<void> SensorsSubHal::debug(const hidl_handle& fd, const hidl_vec<hidl_string>& args) {
    impl_->debug(fd, args);
    if (fd.getNativeHandle() == nullptr || fd->numFds < 1) return Void();

    std::lock_guard<std::mutex> lock(mutex_);
    std::string out = StringPrintf("qsh_wrapper: rear 0x%x %s (fw: %d) lux=%.1f torch=%d cover=%d\n",
                                   rear_handle_, rear_on_ ? "on" : "off", fw_rear_.active,
                                   rear_samples_.Empty() ? -1.f : rear_samples_.Latest(),
                                   IsTorchSuppressed(), touch_.Blocks(NowNs()));
    for (const auto& [handle, front] : front_lights_) {
        out += StringPrintf("  front 0x%x active=%d lux=%.1f sent=%.1f source=%s\n", handle,
                            front.active, front.samples.Empty() ? -1.f : front.samples.Latest(),
                            front.sent_lux, front.selection.UsingRear() ? "rear" : "front");
    }
    write(fd->data[0], out.c_str(), out.size());
    return Void();
}

const std::string SensorsSubHal::getName() {
    return impl_->getName();
}

Return<Result> SensorsSubHal::initialize(const sp<IHalProxyCallback>& hal_proxy_callback) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        hal_proxy_callback_ = hal_proxy_callback;
        if (!timer_.joinable()) {
            timer_ = std::thread(&SensorsSubHal::RunTimer, this);
        }
    }
    return impl_->initialize(this);
}

Return<void> SensorsSubHal::onDynamicSensorsConnected(
        const hidl_vec<V1_0::SensorInfo>& sensor_infos) {
    return hal_proxy_callback_->onDynamicSensorsConnected(sensor_infos);
}

Return<void> SensorsSubHal::onDynamicSensorsDisconnected(const hidl_vec<int32_t>& sensor_handles) {
    return hal_proxy_callback_->onDynamicSensorsDisconnected(sensor_handles);
}

Return<void> SensorsSubHal::onDynamicSensorsConnected_2_1(
        const hidl_vec<V2_1::SensorInfo>& sensor_infos) {
    return hal_proxy_callback_->onDynamicSensorsConnected_2_1(sensor_infos);
}

void SensorsSubHal::postEvents(const std::vector<Event>& events, ScopedWakelock wakelock) {
    std::lock_guard<std::mutex> event_lock(event_mutex_);
    std::vector<Event> out;
    bool wake_up = false;
    bool dropped_wake_up = false;
    sp<IHalProxyCallback> callback;
    out.reserve(events.size());
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callback = hal_proxy_callback_;
        for (const auto& event : events) {
            if (rear_handle_ < 0) {
                out.push_back(event);
            } else if (event.sensorHandle == rear_handle_) {
                if (fw_rear_.active) {
                    out.push_back(event);
                }
                if ((!rear_on_ && !rear_enabling_) || event.sensorType != rear_type_) {
                    continue;
                }
                if (!IsTorchSuppressed() && event.timestamp > torch_off_ns_ + kTorchHoldoffNs) {
                    if (!rear_samples_.Push(event.timestamp, event.u.data[0])) {
                        continue;
                    }
                }
                EvaluateLights(event.timestamp, out, wake_up);
            } else if (auto it = front_lights_.find(event.sensorHandle);
                       it != front_lights_.end() && event.sensorType == SensorType::LIGHT) {
                auto& front = it->second;
                if (!front.active || !touch_.Sample(front.samples, event.timestamp, event.u.scalar)) {
                    dropped_wake_up |= front.wake_up;
                    continue;
                }
                EvaluateLights(event.timestamp, out, wake_up, event.sensorHandle);
            } else {
                out.push_back(event);
            }
        }
        // 混合批次中仅有的唤醒事件也可能被遮挡过滤，锁必须与剩余事件匹配。
        if (dropped_wake_up && !wake_up) {
            wake_up = std::any_of(out.begin(), out.end(), [this](const auto& event) {
                return wake_handles_.count(event.sensorHandle) != 0;
            });
        }
    }

    if (out.empty()) {
        return;
    }
    if ((wake_up || dropped_wake_up) && wake_up != wakelock.isLocked()) {
        wakelock = callback->createScopedWakelock(wake_up);
    }
    callback->postEvents(out, std::move(wakelock));
}

ScopedWakelock SensorsSubHal::createScopedWakelock(bool lock) {
    return hal_proxy_callback_->createScopedWakelock(lock);
}

bool SensorsSubHal::IsRearLight(int32_t sensor_handle) {
    std::lock_guard<std::mutex> lock(mutex_);
    return rear_handle_ >= 0 && sensor_handle == rear_handle_;
}

Result SensorsSubHal::UpdateRearLight() {
    int32_t rear;
    bool need, do_batch;
    int64_t sampling_period_ns = INT64_MAX, max_report_latency_ns;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (rear_handle_ < 0) return Result::OK;
        rear = rear_handle_;

        bool front_active = false;
        for (const auto& [handle, front] : front_lights_) {
            if (!front.active) continue;
            front_active = true;
            sampling_period_ns = std::min(sampling_period_ns, front.sampling_period_ns);
        }
        need = front_active || fw_rear_.active;
        if (fw_rear_.active) {
            sampling_period_ns = std::min(sampling_period_ns, fw_rear_.sampling_period_ns);
        }
        max_report_latency_ns = front_active ? 0 : fw_rear_.max_report_latency_ns;
        do_batch = need && (!rear_batched_ || sampling_period_ns != rear_sampling_period_ns_ ||
                            max_report_latency_ns != rear_max_report_latency_ns_);
        if (need == rear_on_ && !do_batch) return Result::OK;
    }

    Result ret = Result::OK;
    if (do_batch) ret = impl_->batch(rear, sampling_period_ns, max_report_latency_ns);
    bool do_activate;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (do_batch) {
            rear_sampling_period_ns_ = sampling_period_ns;
            rear_max_report_latency_ns_ = max_report_latency_ns;
            rear_batched_ = ret == Result::OK;
        }
        do_activate = ret == Result::OK && need != rear_on_;
        rear_enabling_ = do_activate && need;
    }
    if (do_activate) ret = impl_->activate(rear, need);

    std::lock_guard<std::mutex> lock(mutex_);
    rear_enabling_ = false;
    if (do_activate && ret == Result::OK) rear_on_ = need;
    if (!rear_on_) {
        rear_samples_.Clear();
    }
    return ret;
}

void SensorsSubHal::EvaluateLights(int64_t timestamp, std::vector<Event>& out, bool& wake_up,
                                  int32_t reporting_handle) {
    if (IsTorchSuppressed()) {
        rear_samples_.Clear();
    } else {
        // 即使闪光完全发生在两个采样之间，也要排除旧窗口里的闪光读数。
        rear_samples_.DiscardThrough(torch_off_ns_ + kTorchHoldoffNs);
    }
    for (auto& [handle, front] : front_lights_) {
        if (!front.active || front.samples.Empty()) {
            continue;
        }
        const int64_t now = std::max({timestamp, front.samples.Timestamp(),
                                      rear_samples_.Empty() ? int64_t{0} : rear_samples_.Timestamp()});
        const float lux = front.selection.Select(now, front.samples, rear_samples_);
        if (front.selection.Pending()) {
            Schedule(now + 250 * kMillisecond);
        }
        if (handle != reporting_handle && lux == front.sent_lux) {
            continue;
        }
        Event fused{};
        fused.sensorHandle = handle;
        fused.sensorType = SensorType::LIGHT;
        fused.timestamp = std::max(now, front.timestamp + 1);
        fused.u.scalar = lux;
        front.timestamp = fused.timestamp;
        front.sent_lux = lux;
        out.push_back(fused);
        wake_up |= front.wake_up;
    }
}

void SensorsSubHal::Schedule(int64_t deadline) {
    if (deadline < deadline_) {
        deadline_ = deadline;
        timer_changed_.notify_one();
    }
}

void SensorsSubHal::RunTimer() {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            while (!stopping_ && deadline_ > NowNs()) {
                if (deadline_ == INT64_MAX) {
                    timer_changed_.wait(lock);
                } else {
                    timer_changed_.wait_for(lock, std::chrono::nanoseconds(deadline_ - NowNs()));
                }
            }
            if (stopping_) {
                return;
            }
            deadline_ = INT64_MAX;
        }
        std::lock_guard<std::mutex> event_lock(event_mutex_);
        std::vector<Event> out;
        bool wake_up = false;
        sp<IHalProxyCallback> callback;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            EvaluateLights(NowNs(), out, wake_up);
            callback = hal_proxy_callback_;
        }
        if (!out.empty()) {
            callback->postEvents(out, callback->createScopedWakelock(wake_up));
        }
    }
}

bool SensorsSubHal::IsTorchSuppressed() {
    if (!torch_pi_) {
        torch_pi_ = __system_property_find(kTorchProp);
        if (!torch_pi_) return false;
    }
    uint32_t serial = __system_property_serial(torch_pi_);
    if (serial != torch_serial_) {
        __system_property_read_callback(
                torch_pi_,
                [](void* cookie, const char*, const char* value, uint32_t serial) {
                    auto& wrapper = *static_cast<SensorsSubHal*>(cookie);
                    const bool on = value[0] == '1';
                    int64_t off_ns;
                    if (value[0] == '0' && value[1] == ':' &&
                        ::android::base::ParseInt(value + 2, &off_ns, int64_t{1}, NowNs())) {
                        wrapper.torch_off_ns_ = off_ns;
                    } else if (wrapper.torch_on_ && !on) {
                        wrapper.torch_off_ns_ = NowNs();
                    }
                    wrapper.torch_on_ = on;
                    wrapper.torch_serial_ = serial;
                },
                this);
    }
    return torch_on_ || NowNs() - torch_off_ns_ < kTorchHoldoffNs;
}

}  // namespace qsh_wrapper
}  // namespace implementation
}  // namespace subhal
}  // namespace V2_1
}  // namespace sensors
}  // namespace hardware
}  // namespace android

ISensorsSubHal* sensorsHalGetSubHal_2_1(uint32_t* version) {
    static ::android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper::SensorsSubHal
            sub_hal;
    *version = SUB_HAL_2_1_VERSION;
    return &sub_hal;
}
