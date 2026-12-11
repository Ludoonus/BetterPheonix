// BetterPhoenix standalone launcher. Adapted from Phoenix Themes (MIT).
// No installer, updater, access-gate changes, shortcuts, or Sunbird integration.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
bool FileExists(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
std::wstring FullPath(const std::wstring& p) {
    if (p.empty() || !fs::path(p).is_absolute()) return {};
    std::error_code ec; auto full = fs::canonical(fs::path(p), ec);
    return ec ? std::wstring{} : full.wstring();
}
std::wstring SelfDir() {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return n && n < buf.size() ? fs::path(std::wstring(buf.data(), n)).parent_path().wstring() : std::wstring{};
}
bool IsPe64(const std::wstring& p, bool wantDll) {
    std::ifstream file(fs::path(p), std::ios::binary);
    IMAGE_DOS_HEADER dos{}; file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 1024 * 1024) return false;
    file.seekg(dos.e_lfanew); DWORD signature = 0; IMAGE_FILE_HEADER header{};
    file.read(reinterpret_cast<char*>(&signature), sizeof(signature)); file.read(reinterpret_cast<char*>(&header), sizeof(header));
    return file && signature == IMAGE_NT_SIGNATURE && header.Machine == IMAGE_FILE_MACHINE_AMD64 &&
        !!(header.Characteristics & IMAGE_FILE_DLL) == wantDll;
}
bool IsBootstrap(const fs::path& dir) {
    return FileExists((dir / L"installer.db").wstring()) && FileExists((dir / L"Update.exe").wstring());
}
bool IsElectron(const fs::path& dir) {
    if (FileExists((dir / L"chrome_elf.dll").wstring()) || FileExists((dir / L"resources" / L"app.asar").wstring()) ||
        FileExists((dir / L"v8_context_snapshot.bin").wstring()) || FileExists((dir / L"snapshot_blob.bin").wstring())) return true;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        auto name = it->path().filename().wstring();
        for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
        if (name.rfind(L"chrome_", 0) == 0 && it->path().extension() == L".pak") return true;
    }
    return false;
}
std::wstring QuoteArg(const std::wstring& arg) {
    std::wstring out = L"\""; size_t slash = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slash; continue; }
        if (c == L'\"') { out.append(slash * 2 + 1, L'\\'); out.push_back(c); }
        else { out.append(slash, L'\\'); out.push_back(c); }
        slash = 0;
    }
    out.append(slash * 2, L'\\'); out.push_back(L'\"'); return out;
}
bool QueueLoadDll(const PROCESS_INFORMATION& pi, const std::wstring& dll) {
    size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(pi.hProcess, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) return false;
    if (!WriteProcessMemory(pi.hProcess, remote, dll.c_str(), bytes, nullptr)) { VirtualFreeEx(pi.hProcess, remote, 0, MEM_RELEASE); return false; }
    auto loadLib = reinterpret_cast<PAPCFUNC>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    if (!loadLib || !QueueUserAPC(loadLib, pi.hThread, reinterpret_cast<ULONG_PTR>(remote))) {
        VirtualFreeEx(pi.hProcess, remote, 0, MEM_RELEASE); return false;
    }
    return true;
}
void Help() {
    std::fwprintf(stdout, L"BetterPhoenix experimental native theme launcher\nUsage: betterphoenix-native.exe --discord-path <absolute exe> --data-dir <absolute dir> [--dll-path <absolute dll>] [--dry-run]\n\nData directory must contain config.json and themes/. Dry run validates files only; native compatibility requires a real Phoenix runtime check.\n");
}
int Error(const wchar_t* message) { std::fwprintf(stderr, L"BetterPhoenix: %ls\n", message); return 1; }
}
int wmain(int argc, wchar_t** argv) {
    std::wstring discord, data, dll; bool dryRun = false;
    if (argc == 1) { Help(); return 2; }
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--help" || a == L"-h") { Help(); return 0; }
        if (a == L"--dry-run") { dryRun = true; continue; }
        if ((a == L"--discord-path" || a == L"--data-dir" || a == L"--dll-path") && i + 1 < argc) {
            if (a == L"--discord-path") discord = argv[++i];
            else if (a == L"--data-dir") data = argv[++i];
            else dll = argv[++i];
            continue;
        }
        return Error(L"Unknown option or missing option value. Use --help.");
    }
    discord = FullPath(discord); data = FullPath(data);
    if (discord.empty() || !FileExists(discord) || !IsPe64(discord, false)) return Error(L"--discord-path must identify an existing absolute x64 executable.");
    if (IsBootstrap(fs::path(discord).parent_path())) return Error(L"Selected executable is in the updater/bootstrap directory; select the native phoenix-version/Discord.exe payload.");
    if (IsElectron(fs::path(discord).parent_path())) return Error(L"Selected installation is Electron; a native Phoenix executable is required.");
    if (data.empty() || !FileExists((fs::path(data) / L"config.json").wstring()) || !fs::is_directory(fs::path(data) / L"themes")) return Error(L"--data-dir must identify an existing absolute directory containing config.json and themes/.");
    if (dll.empty()) dll = (fs::path(SelfDir()) / L"phoenix-themes.dll").wstring();
    dll = FullPath(dll);
    if (dll.empty() || !FileExists(dll) || !IsPe64(dll, true)) return Error(L"Theme DLL is missing or is not an x64 DLL.");
    if (dryRun) {
        std::fwprintf(stdout, L"Validated files only. No process started or modified.\nExecutable: %ls\nTheme data: %ls\nTheme DLL: %ls\nRuntime compatibility: unverified\n", discord.c_str(), data.c_str(), dll.c_str()); return 0;
    }
    const auto themes = (fs::path(data) / L"themes").wstring();
    if (!SetEnvironmentVariableW(L"PHOENIX_THEMES_HOME", data.c_str()) || !SetEnvironmentVariableW(L"PHOENIX_THEMES_DIR", themes.c_str()) ||
        !SetEnvironmentVariableW(L"PHOENIX_THEMES_NO_SUNBIRD", L"1")) return Error(L"Could not configure child process environment.");
    std::wstring cmd = QuoteArg(discord); auto appDir = fs::path(discord).parent_path().wstring();
    STARTUPINFOW si{}; si.cb = sizeof(si);
    // The manager runs this console helper hidden; the selected GUI client must
    // receive its own visible startup state rather than inherit that setting.
    si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWNORMAL;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(discord.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, appDir.c_str(), &si, &pi)) return Error(L"Could not start selected client.");
    if (!QueueLoadDll(pi, dll) || ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
        TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return Error(L"Could not queue theme DLL; the new child process was stopped.");
    }
    std::fwprintf(stdout, L"Started selected client (PID %lu) and queued theme DLL. Confirm appearance and hook status in phoenix-themes.log.\n", pi.dwProcessId);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 0;
}
