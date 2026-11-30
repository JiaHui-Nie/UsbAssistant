// 设置窗口：自绘行式布局，选项用原生弹出菜单，不引入任何控件库。
#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <functional>
#include <string>
#include <vector>

#include "core/settings.h"
#include "ui/text.h"
#include "ui/theme.h"

namespace usb::ui {

class SettingsWindow {
public:
    using ChangeHandler = std::function<void(const Settings&)>;
    // 校验并注册全局快捷键；成功返回空字符串，失败返回给用户看的原因。
    using HotkeyHandler = std::function<std::wstring(int mods, int vk)>;
    using CloseHandler = std::function<void()>;

    SettingsWindow() = default;
    ~SettingsWindow();
    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool Open(HINSTANCE instance, HWND owner, ID2D1Factory* d2d,
              IDWriteFactory* dwrite, const Fonts* fonts,
              const Palette& palette, const Settings& settings,
              ChangeHandler on_change, HotkeyHandler on_hotkey = {},
              CloseHandler on_close = {});
    void Close();
    bool IsOpen() const;

    // 与主窗口的「始终置顶」保持一致：开启时设置窗口也置顶。
    // 打开时临时置顶并激活，随后恢复普通层级；不做永久置顶。
    void RaiseToFront();

    void SetPalette(const Palette& palette);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam,
                                    LPARAM lparam);
    LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wparam,
                          LPARAM lparam);

    void ApplyScale();
    void ResizeWindow();
    bool EnsureTarget();
    void ReleaseTarget();
    void Paint();
    void PaintRows(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush);
    void PaintRow(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                  int row, const D2D1_RECT_F& rect, bool hovered,
                  bool enabled);

    D2D1_RECT_F RowRect(int row) const;
    std::vector<int> RowOrder() const;
    float ContentHeight() const;
    float BaseContentHeight() const;
    void UpdateScrollBounds();
    static bool IsSubRow(int row);
    static int SubRowParent(int row);
    static bool SubRowIsChoice(int row);
    static const wchar_t* SubRowLabel(int row);
    // 带展开箭头的父行：显示无盘符分区、自动更新。
    static bool IsExpandable(int row);
    bool IsExpanded(int row) const;
    void ToggleExpanded(int row);
    void PaintChoice(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                     int row, bool enabled);
    D2D1_RECT_F ToggleRect(int row) const;
    D2D1_RECT_F ChoiceRect(int row) const;
    D2D1_RECT_F ShortcutRect(int row) const;
    D2D1_RECT_F ShortcutClearRect(int row) const;
    D2D1_RECT_F CloseRect() const;
    D2D1_RECT_F ScrollBarRect() const;
    D2D1_RECT_F ScrollThumbRect() const;
    void BeginScrollDrag(float y);
    void DragScrollTo(float y);
    void EndScrollDrag();
    void UpdateScrollGrow();
    int HitRow(float x, float y) const;

    void ToggleRow(int row);
    void ChooseRow(int row);
    void HandleHotkeyCapture(int vk);
    void ClearHotkey();
    void ApplyHotkey(int mods, int vk);
    void NotifyChange();
    void SetScroll(float value);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    const Fonts* fonts_ = nullptr;
    ID2D1HwndRenderTarget* target_ = nullptr;
    Palette palette_ = MakePalette(false);
    Settings settings_;
    ChangeHandler on_change_;
    HotkeyHandler on_hotkey_;
    CloseHandler on_close_;

    float scale_ = 1.0f;
    float view_height_ = 0.0f;
    float scroll_max_ = 0.0f;
    float scroll_ = 0.0f;
    int hover_row_ = -1;
    bool close_hover_ = false;
    bool clear_hover_ = false;
    bool capturing_hotkey_ = false;
    bool menu_open_ = false;
    // 两个可折叠分组的展开状态，分别对应“显示无盘符分区”和“自动检查更新”。
    bool hidden_expanded_ = false;
    bool update_expanded_ = false;
    int open_row_ = -1;
    // 下拉弹层打开期间窗口收到的按下：用于判定“点在外面”，不依赖轮询。
    bool menu_press_seen_ = false;
    POINT menu_press_point_ = {};
    bool tracking_leave_ = false;
    // 单指竖直平移手势：仅当起点在内容区且存在滚动条时接管。
    bool pan_active_ = false;
    float pan_last_y_ = 0.0f;
    // 滚动条：hover/按下/拖动任一成立即加粗；拖动直接改 scroll_。
    bool scroll_hover_ = false;
    bool scroll_pressed_ = false;
    bool scroll_dragging_ = false;
    float scroll_drag_start_y_ = 0.0f;
    float scroll_drag_start_scroll_ = 0.0f;
    bool scroll_gesture_ = false;
    float scroll_grow_ = 0.0f;
    bool dragging_ = false;
    POINT drag_cursor_start_ = {};
    RECT drag_window_start_ = {};
};

}  // namespace usb::ui
