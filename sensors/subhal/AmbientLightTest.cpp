// SPDX-License-Identifier: Apache-2.0

#include "AmbientLight.h"

#include <gtest/gtest.h>

#include <cmath>

namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper {
namespace {

TEST(LuxHistoryTest, WeightsDurationsInsteadOfCountingEvents) {
    LuxHistory main;
    main.Push(0, 10);
    main.Push(1000 * kMillisecond, 100);
    const auto now = 1500 * kMillisecond;
    const float fast = main.Average(now, kShortHorizon);
    const float slow = main.Average(now, kLongHorizon);
    EXPECT_GT(fast, slow);
    EXPECT_GT(fast, 55);
    main.Push(1200 * kMillisecond, 100);
    EXPECT_FLOAT_EQ(fast, main.Average(now, kShortHorizon));
    EXPECT_FLOAT_EQ(slow, main.Average(now, kLongHorizon));
    EXPECT_FLOAT_EQ(100, main.Average(4000 * kMillisecond, kLongHorizon));
}

TEST(LuxHistoryTest, RejectsMalformedAndOutOfOrderSamples) {
    LuxHistory main;
    EXPECT_TRUE(main.Push(100, 2));
    EXPECT_FALSE(main.Push(99, 500));
    EXPECT_FALSE(main.Push(101, NAN));
    EXPECT_FALSE(main.Push(102, INFINITY));
    EXPECT_FALSE(main.Push(103, -1));
    EXPECT_FLOAT_EQ(2, main.Latest());
    EXPECT_TRUE(main.Push(100, 0));
    EXPECT_FLOAT_EQ(0, main.Average(100, kShortHorizon));
}

TEST(LightSelectionTest, RearMustStayAboveBothWindows) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 100);
    rear.Push(0, 10);
    EXPECT_FLOAT_EQ(100, source.Select(0, main, rear));
    rear.Push(3000 * kMillisecond, 280);
    EXPECT_FLOAT_EQ(100, source.Select(4000 * kMillisecond, main, rear));
    EXPECT_TRUE(source.Pending());
    EXPECT_FLOAT_EQ(280, source.Select(6000 * kMillisecond, main, rear));
    EXPECT_TRUE(source.UsingRear());
    EXPECT_FALSE(source.Pending());
    rear.Push(6100 * kMillisecond, 10);
    EXPECT_FLOAT_EQ(100, source.Select(7200 * kMillisecond, main, rear));
    EXPECT_FALSE(source.UsingRear());
}

TEST(LightSelectionTest, RejectsTransientAndRestartsDebounceAfterDip) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 200);
    rear.Push(0, 10);
    source.Select(0, main, rear);
    rear.Push(100 * kMillisecond, 3000);
    rear.Push(990 * kMillisecond, 1);
    rear.Push(1000 * kMillisecond, 3000);
    EXPECT_FLOAT_EQ(200, source.Select(1500 * kMillisecond, main, rear));
    EXPECT_FLOAT_EQ(3000, source.Select(2000 * kMillisecond, main, rear));
    rear.Clear();
    EXPECT_FLOAT_EQ(200, source.Select(2001 * kMillisecond, main, rear));
    EXPECT_FALSE(source.UsingRear());
}

TEST(LightSelectionTest, FrontDarkeningSwitchesToStableRearThenBackToFront) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 300);
    rear.Push(0, 100);
    source.Select(0, main, rear);
    main.Push(100 * kMillisecond, 2);
    EXPECT_FLOAT_EQ(100, source.Select(1100 * kMillisecond, main, rear));
    main.Push(1200 * kMillisecond, 350);
    EXPECT_FLOAT_EQ(350, source.Select(2300 * kMillisecond, main, rear));
}

TEST(LightSelectionTest, DoesNotChatterInsideHysteresisBand) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 500);
    rear.Push(0, 495);
    source.Select(0, main, rear);
    rear.Push(100 * kMillisecond, 525);
    EXPECT_FLOAT_EQ(500, source.Select(4000 * kMillisecond, main, rear));
    EXPECT_FALSE(source.UsingRear());
}

TEST(LuxHistoryTest, ShortFlashBetweenCallbacksCannotPolluteRecovery) {
    LuxHistory rear;
    rear.Push(0, 400);
    rear.Push(100 * kMillisecond, 12000);
    rear.Push(2000 * kMillisecond, 50);
    rear.DiscardThrough(1900 * kMillisecond);
    EXPECT_FLOAT_EQ(50, rear.Average(2100 * kMillisecond, kLongHorizon));
    rear.DiscardThrough(2200 * kMillisecond);
    EXPECT_TRUE(rear.Empty());
}

TEST(TouchCoverTest, KeepsFirstSampleAndDoesNotContaminateEitherWindow) {
    TouchCover cover;
    LuxHistory main;
    cover.Set(true, 0);
    EXPECT_TRUE(cover.Sample(main, 10, 90));
    EXPECT_FALSE(cover.Sample(main, 100 * kMillisecond, 0));
    cover.Set(false, 500 * kMillisecond);
    EXPECT_FALSE(cover.Sample(main, 1400 * kMillisecond, 1));
    EXPECT_TRUE(cover.Sample(main, 1500 * kMillisecond, 90));
    EXPECT_FLOAT_EQ(90, main.Average(1600 * kMillisecond, kLongHorizon));
    EXPECT_FLOAT_EQ(90, main.Average(1600 * kMillisecond, kShortHorizon));
}

TEST(LightSelectionTest, SmallBrighteningCanRestoreMainAfterSustainedChange) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 100);
    rear.Push(0, 170);
    EXPECT_FLOAT_EQ(170, source.Select(0, main, rear));
    main.Push(1000 * kMillisecond, 220);
    EXPECT_FLOAT_EQ(170, source.Select(5000 * kMillisecond, main, rear));
    EXPECT_TRUE(source.Pending());
    EXPECT_FLOAT_EQ(220, source.Select(6000 * kMillisecond, main, rear));
    EXPECT_FALSE(source.UsingRear());
}

TEST(LightSelectionTest, SmallRearRiseAloneCannotTakeOverFromMain) {
    LuxHistory main, rear;
    LightSelection source;
    main.Push(0, 100);
    rear.Push(0, 90);
    source.Select(0, main, rear);
    rear.Push(1000 * kMillisecond, 220);
    EXPECT_FLOAT_EQ(100, source.Select(6500 * kMillisecond, main, rear));
    EXPECT_FALSE(source.UsingRear());
}

TEST(TouchCoverTest, IgnoresInitialReleaseAndHoldsAcrossRepeatedTouches) {
    TouchCover cover;
    cover.Set(false, 0);
    EXPECT_FALSE(cover.Blocks(1));
    cover.Set(true, 10);
    EXPECT_TRUE(cover.Blocks(5000 * kMillisecond));
    cover.Set(false, 5000 * kMillisecond);
    EXPECT_TRUE(cover.Blocks(5500 * kMillisecond));
    cover.Set(true, 5550 * kMillisecond);
    cover.Set(false, 5600 * kMillisecond);
    EXPECT_TRUE(cover.Blocks(6500 * kMillisecond));
    EXPECT_FALSE(cover.Blocks(6600 * kMillisecond));
}

}  // namespace
}  // namespace android::hardware::sensors::V2_1::subhal::implementation::qsh_wrapper
