// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include "client_refresh.hpp"
#include "plugin_client.hpp"
#include "quick_css.hpp"
#include "plugin_options.hpp"
#include <fstream>
#include "updates.hpp"
#include "../plugins/host.hpp"
#include "../plugins/worker.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <roapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iterator>
#include <memory>
#include <thread>
#include <utility>

#ifndef BETTERPHOENIX_VERSION
#define BETTERPHOENIX_VERSION "0.1.0"
#endif


namespace {
constexpr wchar_t kWindowClass[] = L"BetterPhoenix.Desktop";
constexpr UINT kWorkerResult = WM_APP + 1;
constexpr UINT kRefreshResult = WM_APP + 3;
constexpr UINT kUpdateResult = WM_APP + 2;
constexpr UINT_PTR kStatusTimer = 1;
constexpr UINT_PTR kQuitTimer = 2;
constexpr UINT_PTR kCssTimer = 3;
constexpr UINT_PTR kOptionsTimer = 4;
constexpr COLORREF kBackground = RGB(31, 27, 34);
constexpr COLORREF kSidebar = RGB(22, 19, 26);
constexpr COLORREF kCard = RGB(38, 33, 42);
constexpr COLORREF kControl = RGB(46, 39, 51);
constexpr COLORREF kBorder = RGB(65, 54, 70);
constexpr COLORREF kText = RGB(242, 233, 239);
constexpr COLORREF kMuted = RGB(173, 157, 177);
constexpr COLORREF kAccent = RGB(244, 177, 139);
constexpr COLORREF kLavender = RGB(194, 173, 244);
constexpr COLORREF kError = RGB(244, 150, 153);
constexpr int kNavFirst = 100;
constexpr int kThemeName = 120;
constexpr int kPresetFirst = 130;
constexpr int kColorFirst = 200;
constexpr int kRadius = 300;
constexpr int kOpacity = 301;
constexpr int kPanelOpacity = 302;
constexpr int kZoom = 303;
constexpr int kFill = 304;
constexpr int kFit = 305;
constexpr int kResetFrame = 306;
constexpr int kChooseImage = 400;
constexpr int kRemoveImage = 401;
constexpr int kPasteImage = 402;
constexpr int kUndoImage = 403;
constexpr int kSave = 500;
constexpr int kExport = 501;
constexpr int kOpenFiles = 502;
constexpr int kOpenPlan = 503;
constexpr int kScan = 600;
constexpr int kBrowseClient = 601;
constexpr int kClientList = 602;
constexpr int kClientPath = 603;
constexpr int kDryRun = 604;
constexpr int kLaunch = 605;
constexpr int kAdvancedClient = 606;
constexpr int kNormal = 607;
constexpr int kMessage = 700;
constexpr int kConnection = 701;
constexpr int kAutomaticUpdates = 800;
constexpr int kCheckUpdates = 801;
constexpr int kApplyUpdate = 802;
constexpr int kUpdateStatus = 803;
constexpr int kPluginList = 810;
constexpr int kPluginToggle = 811;
constexpr int kPluginAdd = 812, kPluginSearch = 813, kPluginReload = 814, kPluginFolder = 815;
constexpr int kPluginRemove = 816, kPluginUndo = 817;
constexpr int kPluginFocus = 819;
constexpr int kPluginSettings = 818, kOptionsBack = 830, kOptionsPrev = 831, kOptionsNext = 832;
constexpr int kOptionAction = 840, kOptionText = 843, kOptionChoice = 846;
constexpr int kCss = 820, kImportCss = 821, kClearCss = 822;
constexpr std::array<const wchar_t*, 8> kColorNames = {
    L"Server rail", L"Sidebar", L"Chat", L"Cards", L"Accent", L"Borders", L"Text", L"Muted text"
};
constexpr std::array<const wchar_t*, 6> kPageNames = { L"Appearance", L"Background", L"Plugins", L"Client", L"Updates", L"Quick CSS" };

struct Options {
    bp::fs::path workspace;
    bp::fs::path importImage;
    bp::fs::path installPlugin;
    bp::fs::path clientPath;
    unsigned page = 0;
    unsigned quitAfterMs = 0;
    bool noUpdateCheck = false;
    bool noPluginWindows = false;
    bool help = false;
};

bp::fs::path executablePath() {
    std::wstring value(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, value.data(), static_cast<DWORD>(value.size()));
    if (!length || length >= value.size()) throw std::runtime_error("Cannot locate the desktop executable.");
    value.resize(length);
    return value;
}

bp::fs::path physicalDirectory(const bp::fs::path& path, bool rejectReparse = false) {
    const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (rejectReparse ? FILE_FLAG_OPEN_REPARSE_POINT : 0), nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot access the portable app folder (Windows error " + std::to_string(GetLastError()) + ").");
    std::unique_ptr<void, decltype(&CloseHandle)> directory(handle, CloseHandle);
    BY_HANDLE_FILE_INFORMATION information{};
    if (!GetFileInformationByHandle(directory.get(), &information)) throw std::runtime_error("Cannot inspect the portable app folder.");
    if (!(information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) throw std::runtime_error("The portable data path must be a folder.");
    if (rejectReparse && (information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Portable data must be a normal folder inside the app folder; linked or redirected data folders are not supported.");
    std::wstring value(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(directory.get(), value.data(), static_cast<DWORD>(value.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!length || length >= value.size()) throw std::runtime_error("Cannot resolve the physical portable app folder.");
    value.resize(length);
    if (value.rfind(L"\\\\?\\UNC\\", 0) == 0) value = L"\\\\" + value.substr(8);
    else if (value.rfind(L"\\\\?\\", 0) == 0) value.erase(0, 4);
    return bp::fs::path(value).lexically_normal();
}

bp::fs::path portableWorkspace(const bp::fs::path& installRoot) {
    const auto data = installRoot / L"data";
    if (!CreateDirectoryW(data.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        throw std::runtime_error("BetterPhoenix needs a writable app folder for its portable data. Move the extracted app to a folder you can write to and try again.");
    const auto physical = physicalDirectory(data, true);
    if (CompareStringOrdinal(physical.parent_path().c_str(), -1, installRoot.c_str(), -1, TRUE) != CSTR_EQUAL)
        throw std::runtime_error("The portable data folder must remain inside the physical app folder on the same volume.");
    const auto probe = physical / (L".write-check-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".tmp");
    const HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("BetterPhoenix cannot write to its portable data folder. Move the extracted app to a writable folder and try again.");
    CloseHandle(file);
    return physical;
}

bp::fs::path findWorkspace() {
    const auto installRoot = physicalDirectory(executablePath().parent_path());
    if (bp::fs::is_regular_file(installRoot / L"portable.flag")) return portableWorkspace(installRoot);
    auto candidate = installRoot;
    for (unsigned depth = 0; depth < 9; ++depth) {
        if (bp::fs::exists(candidate / L"package.json") && bp::fs::exists(candidate / L"schema" / L"theme.schema.json")) return candidate;
        const auto parent = candidate.parent_path();
        if (parent == candidate) break;
        candidate = parent;
    }
    candidate = bp::fs::current_path();
    if (bp::fs::exists(candidate / L"package.json") && bp::fs::exists(candidate / L"schema" / L"theme.schema.json")) return candidate;
    return portableWorkspace(installRoot);
}

Options parseOptions() {
    int count = 0;
    wchar_t** values = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!values) throw std::runtime_error("Cannot read command-line options.");
    Options result;
    try {
        for (int i = 1; i < count; ++i) {
            const std::wstring option = values[i];
            if (option == L"--help" || option == L"-h") result.help = true;
            else if (option == L"--no-update-check") result.noUpdateCheck = true;
            else if (option == L"--no-plugin-windows") result.noPluginWindows = true;
            else if (option == L"--workspace" && i + 1 < count) result.workspace = bp::fs::absolute(values[++i]);
            else if (option == L"--install-plugin" && i + 1 < count) {
                result.installPlugin = values[++i];
                if (!result.installPlugin.is_absolute()) throw std::runtime_error("--install-plugin requires an absolute plugin path.");
                result.page = 2;
            }
            else if (option == L"--import-image" && i + 1 < count) {
                result.importImage = values[++i];
                if (!result.importImage.is_absolute()) throw std::runtime_error("--import-image requires an absolute image path.");
            }
            else if (option == L"--client-path" && i + 1 < count) {
                result.clientPath = values[++i];
                if (!result.clientPath.is_absolute()) throw std::runtime_error("--client-path requires an absolute native client path.");
            }
            else if (option == L"--page" && i + 1 < count) {
                const std::wstring page = values[++i];
                if (page == L"appearance") result.page = 0;
                else if (page == L"background") result.page = 1;
                else if (page == L"plugins") result.page = 2;
                else if (page == L"client") result.page = 3;
                else if (page == L"updates") result.page = 4;
                else if (page == L"quick-css") result.page = 5;
                else throw std::runtime_error("Page must be appearance, background, plugins, client, updates or quick-css.");
            } else if (option == L"--quit-after-ms" && i + 1 < count) {
                std::size_t consumed = 0;
                const std::wstring value = values[++i];
                const unsigned long parsed = std::stoul(value, &consumed);
                if (consumed != value.size() || parsed < 100 || parsed > 3600000) throw std::runtime_error("--quit-after-ms must be between 100 and 3600000.");
                result.quitAfterMs = static_cast<unsigned>(parsed);
            } else throw std::runtime_error("Unknown option or missing value. Use --help.");
        }
    } catch (...) { LocalFree(values); throw; }
    LocalFree(values);
    return result;
}

void fillRect(HDC dc, RECT bounds, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &bounds, brush);
    DeleteObject(brush);
}

void roundedRect(HDC dc, RECT bounds, COLORREF fill, COLORREF border, int radius = 10) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    const HGDIOBJ previousBrush = SelectObject(dc, brush);
    const HGDIOBJ previousPen = SelectObject(dc, pen);
    RoundRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom, radius, radius);
    SelectObject(dc, previousPen);
    SelectObject(dc, previousBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

void text(HDC dc, const std::wstring& value, RECT bounds, HFONT font, COLORREF color, UINT flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX) {
    const HGDIOBJ previousFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &bounds, flags);
    SelectObject(dc, previousFont);
}

void phoenix(HDC dc, int x, int y, int size, COLORREF background) {
    const auto point = [=](int px, int py) -> POINT { return { x + px * size / 128, y + py * size / 128 }; };
    const auto polygon = [&](const std::vector<POINT>& points, COLORREF color) {
        HBRUSH brush = CreateSolidBrush(color);
        const auto previousBrush = SelectObject(dc, brush);
        const auto previousPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, points.data(), static_cast<int>(points.size()));
        SelectObject(dc, previousPen); SelectObject(dc, previousBrush); DeleteObject(brush);
    };
    polygon({ point(13,30), point(43,45), point(64,62), point(85,45), point(115,30), point(98,66), point(74,88), point(64,113), point(54,88), point(30,66) }, kAccent);
    polygon({ point(64,14), point(82,31), point(71,34), point(64,45), point(53,32) }, kLavender);
    polygon({ point(22,44), point(49,62), point(38,64) }, background);
    polygon({ point(106,44), point(79,62), point(90,64) }, background);
    polygon({ point(48,73), point(64,84), point(80,73), point(71,92), point(64,108), point(57,92) }, kLavender);
}

HICON makeIcon() {
    HDC screen = GetDC(nullptr);
    HDC colorDc = CreateCompatibleDC(screen);
    HDC maskDc = CreateCompatibleDC(screen);
    HBITMAP color = CreateCompatibleBitmap(screen, 32, 32);
    HBITMAP mask = CreateBitmap(32, 32, 1, 1, nullptr);
    const auto oldColor = SelectObject(colorDc, color);
    const auto oldMask = SelectObject(maskDc, mask);
    fillRect(colorDc, { 0,0,32,32 }, kSidebar);
    PatBlt(maskDc, 0, 0, 32, 32, BLACKNESS);
    phoenix(colorDc, 1, 1, 30, kSidebar);
    ICONINFO info{}; info.fIcon = TRUE; info.hbmColor = color; info.hbmMask = mask;
    HICON icon = CreateIconIndirect(&info);
    SelectObject(colorDc, oldColor); SelectObject(maskDc, oldMask);
    DeleteObject(color); DeleteObject(mask); DeleteDC(colorDc); DeleteDC(maskDc); ReleaseDC(nullptr, screen);
    return icon;
}

enum class ResultKind { Image, Scan, Refresh, Save, Export, Launch };
struct Result {
    ResultKind kind = ResultKind::Save;
    bp::ImageInfo image;
    bp::ImageInfo fallbackImage;
    std::vector<bp::ClientInfo> clients;
    bp::Theme savedTheme;
    bp::fs::path output;
    std::string revision;
    std::wstring message;
    std::wstring error;
    bool markChanged = true;
    bool undoImage = false;
};

enum class UpdateKind { Inspect, Check, Preference, Apply };

// Finds the visible top-level window of the native client process so plugins
// can bind overlays to it. Returns nullptr when no session is reporting.
HWND findClientWindowForPid(DWORD pid) {
    if (!pid) return nullptr;
    HWND found = nullptr;
    struct Ctx { DWORD pid; HWND* found; long long area; } ctx{pid, &found, 0};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto* context = reinterpret_cast<Ctx*>(param);
        DWORD windowPid = 0;
        GetWindowThreadProcessId(hwnd, &windowPid);
        if (windowPid != context->pid || !IsWindowVisible(hwnd)) return TRUE;
        RECT bounds{};
        if (!GetWindow(hwnd, GW_OWNER) && GetClientRect(hwnd, &bounds)) {
            const auto area = static_cast<long long>(bounds.right) * bounds.bottom;
            if (area > context->area) { *context->found = hwnd; context->area = area; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return found;
}

struct UpdateResult {
    UpdateKind kind = UpdateKind::Inspect;
    bp::updates::Settings updateSettings;
    bp::updates::CheckResult updateCheck;
    std::optional<bp::updates::Pending> pendingUpdate;
    bool updateDue = false;
    bool settingsRead = false;
    bool restart = false;
    std::wstring error;
};

class App {
public:
    App(bp::fs::path workspace, Options options) : workspace_(std::move(workspace)), model_(workspace_, physicalDirectory(executablePath().parent_path())), updates_(model_.root(), executablePath().parent_path(), BETTERPHOENIX_VERSION), plugins_(workspace_), options_(std::move(options)), page_(options_.importImage.empty() ? (options_.clientPath.empty() ? options_.page : 3) : 1) {
        model_.prepareBundledPlugins();
        theme_ = model_.load();
        selectedClient_ = options_.clientPath;
        manualClient_ = selectedClient_;
        plugins_.isolateScripts(executablePath());
        plugins_.setClientWindowResolver([this]() -> HWND {
            return pluginClient_.target.current();
        });
        pluginList_ = plugins_.scan();
        try {
            plugins_.setPanelCss(bp::quick_css::compile(theme_,theme_.quickCss).panelCss);
        } catch (const std::exception&) {
            // A bad externally edited sheet must not block startup. The editor
            // reports the error after the controls have been created.
        }
        plugins_.startEnabled();
    }
    ~App() {
        closing_.store(true);
        if (refreshThread_.joinable()) refreshThread_.join();
        plugins_.stopAll();
        updates_.cancel();
        if (updateWorker_.joinable()) updateWorker_.join();
        if (worker_.joinable()) worker_.join();
        preview_.reset();
        deleteFonts();
        if (backgroundBrush_) DeleteObject(backgroundBrush_);
        if (controlBrush_) DeleteObject(controlBrush_);
        if (cardBrush_) DeleteObject(cardBrush_);
        if (icon_) DestroyIcon(icon_);
    }

    int run(HINSTANCE instance, int show) {
        instance_ = instance;
        INITCOMMONCONTROLSEX common{ sizeof(common), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
        SetLastError(ERROR_SUCCESS);
        if (!InitCommonControlsEx(&common)) throw std::runtime_error("Cannot initialize Windows controls (Windows error " + std::to_string(GetLastError()) + ").");
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        dpi_ = GetDpiForSystem();
        icon_ = makeIcon();
        WNDCLASSEXW cls{}; cls.cbSize = sizeof(cls); cls.lpfnWndProc = windowProc;
        cls.hInstance = instance; cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = kWindowClass; cls.hIcon = icon_; cls.hIconSm = icon_;
        if (!RegisterClassExW(&cls)) throw std::runtime_error("Cannot register the desktop window.");
        RECT bounds{ 0, 0, scale(1080), scale(730) };
        AdjustWindowRectExForDpi(&bounds, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi_);
        hwnd_ = CreateWindowExW(0, kWindowClass, L"BetterPhoenix", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
            CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left, bounds.bottom - bounds.top,
            nullptr, nullptr, instance, this);
        if (!hwnd_) throw std::runtime_error("Cannot create the desktop window.");
        BOOL dark = TRUE; DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const COLORREF caption = kSidebar; DwmSetWindowAttribute(hwnd_, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
        const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND; DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
        SetTimer(hwnd_, kStatusTimer, 1000, nullptr);
        if (options_.quitAfterMs) SetTimer(hwnd_, kQuitTimer, options_.quitAfterMs, nullptr);
        updateNativeStatus();
        if (page_ == 2) refreshPlugins();
        if (!options_.installPlugin.empty()) installScript(options_.installPlugin);
        if (!options_.importImage.empty()) importImage(options_.importImage);
        else if (!theme_.wallpaperAsset.empty()) loadCurrentImage();
        else scanClients();
        maybeCheckUpdates();
        ShowWindow(hwnd_, show); UpdateWindow(hwnd_);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (message.message == WM_KEYDOWN && canPan() && (GetKeyState(VK_CONTROL) & 0x8000) &&
                message.wParam >= VK_LEFT && message.wParam <= VK_DOWN) {
                const int step = scale(8);
                pan(theme_.framing, step * ((message.wParam == VK_RIGHT) - (message.wParam == VK_LEFT)),
                    step * ((message.wParam == VK_DOWN) - (message.wParam == VK_UP)));
                continue;
            }
            if (message.message == WM_KEYDOWN && page_ == 1 && (GetKeyState(VK_CONTROL) & 0x8000) &&
                (message.wParam == 'V' || message.wParam == 'Z')) {
                if (!busy_ && !updateRestarting_ && !(message.lParam & (1LL << 30))) {
                    if (message.wParam == 'V') importImage({}, true); else undoBackground();
                }
                continue;
            }
            if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
                const HWND focus = GetFocus(); wchar_t type[32]{}; GetClassNameW(focus, type, static_cast<int>(std::size(type)));
                if (std::wstring(type) == L"Button") { SendMessageW(focus, BM_CLICK, 0, 0); continue; }
                if (focus == control(kThemeName) && !busy_) { save(); continue; }
            }
            if (!IsDialogMessageW(hwnd_, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
        return static_cast<int>(message.wParam);
    }

private:
    bp::fs::path workspace_;
    bp::Model model_;
    bp::updates::Manager updates_;
    bp::PluginHost plugins_;
    std::vector<bp::PluginInfo> pluginList_;
    std::wstring optionsId_, optionsName_;
    std::vector<bp::options::Row> optionsRows_;
    size_t firstOption_ = 0;
    ULONGLONG optionsDeadline_ = 0;
    bp::fs::path removedScript_;
    Options options_;
    bp::Theme theme_;
    bp::ImageInfo image_;
    std::optional<std::wstring> undoAsset_;
    phoenix_wallpaper::Framing undoFrame_, dragFrame_;
    std::optional<POINT> dragStart_;
    double previewAspect_ = 16.0 / 9.0;
    std::unique_ptr<Gdiplus::Image> preview_;
    std::vector<bp::ClientInfo> clients_;
    bp::fs::path selectedClient_, manualClient_;
    bp::plugin_client::Choice pluginClient_;
    ULONGLONG nextInventoryCheck_ = 0;
    std::wstring connectionText_;
    bp::NativeStatus native_;
    std::string pendingRevision_;
    std::wstring nativeFeedback_;
    std::wstring cssSummary_;
    std::wstring message_ = L"Ready. Choose a theme and save when you are happy with it.";
    bool messageError_ = false;
    bool dirty_ = false;
    bool updating_ = false;
    bool busy_ = false;
    bool scanned_ = false;
    bool advancedClient_ = false;
    bp::updates::Settings updateSettings_;
    std::optional<bp::updates::Pending> pendingUpdate_;
    bool updatesLoaded_ = false;
    bool updateBusy_ = false;
    bool updateRestarting_ = false;
    bool startupUpdateDue_ = false;
    bool updateError_ = false;
    std::wstring updateMessage_ = L"Reading update settings...";
    std::atomic<bool> closing_{ false };
    std::atomic<bool> refreshing_{false};
    ULONGLONG refreshUntil_ = 0;
    std::thread refreshThread_;
    std::thread worker_;
    std::thread updateWorker_;
    HWND hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;
    UINT dpi_ = 96;
    unsigned page_ = 0;
    int width_ = 1080;
    int height_ = 730;
    HFONT body_ = nullptr;
    HFONT small_ = nullptr;
    HFONT strong_ = nullptr;
    HFONT heading_ = nullptr;
    HBRUSH backgroundBrush_ = nullptr;
    HBRUSH controlBrush_ = nullptr;
    HBRUSH cardBrush_ = nullptr;
    HICON icon_ = nullptr;
    std::vector<HWND> controls_;

    int scale(int value) const { return MulDiv(value, static_cast<int>(dpi_), 96); }
    RECT rect(int x, int y, int width, int height) const { return { scale(x), scale(y), scale(x + width), scale(y + height) }; }
    HWND control(int id) const { return GetDlgItem(hwnd_, id); }
    void move(int id, int x, int y, int width, int height) const { MoveWindow(control(id), scale(x), scale(y), scale(width), scale(height), TRUE); }
    void show(int id, bool visible) const { ShowWindow(control(id), visible ? SW_SHOW : SW_HIDE); }
    void invalidate() const { InvalidateRect(hwnd_, nullptr, FALSE); }

    void deleteFonts() {
        for (HFONT font : { body_, small_, strong_, heading_ }) if (font) DeleteObject(font);
        body_ = small_ = strong_ = heading_ = nullptr;
    }
    HFONT font(int pixels, int weight) const {
        return CreateFontW(-scale(pixels), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    void refreshFonts() {
        deleteFonts(); body_ = font(14, FW_NORMAL); small_ = font(12, FW_NORMAL);
        strong_ = font(14, FW_SEMIBOLD); heading_ = font(27, FW_SEMIBOLD);
        for (HWND child : controls_) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(body_), TRUE);
        SendMessageW(control(kMessage), WM_SETFONT, reinterpret_cast<WPARAM>(small_), TRUE);
        SendMessageW(control(kConnection), WM_SETFONT, reinterpret_cast<WPARAM>(small_), TRUE);
    }
    HWND add(const wchar_t* type, const wchar_t* label, DWORD style, int id, DWORD extra = 0) {
        HWND child = CreateWindowExW(extra, type, label, WS_CHILD | WS_TABSTOP | style, 0, 0, 0, 0,
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        if (!child) throw std::runtime_error("Cannot create a native desktop control.");
        controls_.push_back(child);
        SetWindowTheme(child, L"DarkMode_Explorer", nullptr);
        return child;
    }
    void button(const wchar_t* label, int id) { add(L"BUTTON", label, BS_OWNERDRAW, id); }
    void slider(const wchar_t* label, int id, int maximum) {
        HWND child = add(TRACKBAR_CLASSW, label, TBS_HORZ | TBS_NOTICKS, id);
        SendMessageW(child, TBM_SETRANGE, TRUE, MAKELPARAM(0, maximum));
        SendMessageW(child, TBM_SETPAGESIZE, 0, maximum == 200 ? 10 : 5);
    }
    void createControls() {
        updating_ = true;
        backgroundBrush_ = CreateSolidBrush(kBackground); controlBrush_ = CreateSolidBrush(kControl); cardBrush_ = CreateSolidBrush(kCard);
        for (unsigned i = 0; i < kPageNames.size(); ++i) button(kPageNames[i], kNavFirst + static_cast<int>(i));
        add(L"EDIT", L"", ES_AUTOHSCROLL, kThemeName, WS_EX_CLIENTEDGE);
        SendMessageW(control(kThemeName), EM_SETLIMITTEXT, 80, 0);
        button(L"Ember", kPresetFirst); button(L"Midnight", kPresetFirst + 1); button(L"Moss", kPresetFirst + 2);
        for (unsigned i = 0; i < kColorNames.size(); ++i) button(kColorNames[i], kColorFirst + static_cast<int>(i));
        slider(L"Corner scale", kRadius, 200); slider(L"Background opacity", kOpacity, 100); slider(L"Panel opacity", kPanelOpacity, 100);
        button(L"Fill", kFill); button(L"Fit", kFit);
        slider(L"Zoom", kZoom, 400);
        SendMessageW(control(kZoom), TBM_SETRANGEMIN, TRUE, 100);
        button(L"Reset crop", kResetFrame);
        button(L"Choose image...", kChooseImage); button(L"Remove", kRemoveImage);
        button(L"Paste image", kPasteImage); button(L"Undo", kUndoImage);
        button(L"Save and apply", kSave); button(L"Export theme", kExport);
        button(L"Open files", kOpenFiles); button(L"View plugin platform", kOpenPlan);
        button(L"Find again", kScan); button(L"Advanced", kAdvancedClient); button(L"Browse...", kBrowseClient);
        add(L"LISTBOX", L"Installed Discord clients", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_HSCROLL, kClientList, WS_EX_CLIENTEDGE);
        add(L"EDIT", L"", ES_AUTOHSCROLL | ES_READONLY, kClientPath, WS_EX_CLIENTEDGE);
        SetWindowTextW(control(kClientPath), selectedClient_.c_str());
        button(L"Check files", kDryRun); button(L"Connect Phoenix", kLaunch);
        button(L"Open Discord normally", kNormal);
        add(L"BUTTON", L"Check for updates automatically", BS_AUTOCHECKBOX, kAutomaticUpdates);
        button(L"Check now", kCheckUpdates); button(L"Restart to update", kApplyUpdate);
        HWND updateStatus = add(L"STATIC", updateMessage_.c_str(), SS_LEFT | SS_NOPREFIX, kUpdateStatus);
        SetWindowLongPtrW(updateStatus, GWL_STYLE, GetWindowLongPtrW(updateStatus, GWL_STYLE) & ~WS_TABSTOP);
        const auto search = add(L"EDIT", L"", ES_AUTOHSCROLL, kPluginSearch, WS_EX_CLIENTEDGE);
        SendMessageW(search, EM_SETLIMITTEXT, 128, 0);
        SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search plugins or authors"));
        button(L"Add plugin...", kPluginAdd);
        button(L"Open folder", kPluginFolder);
        button(L"Reload", kPluginReload);
        button(L"Remove", kPluginRemove);
        button(L"Undo remove", kPluginUndo);
        add(L"LISTBOX", L"Installed plugins", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL, kPluginList, WS_EX_CLIENTEDGE);
        button(L"Enable / Disable", kPluginToggle);
        button(L"Settings", kPluginSettings);
        button(L"Focus controls", kPluginFocus);
        button(L"Back to plugins", kOptionsBack);
        button(L"Previous", kOptionsPrev);
        button(L"Next", kOptionsNext);
        for (int i = 0; i < 3; ++i) {
            button(L"", kOptionAction+i);
            add(L"EDIT", L"", ES_AUTOHSCROLL, kOptionText+i, WS_EX_CLIENTEDGE);
            add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, kOptionChoice+i);
        }
        SendMessageW(control(kAutomaticUpdates), BM_SETCHECK, BST_CHECKED, 0);
        HWND status = add(L"STATIC", message_.c_str(), SS_LEFT | SS_NOPREFIX, kMessage);
        HWND connection = add(L"STATIC", L"Not connected", SS_RIGHT | SS_NOPREFIX, kConnection);
        SetWindowLongPtrW(status, GWL_STYLE, GetWindowLongPtrW(status, GWL_STYLE) & ~WS_TABSTOP);
        SetWindowLongPtrW(connection, GWL_STYLE, GetWindowLongPtrW(connection, GWL_STYLE) & ~WS_TABSTOP);
        add(L"EDIT", L"", ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL, kCss, WS_EX_CLIENTEDGE);
        SendMessageW(control(kCss), EM_SETLIMITTEXT, 512 * 1024, 0);
        SetWindowTextW(control(kCss), bp::wide(theme_.quickCss).c_str());
        button(L"Import CSS...", kImportCss);
        button(L"Clear CSS", kClearCss);
        refreshFonts(); syncControls(); DragAcceptFiles(hwnd_, TRUE);
        showCssSummary();
    }
    void syncFrame() {
        SendMessageW(control(kZoom), TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(theme_.framing.zoom * 100)));
        InvalidateRect(control(kFill), nullptr, FALSE);
        InvalidateRect(control(kFit), nullptr, FALSE);
    }
    void syncControls() {
        syncFrame();
        updating_ = true;
        SetWindowTextW(control(kThemeName), theme_.name.c_str());
        SendMessageW(control(kRadius), TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(theme_.radiusScale * 100)));
        SendMessageW(control(kOpacity), TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(theme_.wallpaperOpacity * 100)));
        SendMessageW(control(kPanelOpacity), TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(theme_.panelOpacity * 100)));
        updating_ = false; invalidate();
    }
    void layout() {
        RECT client{}; GetClientRect(hwnd_, &client);
        width_ = MulDiv(client.right, 96, static_cast<int>(dpi_));
        height_ = MulDiv(client.bottom, 96, static_cast<int>(dpi_));
        const int left = 230, content = std::max(600, width_ - 262);
        for (int i = 0; i < static_cast<int>(kPageNames.size()); ++i) { move(kNavFirst + i, 16, 111 + 49 * i, 168, 40); show(kNavFirst + i, true); }
        move(kOpenFiles, 16, height_ - 62, 168, 34); show(kOpenFiles, true);
        move(kConnection, width_ - 230, 41, 198, 22); show(kConnection, true);
        move(kMessage, left, height_ - 65, std::max(250, content - 312), 48); show(kMessage, true);
        move(kExport, width_ - 304, height_ - 60, 122, 36); show(kExport, page_ < 2);
        move(kSave, width_ - 170, height_ - 60, 138, 36); show(kSave, page_ < 2 || page_ == 5);
        move(kImportCss, left, 120, 150, 36); show(kImportCss, page_ == 5);
        move(kClearCss, left + 162, 120, 120, 36); show(kClearCss, page_ == 5);
        move(kCss, left, 176, content, height_ - 355); show(kCss, page_ == 5);
        move(kThemeName, left, 128, 246, 34); show(kThemeName, page_ == 0);
        const int presetLeft = left + 274, presetWidth = std::max(90, (content - 274 - 16) / 3);
        for (int i = 0; i < 3; ++i) { move(kPresetFirst + i, presetLeft + i * (presetWidth + 8), 128, presetWidth, 34); show(kPresetFirst + i, page_ == 0); }
        const int colorWidth = (content - 40 - 36) / 4;
        for (int i = 0; i < 8; ++i) { move(kColorFirst + i, left + 20 + (i % 4) * (colorWidth + 12), 230 + (i / 4) * 82, colorWidth, 66); show(kColorFirst + i, page_ == 0); }
        move(kRadius, left + 16, 487, content - 110, 34); show(kRadius, page_ == 0);
        move(kFill, left, 376, 65, 34); show(kFill, page_ == 1);
        move(kFit, left + 72, 376, 65, 34); show(kFit, page_ == 1);
        move(kZoom, left + 214, 378, content - 405, 30); show(kZoom, page_ == 1);
        move(kResetFrame, left + content - 112, 376, 112, 34); show(kResetFrame, page_ == 1);
        move(kChooseImage, left, 428, 154, 36); show(kChooseImage, page_ == 1);
        move(kPasteImage, left + 166, 428, 130, 36); show(kPasteImage, page_ == 1);
        move(kRemoveImage, left + 308, 428, 102, 36); show(kRemoveImage, page_ == 1);
        move(kUndoImage, left + content - 92, 428, 92, 36); show(kUndoImage, page_ == 1);
        move(kOpacity, left + 8, 507, content - 108, 30); show(kOpacity, page_ == 1);
        move(kPanelOpacity, left + 8, 574, content - 108, 30); show(kPanelOpacity, page_ == 1);
        move(kOpenPlan, left, 461, 146, 36); show(kOpenPlan, false);
        const bool details = page_ == 3 && advancedClient_;
        move(kLaunch, left + 20, 232, 178, 40); show(kLaunch, page_ == 3);
        move(kNormal, left + 210, 232, 205, 40); show(kNormal, page_ == 3);
        move(kScan, left + content - 130, 311, 130, 34); show(kScan, page_ == 3);
        move(kAdvancedClient, left + content - 156, 232, 136, 40); show(kAdvancedClient, page_ == 3);
        move(kClientList, left, 350, content, 102); show(kClientList, details);
        move(kClientPath, left, 493, content - 124, 34); show(kClientPath, details);
        move(kBrowseClient, left + content - 112, 493, 112, 34); show(kBrowseClient, details);
        move(kDryRun, left, 548, 146, 38); show(kDryRun, details);
        move(kAutomaticUpdates, left + 20, 197, content - 40, 30); show(kAutomaticUpdates, page_ == 4);
        move(kCheckUpdates, left + 20, 254, 126, 38); show(kCheckUpdates, page_ == 4);
        move(kApplyUpdate, left + 20, 470, 170, 38); show(kApplyUpdate, page_ == 4);
        move(kUpdateStatus, left + 20, 362, content - 40, 78); show(kUpdateStatus, page_ == 4);
        const bool listing = page_ == 2 && optionsId_.empty();
        move(kPluginSearch, left, 122, content - 292, 36); show(kPluginSearch, listing);
        move(kPluginAdd, left + content - 280, 122, 135, 36); show(kPluginAdd, listing);
        move(kPluginFolder, left + content - 135, 122, 135, 36); show(kPluginFolder, listing);
        move(kPluginList, left, 174, content, 296); show(kPluginList, listing);
        move(kPluginToggle, left, 490, 104, 38); show(kPluginToggle, listing);
        move(kPluginSettings, left + 116, 490, 108, 38); show(kPluginSettings, listing);
        move(kPluginReload, left + 236, 490, 96, 38); show(kPluginReload, listing);
        move(kPluginRemove, left + 344, 490, 100, 38); show(kPluginRemove, listing);
        move(kPluginUndo, left + 456, 490, 144, 38); show(kPluginUndo, listing);
        move(kPluginFocus, left + content - 154, 536, 154, 34);
        layoutOptions(left, content);
        refreshEnabled(); invalidate();
    }
    void refreshPanelAction() {
        const auto* plugin = page_==2 && optionsId_.empty() ? selectedPlugin() : nullptr;
        const bool available = plugin && plugin->running && plugins_.keyboardPanel(plugin->id);
        const HWND buttonWindow=control(kPluginFocus);
        if (available != ((GetWindowLongPtrW(buttonWindow,GWL_STYLE)&WS_VISIBLE)!=0)) {
            show(kPluginFocus,available);
            invalidate();
        }
    }
    void refreshEnabled() {
        refreshPanelAction();
        for (HWND child : controls_) {
            const int id = GetDlgCtrlID(child);
            const bool permanent = (id >= kNavFirst && id < kNavFirst + static_cast<int>(kPageNames.size())) || id == kOpenFiles || id == kMessage || id == kConnection;
            bool enabled = !busy_ || permanent;
            if (id >= kZoom && id <= kResetFrame && !preview_) enabled = false;
            if (id == kRemoveImage && theme_.wallpaperAsset.empty()) enabled = false;
            if (id == kUndoImage && !undoAsset_) enabled = false;
            if ((id == kDryRun || id == kLaunch || id == kNormal) && selectedClient_.empty()) enabled = false;
            if (id == kAutomaticUpdates || id == kCheckUpdates) enabled = !updateBusy_ && updatesLoaded_;
            if (id == kApplyUpdate) enabled = !updateBusy_ && !busy_ && updatesLoaded_ && pendingUpdate_.has_value() && !dirty_;
            if (id == kUpdateStatus) enabled = true;
            if (id == kPluginSettings) {
                const auto* plugin = selectedPlugin();
                enabled = enabled && plugin && plugin->running && plugins_.hasSettings(plugin->id);
            }
            if (id >= kOptionAction && id < kOptionChoice+3) {
                const auto* row = option((id-kOptionAction)%3);
                enabled = enabled && row && !row->disabled && !optionsDeadline_;
            }
            if (id >= kOptionsBack && id <= kOptionsNext) enabled = enabled && !optionsDeadline_;
            if (id == kPluginUndo) enabled = enabled && !removedScript_.empty();
            if (id == kPluginToggle || id == kPluginReload || id == kPluginRemove) {
                const auto* plugin = selectedPlugin();
                enabled = enabled && plugin && plugin->available && (id != kPluginReload || plugin->enabled);
                if (id == kPluginRemove) enabled = enabled && plugin && plugin->removable();
                if (id == kPluginToggle) SetWindowTextW(child, plugin && plugin->enabled ? L"Disable" : L"Enable");
            }
            if (updateRestarting_ && !permanent && id != kUpdateStatus) enabled = false;
            EnableWindow(child, enabled);
        }
    }
    void setMessage(std::wstring message, bool error = false) {
        message_ = std::move(message); messageError_ = error;
        SetWindowTextW(control(kMessage), message_.c_str()); invalidate();
    }
    void changed() { dirty_ = true; refreshEnabled(); setMessage(L"Unsaved changes. Save to prepare a new native theme revision."); }
    std::wstring nativeFeedbackKey() const {
        return native_.phase + L"|" + bp::wide(native_.reportedRevision) + (native_.online ? L"|online" : L"|offline") + (native_.presented ? L"|presented" : L"|pending");
    }
    void refreshSavedPanels() {
        if (!refreshUntil_ || GetTickCount64() > refreshUntil_ || pendingRevision_.empty()) return;
        for (const auto& client : clients_) {
            if (!bp::refresh::eligible(native_.online, native_.phase, pendingRevision_,
                                      native_.requestedRevision, native_.reportedRevision, client.version) ||
                !bp::refresh::matches(native_.pid, native_.processCreationTime, client.executable.native())) continue;
            refreshUntil_ = 0;
            const auto window = findClientWindowForPid(native_.pid);
            if (!window || refreshing_.exchange(true)) return;
            if (refreshThread_.joinable()) refreshThread_.join();
            try {
                refreshThread_ = std::thread([this, window, pid = native_.pid] {
                    const bool refreshed = bp::refresh::redraw(window, pid);
                    if (!closing_) PostMessageW(hwnd_, kRefreshResult, refreshed, 0);
                    refreshing_ = false;
                });
            } catch (...) {
                refreshing_ = false;
                setMessage(L"Saved. Resize Phoenix to refresh the colors.");
            }
            return;
        }
    }
    void updatePreviewAspect() {
        if (page_ != 1 || dragStart_ || !native_.online) return;
        const auto client = findClientWindowForPid(native_.pid);
        RECT bounds{};
        if (!client || IsIconic(client) || !GetClientRect(client, &bounds) || bounds.right <= 0 || bounds.bottom <= 0) return;
        const double ratio = static_cast<double>(bounds.right) / bounds.bottom;
        if (ratio != previewAspect_) { previewAspect_ = ratio; invalidate(); }
    }
    void updatePluginWindow(bool allowRescan=false) {
        const auto before=pluginClient_.target.handle;
        const bool ambiguous=pluginClient_.ambiguous;
        // Only inspect windows when the manager or a running addon needs one.
        const bool needed=page_==2 || page_==3 || std::any_of(pluginList_.begin(),pluginList_.end(),
            [](const auto& plugin){ return plugin.running; });
        if (scanned_ && needed && !options_.noPluginWindows) {
            pluginClient_=bp::plugin_client::choose(clients_,bp::plugin_client::visible(),manualClient_,native_);
            if (allowRescan && pluginClient_.unknownBuild && !busy_ && !updateRestarting_ &&
                GetTickCount64()>=nextInventoryCheck_) {
                // Discord updates change the executable path. Revalidate the
                // installation off the UI thread before workers receive it.
                nextInventoryCheck_=GetTickCount64()+15000;
                startJob(ResultKind::Refresh,nullptr,[this](Result& result){result.clients=model_.inspectClients();});
            }
            const auto& target=pluginClient_.target;
            if (target.handle && manualClient_.empty() && !bp::plugin_client::samePath(selectedClient_,target.executable)) {
                for (size_t n=0;n<clients_.size();++n) {
                    if (!bp::plugin_client::samePath(clients_[n].executable,target.executable)) continue;
                    selectedClient_=clients_[n].executable;
                    SetWindowTextW(control(kClientPath),selectedClient_.c_str());
                    SendMessageW(control(kClientList),LB_SETCURSEL,n,0);
                    break;
                }
            }
        } else pluginClient_={};
        if (before!=pluginClient_.target.handle || ambiguous!=pluginClient_.ambiguous) invalidate();
        std::wstring state=L"Theme off";
        if (page_==2) {
            if (options_.noPluginWindows) state=L"Overlays off";
            else if (!scanned_) state=L"Looking for Phoenix";
            else if (pluginClient_.ambiguous) state=L"Choose a client";
            else state=pluginClient_.target.handle ? L"Plugins ready" : L"Waiting for Phoenix";
        } else if (native_.online) {
            state=native_.phase==L"error" ? L"Theme unavailable" : L"Connected";
        } else if (page_==3 && pluginClient_.target.handle) state=L"Plugins ready";
        if (connectionText_!=state) {
            connectionText_=state;
            SetWindowTextW(control(kConnection),state.c_str());
        }
    }
    const wchar_t* pluginDescription() const {
        if (options_.noPluginWindows) return L"Plugin windows are off for this session.";
        if (pluginClient_.ambiguous) return L"Several clients are open. Pick one in Client → Advanced.";
        if (pluginClient_.target.handle) return L"Enable a plugin to use it in the open Phoenix window.";
        if (!manualClient_.empty()) return L"Open the selected Phoenix version or choose Client → Find again.";
        return L"Open Discord Phoenix to see plugin panels. You can enable plugins now.";
    }
    void updateNativeStatus() {
        const auto oldFeedback = nativeFeedbackKey();
        const auto oldMessage = native_.message;
        try { native_ = model_.nativeStatus(); }
        catch (const std::exception& error) { native_ = {}; native_.message = bp::wide(error.what()); }
        updatePreviewAspect();
        updatePluginWindow(true);
        const bool failed = native_.phase == L"error" || native_.phase == L"failed" || native_.phase == L"rejected";
        const std::wstring feedback = nativeFeedbackKey();
        if (feedback != oldFeedback || oldMessage != native_.message) {
            if (page_ == 3) invalidate();
        }
        if (!pendingRevision_.empty() && !busy_ && feedback != nativeFeedback_) {
            nativeFeedback_ = feedback;
            refreshSavedPanels();
            if (native_.online && native_.reportedRevision == pendingRevision_) {
                if (native_.presented || native_.phase == L"resources-ready") {
                    pendingRevision_.clear();
                    setMessage(dirty_ ? L"Newer changes are still unsaved." : L"Theme loaded. If the old colors remain, resize Phoenix once.");
                }
                else if (failed) { pendingRevision_.clear(); setMessage(native_.message, true); }
                else if (!dirty_) setMessage(L"Saved. Waiting for Phoenix to display the change.");
            } else if (!native_.online && !dirty_) setMessage(L"Theme saved. Open Client and choose Connect Phoenix.");
        }
    }
    void startJob(ResultKind kind, const wchar_t* message, std::function<void(Result&)> work) {
        if (updateRestarting_) return;
        if (busy_) { setMessage(L"The current operation is finishing. Please try this action again in a moment."); return; }
        if (worker_.joinable()) worker_.join();
        busy_ = true; refreshEnabled(); if (message) setMessage(message);
        const bool discover = kind == ResultKind::Image && !scanned_;
        worker_ = std::thread([this, kind, discover, work = std::move(work)] {
            const HRESULT initialized = RoInitialize(RO_INIT_SINGLETHREADED);
            auto result = std::make_unique<Result>(); result->kind = kind;
            if (discover) {
                try { result->clients = model_.inspectClients(); } catch (...) {}
            }
            try { work(*result); }
            catch (const std::exception& error) { result->error = bp::wide(error.what()); }
            catch (...) { result->error = L"The operation failed unexpectedly. The previous theme was kept."; }
            if (SUCCEEDED(initialized)) RoUninitialize();
            if (!closing_.load()) {
                Result* raw = result.release();
                if (!PostMessageW(hwnd_, kWorkerResult, 0, reinterpret_cast<LPARAM>(raw))) delete raw;
            }
        });
    }
    void setPreview(bp::ImageInfo value) {
        auto replacement = std::make_unique<Gdiplus::Image>(value.file.c_str(), FALSE);
        if (replacement->GetLastStatus() != Gdiplus::Ok) throw std::runtime_error("The normalized image could not be displayed. The previous background was kept.");
        preview_ = std::move(replacement); image_ = std::move(value);
    }
    void complete(std::unique_ptr<Result> result) {
        if (worker_.joinable()) worker_.join();
        busy_ = false;
        if (result->kind == ResultKind::Launch) refreshUntil_ = 0;
        if (result->kind == ResultKind::Image && !scanned_)
            acceptClients(std::move(result->clients));
        if (!result->error.empty()) {
            if (result->kind == ResultKind::Image && !preview_ && !result->fallbackImage.file.empty()) {
                try { setPreview(std::move(result->fallbackImage)); }
                catch (...) { /* Preserve the original import error if the saved preview is unavailable. */ }
            }
            if (result->kind == ResultKind::Launch && !result->revision.empty()) {
                pendingRevision_ = result->revision; nativeFeedback_ = nativeFeedbackKey(); theme_ = result->savedTheme; dirty_ = false;
                setMessage(L"Theme saved locally. Launch failed: " + result->error, true);
            } else setMessage(result->error, true);
            refreshEnabled(); return;
        }
        try {
            switch (result->kind) {
            case ResultKind::Image:
                setPreview(std::move(result->image));
                if (result->undoImage) {
                    theme_.framing = undoFrame_;
                    undoAsset_.reset();
                } else if (result->markChanged && theme_.wallpaperAsset != image_.assetPath) {
                    undoAsset_ = theme_.wallpaperAsset;
                    undoFrame_ = theme_.framing;
                    theme_.framing = {};
                }
                syncFrame();
                theme_.wallpaperAsset = image_.assetPath;
                if (result->markChanged) { changed(); setMessage(L"Image ready: " + image_.displayName + L". Save to apply this background."); }
                else setMessage(L"Saved background loaded.");
                break;
            case ResultKind::Refresh:
                acceptClients(std::move(result->clients));
                break;
            case ResultKind::Scan:
                acceptClients(std::move(result->clients));
                if (page_ == 3) setMessage(clients_.empty() ? L"Could not find an installed copy of Phoenix." : L"Phoenix is ready to connect.");
                else setMessage(dirty_ ? L"Unsaved changes." : L"");
                break;
            case ResultKind::Save:
                theme_ = result->savedTheme; dirty_ = false; pendingRevision_ = result->revision; nativeFeedback_.clear();
                refreshUntil_ = GetTickCount64() + 5000;
                setMessage(L"Saved. Waiting for Phoenix."); updateNativeStatus(); break;
            case ResultKind::Export:
                setMessage(L"Exported to " + result->output.wstring()); break;
            case ResultKind::Launch:
                if (!result->revision.empty()) { pendingRevision_ = result->revision; nativeFeedback_.clear(); theme_ = result->savedTheme; dirty_ = false; }
                setMessage(result->message); updateNativeStatus(); break;
            }
        } catch (const std::exception& error) { setMessage(bp::wide(error.what()), true); }
        refreshEnabled(); invalidate();
    }
    void setUpdateMessage(std::wstring message, bool error = false) {
        updateMessage_ = std::move(message); updateError_ = error;
        SetWindowTextW(control(kUpdateStatus), updateMessage_.c_str()); invalidate();
    }
    void startUpdateJob(UpdateKind kind, std::function<void(UpdateResult&)> work) {
        if (updateBusy_ || closing_.load()) return;
        if (updateWorker_.joinable()) updateWorker_.join();
        updateBusy_ = true; refreshEnabled();
        try {
            updateWorker_ = std::thread([this, kind, work = std::move(work)] {
                const HRESULT initialized = RoInitialize(RO_INIT_SINGLETHREADED);
                auto result = std::make_unique<UpdateResult>(); result->kind = kind;
                try { work(*result); }
                catch (const std::exception& error) { result->error = bp::wide(error.what()); }
                catch (...) { result->error = L"The update operation could not be completed. You can try again later."; }
                if (SUCCEEDED(initialized)) RoUninitialize();
                if (!closing_.load()) {
                    UpdateResult* raw = result.release();
                    if (!PostMessageW(hwnd_, kUpdateResult, 0, reinterpret_cast<LPARAM>(raw))) delete raw;
                }
            });
        } catch (...) {
            updateBusy_ = false; updateRestarting_ = false; refreshEnabled();
            setUpdateMessage(L"Windows could not start the background update operation. Please try again.", true);
        }
    }
    void completeUpdate(std::unique_ptr<UpdateResult> result) {
        if (updateWorker_.joinable()) updateWorker_.join();
        updateBusy_ = false;
        if (result->settingsRead) updateSettings_ = result->updateSettings;
        SendMessageW(control(kAutomaticUpdates), BM_SETCHECK, updateSettings_.automatic ? BST_CHECKED : BST_UNCHECKED, 0);
        if (!result->error.empty()) {
            updatesLoaded_ = true; startupUpdateDue_ = false; updateRestarting_ = false;
            setUpdateMessage(result->error, true); refreshEnabled(); return;
        }
        switch (result->kind) {
        case UpdateKind::Inspect:
            pendingUpdate_ = std::move(result->pendingUpdate); updatesLoaded_ = true; startupUpdateDue_ = result->updateDue;
            setUpdateMessage(pendingUpdate_ ? L"The update is verified and ready. Restart when you are ready to install it." : L"No update is staged. You can check for a new version at any time.");
            break;
        case UpdateKind::Check:
            pendingUpdate_ = std::move(result->pendingUpdate);
            setUpdateMessage(pendingUpdate_ ? L"The update is verified and ready. Restart when you are ready to install it." : result->updateCheck.message);
            break;
        case UpdateKind::Preference:
            startupUpdateDue_ = result->updateDue;
            setUpdateMessage(updateSettings_.automatic ? L"Automatic update checks are on. Installation waits until you choose Restart to update." : L"Automatic checks are off. You can still use Check now.");
            break;
        case UpdateKind::Apply:
            if (result->restart) {
                setUpdateMessage(L"Restarting to install the verified update...");
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            } else updateRestarting_ = false;
            break;
        }
        refreshEnabled(); invalidate();
    }
    void maybeCheckUpdates() {
        if (updateBusy_ || updateRestarting_ || closing_.load()) return;
        if (!updatesLoaded_) {
            startUpdateJob(UpdateKind::Inspect, [this](UpdateResult& result) {
                updates_.finishRestart();
                result.updateSettings = updates_.settings(); result.settingsRead = true;
                result.pendingUpdate = updates_.pending();
                result.updateDue = !options_.noUpdateCheck && updates_.due();
            });
        } else if (startupUpdateDue_) {
            startupUpdateDue_ = false; checkUpdates();
        }
    }
    void checkUpdates() {
        if (updateBusy_ || updateRestarting_ || !updatesLoaded_) return;
        startupUpdateDue_ = false; pendingUpdate_.reset();
        setUpdateMessage(L"Checking for a new version. Available updates are downloaded and verified in the background.");
        startUpdateJob(UpdateKind::Check, [this](UpdateResult& result) {
            result.updateCheck = updates_.check();
            result.updateSettings = updates_.settings(); result.settingsRead = true;
            if (result.updateCheck.state == bp::updates::State::Available) updates_.stage(result.updateCheck.release);
            result.pendingUpdate = updates_.pending();
            if (result.updateCheck.state == bp::updates::State::Available && !result.pendingUpdate) throw std::runtime_error("The update was downloaded but could not be verified. Check again to retry.");
        });
    }
    void changeAutomaticUpdates() {
        auto settings = updateSettings_;
        settings.automatic = SendMessageW(control(kAutomaticUpdates), BM_GETCHECK, 0, 0) == BST_CHECKED;
        startUpdateJob(UpdateKind::Preference, [this, settings](UpdateResult& result) {
            updates_.saveSettings(settings); result.updateSettings = settings; result.settingsRead = true; result.updateDue = !options_.noUpdateCheck && updates_.due();
        });
    }
    static std::wstring quoteArgument(const std::wstring& value) {
        std::wstring quoted = L"\""; std::size_t slashes = 0;
        for (const wchar_t character : value) {
            if (character == L'\\') { ++slashes; continue; }
            quoted.append(character == L'\"' ? slashes * 2 + 1 : slashes, L'\\');
            quoted += character; slashes = 0;
        }
        quoted.append(slashes * 2, L'\\'); quoted += L'\"'; return quoted;
    }
    void applyUpdate() {
        if (busy_ || updateBusy_ || updateRestarting_ || dirty_ || !pendingUpdate_) return;
        updateRestarting_ = true;
        setUpdateMessage(L"Preparing the verified update for restart...");
        startUpdateJob(UpdateKind::Apply, [this](UpdateResult& result) {
            const auto installRoot = executablePath().parent_path();
            const auto helper = installRoot / L"betterphoenix-update.exe";
            if (!bp::fs::is_regular_file(helper)) throw std::runtime_error("The update helper is missing. Rebuild or extract the complete desktop distribution.");
            std::wstring command = quoteArgument(helper.wstring()) + L" --bootstrap --workspace " + quoteArgument(model_.root().wstring()) + L" --install-root " + quoteArgument(installRoot.wstring()) + L" --parent-pid " + std::to_wstring(GetCurrentProcessId());
            STARTUPINFOW startup{}; startup.cb = sizeof(startup); startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, nullptr, model_.root().c_str(), &startup, &process)) throw std::runtime_error("Cannot start the update helper (Windows error " + std::to_string(GetLastError()) + ").");
            CloseHandle(process.hThread);
            const DWORD waited = WaitForSingleObject(process.hProcess, 30000);
            DWORD failure = waited == WAIT_FAILED ? GetLastError() : ERROR_SUCCESS;
            DWORD exitCode = 1;
            if (waited == WAIT_OBJECT_0 && !GetExitCodeProcess(process.hProcess, &exitCode)) failure = GetLastError();
            CloseHandle(process.hProcess);
            if (waited == WAIT_TIMEOUT) throw std::runtime_error("The update helper did not become ready within 30 seconds. BetterPhoenix is staying open; the staged update was kept.");
            if (waited != WAIT_OBJECT_0 || failure) throw std::runtime_error("Cannot confirm the update helper is ready (Windows error " + std::to_string(failure) + "). BetterPhoenix is staying open.");
            if (exitCode != 0) throw std::runtime_error("The update helper could not prepare the restart (exit " + std::to_string(exitCode) + "). BetterPhoenix is staying open; the staged update was kept.");
            result.restart = true;
        });
    }
    void loadCurrentImage() {
        const std::wstring asset = theme_.wallpaperAsset;
        startJob(ResultKind::Image, L"Loading the saved background...", [this, asset](Result& result) { result.image = model_.imageInfo(asset); result.markChanged = false; });
    }
    void removeBackground() {
        undoAsset_ = theme_.wallpaperAsset;
        undoFrame_ = theme_.framing;
        theme_.framing = {};
        syncFrame();
        theme_.wallpaperAsset.clear();
        image_ = {};
        preview_.reset();
        changed();
        setMessage(L"Background removed. Save to apply or undo to restore it.");
    }
    void undoBackground() {
        if (!undoAsset_ || busy_ || updateRestarting_) return;
        if (undoAsset_->empty()) {
            removeBackground();
            undoAsset_.reset();
            refreshEnabled();
            return;
        }
        startJob(ResultKind::Image, L"Restoring your background...", [this, asset = *undoAsset_](Result& result) {
            result.image = model_.imageInfo(asset);
            result.undoImage = true;
        });
    }
    void importImage(const bp::fs::path& source, bool paste = false) {
        const std::wstring fallbackAsset = theme_.wallpaperAsset;
        startJob(ResultKind::Image, L"Decoding and preparing your image...", [this, source, fallbackAsset, paste](Result& result) {
            try { result.image = paste ? model_.pasteImage() : model_.importImage(source); }
            catch (...) {
                if (!fallbackAsset.empty()) {
                    try { result.fallbackImage = model_.imageInfo(fallbackAsset); }
                    catch (...) { /* Keep the original decode error. */ }
                }
                throw;
            }
        });
    }
    void chooseImage() {
        wchar_t filename[32768]{};
        OPENFILENAMEW picker{}; picker.lStructSize = sizeof(picker); picker.hwndOwner = hwnd_;
        picker.lpstrFilter = L"Images\0*.png;*.jpg;*.jpeg;*.webp;*.bmp;*.gif;*.tif;*.tiff\0All files\0*.*\0\0";
        picker.lpstrFile = filename; picker.nMaxFile = static_cast<DWORD>(std::size(filename));
        picker.lpstrTitle = L"Choose a background image";
        picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&picker)) importImage(filename);
        else if (CommDlgExtendedError()) setMessage(L"Windows could not open the image picker. You can also drop an image onto this window.", true);
    }
    bool readCssEditor() {
        // Multiline EDIT controls do not send EN_CHANGE for WM_SETTEXT.
        const auto edit = control(kCss);
        const int length = GetWindowTextLengthW(edit);
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        value.resize(GetWindowTextW(edit, value.data(), length + 1));
        try {
            auto source = bp::utf8(value);
            if (theme_.quickCss != source) {
                theme_.quickCss = std::move(source);
                changed();
                SetTimer(hwnd_, kCssTimer, 250, nullptr);
            }
            return true;
        } catch (const std::exception& error) {
            setMessage(bp::wide(error.what()), true);
            return false;
        }
    }
    void showCssSummary() {
        try {
            const auto result = bp::quick_css::compile(theme_, theme_.quickCss);
            plugins_.setPanelCss(result.panelCss);
            cssSummary_ = result.mapped ? std::to_wstring(result.mapped) + L" of 8 colors overridden." : L"Using your Appearance colors.";
            if (result.panelSelectors)
                cssSummary_+=L"  Sent "+std::to_wstring(result.panelSelectors)+
                    (result.panelSelectors==1 ? L" selector to plugins." : L" selectors to plugins.");
            if (result.skipped) cssSummary_ += L"  " + bp::wide(result.firstGap) + L".";
        } catch (const std::exception& error) {
            cssSummary_ = bp::wide(error.what());
        }
        invalidate();
    }
    void loadCss(bp::fs::path file = {}) {
        if (file.empty()) {
            wchar_t filename[32768]{};
            OPENFILENAMEW picker{}; picker.lStructSize = sizeof(picker); picker.hwndOwner = hwnd_;
            picker.lpstrFilter = L"CSS themes\0*.css\0\0"; picker.lpstrFile = filename;
            picker.nMaxFile = static_cast<DWORD>(std::size(filename));
            picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (!GetOpenFileNameW(&picker)) return;
            file = filename;
        }
        try {
            if (!bp::fs::is_regular_file(file) || bp::fs::file_size(file) > 512 * 1024)
                throw std::runtime_error("Choose a local CSS file up to 512 KiB.");
            std::ifstream input(file, std::ios::binary);
            if (!input) throw std::runtime_error("Could not open the theme file.");
            const std::string source((std::istreambuf_iterator<char>(input)), {});
            bp::quick_css::compile(theme_, source);
            auto value = bp::wide(source);
            if (!value.empty() && value.front() == 0xfeff) value.erase(0, 1);
            std::wstring editor;
            for (wchar_t c : value) {
                if (c == L'\n' && !editor.empty() && editor.back() != L'\r') editor += L'\r';
                editor += c;
            }
            if (bp::utf8(editor).size() > 512 * 1024)
                throw std::runtime_error("The imported CSS is too large for the editor.");
            if (!theme_.quickCss.empty() && MessageBoxW(hwnd_, L"Replace the current CSS in the editor? Your saved theme stays unchanged until you save.",
                    L"Import CSS", MB_YESNO | MB_DEFBUTTON2) != IDYES) return;
            page_ = 5;
            layout();
            SetWindowTextW(control(kCss), editor.c_str());
            if (!readCssEditor()) return;
            setMessage(L"CSS imported. Review the preview, then save.");
        } catch (const std::exception& error) { setMessage(bp::wide(error.what()), true); }
    }
    void browseClient() {
        wchar_t filename[32768]{};
        OPENFILENAMEW picker{}; picker.lStructSize = sizeof(picker); picker.hwndOwner = hwnd_;
        picker.lpstrFilter = L"Windows executables\0*.exe\0\0"; picker.lpstrFile = filename;
        picker.nMaxFile = static_cast<DWORD>(std::size(filename)); picker.lpstrTitle = L"Select your native Phoenix executable";
        picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&picker)) {
            selectedClient_ = manualClient_ = filename; SetWindowTextW(control(kClientPath), filename);
            SendMessageW(control(kClientList), LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
            updatePluginWindow();
            setMessage(L"Location selected. Choose Connect Phoenix to continue."); refreshEnabled();
        } else if (CommDlgExtendedError()) setMessage(L"Windows could not open the executable picker.", true);
    }
    void acceptClients(std::vector<bp::ClientInfo> found) {
        clients_ = std::move(found);
        scanned_ = true;
        selectedClient_=manualClient_;
        SendMessageW(control(kClientList), LB_RESETCONTENT, 0, 0);
        for (const auto& client : clients_) {
            const std::wstring item = client.channel + L"   " + client.version + (client.running ? L"   (open)" : L"");
            SendMessageW(control(kClientList), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        }
        for (size_t n=0;n<clients_.size();++n) {
            if (!manualClient_.empty() && !bp::plugin_client::samePath(manualClient_,clients_[n].executable)) continue;
            SendMessageW(control(kClientList), LB_SETCURSEL, n, 0);
            selectedClient_ = clients_[n].executable;
            break;
        }
        SetWindowTextW(control(kClientPath), selectedClient_.c_str());
        updatePluginWindow();
    }
    void scanClients() {
        startJob(ResultKind::Scan, L"Looking for Phoenix...", [this](Result& result) { result.clients = model_.inspectClients(); });
    }
    const bp::options::Row* option(int slot) const {
        const auto index = firstOption_ + static_cast<size_t>(slot);
        return index < optionsRows_.size() ? &optionsRows_[index] : nullptr;
    }
    void layoutOptions(int left, int content) {
        const bool open = page_ == 2 && !optionsId_.empty();
        move(kOptionsBack, left, 120, 135, 36); show(kOptionsBack, open);
        move(kOptionsPrev, left + content - 220, 120, 110, 36); show(kOptionsPrev, open && firstOption_ > 0);
        move(kOptionsNext, left + content - 98, 120, 98, 36); show(kOptionsNext, open && firstOption_ + 3 < optionsRows_.size());
        for (int i = 0; i < 3; ++i) {
            const auto* row = open ? option(i) : nullptr;
            const int y = 174 + 142 * i;
            const int right = left + content - 116;
            move(kOptionAction+i, right, y + (row && row->toggle() ? 44 : 71), 96, 36);
            move(kOptionText+i, left + 20, y + 71, content - 148, 36);
            move(kOptionChoice+i, left + 20, y + 71, content - 148, 250);
            show(kOptionAction+i, row && (row->toggle() || row->select() || row->field()));
            show(kOptionText+i, row && row->field());
            show(kOptionChoice+i, row && row->select());
        }
    }
    void displayOptions() {
        for (int i = 0; i < 3; ++i) {
            const auto* row = option(i);
            if (!row) continue;
            const auto caption = row->toggle() ? (row->value == L"true" ? L"On" : L"Off") : L"Apply";
            SetWindowTextW(control(kOptionAction+i), caption);
            if (row->field()) SetWindowTextW(control(kOptionText+i), row->value.c_str());
            if (row->select()) {
                const HWND list = control(kOptionChoice+i);
                SendMessageW(list, CB_RESETCONTENT, 0, 0);
                for (const auto& choice : row->choices)
                    SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
                SendMessageW(list, CB_SETCURSEL, static_cast<WPARAM>(_wtoi(row->value.c_str())), 0);
            }
        }
        layout();
    }
    void closeOptions() {
        KillTimer(hwnd_, kOptionsTimer);
        optionsId_.clear(); optionsName_.clear(); optionsRows_.clear();
        firstOption_ = 0; optionsDeadline_ = 0;
    }
    void requestOptions(const std::string& request) {
        if (optionsDeadline_) return;
        if (!plugins_.requestSettings(optionsId_, request)) {
            closeOptions(); layout();
            setMessage(L"Could not reach the plugin. Reload it and try again.", true);
            return;
        }
        optionsDeadline_ = GetTickCount64() + 2500;
        SetTimer(hwnd_, kOptionsTimer, 30, nullptr);
        setMessage(request.empty() ? L"Loading settings..." : L"Saving...");
        layout();
    }
    void pollOptions() {
        if (!optionsDeadline_) return;
        std::string response;
        if (!plugins_.pollSettings(optionsId_, response) && GetTickCount64() < optionsDeadline_) return;
        KillTimer(hwnd_, kOptionsTimer);
        optionsDeadline_ = 0;
        try {
            auto reply = bp::options::parse(response);
            const bool opening = optionsRows_.empty();
            optionsRows_ = std::move(reply.rows);
            if (firstOption_ >= optionsRows_.size()) firstOption_ = 0;
            displayOptions();
            if (!reply.error.empty()) setMessage(reply.error, true);
            else if (reply.restart) setMessage(L"Saved. Reload the plugin to apply this change.");
            else setMessage(opening ? L"" : L"Saved.");
        } catch (...) {
            closeOptions(); layout();
            setMessage(L"Could not confirm settings. Reload the plugin and check its values.", true);
        }
    }
    void applyOption(int slot) {
        const auto* row = option(slot);
        if (!row || row->disabled || optionsDeadline_) return;
        std::wstring input;
        if (row->toggle()) input = row->value == L"true" ? L"false" : L"true";
        else if (row->select()) input = std::to_wstring(SendMessageW(control(kOptionChoice+slot), CB_GETCURSEL, 0, 0));
        else if (row->field()) {
            const auto edit = control(kOptionText+slot);
            std::vector<wchar_t> buffer(static_cast<size_t>(GetWindowTextLengthW(edit)) + 1);
            GetWindowTextW(edit, buffer.data(), static_cast<int>(buffer.size()));
            input = buffer.data();
        } else return;
        try { requestOptions(bp::options::request(*row, input)); }
        catch (...) { setMessage(L"Could not send this value.", true); }
    }
    void paintOptions(HDC dc, int left, int content) {
        if (optionsRows_.empty() && !optionsDeadline_) label(dc, L"No visible options.", left, 184, content);
        if (optionsRows_.size() > 3)
            label(dc, std::to_wstring(firstOption_ / 3 + 1) + L" of " + std::to_wstring((optionsRows_.size()+2)/3),
                  left + 156, 126, 150);
        for (int i = 0; i < 3; ++i) {
            const auto* row = option(i);
            if (!row) break;
            const int y = 174 + 142 * i;
            roundedRect(dc, rect(left, y, content, 126), kCard, kBorder, scale(14));
            const int span = content - (row->toggle() ? 156 : 40);
            const auto suffix = row->disabled ? L"  ·  Disabled" :
                (!row->toggle() && !row->select() && !row->field()) ? L"  ·  Unsupported control" : L"";
            label(dc, row->title + suffix, left + 20, y + 12, span, 24, true, kText);
            text(dc, row->description, rect(left + 20, y + 39, span, row->toggle() ? 76 : 30),
                 row->toggle() ? body_ : small_, kMuted, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    const bp::PluginInfo* selectedPlugin() const {
        const HWND list = control(kPluginList);
        const auto row = SendMessageW(list, LB_GETCURSEL, 0, 0);
        if (row == LB_ERR) return nullptr;
        const auto index = static_cast<size_t>(SendMessageW(list, LB_GETITEMDATA, row, 0));
        return index < pluginList_.size() ? &pluginList_[index] : nullptr;
    }
    void refreshPlugins(std::wstring preferred = {}, bool rescan = true) {
        if (const auto* current = selectedPlugin(); current && preferred.empty()) preferred = current->id;
        if (rescan) pluginList_ = plugins_.scan();
        wchar_t filter[129]{};
        GetWindowTextW(control(kPluginSearch), filter, 129);
        const HWND list = control(kPluginList);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        LRESULT chosen = 0;
        for (size_t index = 0; index < pluginList_.size(); ++index) {
            const auto& plugin = pluginList_[index];
            const std::wstring item = plugin.name.empty() ? plugin.id : plugin.name;
            const auto fields = item + L" " + plugin.id + L" " + plugin.author;
            if (filter[0] && FindStringOrdinal(FIND_FROMSTART, fields.c_str(), -1, filter, -1, TRUE) < 0) continue;
            const std::wstring type = plugin.singleFile && plugin.entryFile.filename().wstring().ends_with(L".vencord.js")
                ? L"Vencord" : plugin.folderPackage ? L"JS folder" : plugin.runtime == L"js" ? L"JS" :
                    plugin.runtime.empty() && !plugin.available ? L"Folder" : L"Native DLL";
            const auto media = (plugin.capabilities & BPH_CAP_MEDIA_CONTROL) ? L" · media controls" :
                (plugin.capabilities & BPH_CAP_MEDIA_READ) ? L" · media information" : L"";
            const auto version = plugin.version.empty() ? L"" : L"   v" + plugin.version;
            const std::wstring line = L"  " + item + version + L"   ·   " + type + media + L"   ·   " +
                (plugin.running ? L"Running" : plugin.status);
            const auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
            if (row < 0) continue;
            SendMessageW(list, LB_SETITEMDATA, row, static_cast<LPARAM>(index));
            if (plugin.id == preferred) chosen = row;
        }
        SendMessageW(list, LB_SETCURSEL, chosen, 0);
        refreshEnabled(); invalidate();
    }
    void togglePlugin(bool reload = false) {
        const auto* plugin = selectedPlugin();
        if (!plugin || !plugin->available) { setMessage(L"Select an available plugin first.", true); return; }
        const bool enable = !plugin->enabled;
        const auto id = plugin->id;
        const auto name = plugin->name;
        const auto changes = reload ? bp::PluginPlan{} : plugins_.plan(id, enable);
        if (!changes.error.empty()) { setMessage(changes.error, true); return; }
        if (!changes.also.empty()) {
            const std::wstring action = enable ? L"Enable" : L"Disable";
            std::wstring message = name + (enable ? L" needs these plugins." : L" is used by these plugins.");
            for (const auto& key : changes.also) {
                const auto peer = std::find_if(pluginList_.begin(), pluginList_.end(),
                    [&](const auto& item) { return item.id == key; });
                if (peer == pluginList_.end()) { refreshPlugins(id); return; }
                message += L"\n\n•  " + key;
                if (peer->capabilities & BPH_CAP_MEDIA_CONTROL) message += L"  (media controls)";
                else if (peer->capabilities & BPH_CAP_MEDIA_READ) message += L"  (media information)";
            }
            message += L"\n\n" + action + L" them together?";
            if (MessageBoxW(hwnd_, message.c_str(), (action + L" linked plugins?").c_str(),
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return;
        }
        const bool ok = reload ? plugins_.reload(id) : plugins_.setEnabled(id, enable, changes.also);
        if (ok) setMessage((reload ? L"Reloaded " : enable ? L"Enabled " : L"Disabled ") + name + L".");
        else setMessage(plugins_.status(id), true);
        refreshPlugins(id);
    }
    void removeScript() {
        const auto* plugin = selectedPlugin();
        if (!plugin || !plugin->removable()) return;
        try {
            removedScript_ = plugins_.archiveScript(plugin->id);
            setMessage(L"Removed " + plugin->name + L". A backup and your settings were kept.");
        } catch (const std::exception& error) { setMessage(bp::wide(error.what()), true); }
        refreshPlugins();
    }
    void installScript(bp::fs::path source = {}) {
        if (source.empty()) {
            wchar_t filename[32768]{};
            OPENFILENAMEW picker{};
            picker.lStructSize = sizeof(picker);
            picker.hwndOwner = hwnd_;
            picker.lpstrFilter = L"Plugin files\0*.plugin.js;index.ts;index.tsx;index.js;index.jsx;manifest.json;plugin.json\0Folder manifests\0manifest.json;plugin.json\0BetterDiscord plugins\0*.plugin.js\0Vencord entry points\0index.ts;index.tsx;index.jsx;index.js\0\0";
            picker.lpstrFile = filename;
            picker.nMaxFile = static_cast<DWORD>(std::size(filename));
            picker.lpstrTitle = L"Add a local plugin";
            picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
            if (!GetOpenFileNameW(&picker)) return;
            source = filename;
        }
        try {
            const auto id = plugins_.installScript(source, source == removedScript_);
            if (source == removedScript_) removedScript_.clear();
            page_ = 2;
            layout();
            SetWindowTextW(control(kPluginSearch), L"");
            refreshPlugins(id);
            setMessage(L"Added " + id + L". Enable it when you trust the source.");
        } catch (const std::exception& error) { setMessage(bp::wide(error.what()), true); }
    }
    void save() {
        if (!readCssEditor()) return;
        wchar_t value[161]{}; GetWindowTextW(control(kThemeName), value, static_cast<int>(std::size(value)));
        theme_.name = value;
        const auto snapshot = theme_;
        startJob(ResultKind::Save, L"Saving your theme...", [this, snapshot](Result& result) { result.revision = model_.save(snapshot); result.savedTheme = snapshot; });
    }
    void exportTheme() {
        if (!readCssEditor()) return;
        const auto snapshot = theme_;
        startJob(ResultKind::Export, L"Preparing the native theme bundle...", [this, snapshot](Result& result) { result.output = model_.exportTheme(snapshot); });
    }
    void launch(bool dryRun) {
        if (!readCssEditor()) return;
        if (selectedClient_.empty()) { setMessage(L"Choose a native Phoenix executable first.", true); return; }
        const auto executable = selectedClient_;
        const auto snapshot = theme_;
        startJob(ResultKind::Launch, dryRun ? L"Validating the selected files..." : L"Starting the selected Phoenix client...", [this, executable, snapshot, dryRun](Result& result) {
            if (!dryRun) { result.revision = model_.save(snapshot); result.savedTheme = snapshot; }
            model_.launchClient(executable, dryRun);
            result.message = dryRun ? L"File validation passed. No Discord process was started or modified." : L"Waiting for Phoenix to connect...";
        });
    }
    void open(const bp::fs::path& file) {
        const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", file.c_str(), nullptr, model_.root().c_str(), SW_SHOWNORMAL));
        if (result <= 32) setMessage(L"Windows could not open " + file.filename().wstring() + L". The file is inside your workspace.", true);
    }
    void chooseColor(unsigned index) {
        static COLORREF custom[16]{};
        CHOOSECOLORW picker{}; picker.lStructSize = sizeof(picker); picker.hwndOwner = hwnd_;
        picker.rgbResult = theme_.colors[index]; picker.lpCustColors = custom; picker.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&picker)) { theme_.colors[index] = picker.rgbResult; changed(); InvalidateRect(control(kColorFirst + static_cast<int>(index)), nullptr, TRUE); }
    }
    void command(int id, int notification) {
        if (id >= kNavFirst && id < kNavFirst + static_cast<int>(kPageNames.size())) {
            closeOptions();
            page_ = static_cast<unsigned>(id - kNavFirst); layout();
            if (page_ == 1) updatePreviewAspect();
            if (page_ == 3 && selectedClient_.empty() && !scanned_ && !busy_) scanClients();
            if (page_ == 2) refreshPlugins();
            updatePluginWindow();
            return;
        }
        if (updateRestarting_ && id != kOpenFiles) return;
        if (id == kPluginSearch && notification == EN_CHANGE && !updating_) { refreshPlugins({}, false); return; }
        if (id == kPluginList && notification == LBN_SELCHANGE) { refreshEnabled(); return; }
        if (id == kCss && notification == EN_CHANGE && !updating_) { readCssEditor(); return; }
        if (id == kThemeName && notification == EN_CHANGE && !updating_) {
            wchar_t value[161]{}; GetWindowTextW(control(kThemeName), value, static_cast<int>(std::size(value))); theme_.name = value; changed(); return;
        }
        if (id == kClientList && notification == LBN_SELCHANGE) {
            const LRESULT selected = SendMessageW(control(kClientList), LB_GETCURSEL, 0, 0);
            if (selected >= 0 && static_cast<std::size_t>(selected) < clients_.size()) {
                selectedClient_ = manualClient_ = clients_[static_cast<std::size_t>(selected)].executable;
                updatePluginWindow();
                SetWindowTextW(control(kClientPath), selectedClient_.c_str()); refreshEnabled(); invalidate();
            }
            return;
        }
        if (notification != BN_CLICKED) return;
        if (id >= kOptionAction && id < kOptionAction+3) { applyOption(id-kOptionAction); return; }
        if (id >= kPresetFirst && id < kPresetFirst + 3) {
            const auto overrides = theme_.quickCss;
            const auto framing = theme_.framing;
            const auto wallpaper = theme_.wallpaperAsset;
            const double opacity = theme_.wallpaperOpacity, panelOpacity = theme_.panelOpacity;
            theme_ = bp::preset(static_cast<unsigned>(id - kPresetFirst)); theme_.wallpaperAsset = wallpaper; theme_.quickCss = overrides;
            theme_.framing = framing;
            theme_.wallpaperOpacity = opacity; theme_.panelOpacity = panelOpacity; syncControls(); changed(); return;
        }
        if (id >= kColorFirst && id < kColorFirst + 8) { chooseColor(static_cast<unsigned>(id - kColorFirst)); return; }
        switch (id) {
        case kFit:
        case kFill:
        case kResetFrame:
            if (!busy_ && preview_) {
                theme_.framing = {};
                theme_.framing.fit = id == kFit;
                syncFrame(); changed();
            }
            break;
        case kChooseImage: chooseImage(); break;
        case kPasteImage: importImage({}, true); break;
        case kUndoImage: undoBackground(); break;
        case kRemoveImage: removeBackground(); break;
        case kSave: save(); break;
        case kImportCss: loadCss(); break;
        case kClearCss: SetWindowTextW(control(kCss), L""); readCssEditor(); break;
        case kExport: exportTheme(); break;
        case kOpenFiles: open(model_.root()); break;
        case kOpenPlan: {
            const auto document = model_.root() / L"docs" / L"PLUGIN_PLATFORM.md";
            if (bp::fs::is_regular_file(document)) open(document);
            else if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", L"https://github.com/Ludoonus/BetterPhoenix/blob/main/docs/PLUGIN_PLATFORM.md", nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
                setMessage(L"Windows could not open the plugin platform documentation in your browser.", true);
            break;
        }
        case kAdvancedClient:
            advancedClient_ = !advancedClient_;
            SetWindowTextW(control(kAdvancedClient), advancedClient_ ? L"Hide details" : L"Advanced");
            layout(); break;
        case kScan: manualClient_.clear(); scanClients(); break;
        case kBrowseClient: browseClient(); break;
        case kDryRun: launch(true); break;
        case kLaunch: launch(false); break;
        case kNormal:
            startJob(ResultKind::Launch, L"Opening Discord...", [this, executable = selectedClient_](Result& result) {
                model_.openNormally(executable);
                result.message = L"Started Discord without a theme. Enabled plugins stay on.";
            });
            break;
        case kAutomaticUpdates: changeAutomaticUpdates(); break;
        case kCheckUpdates: checkUpdates(); break;
        case kApplyUpdate: applyUpdate(); break;
        case kPluginFocus:
            if (const auto* plugin=selectedPlugin(); plugin && plugin->running) {
                const auto panel=plugins_.keyboardPanel(plugin->id);
                if (!panel || !SetForegroundWindow(panel))
                    setMessage(L"Keep Discord and the plugin controls visible, then try again.",true);
                else setMessage(L"Tab moves between controls. Enter activates. Escape returns to Discord.");
            }
            break;
        case kPluginSettings:
            if (const auto* plugin = selectedPlugin(); plugin && plugins_.hasSettings(plugin->id)) {
                optionsId_ = plugin->id;
                optionsName_ = plugin->name.empty() ? plugin->id : plugin->name;
                requestOptions({});
            }
            break;
        case kOptionsBack: closeOptions(); layout(); SetFocus(control(kPluginSettings)); break;
        case kOptionsPrev: if (firstOption_ >= 3) { firstOption_ -= 3; displayOptions(); } break;
        case kOptionsNext: if (firstOption_+3 < optionsRows_.size()) { firstOption_ += 3; displayOptions(); } break;
        case kPluginAdd: installScript(); break;
        case kPluginFolder: {
            const auto folder = workspace_ / L"plugins";
            std::error_code ec;
            bp::fs::create_directories(folder, ec);
            if (ec) setMessage(L"Could not create the plugins folder.", true);
            else open(folder);
            break;
        }
        case kPluginReload: togglePlugin(true); break;
        case kPluginRemove: removeScript(); break;
        case kPluginUndo: if (!removedScript_.empty()) installScript(removedScript_); break;
        case kPluginToggle: togglePlugin(); break;
        }
    }
    void drawButton(const DRAWITEMSTRUCT& item) {
        const int id = static_cast<int>(item.CtlID);
        const bool disabled = (item.itemState & ODS_DISABLED) != 0;
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const bool focused = (item.itemState & ODS_FOCUS) != 0;
        const bool nav = id >= kNavFirst && id < kNavFirst + static_cast<int>(kPageNames.size());
        const bool selectedNav = nav && static_cast<unsigned>(id - kNavFirst) == page_;
        const bool primary = id == kSave || id == kLaunch || id == kApplyUpdate;
        COLORREF fill = nav ? kSidebar : kControl;
        COLORREF border = nav ? kSidebar : kBorder;
        COLORREF foreground = disabled ? RGB(112, 101, 119) : kText;
        if (selectedNav) { fill = RGB(56, 41, 48); border = fill; foreground = kAccent; }
        if (id >= kPresetFirst && id < kPresetFirst + 3 && bp::preset(static_cast<unsigned>(id - kPresetFirst)).colors == theme_.colors) { fill = RGB(56, 41, 48); border = RGB(132, 91, 76); foreground = kAccent; }
        if (!disabled && id == (theme_.framing.fit ? kFit : kFill)) {
            fill = RGB(56, 41, 48); border = RGB(132, 91, 76); foreground = kAccent;
        }
        if (id >= kOptionAction && id < kOptionAction+3 && !disabled) {
            const auto* row = option(id-kOptionAction);
            if (row && row->toggle() && row->value == L"true") { fill = kAccent; foreground = kBackground; }
        }
        if (primary && !disabled) { fill = pressed ? RGB(219, 150, 116) : kAccent; border = fill; foreground = RGB(45, 30, 34); }
        if (pressed && !primary) fill = RGB(62, 48, 63);
        if (focused) border = kAccent;
        RECT bounds = item.rcItem;
        roundedRect(item.hDC, bounds, fill, border, scale(10));
        wchar_t label[256]{}; GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
        if (id >= kColorFirst && id < kColorFirst + 8) {
            const unsigned index = static_cast<unsigned>(id - kColorFirst);
            RECT swatch{ bounds.left + scale(12), bounds.top + scale(17), bounds.left + scale(42), bounds.top + scale(47) };
            roundedRect(item.hDC, swatch, theme_.colors[index], RGB(97, 80, 104), scale(8));
            RECT name{ bounds.left + scale(51), bounds.top + scale(13), bounds.right - scale(8), bounds.top + scale(33) };
            text(item.hDC, kColorNames[index], name, small_, foreground);
            wchar_t hex[16]{}; swprintf_s(hex, L"#%02X%02X%02X", GetRValue(theme_.colors[index]), GetGValue(theme_.colors[index]), GetBValue(theme_.colors[index]));
            RECT code{ name.left, bounds.top + scale(34), name.right, bounds.top + scale(53) };
            text(item.hDC, hex, code, small_, disabled ? foreground : kMuted);
        } else {
            bounds.left += scale(nav ? 18 : 8); bounds.right -= scale(8);
            text(item.hDC, label, bounds, selectedNav || primary ? strong_ : body_, foreground, (nav ? DT_LEFT : DT_CENTER) | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }
    void label(HDC dc, const std::wstring& value, int x, int y, int width, int height = 22, bool strong = false, COLORREF color = kMuted) const {
        text(dc, value, rect(x, y, width, height), strong ? strong_ : body_, color);
    }
    RECT previewBounds() const { return rect(230, 115, std::max(600, width_ - 262), 211); }
    RECT imageBounds() const {
        auto bounds = previewBounds();
        InflateRect(&bounds, -scale(10), -scale(10));
        const int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
        if (w > h * previewAspect_) {
            const int width = std::max(1, static_cast<int>(std::lround(h * previewAspect_)));
            bounds.left += (w - width) / 2;
            bounds.right = bounds.left + width;
        } else {
            const int height = std::max(1, static_cast<int>(std::lround(w / previewAspect_)));
            bounds.top += (h - height) / 2;
            bounds.bottom = bounds.top + height;
        }
        return bounds;
    }
    bool canPan() const { return page_ == 1 && preview_ && !busy_ && !updateRestarting_; }
    void pan(phoenix_wallpaper::Framing start, int dx, int dy) {
        const auto bounds = imageBounds();
        const int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
        const auto frame = phoenix_wallpaper::place(start, w, h, preview_->GetWidth(), preview_->GetHeight());
        if (std::abs(w - frame.width) >= 1) start.x = std::clamp(start.x + dx / (w - frame.width), 0.0, 1.0);
        if (std::abs(h - frame.height) >= 1) start.y = std::clamp(start.y + dy / (h - frame.height), 0.0, 1.0);
        if (start.x == theme_.framing.x && start.y == theme_.framing.y) return;
        theme_.framing = start;
        if (!dirty_) changed();
        else InvalidateRect(hwnd_, &bounds, FALSE);
    }
    void drawImage(HDC dc, RECT bounds) {
        roundedRect(dc, bounds, RGB(24, 21, 29), kBorder, scale(14));
        if (!preview_) {
            RECT title{ bounds.left + scale(20), bounds.top + scale(82), bounds.right - scale(20), bounds.top + scale(116) };
            text(dc, L"Choose a background", title, strong_, kText, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            title.top += scale(37); title.bottom += scale(37);
            text(dc, L"Drop an image here or press Ctrl+V to paste.", title, body_, kMuted, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            return;
        }
        bounds = imageBounds();
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const auto frame = phoenix_wallpaper::place(theme_.framing, width, height, preview_->GetWidth(), preview_->GetHeight());
        if (frame.width <= 0 || frame.height <= 0) return;
        fillRect(dc, bounds, theme_.colors[0]);
        Gdiplus::Graphics graphics(dc);
        graphics.SetClip(Gdiplus::Rect(bounds.left, bounds.top, width, height));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.DrawImage(preview_.get(), Gdiplus::RectF(static_cast<float>(bounds.left + frame.left),
            static_cast<float>(bounds.top + frame.top), static_cast<float>(frame.width), static_cast<float>(frame.height)),
            0.0f, 0.0f, static_cast<float>(preview_->GetWidth()), static_cast<float>(preview_->GetHeight()), Gdiplus::UnitPixel);
    }
    void paint() {
        PAINTSTRUCT painting{}; HDC target = BeginPaint(hwnd_, &painting);
        RECT client{}; GetClientRect(hwnd_, &client);
        HDC dc = CreateCompatibleDC(target); HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
        const auto previous = SelectObject(dc, bitmap);
        fillRect(dc, client, kBackground); fillRect(dc, rect(0, 0, 200, height_), kSidebar);
        phoenix(dc, scale(22), scale(31), scale(28), kSidebar);
        text(dc, L"BetterPhoenix", rect(57, 31, 132, 28), strong_, kText);
        text(dc, L"DESKTOP", rect(26, 68, 158, 18), small_, kMuted);
        const int left = 230, content = std::max(600, width_ - 262);
        text(dc, optionsId_.empty() ? std::wstring(kPageNames[page_]) : optionsName_, rect(left, 30, content - 215, 39), heading_, kText);
        const std::array<const wchar_t*, 6> descriptions = { L"Choose a palette or edit individual colors.", L"Drag the image or use Ctrl + arrow keys to move it. Zoom in to crop.", pluginDescription(), L"Use your theme in Discord for Windows.", L"Keep BetterPhoenix current.", L"Paste CSS or drop a theme file here. Save to apply supported colors." };
        label(dc, optionsId_.empty() ? descriptions[page_] : L"Plugin settings", left, 76, content);
        if (page_ == 0) {
            label(dc, L"Theme name", left, 103, 246, 20);
            label(dc, L"Starting palette", left + 274, 103, content - 274, 20);
            roundedRect(dc, rect(left, 186, content, 236), kCard, kBorder, scale(14));
            label(dc, L"Palette", left + 20, 200, content - 40, 22, true, kText);
            roundedRect(dc, rect(left, 444, content, 132), kCard, kBorder, scale(14));
            label(dc, L"Corner scale", left + 20, 460, content - 40, 22, true, kText);
            wchar_t radius[32]{}; swprintf_s(radius, L"%.2f x", theme_.radiusScale);
            label(dc, radius, left + content - 85, 492, 67, 22, true, kAccent);
            label(dc, L"Scales eligible existing rounded corners. Square elements may keep their shape.", left + 20, 538, content - 40, 22);
        } else if (page_ == 1) {
            drawImage(dc, previewBounds());
            std::wstring info = L"No background selected";
            if (!theme_.wallpaperAsset.empty()) info = image_.width && image_.height ? image_.displayName + L"  ·  " + std::to_wstring(image_.width) + L" × " + std::to_wstring(image_.height) : bp::fs::path(theme_.wallpaperAsset).filename().wstring() + L"  ·  Preview unavailable";
            label(dc, info, left, 334, content, 24);
            label(dc, L"Zoom", left + 158, 382, 56, 22, true, kText);
            label(dc, std::to_wstring(std::lround(theme_.framing.zoom * 100)) + L"%", left + content - 180, 382, 62, 22, true, kAccent);
            label(dc, L"Background opacity", left, 479, content - 85, 24, true, kText);
            label(dc, std::to_wstring(static_cast<int>(std::lround(theme_.wallpaperOpacity * 100))) + L"%", left + content - 73, 508, 73, 22, true, kAccent);
            label(dc, L"Panel opacity", left, 546, content - 85, 24, true, kText);
            label(dc, std::to_wstring(static_cast<int>(std::lround(theme_.panelOpacity * 100))) + L"%", left + content - 73, 575, 73, 22, true, kAccent);
        } else if (page_ == 2 && !optionsId_.empty()) {
            paintOptions(dc, left, content);
        } else if (page_ == 2) {
            const bool empty = SendMessageW(control(kPluginList), LB_GETCOUNT, 0, 0) == 0;
            label(dc, empty ? L"No matches. Clear the search or add a plugin."
                            : L"Drop a plugin folder or .plugin.js file here.", left, 542, content - 164, 24);
            label(dc, L"Keep BetterPhoenix open while using plugins. Native DLLs have full app access.", left, 570, content, 24);
        } else if (page_ == 3) {
            roundedRect(dc, rect(left, 118, content, 178), kCard, kBorder, scale(14));
            std::wstring title = !scanned_ && selectedClient_.empty() ? L"Looking for Phoenix..." :
                selectedClient_.empty() ? L"Phoenix not found" : L"Discord Phoenix";
            for (const auto& installation : clients_) if (installation.executable == selectedClient_) {
                title = installation.channel + L" Phoenix   " + installation.version;
                if (bp::plugin_client::samePath(pluginClient_.target.executable,installation.executable)) title += L"   (open)";
            }
            label(dc, title, left + 20, 143, content - 40, 28, true, kText);
            label(dc, selectedClient_.empty() ? L"Install Phoenix for Windows or choose its location under Advanced." :
                  native_.online ? L"Connected. Quit Discord from the tray before starting it again." :
                  pluginClient_.ambiguous ? L"Choose the open version you want under Advanced." :
                  pluginClient_.target.handle ? L"Plugins are ready. Quit Discord first to connect your theme." :
                  L"Open Phoenix for plugins or connect to apply a theme.", left + 20, 182, content - 40, 36);
            if (advancedClient_) {
                label(dc, L"Phoenix installations", left, 316, content - 150, 24, true, kText);
                label(dc, L"Application location", left, 465, content, 24);
                label(dc, native_.message, left + 170, 548, content - 180, 44);
            }
        } else if (page_ == 5) {
            label(dc, L"Plugin styles preview live. Save to keep them and apply Discord colors.",
                  left, height_ - 163, content, 26, false, kMuted);
            label(dc, cssSummary_, left, height_ - 131, content, 30, true, kText);
        } else if (page_ == 4) {
            roundedRect(dc, rect(left, 118, content, 444), kCard, kBorder, scale(14));
            label(dc, L"BetterPhoenix " + bp::wide(BETTERPHOENIX_VERSION), left + 20, 139, content - 40, 28, true, kText);
            label(dc, L"Updates download in the background. Choose when to restart and install.", left + 20, 173, content - 40, 22);
            label(dc, pendingUpdate_ ? L"Version " + bp::wide(pendingUpdate_->version) + L" is ready to install" : L"Update status", left + 20, 324, content - 40, 28, true, kText);
            label(dc, dirty_ ? L"Save your theme changes before restarting to update." : L"Your themes and background files stay in your workspace.", left + 20, 523, content - 40, 22, false, dirty_ ? kAccent : kMuted);
        }
        fillRect(dc, rect(216, height_ - 81, width_ - 232, 1), kBorder);
        BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, previous); DeleteObject(bitmap); DeleteDC(dc); EndPaint(hwnd_, &painting);
    }
    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam) {
        switch (message) {
        case WM_CREATE: createControls(); layout(); return 0;
        case WM_SIZE: if (wparam != SIZE_MINIMIZED) layout(); return 0;
        case WM_GETMINMAXINFO: {
            auto info = reinterpret_cast<MINMAXINFO*>(lparam); info->ptMinTrackSize = { scale(920), scale(720) }; return 0;
        }
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wparam); refreshFonts();
            const auto bounds = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(hwnd_, nullptr, bounds->left, bounds->top, bounds->right - bounds->left, bounds->bottom - bounds->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout(); return 0;
        }
        case WM_LBUTTONDOWN: {
            const POINT point{ static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam)) };
            const auto bounds = imageBounds();
            if (canPan() && PtInRect(&bounds, point)) {
                SetCapture(hwnd_); dragStart_ = point; dragFrame_ = theme_.framing;
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (dragStart_ && canPan() && GetCapture() == hwnd_ && (wparam & MK_LBUTTON))
                pan(dragFrame_, static_cast<short>(LOWORD(lparam)) - dragStart_->x,
                    static_cast<short>(HIWORD(lparam)) - dragStart_->y);
            return 0;
        case WM_LBUTTONUP:
            if (dragStart_ && GetCapture() == hwnd_) ReleaseCapture();
            dragStart_.reset();
            return 0;
        case WM_CANCELMODE:
            if (dragStart_ && GetCapture() == hwnd_) ReleaseCapture();
            dragStart_.reset();
            break;
        case WM_CAPTURECHANGED: dragStart_.reset(); break;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(); return 0;
        case WM_DRAWITEM: drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lparam)); return TRUE;
        case WM_COMMAND: command(LOWORD(wparam), HIWORD(wparam)); return 0;
        case WM_HSCROLL: {
            if (updating_ || updateRestarting_) return 0;
            const HWND sliderWindow = reinterpret_cast<HWND>(lparam);
            const int id = GetDlgCtrlID(sliderWindow);
            if (id != kRadius && id != kOpacity && id != kPanelOpacity && id != kZoom) return 0;
            const auto position = static_cast<double>(SendMessageW(sliderWindow, TBM_GETPOS, 0, 0)) / 100.0;
            if (id == kRadius) theme_.radiusScale = position;
            else if (id == kZoom) theme_.framing.zoom = position;
            else if (id == kOpacity) theme_.wallpaperOpacity = position;
            else if (id == kPanelOpacity) theme_.panelOpacity = position;
            changed(); return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wparam); const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
            if (id == kClientPath) { SetBkColor(dc, kControl); SetTextColor(dc, kText); return reinterpret_cast<LRESULT>(controlBrush_); }
            if (id == kUpdateStatus) { SetBkColor(dc, kCard); SetTextColor(dc, updateError_ ? kError : kMuted); return reinterpret_cast<LRESULT>(cardBrush_); }
            if (id == kRadius) { SetBkColor(dc, kCard); return reinterpret_cast<LRESULT>(cardBrush_); }
            SetBkColor(dc, kBackground); SetTextColor(dc, id == kMessage && messageError_ ? kError : kMuted);
            return reinterpret_cast<LRESULT>(backgroundBrush_);
        }
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wparam); SetBkColor(dc, kCard); SetTextColor(dc, kText);
            return reinterpret_cast<LRESULT>(cardBrush_);
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wparam); SetBkColor(dc, kControl); SetTextColor(dc, kText);
            return reinterpret_cast<LRESULT>(controlBrush_);
        }
        case WM_NOTIFY: {
            const auto header = reinterpret_cast<NMHDR*>(lparam);
            if ((header->idFrom == kRadius || header->idFrom == kOpacity || header->idFrom == kPanelOpacity || header->idFrom == kZoom) && header->code == NM_CUSTOMDRAW) {
                const auto draw = reinterpret_cast<NMCUSTOMDRAW*>(lparam);
                if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
                    if (draw->dwItemSpec == TBCD_CHANNEL) { RECT bounds = draw->rc; bounds.top += (bounds.bottom - bounds.top) / 2 - scale(2); bounds.bottom = bounds.top + scale(4); roundedRect(draw->hdc, bounds, kBorder, kBorder, scale(4)); return CDRF_SKIPDEFAULT; }
                    if (draw->dwItemSpec == TBCD_THUMB) { roundedRect(draw->hdc, draw->rc, kAccent, kAccent, scale(10)); return CDRF_SKIPDEFAULT; }
                }
            }
            break;
        }
        case WM_DROPFILES: {
            const HDROP dropped = reinterpret_cast<HDROP>(wparam); wchar_t filename[32768]{};
            if (busy_ || updateRestarting_) { DragFinish(dropped); return 0; }
            const UINT count = DragQueryFileW(dropped, 0xFFFFFFFF, nullptr, 0);
            if (count == 1 && DragQueryFileW(dropped, 0, filename, static_cast<UINT>(std::size(filename)))) {
                const std::wstring droppedName = filename;
                const auto file = bp::fs::path(filename);
                const auto base = file.filename();
                std::error_code ec;
                if ((droppedName.size() >= 10 && !_wcsicmp(filename + droppedName.size() - 10, L".plugin.js")) ||
                    bp::fs::is_directory(file, ec) || base == L"index.ts" || base == L"index.tsx" ||
                    base == L"index.js" || base == L"index.jsx" || base == L"manifest.json" || base == L"plugin.json") installScript(file);
                else if (_wcsicmp(bp::fs::path(filename).extension().c_str(), L".css") == 0) loadCss(filename);
                else { page_ = 1; layout(); importImage(filename); }
            }
            else setMessage(L"Drop one plugin, image or CSS file at a time.", true);
            DragFinish(dropped); return 0;
        }
        case kRefreshResult:
            if (!dirty_ && !busy_ && pendingRevision_.empty() && !closing_)
                setMessage(wparam ? L"Theme loaded. Phoenix was refreshed." : L"Theme loaded. Resize Phoenix once if the colors haven’t changed.");
            return 0;
        case kWorkerResult: complete(std::unique_ptr<Result>(reinterpret_cast<Result*>(lparam))); return 0;
        case kUpdateResult: completeUpdate(std::unique_ptr<UpdateResult>(reinterpret_cast<UpdateResult*>(lparam))); return 0;
        case WM_TIMER:
            if (wparam == kOptionsTimer) { pollOptions(); return 0; }
            if (wparam == kCssTimer) { KillTimer(hwnd_, kCssTimer); showCssSummary(); return 0; }
            if (wparam == kStatusTimer) {
                updateNativeStatus(); maybeCheckUpdates();
                auto warning = plugins_.stopTimedOut();
                if (page_==2) refreshPanelAction();
                if (!warning.empty()) { if (!optionsId_.empty() && !plugins_.hasSettings(optionsId_)) { closeOptions(); layout(); } if (page_ == 2) refreshPlugins(); setMessage(std::move(warning), true); }
                else if (auto notice = plugins_.takeNotice(); !notice.empty() && !busy_ && !messageError_)
                    setMessage(std::move(notice));
            }
            else if (wparam == kQuitTimer) { KillTimer(hwnd_, kQuitTimer); PostMessageW(hwnd_, WM_CLOSE, 0, 0); }
            return 0;
        case WM_CLOSE:
            if (dirty_ && !options_.quitAfterMs && MessageBoxW(hwnd_, L"There are unsaved theme changes. Close without saving?", L"BetterPhoenix", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES) return 0;
            closing_.store(true); updates_.cancel();
            if (updateWorker_.joinable()) updateWorker_.join();
            if (worker_.joinable()) worker_.join(); DestroyWindow(hwnd_); return 0;
        case WM_DESTROY: {
            closing_.store(true); KillTimer(hwnd_, kStatusTimer); KillTimer(hwnd_, kQuitTimer);
            updates_.cancel();
            if (updateWorker_.joinable()) updateWorker_.join();
            if (worker_.joinable()) worker_.join();
            MSG pending{}; while (PeekMessageW(&pending, hwnd_, kWorkerResult, kWorkerResult, PM_REMOVE)) delete reinterpret_cast<Result*>(pending.lParam);
            while (PeekMessageW(&pending, hwnd_, kUpdateResult, kUpdateResult, PM_REMOVE)) delete reinterpret_cast<UpdateResult*>(pending.lParam);
            PostQuitMessage(0); return 0;
        }
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
            app->hwnd_ = hwnd; SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        }
        if (!app) return DefWindowProcW(hwnd, message, wparam, lparam);
        try { return app->handle(message, wparam, lparam); }
        catch (const std::exception& error) { app->setMessage(bp::wide(error.what()), true); return message == WM_CREATE ? -1 : 0; }
        catch (...) { app->setMessage(L"The desktop interface encountered an unexpected error.", true); return message == WM_CREATE ? -1 : 0; }
    }
};
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR commandLine, int show) {
    static_cast<void>(previous); static_cast<void>(commandLine);
    ULONG_PTR graphicsToken = 0;
    Gdiplus::GdiplusStartupInput graphics;
    if (Gdiplus::GdiplusStartup(&graphicsToken, &graphics, nullptr) != Gdiplus::Ok) return 1;
    const HRESULT initialized = RoInitialize(RO_INIT_SINGLETHREADED);
    int result = 1;
    try {
        constexpr wchar_t workerPrefix[] = L"--plugin-worker ";
        if (commandLine && wcsncmp(commandLine, workerPrefix, std::size(workerPrefix) - 1) == 0) {
            wchar_t* end{};
            const auto handle = _wcstoui64(commandLine + std::size(workerPrefix) - 1, &end, 10);
            result = handle && end && !*end ? bp::addon::runWorker(reinterpret_cast<HANDLE>(handle)) : 2;
        } else {
            Options options = parseOptions();
            if (options.help) {
                std::fwprintf(stdout, L"BetterPhoenix native desktop manager\nUsage: betterphoenix.exe [--workspace <folder>] [--page appearance|background|plugins|client|updates|quick-css] [--install-plugin <absolute-path>] [--import-image <absolute-path>] [--client-path <absolute-exe>] [--no-update-check] [--no-plugin-windows] [--quit-after-ms <100..3600000>]\nWithout --workspace, packaged apps use their adjacent data folder. --client-path selects a client without starting it. --no-plugin-windows disables plugin overlays for this run. --no-update-check skips automatic checks. Check now remains available.\n");
                result = 0;
            } else {
                if (options.workspace.empty()) options.workspace = findWorkspace();
                App app(options.workspace, options); result = app.run(instance, show);
            }
        }
    } catch (const std::exception& error) {
        const std::wstring message = bp::wide(error.what());
        std::fwprintf(stderr, L"BetterPhoenix: %ls\n", message.c_str());
        MessageBoxW(nullptr, message.c_str(), L"BetterPhoenix", MB_OK | MB_ICONERROR);
    }
    if (SUCCEEDED(initialized)) RoUninitialize();
    Gdiplus::GdiplusShutdown(graphicsToken);
    return result;
}
