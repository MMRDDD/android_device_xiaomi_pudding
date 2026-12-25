/*
 * SPDX-License-Identifier: Apache-2.0
 */

package org.uwuaosp.pudding;

import static android.view.Display.DEFAULT_DISPLAY;

import android.content.Context;
import android.database.ContentObserver;
import android.hardware.Sensor;
import android.hardware.SensorAdditionalInfo;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.os.Handler;
import android.os.UserHandle;
import android.provider.Settings;
import android.util.Slog;
import android.view.Display;
import android.view.DisplayInfo;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.WindowManagerPolicyConstants.PointerEventListener;

import com.android.internal.os.BackgroundThread;
import com.android.server.SystemService;
import com.android.server.UiThread;
import com.android.server.policy.WindowManagerPolicy.WindowManagerFuncs;

/** 横屏自动亮度启用时，仅向光感上报遮挡状态，触摸坐标留在窗口管理器所在进程。 */
public final class TouchCoverService extends SystemService
        implements DisplayManager.DisplayListener, PointerEventListener {
    private static final String TAG = "TouchCoverService";
    private static final int TOUCH_COVER = SensorAdditionalInfo.TYPE_CUSTOM_INFO + 0x5044;
    private static final int RETRY_MS = 250;
    private static final int MAX_RETRY_MS = 30_000;

    private final Handler mUi = UiThread.getHandler();
    private final Handler mWorker = BackgroundThread.getHandler();
    private final DisplayInfo mInfo = new DisplayInfo();
    private final TouchCover mCover = new TouchCover();
    private final DisplayManager mDisplays;
    private final SensorManager mSensors;
    private final Sensor mLight;
    private WindowManagerFuncs mWindows;
    private boolean mAutomatic;
    private boolean mListening;
    private boolean mCovered;
    private int mUser = UserHandle.USER_SYSTEM;

    // 传感器服务重连期间丢失松手事件会让主光感持续受限，后台只重试最新状态。
    private final Runnable mRetry = this::sendPending;
    private SensorAdditionalInfo mPending;
    private int mRetryDelay;

    public TouchCoverService(Context context) {
        super(context);
        mDisplays = context.getSystemService(DisplayManager.class);
        mSensors = context.getSystemService(SensorManager.class);
        mLight = mSensors.getDefaultSensor(Sensor.TYPE_LIGHT, false);
    }

    @Override
    public void onStart() {
        if (mLight == null || !(getBinderService(Context.WINDOW_SERVICE)
                instanceof WindowManagerFuncs windows)) {
            Slog.w(TAG, "缺少主光感或本地窗口服务，无法启动遮挡保护");
            return;
        }
        mWindows = windows;
        mWorker.post(() -> publish(false));
        getContext().getContentResolver().registerContentObserver(
                Settings.System.getUriFor(Settings.System.SCREEN_BRIGHTNESS_MODE), false,
                new ContentObserver(mUi) {
                    @Override
                    public void onChange(boolean selfChange) {
                        updateMode();
                    }
                }, UserHandle.USER_ALL);
        mDisplays.registerDisplayListener(this, mUi, DisplayManager.EVENT_TYPE_DISPLAY_ADDED
                | DisplayManager.EVENT_TYPE_DISPLAY_REMOVED
                | DisplayManager.EVENT_TYPE_DISPLAY_CHANGED
                | DisplayManager.EVENT_TYPE_DISPLAY_STATE);
        mUi.post(this::updateMode);
    }

    @Override
    public void onUserSwitching(TargetUser from, TargetUser to) {
        mUi.post(() -> {
            if (mWindows != null) {
                mUser = to.getUserIdentifier();
                mCover.clear();
                updateMode();
            }
        });
    }

    private void updateMode() {
        mAutomatic = Settings.System.getIntForUser(getContext().getContentResolver(),
                Settings.System.SCREEN_BRIGHTNESS_MODE,
                Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL, mUser)
                == Settings.System.SCREEN_BRIGHTNESS_MODE_AUTOMATIC;
        onDisplayChanged(DEFAULT_DISPLAY);
    }

    @Override
    public void onDisplayAdded(int displayId) {
        onDisplayChanged(displayId);
    }

    @Override
    public void onDisplayRemoved(int displayId) {
        if (displayId == DEFAULT_DISPLAY) {
            setListening(false);
        }
    }

    @Override
    public void onDisplayChanged(int displayId) {
        if (displayId != DEFAULT_DISPLAY) {
            return;
        }
        Display display = mDisplays.getDisplay(displayId);
        boolean enabled = mAutomatic && display != null && display.getDisplayInfo(mInfo)
                && mInfo.state == Display.STATE_ON
                && (mInfo.rotation == Surface.ROTATION_90 || mInfo.rotation == Surface.ROTATION_270);
        if (enabled) {
            mCover.configure(mInfo.rotation == Surface.ROTATION_90, mInfo.logicalWidth,
                    mInfo.logicalHeight, mInfo.getMode().getPhysicalWidth());
        }
        setListening(enabled);
    }

    private void setListening(boolean enabled) {
        if (enabled != mListening) {
            mListening = enabled;
            if (enabled) {
                mWindows.registerPointerEventListener(this, DEFAULT_DISPLAY);
            } else {
                mWindows.unregisterPointerEventListener(this, DEFAULT_DISPLAY);
                mCover.clear();
            }
        }
        reportChange();
    }

    @Override
    public void onPointerEvent(MotionEvent event) {
        if (!mListening || !event.isTouchEvent()
                || !event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) {
            return;
        }
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
            mCover.clear();
        } else {
            if (action == MotionEvent.ACTION_DOWN) {
                mCover.clear();
            }
            for (int i = 0; i < event.getPointerCount(); i++) {
                int id = event.getPointerId(i);
                if (action == MotionEvent.ACTION_POINTER_UP && i == event.getActionIndex()) {
                    mCover.removePointer(id);
                } else {
                    mCover.updatePointer(id, event.getX(i), event.getY(i));
                }
            }
        }
        reportChange();
    }

    private void reportChange() {
        boolean covered = mCover.isCovered();
        if (covered != mCovered) {
            mCovered = covered;
            mWorker.post(() -> publish(covered));
        }
    }

    private void publish(boolean covered) {
        mWorker.removeCallbacks(mRetry);
        mPending = SensorAdditionalInfo.createCustomInfo(
                mLight, TOUCH_COVER, new float[] {covered ? 1f : 0f});
        mRetryDelay = RETRY_MS;
        sendPending();
    }

    private void sendPending() {
        if (!mSensors.setOperationParameter(mPending)) {
            if (mRetryDelay == RETRY_MS) {
                Slog.w(TAG, "光感未接受遮挡状态，将重试 " + mPending.floatValues[0]);
            }
            mWorker.postDelayed(mRetry, mRetryDelay);
            mRetryDelay = Math.min(MAX_RETRY_MS, mRetryDelay * 2);
        }
    }
}
