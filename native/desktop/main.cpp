// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include "updates.hpp"
#include "../plugins/host.hpp"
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
constexpr UINT kUpdateResult = WM_APP + 2;
constexpr UINT_PTR kStatusTimer = 1;
constexpr UINT_PTR kQuitTimer = 2;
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
constexpr int kChooseImage = 400;
constexpr int kRemoveImage = 401;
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
constexpr int kMessage = 700;
constexpr int kConnection = 701;
constexpr int kAutomaticUpdates = 800;
constexpr int kCheckUpdates = 801;
constexpr int kApplyUpdate = 802;
constexpr int kUpdateStatus = 803;
constexpr int kPluginList = 810;
constexpr int kPluginToggle = 811;
constexpr std::array<const wchar_t*, 8> kColorNames = {
    L"Server rail", L"Sidebar", L"Chat", L"Cards", L"Accent", L"Borders", L"Text", L"Muted text"
};
constexpr std::array<const wchar_t*, 5> kPageNames = { L"Appearance", L"Background", L"Plugins", L"Client", L"Updates" };

struct Options {
    bp::fs::path workspace;
    bp::fs::path importImage;
    bp::fs::path clientPath;
    unsigned page = 0;
    unsigned quitAfterMs = 0;
    bool noUpdateCheck = false;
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
            else if (option == L"--workspace" && i + 1 < count) result.workspace = bp::fs::absolute(values[++i]);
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
                else throw std::runtime_error("Page must be appearance, background, plugins, client or updates.");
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

enum class ResultKind { Image, Scan, Save, Export, Launch };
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
};

enum class UpdateKind { Inspect, Check, Preference, Apply };

// Finds the visible top-level window of the native client process so plugins
// can bind overlays to it. Returns nullptr when no session is reporting.
HWND findClientWindowForPid(DWORD pid) {
    if (!pid) return nullptr;
    HWND found = nullptr;
    struct Ctx { DWORD pid; HWND* found; } ctx{pid, &found};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        const auto* context = reinterpret_cast<const Ctx*>(param);
        DWORD windowPid = 0;
        GetWindowThreadProcessId(hwnd, &windowPid);
        if (windowPid != context->pid || !IsWindowVisible(hwnd)) return TRUE;
        wchar_t title[256]{};
        if (GetWindowTextW(hwnd, title, static_cast<int>(std::size(title))) <= 0) return TRUE;
        *context->found = hwnd;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return found;
}

// Fallback client discovery: the first visible top-level window owned by a
// running Discord.exe, cached for two seconds (the resolver runs per tick).
HWND findRunningDiscordWindow() {
    static HWND cached = nullptr;
    static unsigned long long lastScanMs = 0;
    const unsigned long long nowMs = GetTickCount64();
    if (nowMs - lastScanMs < 2000) return cached;
    lastScanMs = nowMs;
    cached = nullptr;
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto* found = reinterpret_cast<HWND*>(param);
        if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
        DWORD windowPid = 0;
        GetWindowThreadProcessId(hwnd, &windowPid);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, windowPid);
        if (!process) return TRUE;
        wchar_t image[1024]{};
        DWORD length = static_cast<DWORD>(std::size(image));
        const BOOL named = QueryFullProcessImageNameW(process, 0, image, &length);
        CloseHandle(process);
        if (!named) return TRUE;
        const std::wstring path = image;
        const auto slash = path.find_last_of(L"\\/");
        const std::wstring file = slash == std::wstring::npos ? path : path.substr(slash + 1);
        if (_wcsicmp(file.c_str(), L"Discord.exe") == 0) { *found = hwnd; return FALSE; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&cached));
    return cached;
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
        theme_ = model_.load();
        selectedClient_ = options_.clientPath;
        // BD/Vencord bind to the running client: prefer the session pid, fall
        // back to any visible Discord.exe top-level window so overlays stay
        // inside the client even before a renderer session reports.
        plugins_.setClientWindowResolver([this]() -> HWND {
            const HWND session = findClientWindowForPid(native_.pid);
            return session ? session : findRunningDiscordWindow();
        });
        pluginList_ = plugins_.scan();
        plugins_.startEnabled();
    }
    ~App() {
        closing_.store(true);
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
        ShowWindow(hwnd_, show); UpdateWindow(hwnd_);
        SetTimer(hwnd_, kStatusTimer, 1000, nullptr);
        if (options_.quitAfterMs) SetTimer(hwnd_, kQuitTimer, options_.quitAfterMs, nullptr);
        updateNativeStatus();
        if (!options_.importImage.empty()) importImage(options_.importImage);
        else if (!theme_.wallpaperAsset.empty()) loadCurrentImage();
        if (page_ == 3 && selectedClient_.empty()) scanClients();
        maybeCheckUpdates();
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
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
    Options options_;
    bp::Theme theme_;
    bp::ImageInfo image_;
    std::unique_ptr<Gdiplus::Image> preview_;
    std::vector<bp::ClientInfo> clients_;
    bp::fs::path selectedClient_;
    bp::NativeStatus native_;
    std::string pendingRevision_;
    std::wstring nativeFeedback_;
    std::wstring message_ = L"Ready. Choose a theme and save when you are happy with it.";
    bool messageError_ = false;
    bool dirty_ = false;
    bool updating_ = false;
    bool busy_ = false;
    bool scanned_ = false;
    bp::updates::Settings updateSettings_;
    std::optional<bp::updates::Pending> pendingUpdate_;
    bool updatesLoaded_ = false;
    bool updateBusy_ = false;
    bool updateRestarting_ = false;
    bool startupUpdateDue_ = false;
    bool updateError_ = false;
    std::wstring updateMessage_ = L"Reading update settings...";
    std::atomic<bool> closing_{ false };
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
        button(L"Choose image...", kChooseImage); button(L"Remove", kRemoveImage);
        button(L"Save and apply", kSave); button(L"Export theme", kExport);
        button(L"Open files", kOpenFiles); button(L"View plugin platform", kOpenPlan);
        button(L"Scan installations", kScan); button(L"Browse...", kBrowseClient);
        add(L"LISTBOX", L"Installed Discord clients", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_HSCROLL, kClientList, WS_EX_CLIENTEDGE);
        add(L"EDIT", L"", ES_AUTOHSCROLL | ES_READONLY, kClientPath, WS_EX_CLIENTEDGE);
        SetWindowTextW(control(kClientPath), selectedClient_.c_str());
        button(L"Validate files", kDryRun); button(L"Launch Phoenix", kLaunch);
        add(L"BUTTON", L"Check for updates automatically", BS_AUTOCHECKBOX, kAutomaticUpdates);
        button(L"Check now", kCheckUpdates); button(L"Restart to update", kApplyUpdate);
        HWND updateStatus = add(L"STATIC", updateMessage_.c_str(), SS_LEFT | SS_NOPREFIX, kUpdateStatus);
        SetWindowLongPtrW(updateStatus, GWL_STYLE, GetWindowLongPtrW(updateStatus, GWL_STYLE) & ~WS_TABSTOP);
        add(L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL, kPluginList, WS_EX_CLIENTEDGE);
        button(L"Enable / Disable", kPluginToggle);
        SendMessageW(control(kAutomaticUpdates), BM_SETCHECK, BST_CHECKED, 0);
        HWND status = add(L"STATIC", message_.c_str(), SS_LEFT | SS_NOPREFIX, kMessage);
        HWND connection = add(L"STATIC", L"Renderer offline", SS_RIGHT | SS_NOPREFIX, kConnection);
        SetWindowLongPtrW(status, GWL_STYLE, GetWindowLongPtrW(status, GWL_STYLE) & ~WS_TABSTOP);
        SetWindowLongPtrW(connection, GWL_STYLE, GetWindowLongPtrW(connection, GWL_STYLE) & ~WS_TABSTOP);
        refreshFonts(); syncControls(); DragAcceptFiles(hwnd_, TRUE);
    }
    void syncControls() {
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
        move(kSave, width_ - 170, height_ - 60, 138, 36); show(kSave, page_ < 2);
        move(kThemeName, left, 128, 246, 34); show(kThemeName, page_ == 0);
        const int presetLeft = left + 274, presetWidth = std::max(90, (content - 274 - 16) / 3);
        for (int i = 0; i < 3; ++i) { move(kPresetFirst + i, presetLeft + i * (presetWidth + 8), 128, presetWidth, 34); show(kPresetFirst + i, page_ == 0); }
        const int colorWidth = (content - 40 - 36) / 4;
        for (int i = 0; i < 8; ++i) { move(kColorFirst + i, left + 20 + (i % 4) * (colorWidth + 12), 230 + (i / 4) * 82, colorWidth, 66); show(kColorFirst + i, page_ == 0); }
        move(kRadius, left + 16, 487, content - 110, 34); show(kRadius, page_ == 0);
        move(kChooseImage, left, 428, 154, 36); show(kChooseImage, page_ == 1);
        move(kRemoveImage, left + 166, 428, 102, 36); show(kRemoveImage, page_ == 1);
        move(kOpacity, left + 8, 507, content - 108, 30); show(kOpacity, page_ == 1);
        move(kPanelOpacity, left + 8, 574, content - 108, 30); show(kPanelOpacity, page_ == 1);
        move(kOpenPlan, left, 461, 146, 36); show(kOpenPlan, false);
        move(kClientPath, left + 18, 164, content - 154, 34); show(kClientPath, page_ == 3);
        move(kBrowseClient, left + content - 124, 164, 106, 34); show(kBrowseClient, page_ == 3);
        move(kScan, left + 18, 216, 172, 34); show(kScan, page_ == 3);
        move(kClientList, left, 310, content, 184); show(kClientList, page_ == 3);
        move(kDryRun, left, 544, 146, 38); show(kDryRun, page_ == 3);
        move(kLaunch, left + 158, 544, 164, 38); show(kLaunch, page_ == 3);
        move(kAutomaticUpdates, left + 20, 197, content - 40, 30); show(kAutomaticUpdates, page_ == 4);
        move(kCheckUpdates, left + 20, 254, 126, 38); show(kCheckUpdates, page_ == 4);
        move(kApplyUpdate, left + 20, 470, 170, 38); show(kApplyUpdate, page_ == 4);
        move(kUpdateStatus, left + 20, 362, content - 40, 78); show(kUpdateStatus, page_ == 4);
        move(kPluginList, left, 190, content, 280); show(kPluginList, page_ == 2);
        move(kPluginToggle, left, 490, 170, 38); show(kPluginToggle, page_ == 2);
        refreshEnabled(); invalidate();
    }
    void refreshEnabled() {
        for (HWND child : controls_) {
            const int id = GetDlgCtrlID(child);
            const bool permanent = (id >= kNavFirst && id < kNavFirst + static_cast<int>(kPageNames.size())) || id == kOpenFiles || id == kMessage || id == kConnection;
            bool enabled = !busy_ || permanent;
            if (id == kRemoveImage && theme_.wallpaperAsset.empty()) enabled = false;
            if ((id == kDryRun || id == kLaunch) && selectedClient_.empty()) enabled = false;
            if (id == kAutomaticUpdates || id == kCheckUpdates) enabled = !updateBusy_ && updatesLoaded_;
            if (id == kApplyUpdate) enabled = !updateBusy_ && !busy_ && updatesLoaded_ && pendingUpdate_.has_value() && !dirty_;
            if (id == kUpdateStatus) enabled = true;
            if (id == kPluginToggle) enabled = SendMessageW(control(kPluginList), LB_GETCURSEL, 0, 0) >= 0;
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
    void updateNativeStatus() {
        try { native_ = model_.nativeStatus(); }
        catch (const std::exception& error) { native_ = {}; native_.message = bp::wide(error.what()); }
        std::wstring state = L"Renderer offline";
        if (native_.online) state = native_.presented ? L"Native theme presented" : L"Renderer connected";
        const bool failed = native_.phase == L"error" || native_.phase == L"failed" || native_.phase == L"rejected";
        if (native_.online && failed) state = L"Native apply failed";
        SetWindowTextW(control(kConnection), state.c_str());
        const std::wstring feedback = nativeFeedbackKey();
        if (!pendingRevision_.empty() && !busy_ && feedback != nativeFeedback_) {
            nativeFeedback_ = feedback;
            if (native_.online && native_.reportedRevision == pendingRevision_) {
                if (native_.presented) { pendingRevision_.clear(); setMessage(dirty_ ? L"The saved revision was applied. Your newer changes are still unsaved." : L"Applied: the native renderer presented this theme revision."); }
                else if (failed) { pendingRevision_.clear(); setMessage(native_.message, true); }
                else if (!dirty_) setMessage(L"Saved. Native resources are loading; waiting for presentation.");
            } else if (!native_.online && !dirty_) setMessage(L"Saved locally. Launch Phoenix with the compatible renderer to apply it.");
        }
        invalidate();
    }
    void startJob(ResultKind kind, const wchar_t* message, std::function<void(Result&)> work) {
        if (updateRestarting_) return;
        if (busy_) { setMessage(L"The current operation is finishing. Please try this action again in a moment."); return; }
        if (worker_.joinable()) worker_.join();
        busy_ = true; refreshEnabled(); setMessage(message);
        worker_ = std::thread([this, kind, work = std::move(work)] {
            const HRESULT initialized = RoInitialize(RO_INIT_SINGLETHREADED);
            auto result = std::make_unique<Result>(); result->kind = kind;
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
                setPreview(std::move(result->image)); theme_.wallpaperAsset = image_.assetPath;
                if (result->markChanged) { changed(); setMessage(L"Image ready: " + image_.displayName + L". Save to apply this background."); }
                else setMessage(L"Saved background loaded.");
                break;
            case ResultKind::Scan:
                clients_ = std::move(result->clients); scanned_ = true;
                SendMessageW(control(kClientList), LB_RESETCONTENT, 0, 0);
                for (const auto& client : clients_) {
                    const std::wstring item = L"[" + client.kind + L"]  " + client.executable.wstring();
                    SendMessageW(control(kClientList), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
                }
                SendMessageW(control(kClientList), LB_SETHORIZONTALEXTENT, scale(1400), 0);
                for (std::size_t i = 0; i < clients_.size(); ++i) {
                    if (clients_[i].kind == L"native-candidate" && clients_[i].x64) {
                        SendMessageW(control(kClientList), LB_SETCURSEL, static_cast<WPARAM>(i), 0);
                        selectedClient_ = clients_[i].executable; SetWindowTextW(control(kClientPath), selectedClient_.c_str()); break;
                    }
                }
                setMessage(clients_.empty() ? L"No client executable found in the standard folders. Browse to an installed native Phoenix executable." : L"Scan complete. Select a native candidate and validate its files before launch."); break;
            case ResultKind::Save:
                theme_ = result->savedTheme; dirty_ = false; pendingRevision_ = result->revision; nativeFeedback_.clear();
                setMessage(L"Saved locally. Waiting for the native renderer."); updateNativeStatus(); break;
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
    void importImage(const bp::fs::path& source) {
        const std::wstring fallbackAsset = theme_.wallpaperAsset;
        startJob(ResultKind::Image, L"Decoding and preparing your image...", [this, source, fallbackAsset](Result& result) {
            try { result.image = model_.importImage(source); }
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
    void browseClient() {
        wchar_t filename[32768]{};
        OPENFILENAMEW picker{}; picker.lStructSize = sizeof(picker); picker.hwndOwner = hwnd_;
        picker.lpstrFilter = L"Windows executables\0*.exe\0\0"; picker.lpstrFile = filename;
        picker.nMaxFile = static_cast<DWORD>(std::size(filename)); picker.lpstrTitle = L"Select your native Phoenix executable";
        picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&picker)) {
            selectedClient_ = filename; SetWindowTextW(control(kClientPath), filename);
            setMessage(L"Executable selected. Validate its files before launching."); refreshEnabled();
        } else if (CommDlgExtendedError()) setMessage(L"Windows could not open the executable picker.", true);
    }
    void scanClients() { startJob(ResultKind::Scan, L"Scanning the standard installation folders...", [this](Result& result) { result.clients = model_.inspectClients(); }); }
    void refreshPlugins() {
        pluginList_ = plugins_.scan();
        SendMessageW(control(kPluginList), LB_RESETCONTENT, 0, 0);
        for (const auto& plugin : pluginList_) {
            const std::wstring item = plugin.name.empty() ? plugin.id : plugin.name;
            const std::wstring status = plugin.running ? L"Running" : plugin.status;
            const std::wstring line = L"  " + item + L"   v" + plugin.version + L"   " + status;
            SendMessageW(control(kPluginList), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
        }
        if (!pluginList_.empty()) SendMessageW(control(kPluginList), LB_SETCURSEL, 0, 0);
        refreshEnabled(); invalidate();
    }
    void togglePlugin() {
        const LRESULT selected = SendMessageW(control(kPluginList), LB_GETCURSEL, 0, 0);
        if (selected < 0 || static_cast<std::size_t>(selected) >= pluginList_.size()) {
            setMessage(L"Select a plugin first.", true);
            return;
        }
        auto& plugin = pluginList_[static_cast<std::size_t>(selected)];
        plugins_.setEnabled(plugin.id, !plugin.enabled);
        setMessage(plugin.enabled ? L"Enabled " + plugin.name + L"." : L"Disabled " + plugin.name + L".");
        refreshPlugins();
    }
    void save() {
        wchar_t value[161]{}; GetWindowTextW(control(kThemeName), value, static_cast<int>(std::size(value)));
        theme_.name = value;
        const auto snapshot = theme_;
        startJob(ResultKind::Save, L"Saving your theme...", [this, snapshot](Result& result) { result.revision = model_.save(snapshot); result.savedTheme = snapshot; });
    }
    void exportTheme() {
        const auto snapshot = theme_;
        startJob(ResultKind::Export, L"Preparing the native theme bundle...", [this, snapshot](Result& result) { result.output = model_.exportTheme(snapshot); });
    }
    void launch(bool dryRun) {
        if (selectedClient_.empty()) { setMessage(L"Choose a native Phoenix executable first.", true); return; }
        const auto executable = selectedClient_;
        const auto snapshot = theme_;
        startJob(ResultKind::Launch, dryRun ? L"Validating the selected files..." : L"Starting the selected Phoenix client...", [this, executable, snapshot, dryRun](Result& result) {
            if (!dryRun) { result.revision = model_.save(snapshot); result.savedTheme = snapshot; }
            model_.launchClient(executable, dryRun);
            result.message = dryRun ? L"File validation passed. No Discord process was started or modified." : L"Launch requested. Waiting for the renderer to report its session.";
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
            page_ = static_cast<unsigned>(id - kNavFirst); layout();
            if (page_ == 3 && selectedClient_.empty() && !scanned_ && !busy_) scanClients();
            if (page_ == 2) refreshPlugins();
            return;
        }
        if (updateRestarting_ && id != kOpenFiles) return;
        if (id == kThemeName && notification == EN_CHANGE && !updating_) {
            wchar_t value[161]{}; GetWindowTextW(control(kThemeName), value, static_cast<int>(std::size(value))); theme_.name = value; changed(); return;
        }
        if (id == kClientList && notification == LBN_SELCHANGE) {
            const LRESULT selected = SendMessageW(control(kClientList), LB_GETCURSEL, 0, 0);
            if (selected >= 0 && static_cast<std::size_t>(selected) < clients_.size()) {
                selectedClient_ = clients_[static_cast<std::size_t>(selected)].executable;
                SetWindowTextW(control(kClientPath), selectedClient_.c_str()); refreshEnabled(); invalidate();
            }
            return;
        }
        if (notification != BN_CLICKED) return;
        if (id >= kPresetFirst && id < kPresetFirst + 3) {
            const auto wallpaper = theme_.wallpaperAsset;
            const double opacity = theme_.wallpaperOpacity, panelOpacity = theme_.panelOpacity;
            theme_ = bp::preset(static_cast<unsigned>(id - kPresetFirst)); theme_.wallpaperAsset = wallpaper;
            theme_.wallpaperOpacity = opacity; theme_.panelOpacity = panelOpacity; syncControls(); changed(); return;
        }
        if (id >= kColorFirst && id < kColorFirst + 8) { chooseColor(static_cast<unsigned>(id - kColorFirst)); return; }
        switch (id) {
        case kChooseImage: chooseImage(); break;
        case kRemoveImage: theme_.wallpaperAsset.clear(); image_ = {}; preview_.reset(); changed(); refreshEnabled(); break;
        case kSave: save(); break;
        case kExport: exportTheme(); break;
        case kOpenFiles: open(model_.root()); break;
        case kOpenPlan: {
            const auto document = model_.root() / L"docs" / L"PLUGIN_PLATFORM.md";
            if (bp::fs::is_regular_file(document)) open(document);
            else if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", L"https://github.com/Ludoonus/BetterPhoenix/blob/main/docs/PLUGIN_PLATFORM.md", nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
                setMessage(L"Windows could not open the plugin platform documentation in your browser.", true);
            break;
        }
        case kScan: scanClients(); break;
        case kBrowseClient: browseClient(); break;
        case kDryRun: launch(true); break;
        case kLaunch: launch(false); break;
        case kAutomaticUpdates: changeAutomaticUpdates(); break;
        case kCheckUpdates: checkUpdates(); break;
        case kApplyUpdate: applyUpdate(); break;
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
    void drawImage(HDC dc, RECT bounds) {
        roundedRect(dc, bounds, RGB(24, 21, 29), kBorder, scale(14));
        if (!preview_) {
            RECT title{ bounds.left + scale(20), bounds.top + scale(82), bounds.right - scale(20), bounds.top + scale(116) };
            text(dc, L"Choose a background", title, strong_, kText, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            title.top += scale(37); title.bottom += scale(37);
            text(dc, L"Select an image or drop it onto this window.", title, body_, kMuted, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            return;
        }
        const int inset = scale(10); InflateRect(&bounds, -inset, -inset);
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const unsigned sourceWidth = preview_->GetWidth(), sourceHeight = preview_->GetHeight();
        if (!sourceWidth || !sourceHeight || width <= 0 || height <= 0) return;
        // Match the supported native centered-cover mode, preserving image aspect ratio.
        const double factor = std::max(static_cast<double>(width) / sourceWidth, static_cast<double>(height) / sourceHeight);
        const auto cropWidth = static_cast<Gdiplus::REAL>(width / factor);
        const auto cropHeight = static_cast<Gdiplus::REAL>(height / factor);
        Gdiplus::Graphics graphics(dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.SetClip(Gdiplus::Rect(bounds.left, bounds.top, width, height));
        graphics.DrawImage(preview_.get(), Gdiplus::RectF(static_cast<Gdiplus::REAL>(bounds.left), static_cast<Gdiplus::REAL>(bounds.top), static_cast<Gdiplus::REAL>(width), static_cast<Gdiplus::REAL>(height)),
            (static_cast<Gdiplus::REAL>(sourceWidth) - cropWidth) / 2,
            (static_cast<Gdiplus::REAL>(sourceHeight) - cropHeight) / 2, cropWidth, cropHeight, Gdiplus::UnitPixel);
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
        text(dc, kPageNames[page_], rect(left, 30, content - 215, 39), heading_, kText);
        const std::array<const wchar_t*, 5> descriptions = { L"A theme that feels like yours.", L"Your image, prepared for the native client.", L"The next chapter: native extensions.", L"Connect your installed Phoenix client.", L"Keep BetterPhoenix current." };
        label(dc, descriptions[page_], left, 76, content);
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
            drawImage(dc, rect(left, 115, content, 268));
            std::wstring info = L"No background selected";
            if (!theme_.wallpaperAsset.empty()) info = image_.width && image_.height ? image_.displayName + L"  ·  " + std::to_wstring(image_.width) + L" × " + std::to_wstring(image_.height) + L"  ·  Centered cover" : bp::fs::path(theme_.wallpaperAsset).filename().wstring() + L"  ·  Preview unavailable";
            label(dc, info, left, 392, content, 24);
            label(dc, L"Background opacity", left, 479, content - 85, 24, true, kText);
            label(dc, std::to_wstring(static_cast<int>(std::lround(theme_.wallpaperOpacity * 100))) + L"%", left + content - 73, 508, 73, 22, true, kAccent);
            label(dc, L"Panel opacity", left, 546, content - 85, 24, true, kText);
            label(dc, std::to_wstring(static_cast<int>(std::lround(theme_.panelOpacity * 100))) + L"%", left + content - 73, 575, 73, 22, true, kAccent);
        } else if (page_ == 2) {
            label(dc, L"Installed plugins", left, 121, content - 200, 24, true, kText);
            label(dc, L"Plugins run inside this app and bind to the connected Phoenix client. Select one, then Enable or Disable.", left, 153, content, 24);
            label(dc, L"Install a plugin by placing its folder (manifest plugin.json plus its DLL) in your workspace's plugins folder.", left, 490 + 44, content, 24);
        } else if (page_ == 3) {
            roundedRect(dc, rect(left, 118, content, 150), kCard, kBorder, scale(14));
            label(dc, L"Native executable", left + 18, 133, content - 36, 22, true, kText);
            label(dc, L"Validation checks files only; launch starts the selected client with the renderer.", left + 210, 220, content - 228, 30);
            label(dc, L"Installed clients", left, 280, content, 22, true, kText);
            label(dc, selectedClient_.empty() ? L"Select a native candidate or browse to its executable." : selectedClient_.filename().wstring(), left, 505, content, 26);
            label(dc, native_.message, left + 340, 542, content - 340, 43);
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
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(); return 0;
        case WM_DRAWITEM: drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lparam)); return TRUE;
        case WM_COMMAND: command(LOWORD(wparam), HIWORD(wparam)); return 0;
        case WM_HSCROLL: {
            if (updating_ || updateRestarting_) return 0;
            const HWND sliderWindow = reinterpret_cast<HWND>(lparam);
            const int id = GetDlgCtrlID(sliderWindow);
            if (id != kRadius && id != kOpacity && id != kPanelOpacity) return 0;
            const auto position = static_cast<double>(SendMessageW(sliderWindow, TBM_GETPOS, 0, 0)) / 100.0;
            if (id == kRadius) theme_.radiusScale = position;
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
            if ((header->idFrom == kRadius || header->idFrom == kOpacity || header->idFrom == kPanelOpacity) && header->code == NM_CUSTOMDRAW) {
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
            if (updateRestarting_) { DragFinish(dropped); return 0; }
            const UINT count = DragQueryFileW(dropped, 0xFFFFFFFF, nullptr, 0);
            if (count == 1 && DragQueryFileW(dropped, 0, filename, static_cast<UINT>(std::size(filename)))) { page_ = 1; layout(); importImage(filename); }
            else setMessage(L"Drop one image at a time.", true);
            DragFinish(dropped); return 0;
        }
        case kWorkerResult: complete(std::unique_ptr<Result>(reinterpret_cast<Result*>(lparam))); return 0;
        case kUpdateResult: completeUpdate(std::unique_ptr<UpdateResult>(reinterpret_cast<UpdateResult*>(lparam))); return 0;
        case WM_TIMER:
            if (wparam == kStatusTimer) { updateNativeStatus(); maybeCheckUpdates(); }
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
        Options options = parseOptions();
        if (options.help) {
            std::fwprintf(stdout, L"BetterPhoenix native desktop manager\nUsage: betterphoenix.exe [--workspace <folder>] [--page appearance|background|plugins|client|updates] [--import-image <absolute-path>] [--client-path <absolute-exe>] [--no-update-check] [--quit-after-ms <100..3600000>]\nWithout --workspace, packaged apps use their adjacent data folder. --client-path selects a client without starting it. --no-update-check skips automatic checks for this session; Check now remains available.\n");
            result = 0;
        } else {
            if (options.workspace.empty()) options.workspace = findWorkspace();
            App app(options.workspace, options); result = app.run(instance, show);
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
