// 开发用触摸注入工具：用 InitializeTouchInjection / InjectTouchInput 注入
// 单指触摸，按接近真人的速度模拟轻点、长按与拖动，用于观察 UsbAssistant
// 主窗口与设置窗口的触摸表现。
//
// 仅当构建时传入 -DUSBASSISTANT_BUILD_DEV_TOOLS=ON 才编译，不进入正式产物。

#include <windows.h>
#include <shellapi.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kMainClass[] = L"UsbAssistantMain";
constexpr wchar_t kSettingsClass[] = L"UsbAssistantSettings";

// 与 MainView / SettingsWindow 的布局常量保持一致（单位 DIP）。
constexpr float kMainWidth = 372.0f;
constexpr float kMainCloseX = 372.0f - 27.0f;
constexpr float kSettingsWidth = 400.0f;
constexpr float kSettingsCardTop = 58.0f;
constexpr float kSettingsRowHeight = 46.0f;
constexpr float kSettingsToggleX = 341.0f;

constexpr int kDefaultSpeed = 500;  // 移动速度 px/s
constexpr int kTapHoldMs = 90;      // 轻点按下到抬起
constexpr int kLongPressMs = 900;   // 长按（超过系统右键转译阈值）
constexpr int kMoveStepMs = 10;

void Print(const wchar_t* format, ...) {
    wchar_t buffer[1024] = {};
    va_list args;
    va_start(args, format);
    const int length = std::vswprintf(buffer, 1024, format, args);
    va_end(args);
    if (length < 0) return;
    std::wstring line(buffer, static_cast<std::size_t>(length));
    line.push_back(L'\n');
    // 控制台直接用宽字符输出；被重定向（管道/文件）时按 UTF-8 写出，
    // 避免 CRT 默认 C locale 把中文全部丢掉。
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (output && output != INVALID_HANDLE_VALUE &&
        GetConsoleMode(output, &mode)) {
        DWORD written = 0;
        WriteConsoleW(output, line.c_str(),
                      static_cast<DWORD>(line.size()), &written, nullptr);
        return;
    }
    const int bytes = WideCharToMultiByte(
        CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), nullptr, 0,
        nullptr, nullptr);
    if (bytes <= 0) return;
    std::string encoded(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(),
                        static_cast<int>(line.size()), encoded.data(), bytes,
                        nullptr, nullptr);
    std::fwrite(encoded.data(), 1, encoded.size(), stdout);
    std::fflush(stdout);
}

float WindowScale(HWND window) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static GetDpiForWindowFn fn = []() -> GetDpiForWindowFn {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32) return nullptr;
        return reinterpret_cast<GetDpiForWindowFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForWindow")));
    }();
    if (fn && window) {
        const UINT dpi = fn(window);
        if (dpi > 0) return static_cast<float>(dpi) / 96.0f;
    }
    HDC dc = GetDC(nullptr);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
}

POINT PointInClient(HWND window, float x_dip, float y_dip) {
    const float scale = WindowScale(window);
    POINT point = {static_cast<LONG>(std::lround(x_dip * scale)),
                   static_cast<LONG>(std::lround(y_dip * scale))};
    ClientToScreen(window, &point);
    return point;
}

// 与主程序提升窗口时相同的做法：附加到前台线程再 SetForegroundWindow。
// 后台进程通常抢不到前台（前台锁），这时会返回 false。
bool ForceForeground(HWND window) {
    if (!window || !IsWindow(window)) return false;
    if (GetForegroundWindow() == window) return true;
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    const HWND foreground = GetForegroundWindow();
    const DWORD foreground_thread =
        foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD current_thread = GetCurrentThreadId();
    const bool attached =
        foreground_thread != 0 && foreground_thread != current_thread &&
        AttachThreadInput(foreground_thread, current_thread, TRUE) != FALSE;
    SetForegroundWindow(window);
    if (attached) AttachThreadInput(foreground_thread, current_thread, FALSE);
    return GetForegroundWindow() == window;
}

// ---------------------------------------------------------------------------
// 触摸注入
// ---------------------------------------------------------------------------

class TouchInjector {
public:
    bool Initialize() {
        if (!InitializeTouchInjection(10, TOUCH_FEEDBACK_DEFAULT)) {
            Print(L"[错误] InitializeTouchInjection 失败，GetLastError=%lu",
                  GetLastError());
            return false;
        }
        ready_ = true;
        return true;
    }

    bool ready() const { return ready_; }

    bool Down(POINT point) {
        return Send(point, POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE |
                               POINTER_FLAG_INCONTACT);
    }

    bool Move(POINT point) {
        return Send(point, POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE |
                               POINTER_FLAG_INCONTACT);
    }

    bool Up(POINT point) { return Send(point, POINTER_FLAG_UP); }

private:
    bool Send(POINT point, DWORD flags) {
        if (!ready_) return false;
        POINTER_TOUCH_INFO info = {};
        info.pointerInfo.pointerType = PT_TOUCH;
        info.pointerInfo.pointerId = 1;
        info.pointerInfo.ptPixelLocation = point;
        info.pointerInfo.pointerFlags = flags;
        info.touchFlags = TOUCH_FLAG_NONE;
        info.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION |
                         TOUCH_MASK_PRESSURE;
        info.orientation = 90;
        info.pressure = 320;
        info.rcContact.left = point.x - 2;
        info.rcContact.top = point.y - 2;
        info.rcContact.right = point.x + 2;
        info.rcContact.bottom = point.y + 2;
        if (!InjectTouchInput(1, &info)) {
            Print(L"[错误] InjectTouchInput 失败，GetLastError=%lu，flags=0x%lX",
                  GetLastError(), flags);
            ready_ = false;
            return false;
        }
        return true;
    }

    bool ready_ = false;
};

TouchInjector g_touch;

// 按给定速度把接触点从 from 移到 to（按下状态）。
bool DragPath(POINT from, POINT to, int speed_px_s) {
    const double dx = static_cast<double>(to.x - from.x);
    const double dy = static_cast<double>(to.y - from.y);
    const double distance = std::sqrt(dx * dx + dy * dy);
    const double duration_ms = distance * 1000.0 / speed_px_s;
    int steps = static_cast<int>(std::lround(duration_ms / kMoveStepMs));
    if (steps < 1) steps = 1;
    for (int i = 1; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        POINT point = {
            static_cast<LONG>(std::lround(from.x + dx * t)),
            static_cast<LONG>(std::lround(from.y + dy * t))};
        if (!g_touch.Move(point)) return false;
        Sleep(kMoveStepMs);
    }
    return true;
}

// ---------------------------------------------------------------------------
// 状态与右键菜单观察
// ---------------------------------------------------------------------------

struct MenuSearch {
    DWORD pid = 0;  // 0 表示不限制进程
    HWND found = nullptr;
};

BOOL CALLBACK MenuEnumProc(HWND window, LPARAM param) {
    auto* search = reinterpret_cast<MenuSearch*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (search->pid != 0 && pid != search->pid) return TRUE;
    wchar_t name[64] = {};
    GetClassNameW(window, name, 64);
    if (std::wcscmp(name, L"#32768") == 0 && IsWindowVisible(window)) {
        search->found = window;
        return FALSE;
    }
    return TRUE;
}

HWND FindMenu(DWORD pid) {
    MenuSearch search;
    search.pid = pid;
    EnumWindows(&MenuEnumProc, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

void PrintState(const wchar_t* label, HWND window) {
    if (!window || !IsWindow(window)) {
        Print(L"[状态] %s：窗口不存在", label);
        return;
    }
    RECT rect = {};
    RECT client = {};
    GetWindowRect(window, &rect);
    GetClientRect(window, &client);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HWND foreground = GetForegroundWindow();
    wchar_t foreground_class[64] = L"(无)";
    if (foreground) GetClassNameW(foreground, foreground_class, 64);
    Print(L"[状态] %s 窗口=(%ld,%ld)-(%ld,%ld) 客户区=%ldx%ld 可见=%s "
          L"前台窗口类=%s 本进程右键菜单=%s",
          label, rect.left, rect.top, rect.right, rect.bottom,
          client.right - client.left, client.bottom - client.top,
          IsWindowVisible(window) ? L"是" : L"否", foreground_class,
          FindMenu(pid) ? L"出现" : L"无");
}

// ---------------------------------------------------------------------------
// 动作
// ---------------------------------------------------------------------------

bool Tap(POINT point, const wchar_t* label) {
    Print(L"[动作] 轻点 %s (%ld,%ld)，按住 %d ms", label, point.x, point.y,
          kTapHoldMs);
    if (!g_touch.Down(point)) return false;
    Sleep(kTapHoldMs);
    return g_touch.Up(point);
}

bool LongPress(POINT point, int hold_ms, const wchar_t* label, DWORD pid) {
    Print(L"[动作] 长按 %s (%ld,%ld)，按住 %d ms", label, point.x, point.y,
          hold_ms);
    if (!g_touch.Down(point)) return false;
    // 真实触摸硬件在按住期间会持续上报接触点，注入时同样要定期发 UPDATE，
    // 否则长时间没有帧会被判定为超时（InjectTouchInput 返回 ERROR_TIMEOUT）。
    bool menu_seen = false;
    for (int elapsed = 0; elapsed < hold_ms; elapsed += 40) {
        Sleep(40);
        if (!g_touch.Move(point)) return false;
        if (!menu_seen && FindMenu(pid) != nullptr) {
            menu_seen = true;
            Print(L"[观察] 长按 %d ms 时右键菜单出现", elapsed + 40);
        }
    }
    const bool ok = g_touch.Up(point);
    if (!menu_seen) {
        Print(L"[观察] 长按到抬起前：右键菜单%s",
              FindMenu(pid) ? L"出现" : L"未出现");
    }
    return ok;
}

bool PressDrag(POINT from, POINT to, int speed_px_s, const wchar_t* label) {
    const double dx = static_cast<double>(to.x - from.x);
    const double dy = static_cast<double>(to.y - from.y);
    const int duration_ms = static_cast<int>(
        std::lround(std::sqrt(dx * dx + dy * dy) * 1000.0 / speed_px_s));
    Print(L"[动作] 拖动 %s (%ld,%ld)->(%ld,%ld)，速度 %d px/s（约 %d ms）",
          label, from.x, from.y, to.x, to.y, speed_px_s, duration_ms);
    if (!g_touch.Down(from)) return false;
    if (!DragPath(from, to, speed_px_s)) return false;
    return g_touch.Up(to);
}

// ---------------------------------------------------------------------------
// 窗口与命名命中点
// ---------------------------------------------------------------------------

HWND FindAppWindow(bool settings) {
    HWND window =
        FindWindowW(settings ? kSettingsClass : kMainClass, nullptr);
    if (!window) {
        Print(L"[错误] 找不到%s窗口，请先启动 UsbAssistant%s",
              settings ? L"设置" : L"主",
              settings ? L" 并打开设置" : L"");
    }
    return window;
}

bool NamedPoint(HWND window, bool settings, const std::wstring& name,
                POINT* out) {
    RECT client = {};
    GetClientRect(window, &client);
    const float scale = WindowScale(window);
    const float width = static_cast<float>(client.right - client.left) / scale;
    const float height = static_cast<float>(client.bottom - client.top) / scale;

    float x = 0.0f;
    float y = 0.0f;
    if (settings) {
        if (name == L"title") {
            x = 100.0f;
            y = 26.0f;
        } else if (name == L"content") {
            x = 140.0f;
            y = height * 0.5f;
        } else if (name == L"scrollbar") {
            x = width - 22.0f;
            y = height * 0.5f;
        } else if (name == L"close") {
            x = kSettingsWidth - 21.0f;
            y = 26.0f;
        } else if (name.rfind(L"toggle", 0) == 0) {
            const int row = std::wcstol(name.c_str() + 6, nullptr, 10);
            if (row < 1 || row > 12) return false;
            x = kSettingsToggleX;
            y = kSettingsCardTop + 8.0f +
                kSettingsRowHeight * (static_cast<float>(row) - 0.5f);
        } else if (name.rfind(L"row", 0) == 0) {
            const int row = std::wcstol(name.c_str() + 3, nullptr, 10);
            if (row < 1 || row > 12) return false;
            x = 120.0f;
            y = kSettingsCardTop + 8.0f +
                kSettingsRowHeight * (static_cast<float>(row) - 0.5f);
        } else {
            return false;
        }
    } else {
        if (name == L"title") {
            x = 100.0f;
            y = 26.0f;
        } else if (name == L"content") {
            x = 140.0f;
            y = height * 0.5f;
        } else if (name == L"scrollbar") {
            x = kMainWidth - 9.0f;
            y = height * 0.5f;
        } else if (name == L"card1") {
            x = 120.0f;
            y = 90.0f;
        } else if (name == L"close") {
            x = kMainCloseX;
            y = 26.0f;
        } else if (name == L"eject1") {
            // 会真正触发安全弹出，仅用于手动测试，演示序列不会使用。
            x = kMainWidth - 14.0f - 44.0f;
            y = 40.0f;
        } else {
            return false;
        }
    }
    *out = PointInClient(window, x, y);
    return true;
}

bool ParsePoint(const std::wstring& text, POINT* out) {
    const size_t comma = text.find(L',');
    if (comma == std::wstring::npos) return false;
    wchar_t* end = nullptr;
    const long x = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != L',') return false;
    const long y = std::wcstol(text.c_str() + comma + 1, &end, 10);
    if (end == text.c_str() + comma + 1) return false;
    out->x = x;
    out->y = y;
    return true;
}

struct Target {
    HWND window = nullptr;
    POINT point = {};
};

// 支持 "x,y"（屏幕坐标）或 "main:content" / "settings:scrollbar" 这类命名点。
bool ResolveTarget(const std::wstring& spec, Target* out) {
    const size_t colon = spec.find(L':');
    if (colon == std::wstring::npos) {
        if (!ParsePoint(spec, &out->point)) {
            Print(L"[错误] 无法解析坐标：%s", spec.c_str());
            return false;
        }
        return true;
    }
    const std::wstring window_name = spec.substr(0, colon);
    const std::wstring point_name = spec.substr(colon + 1);
    bool settings = false;
    if (window_name == L"settings") {
        settings = true;
    } else if (window_name != L"main") {
        Print(L"[错误] 未知窗口：%s（可用 main / settings）",
              window_name.c_str());
        return false;
    }
    out->window = FindAppWindow(settings);
    if (!out->window) return false;
    if (!NamedPoint(out->window, settings, point_name, &out->point)) {
        Print(L"[错误] 未知命中点：%s", point_name.c_str());
        return false;
    }
    Print(L"[解析] %s -> (%ld,%ld)", spec.c_str(), out->point.x,
          out->point.y);
    return true;
}

// ---------------------------------------------------------------------------
// 验证：本机注入的触摸能走到哪一步
// ---------------------------------------------------------------------------

double CursorDistance(POINT a, POINT b) {
    const double dx = static_cast<double>(a.x - b.x);
    const double dy = static_cast<double>(a.y - b.y);
    return std::sqrt(dx * dx + dy * dy);
}

bool RunVerify() {
    Print(L"==== 触摸注入验证 ====");
    if (!g_touch.Initialize()) return false;
    Print(L"触摸注入初始化：成功");

    HWND window = FindAppWindow(false);
    if (!window) return false;
    PrintState(L"主窗口", window);

    const bool focused = ForceForeground(window);
    if (!focused) {
        Print(L"[提示] 主窗口不在前台，注入的触摸通常不会转成鼠标。");
        Print(L"       请先点击主窗口让它到前台，再重新运行 verify。");
        return false;
    }

    // 轻点内容区（无副作用），观察系统光标是否跟随到注入点：触摸被系统
    // 转译成鼠标时，光标会被移到接触点。
    POINT before = {};
    GetCursorPos(&before);
    const POINT content = PointInClient(window, 140.0f, 120.0f);
    if (!Tap(content, L"主窗口内容区")) return false;
    Sleep(300);
    POINT after = {};
    GetCursorPos(&after);
    const double moved = CursorDistance(before, after);
    const double offset = CursorDistance(after, content);
    Print(L"[观察] 光标 (%ld,%ld) -> (%ld,%ld)，注入点 (%ld,%ld)，"
          L"移动 %.0f px，落点偏差 %.0f px",
          before.x, before.y, after.x, after.y, content.x, content.y, moved,
          offset);

    const bool promoted = offset <= 20.0;
    if (promoted) {
        Print(L"结论：注入的轻点已被系统转成鼠标（光标跟随注入点）。");
    } else {
        Print(L"结论：这次注入的轻点没有转成鼠标（光标未跟随）。");
        Print(L"说明：触摸注入只在目标窗口位于前台时才走鼠标转译，"
              L"或本机系统限制了注入输入。");
    }
    Print(L"长按转右键：UsbAssistant 自身不弹上下文菜单，无法在主窗口上观察；"
          L"本机任务栏测试也未触发右键。");
    Print(L"手势识别（单指竖直平移）：列表可滚动时才能观察，"
          L"当前窗口内容不足或为空，请用 demo 配合真机手指确认。");
    return promoted;
}

// ---------------------------------------------------------------------------
// 演示序列
// ---------------------------------------------------------------------------

int RunDemo(const std::wstring& which) {
    const bool settings = which == L"settings";
    if (!settings && which != L"main") {
        Print(L"[错误] demo 只支持 main 或 settings");
        return 1;
    }
    HWND window = FindAppWindow(settings);
    if (!window) return 1;
    if (!g_touch.Initialize()) return 1;
    Print(L"[焦点] %s", ForceForeground(window) ? L"已切到前台"
                                                : L"未能切到前台");

    Print(L"==== 演示：%s ====", settings ? L"设置窗口" : L"主窗口");
    PrintState(L"开始", window);

    POINT point = {};
    const bool has_scroll = NamedPoint(window, settings, L"scrollbar", &point);
    Print(L"[提示] 滚动位置/滚动条是否变粗无法从外部读取，请肉眼对照。");

    // 1) 内容区上划：只有列表超出时才滚动。
    POINT content = PointInClient(window, 140.0f,
                                 settings ? 300.0f : 180.0f);
    POINT content_up = {content.x, content.y - 100};
    PressDrag(content, content_up, kDefaultSpeed, L"内容区上划");
    Sleep(350);
    PressDrag(content_up, content, kDefaultSpeed, L"内容区划回");
    Sleep(350);

    // 2) 长按滚动条：按需求这里不应弹出右键菜单。
    if (has_scroll) {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        LongPress(point, kLongPressMs, L"滚动条", pid);
        Sleep(350);
    }

    // 3) 拖动标题栏：窗口应移动，内容不应滚动。
    RECT before = {};
    GetWindowRect(window, &before);
    POINT title = PointInClient(window, 100.0f, 26.0f);
    POINT title_right = {title.x + 80, title.y};
    PressDrag(title, title_right, 400, L"标题栏向右");
    Sleep(250);
    RECT moved = {};
    GetWindowRect(window, &moved);
    Print(L"[观察] 标题栏拖动后窗口左上角 (%ld,%ld) -> (%ld,%ld)",
          before.left, before.top, moved.left, moved.top);
    POINT title_again = PointInClient(window, 100.0f, 26.0f);
    POINT title_back = {title_again.x - 80, title_again.y};
    PressDrag(title_again, title_back, 400, L"标题栏拖回");
    Sleep(250);
    PrintState(L"结束", window);
    return 0;
}

// ---------------------------------------------------------------------------
// 命令行
// ---------------------------------------------------------------------------

void PrintUsage() {
    Print(L"UsbAssistant 触摸注入工具（仅开发用）");
    Print(L"");
    Print(L"用法：");
    Print(L"  usbassistant_touch_inject list");
    Print(L"      列出主窗口/设置窗口的位置与可用的命名点。");
    Print(L"  usbassistant_touch_inject focus <main|settings>");
    Print(L"      把目标窗口切到前台（触摸注入不会像真手指那样激活窗口）。");
    Print(L"  usbassistant_touch_inject tap <目标>");
    Print(L"  usbassistant_touch_inject press <目标> [按住毫秒=900]");
    Print(L"      轻点 / 长按。<目标> 可以是屏幕坐标 x,y，");
    Print(L"      也可以是 main:title、main:content、main:scrollbar、");
    Print(L"      main:card1、main:close、settings:title、settings:row3、");
    Print(L"      settings:toggle3 这类命名点。");
    Print(L"  usbassistant_touch_inject drag <起点> <终点> [速度px/s=500]");
    Print(L"      按住拖动，默认按 500 px/s 匀速移动。");
    Print(L"  usbassistant_touch_inject demo <main|settings>");
    Print(L"      自动演示：内容区划动、长按滚动条、拖动标题栏。");
    Print(L"  usbassistant_touch_inject verify");
    Print(L"      在主窗口内容区轻点，根据系统光标是否跟随注入点，判断触摸"
          L"是否被转成鼠标。");
    Print(L"");
    Print(L"注意：main:eject1 会真正触发安全弹出，演示不会使用。");
}

int CommandList() {
    for (const bool settings : {false, true}) {
        HWND window =
            FindWindowW(settings ? kSettingsClass : kMainClass, nullptr);
        if (!window) {
            Print(L"%s窗口：未运行", settings ? L"设置" : L"主");
            continue;
        }
        PrintState(settings ? L"设置" : L"主", window);
        const wchar_t* names[] = {L"title", L"content", L"scrollbar",
                                  L"close"};
        for (const wchar_t* name : names) {
            POINT point = {};
            if (NamedPoint(window, settings, name, &point)) {
                Print(L"  %s:%s -> (%ld,%ld)",
                      settings ? L"settings" : L"main", name, point.x,
                      point.y);
            }
        }
    }
    return 0;
}

int CommandFocus(const std::wstring& which) {
    const bool settings = which == L"settings";
    if (!settings && which != L"main") {
        Print(L"[错误] focus 只支持 main 或 settings");
        return 1;
    }
    HWND window = FindAppWindow(settings);
    if (!window) return 1;
    const bool ok = ForceForeground(window);
    Print(L"[焦点] %s窗口%s前台", settings ? L"设置" : L"主",
          ok ? L"已切到" : L"未能切到");
    return ok ? 0 : 1;
}

int CommandTap(const std::wstring& spec) {
    Target target;
    if (!ResolveTarget(spec, &target)) return 1;
    if (!g_touch.Initialize()) return 1;
    if (target.window) {
        Print(L"[焦点] %s", ForceForeground(target.window) ? L"已切到前台"
                                                          : L"未能切到前台");
        PrintState(L"动作前", target.window);
    }
    const bool ok = Tap(target.point, L"指定点");
    Sleep(200);
    if (target.window) PrintState(L"动作后", target.window);
    return ok ? 0 : 1;
}

int CommandPress(const std::wstring& spec, int hold_ms) {
    Target target;
    if (!ResolveTarget(spec, &target)) return 1;
    if (!g_touch.Initialize()) return 1;
    DWORD pid = 0;
    if (target.window) {
        Print(L"[焦点] %s", ForceForeground(target.window) ? L"已切到前台"
                                                          : L"未能切到前台");
        GetWindowThreadProcessId(target.window, &pid);
        PrintState(L"动作前", target.window);
    } else {
        const HWND under = WindowFromPoint(target.point);
        if (under) GetWindowThreadProcessId(under, &pid);
    }
    const bool ok = LongPress(target.point, hold_ms, L"指定点", pid);
    Sleep(200);
    if (target.window) PrintState(L"动作后", target.window);
    return ok ? 0 : 1;
}

int CommandDrag(const std::wstring& from_spec, const std::wstring& to_spec,
                int speed) {
    Target from;
    Target to;
    if (!ResolveTarget(from_spec, &from)) return 1;
    if (!ResolveTarget(to_spec, &to)) return 1;
    if (!g_touch.Initialize()) return 1;
    if (from.window) {
        Print(L"[焦点] %s", ForceForeground(from.window) ? L"已切到前台"
                                                         : L"未能切到前台");
        PrintState(L"动作前", from.window);
    }
    const bool ok = PressDrag(from.point, to.point, speed, L"指定点");
    Sleep(200);
    if (from.window) PrintState(L"动作后", from.window);
    return ok ? 0 : 1;
}

int ParseInt(const std::wstring& text, int fallback) {
    wchar_t* end = nullptr;
    const long value = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str()) return fallback;
    return static_cast<int>(value);
}

}  // namespace

int main() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);

    if (args.empty()) {
        PrintUsage();
        return 1;
    }
    const std::wstring command = args[0];
    if (command == L"list") return CommandList();
    if (command == L"focus") {
        return CommandFocus(args.size() > 1 ? args[1] : L"main");
    }
    if (command == L"verify") return RunVerify() ? 0 : 1;
    if (command == L"demo") {
        return RunDemo(args.size() > 1 ? args[1] : L"main");
    }
    if (command == L"tap") {
        if (args.size() < 2) {
            PrintUsage();
            return 1;
        }
        return CommandTap(args[1]);
    }
    if (command == L"press") {
        if (args.size() < 2) {
            PrintUsage();
            return 1;
        }
        const int hold = args.size() > 2 ? ParseInt(args[2], kLongPressMs)
                                         : kLongPressMs;
        return CommandPress(args[1], hold);
    }
    if (command == L"drag") {
        if (args.size() < 3) {
            PrintUsage();
            return 1;
        }
        const int speed =
            args.size() > 3 ? ParseInt(args[3], kDefaultSpeed)
                            : kDefaultSpeed;
        return CommandDrag(args[1], args[2], speed > 0 ? speed : kDefaultSpeed);
    }
    PrintUsage();
    return 1;
}
