// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <deque>

namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper {

constexpr int64_t kMillisecond = 1000000;
constexpr int64_t kShortHorizon = 1000 * kMillisecond;
constexpr int64_t kLongHorizon = 3000 * kMillisecond;
constexpr int64_t kSmallBrighteningDelay = 5000 * kMillisecond;

class LuxHistory {
  public:
    bool Push(int64_t timestamp, float lux);
    float Average(int64_t now, int64_t horizon) const;
    bool Held(int64_t now, float threshold, bool brightening, int64_t duration) const;
    void DiscardThrough(int64_t timestamp);
    bool Empty() const { return samples_.empty(); }
    float Latest() const { return samples_.back().lux; }
    int64_t Timestamp() const { return samples_.back().timestamp; }
    void Clear() { samples_.clear(); }

  private:
    struct Sample {
        int64_t timestamp;
        float lux;
    };
    std::deque<Sample> samples_;
};

class LightSelection {
  public:
    float Select(int64_t now, const LuxHistory& main, const LuxHistory& rear);
    bool UsingRear() const { return rear_; }
    bool Pending() const { return pending_; }

  private:
    bool rear_ = false;
    bool pending_ = false;
    float main_reference_ = -1;
    float rear_reference_ = -1;
};

class TouchCover {
  public:
    void Set(bool covered, int64_t timestamp);
    bool Blocks(int64_t timestamp) const { return covered_ || timestamp < resume_; }
    bool Sample(LuxHistory& main, int64_t timestamp, float lux) const;

  private:
    bool covered_ = false;
    int64_t resume_ = 0;
};

}  // namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper
