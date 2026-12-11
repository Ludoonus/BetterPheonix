// SPDX-License-Identifier: Apache-2.0
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "updates.hpp"
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifndef BETTERPHOENIX_VERSION
#define BETTERPHOENIX_VERSION "0.1.0"
#endif

namespace {
namespace fs = std::filesystem;
using bp::updates::File;
using bp::updates::Pending;
constexpr std::array<const char*, 8> distribution = {
    "betterphoenix.exe", "betterphoenix-native.exe", "betterphoenix-update.exe", "phoenix-themes.dll",
    "LICENSE-Phoenix-Themes.txt", "LICENSE-MinHook.txt", "LICENSE-BetterPhoenix.txt", "NOTICE-BetterPhoenix.txt"
};
constexpr std::uint64_t reserveBytes = 8ull * 1024 * 1024;

struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
    Handle& operator=(Handle&& other) noexcept { if (this != &other) { reset(); value = std::exchange(other.value, INVALID_HANDLE_VALUE); } return *this; }
    bool valid() const { return value != nullptr && value != INVALID_HANDLE_VALUE; }
    void reset() { if (valid()) CloseHandle(value); value = INVALID_HANDLE_VALUE; }
};
std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!size) throw std::runtime_error("Update text is not valid UTF-8.");
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size); return result;
}
std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("Update text contains invalid Unicode.");
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr); return result;
}
std::runtime_error failure(const char* message, DWORD code = GetLastError()) {
    return std::runtime_error(std::string(message) + " (Windows error " + std::to_string(code) + ").");
}
void output(const std::string& message, bool error = false) {
    const HANDLE stream = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    if (stream && stream != INVALID_HANDLE_VALUE) { DWORD written = 0; const std::string line = message + "\r\n"; WriteFile(stream, line.data(), static_cast<DWORD>(line.size()), &written, nullptr); }
}
bool equal(const fs::path& left, const fs::path& right) {
    const auto a = left.wstring(), b = right.wstring();
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
bool inside(const fs::path& root, const fs::path& value) {
    auto a = root.begin(), b = value.begin();
    for (; a != root.end(); ++a, ++b) if (b == value.end() || !equal(*a, *b)) return false;
    return true;
}
fs::path physicalDirectory(const fs::path& input) {
    if (!input.is_absolute() || !input.has_root_name()) throw std::runtime_error("Workspace and installation paths must be absolute.");
    const auto result = fs::canonical(input);
    if (!fs::is_directory(result)) throw std::runtime_error("Workspace and installation paths must identify existing folders.");
    return result;
}
fs::path guarded(const fs::path& root, const fs::path& candidate) {
    const auto value = candidate.lexically_normal();
    if (!inside(root, value) || !inside(root, fs::weakly_canonical(value))) throw std::runtime_error("An update path left its owned physical directory.");
    auto cursor = root;
    const DWORD rootAttributes = GetFileAttributesW(root.c_str());
    if (rootAttributes == INVALID_FILE_ATTRIBUTES || (rootAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Update roots cannot be missing or use reparse points.");
    for (const auto& part : value.lexically_relative(root)) {
        if (part == L"." || part.empty()) continue;
        if (part == L".." || part.has_root_path()) throw std::runtime_error("Update paths cannot traverse folders.");
        cursor /= part; const DWORD attributes = GetFileAttributesW(cursor.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Update files and folders cannot use reparse points.");
    }
    return value;
}
std::wstring volume(const fs::path& path) {
    wchar_t mount[32768]{}, name[128]{};
    if (!GetVolumePathNameW(path.c_str(), mount, static_cast<DWORD>(std::size(mount))) || !GetVolumeNameForVolumeMountPointW(mount, name, static_cast<DWORD>(std::size(name)))) throw failure("The physical update volume could not be identified");
    return name;
}
std::wstring uuid() {
    GUID id{}; if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("A unique update transaction could not be created.");
    wchar_t text[40]{}; if (!StringFromGUID2(id, text, 40)) throw std::runtime_error("The update transaction identifier is invalid.");
    return std::wstring(text + 1, 36);
}
bool identifier(const std::wstring& text) {
    if (text.size() != 36) return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (text[i] != L'-') return false; }
        else if (!((text[i] >= L'0' && text[i] <= L'9') || (text[i] >= L'a' && text[i] <= L'f') || (text[i] >= L'A' && text[i] <= L'F'))) return false;
    }
    return true;
}
fs::path executable() {
    std::wstring result(32768, L'\0'); const DWORD size = GetModuleFileNameW(nullptr, result.data(), static_cast<DWORD>(result.size()));
    if (!size || size >= result.size()) throw failure("The updater executable path could not be read");
    result.resize(size); return fs::canonical(result);
}
Handle pinDirectory(const fs::path& path) {
    Handle handle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!handle.valid() || !GetFileInformationByHandleEx(handle.value, FileAttributeTagInfo, &info, sizeof(info)) || !(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) throw failure("An update directory could not be protected against replacement");
    return handle;
}
fs::path ensureDirectory(const fs::path& root, const fs::path& requested) {
    const auto value = guarded(root, requested); auto cursor = root;
    for (const auto& component : value.lexically_relative(root)) {
        if (component.empty() || component == L".") continue;
        cursor /= component; guarded(root, cursor);
        if (!fs::exists(cursor) && !CreateDirectoryW(cursor.c_str(), nullptr)) throw failure("An owned update directory could not be created");
        if (!fs::is_directory(cursor)) throw std::runtime_error("An update storage path is not a folder.");
    }
    return guarded(root, value);
}
Handle acquireApplyLock(const fs::path& storage) {
    const auto path = guarded(storage,storage/L"apply.owner");
    Handle handle(CreateFileW(path.c_str(),GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!handle.valid()) throw std::runtime_error("Another BetterPhoenix update is already applying. Wait for it to finish, then retry.");
    if (!GetFileInformationByHandleEx(handle.value,FileAttributeTagInfo,&info,sizeof(info)) || (info.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) throw std::runtime_error("The updater ownership file is unsafe.");
    return handle;
}
Handle protectFile(const fs::path& path) {
    Handle handle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!handle.valid() || !GetFileInformationByHandleEx(handle.value, FileAttributeTagInfo, &info, sizeof(info)) || (info.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) throw failure("A staged update file could not be protected for verification");
    return handle;
}
std::uint64_t number(const std::wstring& text) {
    if (text.empty()) throw std::runtime_error("An updater process identifier is missing.");
    std::uint64_t result = 0;
    for (const auto c : text) {
        if (c < L'0' || c > L'9' || result > ((std::numeric_limits<std::uint64_t>::max)() - static_cast<unsigned>(c - L'0')) / 10) throw std::runtime_error("An updater process identifier is invalid.");
        result = result * 10 + static_cast<unsigned>(c - L'0');
    }
    return result;
}
struct Options { fs::path workspace, install; DWORD parent = 0; std::uintptr_t inheritedParent = 0; bool bootstrap = false, verifyOnly = false, help = false; };
Options parse() {
    int count = 0; auto* args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) throw failure("Updater arguments could not be read");
    Options result; std::set<std::wstring> seen;
    try {
        for (int i = 1; i < count; ++i) {
            const std::wstring arg = args[i];
            if (!seen.insert(arg).second) throw std::runtime_error("An updater argument was repeated.");
            if (arg == L"--bootstrap") result.bootstrap = true;
            else if (arg == L"--verify-only") result.verifyOnly = true;
            else if (arg == L"--help" || arg == L"-h") result.help = true;
            else if (arg == L"--workspace" || arg == L"--install-root" || arg == L"--parent-pid" || arg == L"--parent-handle") {
                if (++i >= count) throw std::runtime_error("An updater argument requires a value.");
                if (arg == L"--workspace") result.workspace = args[i];
                else if (arg == L"--install-root") result.install = args[i];
                else {
                    const auto value = number(args[i]);
                    if (!value || value > (arg == L"--parent-pid" ? (std::numeric_limits<DWORD>::max)() : (std::numeric_limits<std::uintptr_t>::max)())) throw std::runtime_error("An updater process identifier is out of range.");
                    if (arg == L"--parent-pid") result.parent = static_cast<DWORD>(value); else result.inheritedParent = static_cast<std::uintptr_t>(value);
                }
            } else throw std::runtime_error("Unknown updater argument. Use --help.");
        }
        LocalFree(args);
    } catch (...) { LocalFree(args); throw; }
    if (!result.help && (result.workspace.empty() || result.install.empty() || (!result.verifyOnly && !result.parent))) throw std::runtime_error("Expected --workspace ABS --install-root ABS --parent-pid PID; use --verify-only for offline validation.");
    if (result.bootstrap && result.inheritedParent) throw std::runtime_error("A bootstrap invocation cannot provide an inherited process handle.");
    return result;
}
std::wstring quote(const std::wstring& text) {
    std::wstring result = L"\""; std::size_t slashes = 0;
    for (const auto c : text) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'\"') result.append(slashes * 2 + 1, L'\\'); else result.append(slashes, L'\\');
        slashes = 0; result.push_back(c);
    }
    result.append(slashes * 2, L'\\'); result.push_back(L'\"'); return result;
}
std::wstring arguments(const fs::path& image, const Options& options) {
    return quote(image.wstring()) + L" --workspace " + quote(options.workspace.wstring()) + L" --install-root " + quote(options.install.wstring()) + L" --parent-pid " + std::to_wstring(options.parent);
}
fs::path processImage(HANDLE process) {
    std::wstring text(32768, L'\0'); DWORD size = static_cast<DWORD>(text.size());
    if (!QueryFullProcessImageNameW(process, 0, text.data(), &size)) throw failure("The parent GUI process image could not be verified");
    text.resize(size); return fs::canonical(text);
}
Handle parentProcess(const Options& options) {
    Handle process(options.inheritedParent ? reinterpret_cast<HANDLE>(options.inheritedParent) : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, options.parent));
    if (!process.valid() || GetProcessId(process.value) != options.parent) throw std::runtime_error("The original BetterPhoenix GUI process could not be retained. Reopen the GUI and try again.");
    if (!equal(processImage(process.value), bp::updates::validateInstallPath(options.install, "betterphoenix.exe"))) throw std::runtime_error("The update parent is not this installation's BetterPhoenix GUI.");
    return process;
}
std::string escaped(const std::string& value) {
    std::string result = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char c : value) {
        if (c == '\\' || c == '\"') { result.push_back('\\'); result.push_back(static_cast<char>(c)); }
        else if (c < 32) { result += "\\u00"; result.push_back(hex[c >> 4]); result.push_back(hex[c & 15]); }
        else result.push_back(static_cast<char>(c));
    }
    result += "\""; return result;
}
std::uint64_t now() {
    FILETIME time{}; GetSystemTimeAsFileTime(&time); ULARGE_INTEGER value{}; value.LowPart = time.dwLowDateTime; value.HighPart = time.dwHighDateTime;
    return (value.QuadPart - 116444736000000000ull) / 10000;
}
void atomicWrite(const fs::path& storage, const fs::path& destination, const std::string& text) {
    const auto target = guarded(storage, destination), temporary = guarded(storage, storage / (L"receipt-" + uuid() + L".tmp"));
    Handle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) throw failure("The update receipt could not be written");
    DWORD written = 0;
    const bool success = text.size() <= (std::numeric_limits<DWORD>::max)() && WriteFile(file.value, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() && FlushFileBuffers(file.value);
    file.reset();
    if (!success || !MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { const DWORD code = GetLastError(); DeleteFileW(temporary.c_str()); throw failure("The update receipt could not be committed", code); }
}
struct Receipt {
    fs::path storage, file, install, stage, backup, temporary;
    std::string version, phase = "verifying", message;
    DWORD parent = 0, child = 0;
    bool installedHashesVerified = false;
    std::string startupProof = "not-attempted";
    void save() const {
        std::ostringstream json;
        json << "{\"schemaVersion\":1,\"phase\":" << escaped(phase) << ",\"message\":" << escaped(message)
             << ",\"version\":" << escaped(version) << ",\"helperPid\":" << GetCurrentProcessId() << ",\"parentPid\":" << parent << ",\"guiPid\":" << child
             << ",\"installedHashesVerified\":" << (installedHashesVerified ? "true" : "false") << ",\"startupProof\":" << escaped(startupProof)
             << ",\"updatedAtUnixMs\":" << now() << ",\"installRoot\":" << escaped(utf8(install.wstring())) << ",\"stageDirectory\":" << escaped(utf8(stage.wstring()))
             << ",\"backupDirectory\":" << escaped(utf8(backup.wstring())) << ",\"installTemporary\":" << escaped(utf8(temporary.wstring())) << "}\n";
        atomicWrite(storage, file, json.str());
        atomicWrite(storage, storage / L"apply-last.json", json.str());
    }
};
void spaceFor(const fs::path& path, std::uint64_t bytes) {
    if (bytes > (std::numeric_limits<std::uint64_t>::max)() - reserveBytes || fs::space(path).available < bytes + reserveBytes) throw std::runtime_error("The physical project drive needs room for another complete update copy plus 8 MiB. Free space and retry.");
}
void bootstrap(const Options& options, const fs::path& storage, Handle& parent) {
    const auto self = executable(), installed = bp::updates::validateInstallPath(options.install, "betterphoenix-update.exe");
    if (!equal(self, installed)) throw std::runtime_error("Start the update helper from this installation's betterphoenix-update.exe.");
    spaceFor(storage, fs::file_size(self));
    const auto runner = guarded(storage, storage / (L"runner-" + uuid() + L".exe"));
    if (!CopyFileW(self.c_str(), runner.c_str(), TRUE)) throw failure("The detached updater runner could not be copied");
    try {
        if (!SetHandleInformation(parent.value, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) throw failure("The original GUI process handle could not be retained by the runner");
        SIZE_T bytes = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        std::vector<unsigned char> attributes(bytes);
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &bytes)) throw failure("The detached updater process could not be initialized");
        struct AttributeCleanup { LPPROC_THREAD_ATTRIBUTE_LIST value; ~AttributeCleanup() { DeleteProcThreadAttributeList(value); } } cleanup{list};
        HANDLE inherited[] = { parent.value };
        if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr)) throw failure("The original GUI process handle could not be passed to the runner");
        auto command = arguments(runner, options) + L" --parent-handle " + std::to_wstring(reinterpret_cast<std::uintptr_t>(parent.value));
        STARTUPINFOEXW startup{}; startup.StartupInfo.cb = sizeof(startup); startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW; startup.StartupInfo.wShowWindow = SW_HIDE; startup.lpAttributeList = list;
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(runner.c_str(), command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, options.workspace.c_str(), &startup.StartupInfo, &process)) throw failure("The detached updater runner could not be started");
        Handle processHandle(process.hProcess), threadHandle(process.hThread);
        SetHandleInformation(parent.value, HANDLE_FLAG_INHERIT, 0);
        output("BetterPhoenix updater is waiting for its GUI to exit.");
    } catch (...) { SetHandleInformation(parent.value, HANDLE_FLAG_INHERIT, 0); DeleteFileW(runner.c_str()); throw; }
}
bool samePending(const Pending& a, const Pending& b) {
    if (a.version != b.version || !equal(a.installRoot,b.installRoot) || !equal(a.stageDirectory,b.stageDirectory) || !equal(a.manifestFile,b.manifestFile) || a.files.size() != b.files.size()) return false;
    for (const auto& file : a.files) {
        const auto other = std::find_if(b.files.begin(),b.files.end(),[&](const File& value) { return value.path == file.path; });
        if (other == b.files.end() || file.bytes != other->bytes || file.sha256 != other->sha256 || file.asset != other->asset) return false;
    }
    return true;
}
void locksAvailable(const Options& options, const Pending& pending, DWORD maximumWaitMs = 30000) {
    const auto deadline = GetTickCount64() + maximumWaitMs; std::string locked;
    do {
        std::vector<Handle> handles; bool ready = true;
        for (const auto& file : pending.files) {
            const auto target = bp::updates::validateInstallPath(options.install,file.path);
            if (!fs::exists(target)) continue;
            Handle handle(CreateFileW(target.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (!handle.valid()) { ready = false; locked = file.path; break; }
            handles.push_back(std::move(handle));
        }
        if (ready) return;
        if (GetTickCount64() >= deadline) break;
        Sleep(200);
    } while (true);
    throw std::runtime_error("The update file is still in use or not writable: " + locked + ". Close BetterPhoenix and any Discord session using this renderer, then reopen BetterPhoenix and retry. No process was terminated.");
}
struct Change { File file; fs::path target, prepared, backup; bool movedOriginal = false, promoted = false; };
std::string rollback(const fs::path& install, const fs::path& storage, const fs::path& temporary, std::vector<Change>& changes) {
    std::string errors;
    for (auto item = changes.rbegin(); item != changes.rend(); ++item) {
        try {
            guarded(install,item->target); guarded(install,item->prepared); guarded(storage,item->backup); guarded(install,temporary);
            if (item->promoted) {
                if (!MoveFileExW(item->target.c_str(),item->prepared.c_str(),MOVEFILE_WRITE_THROUGH)) throw failure("A newly installed file could not be retained during rollback");
                item->promoted = false;
            }
            if (item->movedOriginal) {
                if (!MoveFileExW(item->backup.c_str(),item->target.c_str(),MOVEFILE_WRITE_THROUGH)) throw failure("An original file could not be restored");
                item->movedOriginal = false;
            }
        } catch (const std::exception& error) { if (!errors.empty()) errors += " "; errors += item->file.path + ": " + error.what(); }
    }
    return errors;
}
// This file transaction is shared by the runner and offline tests. The callback
// runs only after installed hashes pass; file success alone grants no startup proof.
// Production supplies restartGui below. Tests exercise files without starting a GUI.
bool canFinalize(const Receipt& receipt) {
    return receipt.installedHashesVerified && receipt.child != 0 &&
        (receipt.startupProof == "visible-desktop-window" || receipt.startupProof == "running-child-process");
}
template<class AfterVerified>
void replaceDistribution(const Options& options, const fs::path& storage, const Pending& checked, Receipt& receipt, AfterVerified afterVerified, DWORD maximumLockWaitMs = 30000) {
    std::vector<Change> changes; changes.reserve(checked.files.size());
    try {
        // Recheck immediately before any payload copy, not only before hashing.
        locksAvailable(options,checked,maximumLockWaitMs);
        for (const auto& file : checked.files) {
            Change item{file,bp::updates::validateInstallPath(options.install,file.path),guarded(options.install,receipt.temporary/wide(file.path)),guarded(storage,receipt.backup/wide(file.path))};
            const auto source = guarded(checked.stageDirectory,checked.stageDirectory/wide(file.path));
            if (!CopyFileW(source.c_str(),item.prepared.c_str(),TRUE)) throw failure("A verified update file could not be copied into installation staging");
            bp::updates::verifyFile(item.prepared,file); changes.push_back(std::move(item));
        }
        receipt.phase = "applying"; receipt.message = "All prepared copies verified; replacing the eight distribution files."; receipt.save();
        for (auto& item : changes) {
            bp::updates::validateInstallPath(options.install,item.file.path); guarded(storage,item.backup); guarded(options.install,item.prepared);
            if (fs::exists(item.target)) { if (!MoveFileExW(item.target.c_str(),item.backup.c_str(),MOVEFILE_WRITE_THROUGH)) throw failure("An original distribution file could not be backed up"); item.movedOriginal = true; }
            if (!MoveFileExW(item.prepared.c_str(),item.target.c_str(),MOVEFILE_WRITE_THROUGH)) throw failure("A verified replacement could not be installed"); item.promoted = true;
        }
        for (const auto& item : changes) bp::updates::verifyFile(bp::updates::validateInstallPath(options.install,item.file.path),item.file);
        receipt.installedHashesVerified = true;
        afterVerified();
    } catch (const std::exception& error) {
        const auto rollbackErrors = rollback(options.install,storage,receipt.temporary,changes);
        receipt.installedHashesVerified = false; receipt.startupProof = "not-attempted"; receipt.child = 0;
        receipt.phase = rollbackErrors.empty() ? "rolled-back" : "rollback-incomplete";
        receipt.message = std::string(error.what()) + (rollbackErrors.empty() ? " Previous installation restored; pending payload retained." : " Restore could not finish: " + rollbackErrors + " Original files remain in the recorded backup folder.");
        try { receipt.save(); } catch (...) {}
        throw std::runtime_error(receipt.message);
    }
}
struct WindowSearch { DWORD pid; bool visible = false; };
BOOL CALLBACK findWindow(HWND window, LPARAM parameter) {
    auto& search = *reinterpret_cast<WindowSearch*>(parameter); DWORD pid = 0; GetWindowThreadProcessId(window,&pid);
    if (pid == search.pid && IsWindowVisible(window)) { wchar_t name[128]{}; GetClassNameW(window,name,static_cast<int>(std::size(name))); if (std::wstring(name) == L"BetterPhoenix.Desktop") { search.visible = true; return FALSE; } }
    return TRUE;
}
DWORD restartGui(const Options& options, bool& visible) {
    const auto image = bp::updates::validateInstallPath(options.install,"betterphoenix.exe");
    auto command = quote(image.wstring()) + L" --workspace " + quote(options.workspace.wstring());
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_SHOWNORMAL; PROCESS_INFORMATION process{};
    if (!CreateProcessW(image.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_UNICODE_ENVIRONMENT,nullptr,options.workspace.c_str(),&startup,&process)) throw failure("Updated files were verified, but the BetterPhoenix GUI could not restart");
    Handle processHandle(process.hProcess), threadHandle(process.hThread);
    WaitForInputIdle(processHandle.value,5000);
    if (WaitForSingleObject(processHandle.value,500) != WAIT_TIMEOUT) throw std::runtime_error("The updated BetterPhoenix GUI exited during startup. The previous files will be restored.");
    WindowSearch search{process.dwProcessId}; EnumWindows(findWindow,reinterpret_cast<LPARAM>(&search)); visible = search.visible;
    return process.dwProcessId;
}
void removeOwnedFiles(const fs::path& owner, const fs::path& directory, bool manifest) {
    const auto target = guarded(owner,directory);
    for (const auto* name : distribution) { const auto file = guarded(owner,target / wide(name)); if (fs::exists(file) && !DeleteFileW(file.c_str())) throw failure("A retained update payload could not be cleaned up"); }
    if (manifest) { const auto file = guarded(owner,target / L"manifest.json"); if (fs::exists(file) && !DeleteFileW(file.c_str())) throw failure("The retained update manifest could not be cleaned up"); }
    if (!RemoveDirectoryW(target.c_str())) throw failure("An update directory contains retained files and was preserved");
}
int apply(const Options& options, const fs::path& storage, Handle& parent, bp::updates::Manager& manager, const Pending& initial, Receipt& receipt) {
    const auto self = executable(); const auto name = self.filename().wstring();
    if (!equal(self.parent_path(),storage) || name.size() != 47 || name.rfind(L"runner-",0) != 0 || name.substr(name.size()-4) != L".exe" || !identifier(name.substr(7,36))) throw std::runtime_error("Updates must run through the installed helper's detached bootstrap runner.");
    guarded(storage,self);
    if (WaitForSingleObject(parent.value,30000) != WAIT_OBJECT_0) throw std::runtime_error("BetterPhoenix did not exit within 30 seconds. Close its GUI and retry; the updater never terminates processes.");
    parent.reset();
    locksAvailable(options,initial);
    std::vector<Handle> directoryPins; directoryPins.push_back(pinDirectory(initial.stageDirectory));
    std::vector<Handle> sourcePins; sourcePins.push_back(protectFile(guarded(storage,storage/L"pending.json"))); sourcePins.push_back(protectFile(guarded(initial.stageDirectory,initial.manifestFile)));
    for (const auto& file : initial.files) sourcePins.push_back(protectFile(guarded(initial.stageDirectory,initial.stageDirectory/wide(file.path))));
    const auto checked = manager.pending();
    if (!checked || !samePending(initial,*checked)) throw std::runtime_error("The pending update changed while waiting. Nothing was replaced; retry the verified update.");
    std::uint64_t total = 0; for (const auto& file : checked->files) total += file.bytes; spaceFor(options.install,total);
    const auto token = uuid();
    receipt.backup = ensureDirectory(storage,storage/(L"backup-"+token));
    receipt.temporary = ensureDirectory(options.install,options.install/(L".betterphoenix-update-"+token));
    directoryPins.push_back(pinDirectory(receipt.backup)); directoryPins.push_back(pinDirectory(receipt.temporary));
    receipt.phase = "preparing"; receipt.message = "Pending integrity revalidated; preparing a verified same-volume replacement."; receipt.save();
    replaceDistribution(options,storage,*checked,receipt,[&] {
        receipt.phase = "starting"; receipt.message = "Every installed hash verified; restarting BetterPhoenix."; receipt.save();
        bool visible = false; receipt.child = restartGui(options,visible);
        receipt.startupProof = visible ? "visible-desktop-window" : "running-child-process";
        receipt.phase = "installed"; receipt.message = visible ? "Installed hashes verified and a visible BetterPhoenix.Desktop child window started." : "Installed hashes verified; the launched BetterPhoenix GUI remained running for 500 ms after a bounded input-idle wait (basic startup proof).";
        if (!canFinalize(receipt)) throw std::runtime_error("The updated GUI has no accepted startup proof; retaining pending update.");
    },0); // Initial lock wait is bounded to 30 s; a new late lock fails immediately.
    // A live updated GUI is the commit point. Cleanup failures must not roll it back.
    receipt.save(); sourcePins.clear(); directoryPins.clear();
    try {
        const auto marker = guarded(storage,storage/L"pending.json");
        if (!DeleteFileW(marker.c_str())) throw failure("The successful update's pending marker could not be cleared");
        removeOwnedFiles(storage,checked->stageDirectory,true);
        removeOwnedFiles(storage,receipt.backup,false);
        removeOwnedFiles(options.install,receipt.temporary,false);
        receipt.phase = "complete"; receipt.save();
    } catch (const std::exception& error) { receipt.phase = "installed-cleanup-pending"; receipt.message += " Cleanup: "; receipt.message += error.what(); try { receipt.save(); } catch (...) {} }
    output(receipt.message); return 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Options options; Receipt receipt; bool parsed = false;
    try {
        options = parse(); parsed = true;
        if (options.help) { output("BetterPhoenix update helper " BETTERPHOENIX_VERSION "\n  --bootstrap --workspace ABS --install-root ABS --parent-pid PID\n  --verify-only --workspace ABS --install-root ABS\nOnly the eight fixed release files can be replaced. No downloads or process termination."); return 0; }
        options.workspace = physicalDirectory(options.workspace); options.install = physicalDirectory(options.install);
        if (volume(options.workspace) != volume(options.install)) throw std::runtime_error("Update installation and workspace must be on the same physical volume.");
        const auto storage = guarded(options.workspace,options.workspace/L".local"/L"updates");
        Handle parent;
        if (!options.verifyOnly) parent = parentProcess(options);
        bp::updates::Manager manager(options.workspace,options.install,BETTERPHOENIX_VERSION);
        if (options.verifyOnly) {
            const auto pending = manager.pending();
            if (!pending) throw std::runtime_error("There is no verified pending update. Download an update first.");
            output("Verified pending BetterPhoenix "+pending->version+": all eight files, sizes, hashes and owned physical paths passed. No files changed."); return 0;
        }
        ensureDirectory(options.workspace,storage);
        std::vector<Handle> pins; pins.push_back(pinDirectory(options.workspace)); pins.push_back(pinDirectory(options.workspace/L".local")); pins.push_back(pinDirectory(storage)); pins.push_back(pinDirectory(options.install));
        Handle applyLock;
        if (!options.bootstrap) applyLock = acquireApplyLock(storage);
        receipt.storage = storage; receipt.file = storage/(L"apply-"+uuid()+L".json"); receipt.install = options.install; receipt.parent = options.parent;
        receipt.message = "Original GUI identity retained; validating the pending distribution."; receipt.save();
        const auto pending = manager.pending();
        if (!pending) throw std::runtime_error("There is no verified pending update. Reopen BetterPhoenix and download an update first.");
        receipt.stage = pending->stageDirectory; receipt.version = pending->version; receipt.message = "Verified pending distribution; original GUI process identity retained."; receipt.save();
        if (options.bootstrap) { bootstrap(options,storage,parent); return 0; }
        return apply(options,storage,parent,manager,*pending,receipt);
    } catch (const std::exception& error) {
        const std::string message = error.what();
        if (!receipt.storage.empty()) { if (receipt.phase != "rolled-back" && receipt.phase != "rollback-incomplete") { receipt.phase = "error"; receipt.message = message; } try { receipt.save(); } catch (...) {} }
        output(message,true);
        if (parsed && !options.verifyOnly && !options.help) {
            auto visible = wide(message + "\n\nThe pending update was retained. Reopen BetterPhoenix to retry.");
            if (!receipt.file.empty()) visible += L"\n\nReceipt: " + receipt.file.wstring();
            MessageBoxW(nullptr,visible.c_str(),L"BetterPhoenix update could not finish",MB_OK|MB_ICONERROR|MB_SETFOREGROUND);
        }
        return 1;
    }
}
