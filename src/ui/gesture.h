#pragma once

#include <windows.h>

namespace usb::ui {

// 只启用单指竖直平移手势，用于内容区跟手滚动。
// 触摸仍由系统转译为鼠标消息，点击、标题栏拖动、下拉弹层行为保持不变；
// 关闭惯性与横向平移，避免与滚动条拖动、窗口拖动混淆。
inline void EnableVerticalPanGesture(HWND hwnd) {
    if (!hwnd) return;
    GESTURECONFIG config = {};
    config.dwID = GID_PAN;
    config.dwWant = GC_PAN | GC_PAN_WITH_SINGLE_FINGER_VERTICALLY;
    config.dwBlock =
        GC_PAN_WITH_INERTIA | GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY;
    SetGestureConfig(hwnd, 0, 1, &config, sizeof(config));
}

}  // namespace usb::ui
