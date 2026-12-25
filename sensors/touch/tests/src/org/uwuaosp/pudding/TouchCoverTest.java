/*
 * SPDX-License-Identifier: Apache-2.0
 */

package org.uwuaosp.pudding;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

/** 验证横屏坐标映射、并发触点以及清除旧手势的时机。 */
public final class TouchCoverTest {
    private final TouchCover mCover = new TouchCover();

    @Test
    public void rotationMovesProtectionToOppositeEdge() {
        mCover.configure(true, 2656, 1220, 1220);
        mCover.updatePointer(0, 100, 1100);
        assertTrue(mCover.isCovered());
        mCover.configure(false, 2656, 1220, 1220);
        assertFalse(mCover.isCovered());
        mCover.updatePointer(0, 100, 1100);
        assertFalse(mCover.isCovered());
        mCover.updatePointer(0, 2556, 1100);
        assertTrue(mCover.isCovered());
    }

    @Test
    public void resolutionChangeRescalesPhysicalBorder() {
        mCover.configure(true, 2400, 1200, 1200);
        mCover.updatePointer(0, 600, 100);
        assertTrue(mCover.isCovered());
        mCover.configure(true, 1200, 600, 1200);
        assertFalse(mCover.isCovered());
        mCover.updatePointer(0, 600, 100);
        assertFalse(mCover.isCovered());
        mCover.updatePointer(0, 300, 50);
        assertTrue(mCover.isCovered());
        mCover.updatePointer(0, 375, 50);
        assertFalse(mCover.isCovered());
        mCover.configure(false, 1200, 600, 1200);
        mCover.updatePointer(0, 825, 50);
        assertTrue(mCover.isCovered());
        mCover.updatePointer(0, 1200, 50);
        assertFalse(mCover.isCovered());
    }

    @Test
    public void lastPointerLeavingReleasesCover() {
        mCover.configure(true, 2400, 1200, 1200);
        mCover.updatePointer(31, 50, 30);
        mCover.updatePointer(4, 120, 330);
        mCover.removePointer(4);
        assertTrue(mCover.isCovered());
        mCover.updatePointer(31, 1000, 30);
        assertFalse(mCover.isCovered());
        mCover.updatePointer(4, 120, 330);
        mCover.removePointer(4);
        assertFalse(mCover.isCovered());
    }

    @Test
    public void unrelatedDisplayChangePreservesTouchUntilCancelled() {
        mCover.configure(false, 2400, 1200, 1200);
        mCover.updatePointer(3, 2200, 40);
        mCover.configure(false, 2400, 1200, 1200);
        assertTrue(mCover.isCovered());
        mCover.clear();
        assertFalse(mCover.isCovered());
    }
}
