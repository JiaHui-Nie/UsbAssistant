// 主界面视图：布局、绘制、命中测试、鼠标/滚轮交互与动画。
// 不持有业务数据，所有内容通过 Model 注入；语义动作通过 ViewAction 返回。
#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/models.h"
#include "ui/canvas.h"
#include "ui/text.h"
#include "ui/theme.h"

namespace usb::ui {

enum class DialogKind { None, ConfirmClose, Busy, Admin };

enum class ActionKind {
    None,
    Close,
    ConfirmExit,
    CancelDialog,
    ToggleDontAsk,
    Eject,
    Open,
    Mount,
    Unmount,
    ReleaseOccupants,
    Elevate,
    DragEnded,
};

struct ViewAction {
    ActionKind kind = ActionKind::None;
    std::size_t device = 0;
    std::size_t partition = 0;
};

enum class HitKind {
    None,
    Close,
    Open,
    Eject,
    Mount,
    Unmount,
    ConfirmOk,
    ConfirmCancel,
    ConfirmCheck,
    BusyCancel,
    BusyRelease,
    AdminCancel,
    AdminElevate,
    ScrollBar,
};

struct Hit {
    HitKind kind = HitKind::None;
    int device = -1;
    int partition = -1;
};

struct PartitionLayout {
    D2D1_RECT_F row = {};
    D2D1_RECT_F open_button = {};
    D2D1_RECT_F mount_button = {};
    D2D1_RECT_F unmount_button = {};
    D2D1_RECT_F pill = {};
};

struct CardLayout {
    D2D1_RECT_F card = {};
    D2D1_RECT_F eject_button = {};
    std::vector<PartitionLayout> partitions;
};

struct ViewLayout {
    float window_w = 0.0f;
    float window_h = 0.0f;
    D2D1_RECT_F panel = {};
    D2D1_RECT_F close_button = {};
    D2D1_RECT_F content_clip = {};
    float content_top = 0.0f;
    std::vector<CardLayout> cards;
    bool scrolling = false;
    float scroll_max = 0.0f;
    D2D1_RECT_F scroll_bar = {};

    D2D1_RECT_F confirm_card = {};
    D2D1_RECT_F confirm_check = {};
    D2D1_RECT_F confirm_cancel = {};
    D2D1_RECT_F confirm_ok = {};

    D2D1_RECT_F busy_card = {};
    D2D1_RECT_F busy_title = {};
    D2D1_RECT_F busy_list = {};
    D2D1_RECT_F busy_cancel = {};
    D2D1_RECT_F busy_release = {};
    float busy_scroll_max = 0.0f;

    D2D1_RECT_F admin_card = {};
    D2D1_RECT_F admin_cancel = {};
    D2D1_RECT_F admin_elevate = {};
};

class MainView {
public:
    struct Model {
        std::shared_ptr<const std::vector<Device>> devices;
        std::shared_ptr<const std::vector<Occupant>> occupants;
        std::uint32_t ejecting_disk = 0;
        std::uint32_t busy_disk = 0;  // 正在显示占用弹层的磁盘
        DialogKind dialog = DialogKind::None;
        std::wstring busy_title;
        bool busy_scanning = false;
        bool busy_releasing = false;
        std::wstring admin_detail;
        bool confirm_dont_ask = false;
        int capacity_base = 1024;
        std::vector<std::wstring> mounted_volumes;
    };

    MainView() = default;
    MainView(const MainView&) = delete;
    MainView& operator=(const MainView&) = delete;

    static constexpr float kPanelWidth = 372.0f;
    static constexpr float kPanelRadius = 16.0f;

    void Attach(HWND hwnd) { hwnd_ = hwnd; }
    void SetPalette(const Palette& palette) { palette_ = palette; }
    // 开启「贴边收起」时，拖动被限制在工作区内，碰到边缘立即停住。
    void SetEdgeClamping(bool enabled) { edge_clamping_ = enabled; }
    void SetFonts(const Fonts* fonts) { fonts_ = fonts; }
    void SetDWrite(IDWriteFactory* factory) { dwrite_ = factory; }
    void SetModel(const Model& model);

    const Model& model() const { return model_; }
    const ViewLayout& layout() const { return layout_; }

    float content_height() const;
    float preferred_panel_height(float max_panel_height) const;
    void Layout(float panel_height, float scale);

    void Paint(Canvas& canvas, float dpi, float window_alpha) const;

    // 动画推进（约 60fps）。返回 true 表示还需要下一帧。
    bool Tick();
    bool Animating() const;
    bool ToastVisible() const { return toast_opacity_ > 0.01f; }
    void ShowToast(std::wstring text, bool ok);
    void HideToast();
    void ResetHover();

    ViewAction OnMouseDown(float x, float y);
    ViewAction OnMouseUp(float x, float y);
    ViewAction OnMouseMove(float x, float y);
    void OnMouseLeave();
    bool OnWheel(float delta);
    void CancelInteraction();
    // 触摸平移：CanPanAt 判断该点是否属于可滚动的内容区；PanBy 按位移
    // 直接滚动（正值向下滚动），抬手前不做缓动以保持跟手。
    bool CanPanAt(float x, float y) const;
    // 是否落在滚动条命中区：用于屏蔽长按触摸翻译出的右键菜单。
    bool IsScrollBarPoint(float x, float y) const;
    void PanBy(float delta);
    // 手势起点落在滚动条上时直接拖动滑块：不依赖鼠标捕获，触摸也跟手。
    bool BeginScrollGesture(float x, float y);
    void DragScrollTo(float y);
    void EndScrollGesture();
    // 手势成立时清掉按下的点击目标，避免拖动结束被当成点击。
    void CancelPress();

    Hit HitTest(float x, float y) const;
    bool OverInteractive(float x, float y) const;
    bool OverPanel(float x, float y) const;
    float scale() const { return scale_; }

private:
    void BuildLayout(float panel_height);
    void PaintHeader(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush) const;
    void PaintDeviceCard(ID2D1RenderTarget* target,
                         ID2D1SolidColorBrush* brush,
                         const Device& device, std::size_t index,
                         const CardLayout& card) const;
    void PaintEmptyState(ID2D1RenderTarget* target,
                         ID2D1SolidColorBrush* brush) const;
    void PaintScrollBar(ID2D1RenderTarget* target,
                        ID2D1SolidColorBrush* brush) const;
    void PaintToast(ID2D1RenderTarget* target,
                    ID2D1SolidColorBrush* brush) const;
    void PaintConfirmDialog(ID2D1RenderTarget* target,
                            ID2D1SolidColorBrush* brush) const;
    void PaintBusyDialog(ID2D1RenderTarget* target,
                         ID2D1SolidColorBrush* brush) const;
    void PaintAdminDialog(ID2D1RenderTarget* target,
                          ID2D1SolidColorBrush* brush) const;

    float ScrollThumbHeight() const;
    D2D1_RECT_F ScrollThumbRect() const;
    void SetHover(const Hit& hit);
    void SetScrollTarget(float value);
    float HoverEject(std::uint32_t disk_number) const;
    float HoverOpen(wchar_t letter) const;
    float HoverVolume(const std::wstring& volume_path) const;
    bool IsManagedMount(const std::wstring& volume_path) const;
    static bool IsMountable(const Partition& part);

    HWND hwnd_ = nullptr;
    Palette palette_ = MakePalette(false);
    const Fonts* fonts_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    Model model_;
    ViewLayout layout_;

    float scale_ = 1.0f;
    float scroll_y_ = 0.0f;
    float scroll_target_ = 0.0f;
    float busy_scroll_ = 0.0f;
    float busy_scroll_target_ = 0.0f;
    float toast_opacity_ = 0.0f;
    float toast_target_ = 0.0f;
    std::wstring toast_text_;
    bool toast_ok_ = true;

    Hit hovered_;
    Hit pressed_;
    // 最近一次鼠标移动的位置（屏幕坐标）。设备列表定时刷新会重建布局，
    // 仅靠索引无法判断指针下还是不是同一个按钮，需要按此位置重新命中。
    POINT pointer_screen_ = {};
    bool pointer_inside_ = false;
    bool hover_revalidate_ = false;
    bool scroll_hover_ = false;
    // 按下滚动条即加粗（触摸没有 hover 阶段），松手或手势结束才恢复。
    bool scroll_pressed_ = false;
    bool scroll_dragging_ = false;
    float scroll_drag_start_y_ = 0.0f;
    float scroll_drag_start_target_ = 0.0f;
    float scroll_grow_ = 0.0f;

    bool dragging_window_ = false;
    bool edge_clamping_ = false;
    POINT drag_cursor_start_ = {};
    RECT drag_window_start_ = {};

    std::unordered_map<std::uint32_t, float> hover_eject_;
    std::unordered_map<wchar_t, float> hover_open_;
    std::unordered_map<std::wstring, float> hover_volume_;
    float hover_close_ = 0.0f;
    float hover_close_target_ = 0.0f;
    // 刚移入按钮时悬停动画值仍是 0，仅靠 Animating() 里的差值判断会误判
    // 为“无需动画”，导致计时器不启动。置位表示下一帧必须推进一次动画。
    bool hover_anim_pending_ = false;
};

}  // namespace usb::ui
