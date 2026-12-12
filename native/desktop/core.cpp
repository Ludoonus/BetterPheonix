// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include "quick_css.hpp"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <roapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>

namespace bp {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr const wchar_t* colorKeys[] = { L"rail",L"sidebar",L"chat",L"elevated",L"accent",L"border",L"text",L"muted" };
constexpr const char* cssKeys[] = { "bg-tertiary","bg-secondary","bg-primary","bg-elevated","accent-color","ui-border-color","text-normal","text-muted" };

struct RuntimeApartment {
    HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
    RuntimeApartment() {
        if (FAILED(result) && result != RPC_E_CHANGED_MODE) throw std::runtime_error("Windows JSON runtime could not be initialized.");
    }
    ~RuntimeApartment() { if (SUCCEEDED(result)) RoUninitialize(); }
};
void runtime() { thread_local RuntimeApartment apartment; (void)apartment; }
template<class Function> auto jsonCall(Function function) -> decltype(function()) {
    runtime();
    try { return function(); }
    catch (const winrt::hresult_error& error) { throw std::runtime_error("Invalid theme or status JSON: " + utf8(error.message().c_str())); }
}

bool equalText(const std::wstring& left, const std::wstring& right) {
    return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}
std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return value;
}
bool inside(const fs::path& parent, const fs::path& child) {
    auto p = parent.begin(), c = child.begin();
    for (; p != parent.end(); ++p, ++c) if (c == child.end() || !equalText(p->wstring(), c->wstring())) return false;
    return true;
}
fs::path checkedPath(const fs::path& root, const fs::path& value) {
    const auto resolved = fs::weakly_canonical(value);
    if (!inside(root, resolved) || !equalText(root.root_path().wstring(), resolved.root_path().wstring())) {
        throw std::runtime_error("Project storage cannot be redirected outside this workspace.");
    }
    return resolved;
}
fs::path directory(const fs::path& root, const fs::path& value) {
    auto resolved = checkedPath(root, value);
    fs::create_directories(resolved);
    return checkedPath(root, fs::canonical(resolved));
}
std::string readBytes(const fs::path& file, std::uint64_t limit = 1024 * 1024) {
    if (!fs::is_regular_file(file)) throw std::runtime_error("Expected a regular file.");
    const auto length = fs::file_size(file);
    if (length > limit) throw std::runtime_error("File exceeds the supported size limit.");
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("The file could not be opened.");
    std::string bytes(static_cast<std::size_t>(length), '\0');
    if (length && !stream.read(bytes.data(), static_cast<std::streamsize>(length))) throw std::runtime_error("The file could not be read completely.");
    return bytes;
}
std::string guid() {
    GUID value{};
    if (FAILED(CoCreateGuid(&value))) throw std::runtime_error("A save revision could not be created.");
    wchar_t text[40]{};
    StringFromGUID2(value, text, static_cast<int>(std::size(text)));
    auto result = utf8(text);
    if (result.size() >= 2) result = result.substr(1, result.size() - 2);
    return result;
}
void atomicWrite(const fs::path& root, const fs::path& target, const std::string& bytes) {
    const auto parent = directory(root, target.parent_path());
    const auto destination = checkedPath(root, target);
    if (fs::exists(destination) && (GetFileAttributesW(destination.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Refusing to overwrite a linked output file.");
    // Keep the sibling staging path independent of a long destination name.
    const auto temporary = parent / (wide(guid()) + L".tmp");
    HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not stage a project file (Windows error " + std::to_string(GetLastError()) + ").");
    bool complete = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto amount = static_cast<DWORD>((std::min)(bytes.size() - offset, static_cast<std::size_t>(1024 * 1024)));
        DWORD written = 0;
        if (!WriteFile(handle, bytes.data() + offset, amount, &written, nullptr) || written != amount) { complete = false; break; }
        offset += written;
    }
    if (complete) complete = FlushFileBuffers(handle) != FALSE;
    CloseHandle(handle);
    if (!complete || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("Could not publish a project file; the previous file was preserved.");
    }
}
struct Output { fs::path file; std::string bytes; };
void publish(const fs::path& root, const std::vector<Output>& outputs) {
    std::vector<std::optional<std::string>> previous;
    for (const auto& output : outputs) {
        checkedPath(root, output.file);
        if (fs::exists(output.file)) previous.push_back(readBytes(output.file, 80 * 1024 * 1024));
        else previous.push_back(std::nullopt);
    }
    std::size_t committed = 0;
    try {
        for (const auto& output : outputs) { atomicWrite(root, output.file, output.bytes); ++committed; }
    } catch (...) {
        for (std::size_t i = committed; i > 0; --i) {
            try {
                if (previous[i - 1]) atomicWrite(root, outputs[i - 1].file, *previous[i - 1]);
                else DeleteFileW(outputs[i - 1].file.c_str());
            } catch (...) { /* Original failure remains the actionable error. */ }
        }
        throw;
    }
}
JsonValue number(double value) { return JsonValue::CreateNumberValue(value); }
JsonValue string(const std::wstring& value) { return JsonValue::CreateStringValue(winrt::hstring(value)); }
std::wstring requiredString(const JsonObject& object, const wchar_t* key) {
    if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != JsonValueType::String) throw std::runtime_error("Theme string field is missing or has the wrong type.");
    return object.GetNamedString(key).c_str();
}
double requiredNumber(const JsonObject& object, const wchar_t* key) {
    if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != JsonValueType::Number) throw std::runtime_error("Theme number field is missing or has the wrong type.");
    return object.GetNamedNumber(key);
}
JsonObject requiredObject(const JsonObject& object, const wchar_t* key) {
    if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != JsonValueType::Object) throw std::runtime_error("Theme object field is missing or has the wrong type.");
    return object.GetNamedObject(key);
}
std::wstring colorString(COLORREF color) {
    std::wostringstream stream;
    stream << L'#' << std::hex << std::setfill(L'0') << std::setw(2) << static_cast<unsigned>(GetRValue(color))
        << std::setw(2) << static_cast<unsigned>(GetGValue(color)) << std::setw(2) << static_cast<unsigned>(GetBValue(color));
    return stream.str();
}
COLORREF parseColor(const std::wstring& value) {
    if (value.size() != 7 || value[0] != L'#') throw std::runtime_error("Every color must use #RRGGBB notation.");
    unsigned result = 0;
    for (std::size_t i = 1; i < value.size(); ++i) {
        wchar_t c = static_cast<wchar_t>(std::towlower(value[i]));
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) throw std::runtime_error("Every color must use #RRGGBB notation.");
        result = result * 16 + static_cast<unsigned>(c <= L'9' ? c - L'0' : c - L'a' + 10);
    }
    return RGB((result >> 16) & 255, (result >> 8) & 255, result & 255);
}
void range(double value, double minimum, double maximum, const char* label) {
    if (!std::isfinite(value) || value < minimum || value > maximum) throw std::runtime_error(std::string(label) + " is outside its supported range.");
}
bool controls(const std::wstring& value) { return std::any_of(value.begin(), value.end(), [](wchar_t c) { return c < 32 || c == 127; }); }
std::wstring trim(std::wstring value) {
    auto whitespace = [](wchar_t c) { return (c >= 9 && c <= 13) || c == 32 || c == 0xa0 || c == 0x1680 ||
        (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000 || c == 0xfeff; };
    auto first = std::find_if_not(value.begin(), value.end(), whitespace);
    auto last = std::find_if_not(value.rbegin(), value.rend(), whitespace).base();
    return first < last ? std::wstring(first, last) : std::wstring{};
}
std::string configJson(const Theme& theme, const std::wstring& wallpaper, const std::string& revision) {
    return jsonCall([&] {
        JsonObject config;
        config.Insert(L"active_theme", string(L"betterphoenix.theme.css"));
        config.Insert(L"wallpaper_file", string(wallpaper));
        config.Insert(L"wallpaper_opacity", number(theme.wallpaperOpacity));

        if (!theme.framing.centeredFill()) {
            config.Insert(L"wallpaper_fit", JsonValue::CreateBooleanValue(theme.framing.fit));
            config.Insert(L"wallpaper_zoom", number(theme.framing.zoom));
            config.Insert(L"wallpaper_x", number(theme.framing.x));
            config.Insert(L"wallpaper_y", number(theme.framing.y));
        }
        config.Insert(L"panel_opacity", number(theme.panelOpacity));
        config.Insert(L"use_sunbird", JsonValue::CreateBooleanValue(false));
        config.Insert(L"auto_update_sunbird", JsonValue::CreateBooleanValue(false));
        if (!revision.empty()) config.Insert(L"betterphoenix_revision", string(wide(revision)));
        return utf8(config.Stringify().c_str()) + "\n";
    });
}
std::string cssString(const std::wstring& value) {
    std::string result = "\"";
    for (char c : utf8(value)) {
        if (c == '\\') result += '/';
        else if (c == '"') result += "\\\"";
        else result += c;
    }
    return result + '"';
}
std::string nativeCss(const Theme& theme, const std::wstring& wallpaper) {
    std::string name = utf8(trim(theme.name));
    for (std::size_t at = 0; (at = name.find("*/", at)) != std::string::npos; at += 3) name.replace(at, 2, "* /");
    std::ostringstream css;
    css << "/* BetterPhoenix theme format v1\n   @name " << name << "\n*/\n:root {\n";
    for (std::size_t i = 0; i < theme.colors.size(); ++i) css << "  --" << cssKeys[i] << ": " << utf8(colorString(theme.colors[i])) << ";\n";
    css << "  --radius-scale: " << theme.radiusScale << ";\n  --background-opacity: " << theme.wallpaperOpacity
        << ";\n  --panel-opacity: " << theme.panelOpacity << ";\n";
    if (!wallpaper.empty()) css << "  --background-image: url(" << cssString(wallpaper) << ");\n";
    return css.str() + "}\n";
}
std::uint64_t unixMs() {
    FILETIME file{}; GetSystemTimeAsFileTime(&file);
    ULARGE_INTEGER value{}; value.LowPart = file.dwLowDateTime; value.HighPart = file.dwHighDateTime;
    return (value.QuadPart - 116444736000000000ULL) / 10000ULL;
}
std::optional<std::uint64_t> unsignedValue(const JsonObject& object, const wchar_t* key) {
    if (!object.HasKey(key)) return std::nullopt;
    const auto value = object.GetNamedValue(key);
    if (value.ValueType() == JsonValueType::String) {
        const auto text = std::wstring(value.GetString().c_str());
        if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring::npos) return std::nullopt;
        try { return std::stoull(text); } catch (...) { return std::nullopt; }
    }
    if (value.ValueType() != JsonValueType::Number) return std::nullopt;
    const double n = value.GetNumber();
    if (!std::isfinite(n) || n < 0 || n > 9007199254740991.0 || std::floor(n) != n) return std::nullopt;
    return static_cast<std::uint64_t>(n);
}
bool processAlive(DWORD pid, const std::optional<std::uint64_t>& creation) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    DWORD exit = 0; bool alive = GetExitCodeProcess(process, &exit) && exit == STILL_ACTIVE;
    if (alive && creation) {
        FILETIME start{}, end{}, kernel{}, user{};
        if (!GetProcessTimes(process, &start, &end, &kernel, &user)) alive = false;
        else { ULARGE_INTEGER stamp{}; stamp.LowPart = start.dwLowDateTime; stamp.HighPart = start.dwHighDateTime; alive = stamp.QuadPart == *creation; }
    }
    CloseHandle(process); return alive;
}
bool fileExists(const fs::path& file) { std::error_code ec; return fs::is_regular_file(file, ec); }
bool candidateName(const fs::path& file) {
    const auto name = lower(file.filename().wstring());
    return name == L"discord.exe" || name == L"discordcanary.exe" || name == L"discordptb.exe" || name == L"phoenix.exe";
}
ClientInfo classify(const fs::path& file) {
    ClientInfo result; result.executable = fs::canonical(file); result.bytes = fs::file_size(result.executable);
    std::ifstream stream(result.executable, std::ios::binary);
    IMAGE_DOS_HEADER dos{}; stream.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!stream || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)) || dos.e_lfanew > 1024 * 1024) throw std::runtime_error("Selected file is not a supported Windows executable.");
    stream.seekg(dos.e_lfanew); DWORD signature = 0; IMAGE_FILE_HEADER header{};
    stream.read(reinterpret_cast<char*>(&signature), sizeof(signature)); stream.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!stream || signature != IMAGE_NT_SIGNATURE || (header.Characteristics & IMAGE_FILE_DLL)) throw std::runtime_error("Selected file is not an executable.");
    result.x64 = header.Machine == IMAGE_FILE_MACHINE_AMD64;
    const auto parent = result.executable.parent_path();
    bool electron = fileExists(parent / L"chrome_elf.dll") || fileExists(parent / L"v8_context_snapshot.bin") || fileExists(parent / L"snapshot_blob.bin") || fileExists(parent / L"resources" / L"app.asar");
    std::error_code ec;
    for (fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = lower(it->path().filename().wstring());
        if (name.rfind(L"chrome_", 0) == 0 && it->path().extension() == L".pak") electron = true;
    }
    if (fileExists(parent / L"installer.db") && fileExists(parent / L"Update.exe")) result.kind = L"bootstrap";
    else result.kind = electron ? L"electron" : L"native-candidate";
    return result;
}
std::wstring quote(const std::wstring& value) {
    std::wstring result = L"\""; std::size_t slashes = 0;
    for (wchar_t c : value) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') { result.append(slashes * 2 + 1, L'\\'); result.push_back(c); }
        else { result.append(slashes, L'\\'); result.push_back(c); }
        slashes = 0;
    }
    result.append(slashes * 2, L'\\'); return result + L'"';
}
fs::path executableDirectory() {
    std::vector<wchar_t> buffer(32768);
    DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    return fs::path(std::wstring(buffer.data(), length)).parent_path();
}
struct RendererFiles {
    fs::path launcher;
    fs::path dll;
};
RendererFiles rendererFiles(const fs::path& workspace, const fs::path& installRoot) {
    const auto inspect = [](const fs::path& directory) -> RendererFiles {
        const auto launcher = directory / L"betterphoenix-native.exe";
        const auto dll = directory / L"phoenix-themes.dll";
        if (!fileExists(launcher) && !fileExists(dll)) return {};
        if (!fileExists(launcher) || !fileExists(dll))
            throw std::runtime_error("The bundled native renderer is incomplete. Extract the complete BetterPhoenix ZIP; betterphoenix-native.exe and phoenix-themes.dll must stay together in " + utf8(directory.wstring()) + ".");
        return { fs::canonical(launcher), fs::canonical(dll) };
    };
    auto bundled = inspect(installRoot);
    if (!bundled.launcher.empty()) return bundled;
    // Only a source checkout can supply build outputs. A portable data directory
    // contains settings and themes, never executable discovery candidates.
    if (fileExists(workspace / L"package.json") && fileExists(workspace / L"schema" / L"theme.schema.json")) {
        for (const auto& directory : { workspace / L"build" / L"desktop" / L"dist", workspace / L"build" / L"native" / L"m0" / L"dist", workspace / L"build" / L"native" / L"dist" }) {
            auto sourceBuild = inspect(directory);
            if (!sourceBuild.launcher.empty()) return sourceBuild;
        }
        throw std::runtime_error("The source checkout has no native renderer build. Build the desktop distribution, or use the complete precompiled BetterPhoenix ZIP.");
    }
    throw std::runtime_error("The bundled native renderer is missing. Extract the complete BetterPhoenix ZIP and run betterphoenix.exe beside betterphoenix-native.exe and phoenix-themes.dll.");
}
struct NativeHandle {
    HANDLE value = nullptr;
    NativeHandle() = default;
    explicit NativeHandle(HANDLE handle) : value(handle) {}
    NativeHandle(const NativeHandle&) = delete;
    NativeHandle& operator=(const NativeHandle&) = delete;
    ~NativeHandle() { reset(); }
    void reset() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = nullptr; }
};
struct InheritedHandles {
    std::vector<BYTE> storage;
    std::array<HANDLE, 2> handles;
    LPPROC_THREAD_ATTRIBUTE_LIST attributes = nullptr;
    InheritedHandles(HANDLE input, HANDLE output) : handles{ input, output } {
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (!bytes) throw std::runtime_error("Could not allocate isolated launcher handle inheritance.");
        storage.resize(bytes);
        auto value = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(value, 1, 0, &bytes)) throw std::runtime_error("Could not initialize launcher handle inheritance.");
        if (!UpdateProcThreadAttribute(value, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(), sizeof(handles), nullptr, nullptr)) {
            DeleteProcThreadAttributeList(value);
            throw std::runtime_error("Could not isolate launcher diagnostic handles.");
        }
        attributes = value;
    }
    ~InheritedHandles() { if (attributes) DeleteProcThreadAttributeList(attributes); }
};
void drainDiagnostics(HANDLE pipe, std::string& retained) {
    // Consume while the launcher is running so a full pipe cannot block its exit.
    // Bound each pass as well as retained output; a noisy child cannot defeat the deadline.
    constexpr DWORD passLimit = 64 * 1024;
    constexpr std::size_t retainedLimit = 8192;
    DWORD consumed = 0;
    while (consumed < passLimit) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) return;
            throw std::runtime_error("Launcher diagnostics could not be inspected.");
        }
        if (!available) return;
        char buffer[4096]; DWORD received = 0;
        const auto amount = (std::min)(available, (std::min)(static_cast<DWORD>(sizeof(buffer)), passLimit - consumed));
        if (!ReadFile(pipe, buffer, amount, &received, nullptr)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) return;
            throw std::runtime_error("Launcher diagnostics could not be read.");
        }
        if (!received) return;
        consumed += received;
        const auto room = retainedLimit - retained.size();
        retained.append(buffer, (std::min)(static_cast<std::size_t>(received), room));
    }
}
} // namespace

std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    if (value.size() > static_cast<std::size_t>(INT_MAX)) throw std::runtime_error("Text is too long.");
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (n <= 0) throw std::runtime_error("Text is not valid UTF-8.");
    std::wstring result(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), n); return result;
}
std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    if (value.size() > static_cast<std::size_t>(INT_MAX)) throw std::runtime_error("Text is too long.");
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) throw std::runtime_error("Text contains invalid Unicode.");
    std::string result(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), n, nullptr, nullptr); return result;
}

Theme preset(unsigned index) {
    Theme result;
    if (index == 1) {
        result.name = L"Midnight";
        result.colors = { RGB(16,19,29),RGB(23,28,41),RGB(28,34,51),RGB(41,49,72),RGB(155,175,255),RGB(57,67,95),RGB(228,233,255),RGB(155,168,200) };
    } else if (index == 2) {
        result.name = L"Moss";
        result.colors = { RGB(17,25,21),RGB(24,34,28),RGB(32,44,36),RGB(45,59,48),RGB(176,214,162),RGB(64,87,71),RGB(237,243,233),RGB(165,183,164) };
    }
    return result;
}
void validateTheme(const Theme& theme) {
    const auto name = trim(theme.name);
    if (name.empty() || theme.name.size() > 80 || controls(theme.name)) throw std::runtime_error("Theme name must contain 1-80 printable characters.");
    for (auto color : theme.colors) if ((color & 0xff000000U) != 0) throw std::runtime_error("A palette color contains unsupported flags.");
    range(theme.radiusScale, 0, 2, "Corner scale"); range(theme.wallpaperOpacity, 0, 1, "Background opacity"); range(theme.panelOpacity, 0, 1, "Panel opacity");
    range(theme.framing.zoom, 1, 4, "Background zoom");
    range(theme.framing.x, 0, 1, "Horizontal alignment");
    range(theme.framing.y, 0, 1, "Vertical alignment");
    range(theme.previewBlur, 0, 32, "Preview blur"); range(theme.previewFontSize, 12, 22, "Preview text size");
    if (theme.previewDensity != L"comfortable" && theme.previewDensity != L"compact") throw std::runtime_error("Invalid preview density.");
    const auto asset = lower(theme.wallpaperAsset);
    if (asset.size() > 2048 || controls(asset) || asset.rfind(L"http:", 0) == 0 || asset.rfind(L"https:", 0) == 0 || asset.rfind(L"data:", 0) == 0 || asset.rfind(L"javascript:", 0) == 0 || asset.rfind(L"file:", 0) == 0) throw std::runtime_error("A background must be a local project asset.");
}
std::string serializeTheme(const Theme& theme) {
    validateTheme(theme);
    return jsonCall([&] {
        JsonObject document, colors, wallpaper, preview;
        document.Insert(L"schemaVersion", number(1)); document.Insert(L"name", string(trim(theme.name)));
        for (std::size_t i = 0; i < theme.colors.size(); ++i) colors.Insert(colorKeys[i], string(colorString(theme.colors[i])));
        wallpaper.Insert(L"path", string(theme.wallpaperAsset)); wallpaper.Insert(L"opacity", number(theme.wallpaperOpacity)); wallpaper.Insert(L"panelOpacity", number(theme.panelOpacity));
        if (!theme.framing.centeredFill()) {
            wallpaper.Insert(L"mode", string(theme.framing.fit ? L"fit" : L"fill"));
            wallpaper.Insert(L"zoom", number(theme.framing.zoom));
            wallpaper.Insert(L"x", number(theme.framing.x));
            wallpaper.Insert(L"y", number(theme.framing.y));
        }
        preview.Insert(L"blur", number(theme.previewBlur)); preview.Insert(L"density", string(theme.previewDensity)); preview.Insert(L"fontSize", number(theme.previewFontSize));
        document.Insert(L"colors", colors); document.Insert(L"radiusScale", number(theme.radiusScale)); document.Insert(L"wallpaper", wallpaper); document.Insert(L"preview", preview);
        return utf8(document.Stringify().c_str()) + "\n";
    });
}
Theme parseTheme(const std::string& document) {
    return jsonCall([&] {
        const auto object = JsonObject::Parse(winrt::hstring(wide(document)));
        if (requiredNumber(object, L"schemaVersion") != 1) throw std::runtime_error("Unsupported theme document version.");
        Theme theme; theme.name = requiredString(object, L"name");
        const auto colors = requiredObject(object, L"colors");
        for (std::size_t i = 0; i < theme.colors.size(); ++i) theme.colors[i] = parseColor(requiredString(colors, colorKeys[i]));
        theme.radiusScale = requiredNumber(object, L"radiusScale");
        const auto wallpaper = requiredObject(object, L"wallpaper");
        theme.wallpaperAsset = requiredString(wallpaper, L"path"); theme.wallpaperOpacity = requiredNumber(wallpaper, L"opacity"); theme.panelOpacity = requiredNumber(wallpaper, L"panelOpacity");
        if (wallpaper.HasKey(L"mode")) {
            const auto mode = requiredString(wallpaper, L"mode");
            if (mode != L"fit" && mode != L"fill") throw std::runtime_error("Unknown background mode.");
            theme.framing.fit = mode == L"fit";
        }
        if (wallpaper.HasKey(L"zoom")) theme.framing.zoom = requiredNumber(wallpaper, L"zoom");
        if (wallpaper.HasKey(L"x")) theme.framing.x = requiredNumber(wallpaper, L"x");
        if (wallpaper.HasKey(L"y")) theme.framing.y = requiredNumber(wallpaper, L"y");
        const auto preview = requiredObject(object, L"preview");
        theme.previewBlur = requiredNumber(preview, L"blur"); theme.previewDensity = requiredString(preview, L"density"); theme.previewFontSize = requiredNumber(preview, L"fontSize");
        validateTheme(theme); theme.name = trim(theme.name); return theme;
    });
}

Model::Model(fs::path projectRoot, fs::path installRoot) : root_(fs::canonical(std::move(projectRoot))), installRoot_(fs::canonical(installRoot.empty() ? executableDirectory() : std::move(installRoot))) {
    if (!fs::is_directory(root_)) throw std::runtime_error("Choose an existing project workspace directory.");
    checkedPath(root_, root_ / L".local"); checkedPath(root_, root_ / L"exports");
}
const fs::path& Model::root() const noexcept { return root_; }
void Model::prepareBundledPlugins() const {
    // The portable manifest verifies the EXE, including these resources.
    // Publish just the four managed files. Plugin preferences and the separate
    // user-owned plugins directory survive upgrades and downgrades.
    const auto folder = root_ / L".local" / L"bundled" / L"oneko-js";
    const wchar_t* names[] = {L"plugin.json", L"assets/oneko-original.js", L"assets/oneko.gif", L"assets/oneko-LICENSE.txt"};
    std::vector<Output> files;
    const auto module = GetModuleHandleW(nullptr);
    for (std::size_t i = 0; i < std::size(names); ++i) {
        const auto target = folder / names[i];
        if (checkedPath(root_, target) != target) throw std::runtime_error("Built-in plugin directory was redirected.");
        const auto handle = FindResourceW(module, MAKEINTRESOURCEW(2001 + i), RT_RCDATA);
        if (!handle) throw std::runtime_error("Built-in plugin files are missing. Extract a fresh copy of BetterPhoenix.");
        const auto size = SizeofResource(module, handle);
        const auto bytes = static_cast<const char*>(LockResource(LoadResource(module, handle)));
        if (!bytes || !size) throw std::runtime_error("Could not load the built-in plugin.");
        std::string content(bytes, size);
        if (!fs::is_regular_file(target) || fs::file_size(target) != size || readBytes(target) != content)
            files.push_back({target, std::move(content)});
    }
    if (!files.empty()) publish(root_, files);
}

Theme Model::load() const {
    const auto file = checkedPath(root_, root_ / L".local" / L"theme.json");
    if (!fs::exists(file)) return preset(0);
    auto base = parseTheme(readBytes(file));
    const auto sheet = checkedPath(root_, root_ / L".local" / L"quick.css");
    if (fs::exists(sheet)) base.quickCss = readBytes(sheet, 512 * 1024);
    return base;
}
std::string Model::save(const Theme& theme) {
    validateTheme(theme);
    const auto effective = quick_css::compile(theme, theme.quickCss).theme;
    std::wstring wallpaper;
    if (!theme.wallpaperAsset.empty()) wallpaper = imageInfo(theme.wallpaperAsset).file.wstring();
    const auto revision = guid();
    const auto native = root_ / L".local" / L"native";
    publish(root_, {
        { native / L"themes" / L"betterphoenix.theme.css", nativeCss(effective, wallpaper) },
        { root_ / L".local" / L"quick.css", theme.quickCss },
        { root_ / L".local" / L"theme.json", serializeTheme(theme) },
        { native / L"config.json", configJson(effective, wallpaper, revision) }
    });
    return revision;
}
ImageInfo Model::importImage(const fs::path& source) const { return importImageAsset(root_, source); }
ImageInfo Model::imageInfo(const std::wstring& asset) const { return inspectImageAsset(root_, asset); }
fs::path Model::exportTheme(const Theme& base) const {
    const auto theme = quick_css::compile(base, base.quickCss).theme;
    validateTheme(theme);
    std::optional<ImageInfo> image;
    if (!theme.wallpaperAsset.empty()) image = imageInfo(theme.wallpaperAsset);
    const auto output = directory(root_, root_ / L"exports");
    const auto themes = directory(root_, output / L"themes");
    std::wstring relativeImage;
    std::vector<Output> files;
    if (image) {
        const auto name = L"wallpaper" + image->file.extension().wstring();
        relativeImage = L"./" + name;
        files.push_back({ themes / name, readBytes(image->file, 80 * 1024 * 1024) });
    }
    files.push_back({ themes / L"betterphoenix.theme.css", nativeCss(theme, relativeImage) });
    files.push_back({ output / L"config.json", configJson(theme, L"", "") });
    files.push_back({ output / L"betterphoenix.theme.json", serializeTheme(theme) });
    publish(root_, files); return output;
}
// Automatic discovery is deliberately narrow. Match finished Phoenix packages,
// never profile directories, download caches, app-* (Electron), or bootstrap EXEs.
std::vector<ClientInfo> discoverPhoenix(const fs::path& local, const fs::path& saved,
                                        const std::set<std::wstring>& running) {
    std::vector<ClientInfo> result;
    for (const auto* channel : {L"Discord", L"DiscordCanary", L"DiscordPTB", L"DiscordPhoenix"}) {
        const auto base = local / channel;
        std::error_code ec;
        for (fs::directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            const auto folder = it->path();
            const auto name = lower(folder.filename().wstring());
            if (name.rfind(L"phoenix-", 0) != 0) continue;
            const auto version = name.substr(8);
            if (version.empty() || version.back() == L'.' || version.front() == L'.' ||
                version.find(L"..") != std::wstring::npos ||
                version.find_first_not_of(L"0123456789.") != std::wstring::npos) continue;
            const auto attributes = GetFileAttributesW(folder.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            try {
                const auto manifest = JsonObject::Parse(winrt::hstring(wide(readBytes(folder / L"discord-packaging.json"))));
                const fs::path file(manifest.GetNamedString(L"runtime_executable").c_str());
                if (file != file.filename() || !candidateName(file) ||
                    manifest.GetNamedString(L"platform") != L"win") continue;
                auto client = classify(folder / file);
                if (client.executable.parent_path() != folder || !client.x64 || client.kind != L"native-candidate") continue;
                client.channel = channel;
                client.version = version;
                client.running = running.count(lower(client.executable.wstring())) != 0;
                result.push_back(std::move(client));
            } catch (...) {
                // A staged or damaged installation must not hide the other channels.
            }
        }
    }
    const auto preferred = lower(saved.wstring());
    const auto numbers = [](const std::wstring& value) {
        std::wistringstream input(value);
        std::vector<unsigned long long> parts;
        unsigned long long n;
        while (input >> n) { parts.push_back(n); input.ignore(1); }
        return parts;
    };
    std::sort(result.begin(), result.end(), [&](const ClientInfo& a, const ClientInfo& b) {
        if (a.running != b.running) return a.running;
        const bool first = lower(a.executable.wstring()) == preferred;
        const bool second = lower(b.executable.wstring()) == preferred;
        if (first != second) return first;
        if (a.version != b.version) {
            const auto av = numbers(a.version), bv = numbers(b.version);
            if (av != bv) return av > bv;
        }
        return a.channel < b.channel;
    });
    return result;
}

std::vector<ClientInfo> Model::inspectClients() const {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &path))) return {};
    const fs::path local(path);
    CoTaskMemFree(path);
    std::set<std::wstring> running;
    EnumWindows([](HWND wnd, LPARAM data) -> BOOL {
        if (!IsWindowVisible(wnd)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(wnd, &pid);
        NativeHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        if (!process.value) return TRUE;
        wchar_t buffer[1024];
        DWORD length = static_cast<DWORD>(std::size(buffer));
        if (QueryFullProcessImageNameW(process.value, 0, buffer, &length) && candidateName(buffer))
            reinterpret_cast<std::set<std::wstring>*>(data)->insert(lower(buffer));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&running));
    fs::path saved;
    try { saved = wide(readBytes(root_ / L".local" / L"client-path.txt", 65536)); } catch (...) {}
    return discoverPhoenix(local, saved, running);
}
NativeStatus Model::nativeStatus() const {
    NativeStatus result;
    try {
        return jsonCall([&] {
            const auto configPath = checkedPath(root_, root_ / L".local" / L"native" / L"config.json");
            if (fs::exists(configPath)) {
                const auto config = JsonObject::Parse(winrt::hstring(wide(readBytes(configPath))));
                result.requestedRevision = utf8(config.GetNamedString(L"betterphoenix_revision", config.GetNamedString(L"betterpheonix_revision", L"")).c_str());
            }
            const auto path = checkedPath(root_, root_ / L".local" / L"native" / L"status.json");
            if (!fs::exists(path)) return result;
            const auto status = JsonObject::Parse(winrt::hstring(wide(readBytes(path))));
            if (status.GetNamedNumber(L"schemaVersion", 0) != 1 || status.GetNamedString(L"sessionId", L"").empty()) { result.message = L"Renderer status format is not supported."; return result; }
            const auto pid = unsignedValue(status, L"pid"), stamp = unsignedValue(status, L"heartbeatUnixMs");
            if (!pid || !stamp || !*pid || *pid > MAXDWORD) { result.message = L"Renderer status is incomplete."; return result; }
            if (!status.HasKey(L"revision") || status.GetNamedValue(L"revision").ValueType() != JsonValueType::String ||
                !status.HasKey(L"phase") || status.GetNamedValue(L"phase").ValueType() != JsonValueType::String) {
                result.message = L"Renderer status format is not supported."; return result;
            }
            const std::wstring phase = status.GetNamedString(L"phase").c_str();
            if (phase != L"parsed" && phase != L"resources-ready" && phase != L"presented" && phase != L"error") {
                result.message = L"Renderer status phase is not supported."; return result;
            }
            result.pid = static_cast<DWORD>(*pid); result.heartbeatUnixMs = *stamp;
            const auto creation = unsignedValue(status, L"processCreationTime");
            if (status.HasKey(L"processCreationTime") && !creation) { result.message = L"Renderer process identity is invalid."; return result; }
            const auto now = unixMs();
            if (*stamp > now + 2000 || now > *stamp + 5000 || !processAlive(result.pid, creation)) {
                result.message = L"Renderer status expired. Launch a compatible themed client."; return result;
            }
            result.processCreationTime = creation.value_or(0);
            result.online = true; result.phase = phase;
            result.reportedRevision = utf8(status.GetNamedString(L"revision", L"").c_str());
            result.message = result.phase == L"error" ? L"The renderer rejected the requested change." : L"Renderer session is reporting status.";
            if (status.HasKey(L"message") && status.GetNamedValue(L"message").ValueType() == JsonValueType::String)
                result.message = status.GetNamedString(L"message").c_str();
            const bool matches = !result.requestedRevision.empty() && result.requestedRevision == result.reportedRevision;
            result.presented = matches && result.phase == L"presented";
            if (result.presented) result.message = L"The renderer presented the saved revision.";
            else if (result.phase == L"error") { if (result.message.empty()) result.message = L"The renderer rejected the requested change."; }
            else if (!matches) { result.phase = L"pending"; result.message = L"Saved. Waiting for the renderer to load this revision."; }
            else if (result.phase == L"resources-ready" || result.phase == L"parsed") result.message = L"Native resources loaded. Waiting for a rendered frame.";
            return result;
        });
    } catch (const std::exception&) { result.message = L"Renderer status could not be read. The saved files are not an apply receipt."; return result; }
}
void Model::openNormally(const fs::path& executable) const {
    // This recovery route must also work when the renderer is missing.
    const auto clients = inspectClients();
    const auto match = std::find_if(clients.begin(), clients.end(), [&](const ClientInfo& client) {
        return client.executable == executable;
    });
    if (match == clients.end())
        throw std::runtime_error("Choose an installed Phoenix version. Use Find again after a Discord update.");
    if (std::any_of(clients.begin(), clients.end(), [&](const ClientInfo& client) {
            return client.channel == match->channel && client.running;
        })) throw std::runtime_error("Quit Discord from the system tray first, then choose Open Discord normally.");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    auto command = quote(executable.wstring());
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        executable.parent_path().c_str(), &startup, &process))
        throw std::runtime_error("Windows could not start Discord. Try your normal Discord shortcut.");
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

void Model::launchClient(const fs::path& executable, bool dryRun) const {
    if (!executable.is_absolute() || !candidateName(executable)) throw std::runtime_error("Select the absolute native Discord executable path from the inventory.");
    const auto client = classify(executable);
    for (const auto& part : client.executable.parent_path()) {
        const auto name = lower(part.wstring());
        if (name.find(L".installing") != std::wstring::npos || name == L"staging")
            throw std::runtime_error("Discord is still updating. Wait for it to finish and try again.");
    }
    if (!client.x64 || client.kind != L"native-candidate") throw std::runtime_error("Select an x64 native Phoenix payload, not Electron or the installation bootstrap.");
    const auto renderer = rendererFiles(root_, installRoot_);
    const auto data = root_ / L".local" / L"native";
    if (!fileExists(data / L"config.json")) Model(root_).save(load());
    std::wstring command = quote(renderer.launcher.wstring()) + L" --discord-path " + quote(client.executable.wstring()) + L" --data-dir " + quote(data.wstring()) + L" --dll-path " + quote(renderer.dll.wstring());
    if (dryRun) command += L" --dry-run";
    SECURITY_ATTRIBUTES security{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    NativeHandle read, write;
    if (!CreatePipe(&read.value, &write.value, &security, 0)) throw std::runtime_error("Could not capture launcher diagnostics.");
    if (!SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0)) throw std::runtime_error("Could not protect the launcher diagnostic read handle.");
    NativeHandle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, nullptr));
    if (input.value == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not provide launcher standard input.");
    InheritedHandles inherited(input.value, write.value);
    STARTUPINFOEXW startup{}; startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; startup.StartupInfo.wShowWindow = SW_HIDE;
    startup.StartupInfo.hStdInput = input.value; startup.StartupInfo.hStdOutput = write.value; startup.StartupInfo.hStdError = write.value;
    startup.lpAttributeList = inherited.attributes;
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(renderer.launcher.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, renderer.launcher.parent_path().c_str(), &startup.StartupInfo, &process);
    write.reset(); input.reset();
    if (!created) throw std::runtime_error("The native launcher could not be started.");
    NativeHandle child(process.hProcess);
    CloseHandle(process.hThread);
    std::string diagnostics; DWORD exit = 1;
    try {
        const auto deadline = GetTickCount64() + 15000;
        for (;;) {
            drainDiagnostics(read.value, diagnostics);
            const DWORD state = WaitForSingleObject(child.value, 0);
            if (state == WAIT_OBJECT_0) break;
            if (state == WAIT_FAILED) throw std::runtime_error("The native launcher process could not be observed.");
            const auto now = GetTickCount64();
            if (now >= deadline) throw std::runtime_error("The launcher timed out; only this new launcher process was stopped.");
            WaitForSingleObject(child.value, static_cast<DWORD>((std::min)(deadline - now, 20ull)));
        }
        // Never wait for pipe EOF: another child could still own a writer after
        // the launcher exits. Consume only buffered bytes and close our reader.
        drainDiagnostics(read.value, diagnostics);
        if (!GetExitCodeProcess(child.value, &exit)) throw std::runtime_error("The native launcher exit code could not be read.");
    } catch (...) {
        DWORD state = 0;
        if (GetExitCodeProcess(child.value, &state) && state == STILL_ACTIVE) {
            TerminateProcess(child.value, 1); WaitForSingleObject(child.value, 1000);
        }
        throw;
    }
    if (exit != 0) throw std::runtime_error("Native launcher rejected the request. " + diagnostics);
    if (!dryRun) {
        try { publish(root_, {{ root_ / L".local" / L"client-path.txt", utf8(client.executable.wstring()) }}); }
        catch (...) { /* A preference write cannot undo an already successful launch. */ }
    }
}
} // namespace bp
