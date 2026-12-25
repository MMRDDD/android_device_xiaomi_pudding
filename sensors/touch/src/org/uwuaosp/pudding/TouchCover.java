/*
 * SPDX-License-Identifier: Apache-2.0
 */

package org.uwuaosp.pudding;

/** 将机身顶部的原厂保护区映射到横屏坐标，并按触点编号跟踪遮挡。 */
final class TouchCover {
    private static final int SENSOR_DEPTH_PX = 750;
    private static final int SENSOR_WIDTH_PX = 1440;

    private int mLeft;
    private int mRight;
    private int mTop;
    private int mBottom;
    private int mPointers;

    void configure(boolean sensorOnLeft, int width, int height, int physicalWidth) {
        float scale = (float) height / physicalWidth;
        int depth = Math.round(SENSOR_DEPTH_PX * scale);
        int span = Math.min(height, Math.round(SENSOR_WIDTH_PX * scale));
        int left = sensorOnLeft ? 0 : width - depth;
        int right = sensorOnLeft ? depth : width;
        int top = sensorOnLeft ? height - span : 0;
        int bottom = sensorOnLeft ? height : span;
        if (mLeft != left || mRight != right || mTop != top || mBottom != bottom) {
            clear();
            mLeft = left;
            mRight = right;
            mTop = top;
            mBottom = bottom;
        }
    }

    void updatePointer(int id, float x, float y) {
        int px = Math.round(x);
        int py = Math.round(y);
        if (px >= mLeft && px < mRight && py >= mTop && py < mBottom) {
            mPointers |= 1 << id;
        } else {
            removePointer(id);
        }
    }

    void removePointer(int id) {
        mPointers &= ~(1 << id);
    }

    void clear() {
        mPointers = 0;
    }

    boolean isCovered() {
        return mPointers != 0;
    }
}
