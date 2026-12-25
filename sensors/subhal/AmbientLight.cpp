// SPDX-License-Identifier: Apache-2.0

#include "AmbientLight.h"

#include <algorithm>
#include <cmath>

namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper {

bool LuxHistory::Push(int64_t timestamp, float lux) {
    if (!std::isfinite(lux) || lux < 0 || timestamp < 0 ||
        (!Empty() && timestamp < Timestamp())) {
        return false;
    }
    // 窗口起点的读数一直有效到下一个样本到达。
    while (samples_.size() > 1 && samples_[1].timestamp <= timestamp - kSmallBrighteningDelay) {
        samples_.pop_front();
    }
    if (!Empty() && timestamp == Timestamp()) {
        samples_.back().lux = lux;
    } else {
        samples_.push_back({timestamp, lux});
    }
    return true;
}

void LuxHistory::DiscardThrough(int64_t timestamp) {
    while (!Empty() && samples_.front().timestamp <= timestamp) {
        samples_.pop_front();
    }
}

float LuxHistory::Average(int64_t now, int64_t horizon) const {
    // 与系统亮度控制器共用线性时间权重，最后一个读数向前预测 100 毫秒。
    const auto integral = [](double t) { return t * (0.5 * t + kLongHorizon); };
    double end = integral(100 * kMillisecond);
    double sum = 0;
    double weights = 0;
    for (auto i = samples_.rbegin(); i != samples_.rend(); ++i) {
        const int64_t start = std::max(i->timestamp - now, -horizon);
        const double weight = end - integral(start);
        sum += weight * i->lux;
        weights += weight;
        end -= weight;
        if (start == -horizon) {
            break;
        }
    }
    return sum / weights;
}

bool LuxHistory::Held(int64_t now, float threshold, bool brightening, int64_t duration) const {
    for (auto i = samples_.rbegin(); i != samples_.rend(); ++i) {
        if (brightening ? i->lux <= threshold : i->lux >= threshold) {
            return false;
        }
        if (now - i->timestamp >= duration) {
            return true;
        }
    }
    return false;
}

namespace {
// 来自 pudding 原厂 framework-ext-res 的照度曲线，横纵坐标单位均为 lux。
struct Point {
    float lux;
    float threshold;
};

constexpr Point kBrightening[] = {
        {0, 2}, {3, 6}, {4, 8.51f}, {6, 13.66f}, {7, 14.84f}, {8, 15.46f}, {9, 17.22f},
        {15, 28.44f}, {30, 160}, {600, 992.58f}, {1677.4f, 3000}, {2000, 4038.77f},
        {2500, 5738.77f}, {3000, 7538.77f}, {8500, 13038.8f},
};

constexpr Point kDarkening[] = {
        {0, 0}, {1, 0.32f}, {7, 3.53f}, {8, 3.8f}, {9, 4.1f}, {10, 4.45f}, {11, 4.82f},
        {12, 5.2f}, {13, 5.58f}, {14, 6.05f}, {15, 6.9f}, {30, 15.83f}, {199, 34.31f},
        {200, 41.39f}, {360, 45.34f}, {600, 216.99f}, {1010.47f, 600}, {3000, 2052.56f},
        {20000, 10012},
};

template <size_t N>
float Interpolate(const Point (&curve)[N], float lux, bool small = false) {
    float value = curve[0].threshold;
    for (size_t i = 1; i < N; ++i) {
        const auto& point = curve[i];
        float next = point.threshold;
        if (small && point.lux > 10) {
            next = std::max(value, 0.6f * next + 0.4f * point.lux);
        }
        if (lux <= point.lux) {
            const float start = curve[i - 1].lux;
            return value + (next - value) * ((lux - start) / (point.lux - start));
        }
        value = next;
    }
    return value;
}

struct Reading {
    float fast;
    float slow;
    float bright;
    bool brightening;
    bool darkening;
    bool pending;
};

Reading Evaluate(const LuxHistory& samples, int64_t now, float reference) {
    const float fast = samples.Average(now, kShortHorizon);
    const float slow = samples.Average(now, kLongHorizon);
    // 两种面板的高亮模式起点均为 4475 lux。
    const float bright = reference > 4475 ? reference + 1 : Interpolate(kBrightening, reference);
    const float dark = Interpolate(kDarkening, reference);
    const bool small = fast < bright && reference <= 4475;
    const float threshold = small ? Interpolate(kBrightening, reference, true) : bright;
    const int64_t delay = small ? kSmallBrighteningDelay : 1000 * kMillisecond;
    const bool brightening = fast > threshold && slow > threshold &&
            samples.Held(now, threshold, true, delay);
    const bool darkening = fast < dark && samples.Held(now, dark, false, 1000 * kMillisecond);
    const bool pending = (now - samples.Timestamp() < kLongHorizon &&
                          (fast != samples.Latest() || slow != samples.Latest())) ||
            (now - samples.Timestamp() < delay && samples.Latest() > threshold && !brightening) ||
            (now - samples.Timestamp() < 1000 * kMillisecond && samples.Latest() < dark &&
             !darkening);
    return {fast, slow, bright, brightening, darkening, pending};
}
}  // namespace

float LightSelection::Select(int64_t now, const LuxHistory& main, const LuxHistory& rear) {
    if (rear.Empty()) {
        rear_ = false;
        pending_ = false;
        main_reference_ = main.Average(now, kShortHorizon);
        rear_reference_ = -1;
        return main.Latest();
    }

    if (main_reference_ < 0) {
        main_reference_ = main.Average(now, kShortHorizon);
        rear_ = rear.Average(now, kShortHorizon) > main_reference_;
    }
    if (rear_reference_ < 0) {
        rear_reference_ = rear.Average(now, kShortHorizon);
    }

    const Reading front = Evaluate(main, now, main_reference_);
    const Reading back = Evaluate(rear, now, rear_ ? rear_reference_ : main_reference_);
    if (rear_) {
        if (front.fast >= back.fast && (front.brightening || back.darkening || back.brightening)) {
            rear_ = false;
        }
    } else if (back.fast > front.fast &&
               (front.darkening || (back.brightening && back.fast > front.bright &&
                                    back.slow > front.bright))) {
        rear_ = true;
    }
    if (front.brightening || front.darkening) {
        main_reference_ = front.fast;
    }
    if (rear_ && (back.brightening || back.darkening || front.darkening)) {
        rear_reference_ = back.fast;
    }
    // 按变化上报的光感可能没有下一帧，窗口稳定前仍需重新判断。
    pending_ = front.pending || back.pending;
    // 滤波结果只控制选源，系统亮度控制器仍使用原始读数计算目标亮度。
    return rear_ ? rear.Latest() : main.Latest();
}

bool TouchCover::Sample(LuxHistory& main, int64_t timestamp, float lux) const {
    // 首次点亮仍需一个有效读数，遮挡期间的后续样本不能进入窗口。
    return (main.Empty() || !Blocks(timestamp)) && main.Push(timestamp, lux);
}

void TouchCover::Set(bool covered, int64_t timestamp) {
    if (covered_ && !covered) {
        resume_ = timestamp + 1000 * kMillisecond;
    }
    covered_ = covered;
}

}  // namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper
