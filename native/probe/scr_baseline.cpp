// SCR-01 baseline capture: record native Spotify presence behavior with the
// SpotifyCrack plugin disabled. Observables only -- no behavior is inferred
// from the Electron implementation. Writes a JSON receipt under the
// workspace .local/scr/ directory.
//
// Usage: scr_baseline.exe <workspace> [samples] [interval-ms]
#include <windows.h>
#include <string>
#include <fstream>
#include <sstream>
#include <cstdio>

static std::wstring spotifyWindowTitle() {
    struct Enum {
        std::wstring* out;
        static BOOL CALLBACK proc(HWND hwnd, LPARAM lp) {
            auto* self = reinterpret_cast<Enum*>(lp);
            if (!IsWindowVisible(hwnd)) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            wchar_t exe[512]{};
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (h) {
                DWORD len = static_cast<DWORD>(std::size(exe));
                QueryFullProcessImageNameW(h, 0, exe, &len);
                CloseHandle(h);
                std::wstring name = exe;
                for (auto& c : name) if (c == L'/') c = L'\\';
                if (name.size() >= 11) {
                    std::wstring tail = name.substr(name.size() - 11);
                    for (auto& c : tail) c = static_cast<wchar_t>(towlower(c));
                    if (tail == L"spotify.exe") {
                        wchar_t title[512]{};
                        if (GetWindowTextW(hwnd, title, 512) > 0 && title[0]) {
                            *self->out = title;
                            return FALSE;
                        }
                    }
                }
            }
            return TRUE;
        }
    };
    std::wstring out;
    Enum e{&out};
    EnumWindows(Enum::proc, reinterpret_cast<LPARAM>(&e));
    return out;
}

static std::wstring jsonEscape(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') { out += L'\\'; out += c; }
        else out += c;
    }
    return out;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { std::printf("usage: scr_baseline.exe <workspace> [samples] [interval-ms]\n"); return 2; }
    const int samples = argc > 2 ? _wtoi(argv[2]) : 6;
    const int intervalMs = argc > 3 ? _wtoi(argv[3]) : 5000;
    std::wostringstream json;
    json << L"{\n  \"gate\": \"SCR-01\",\n  \"plugin\": \"spotify-crack-js\",\n  \"pluginState\": \"disabled\",\n  \"samples\": [\n";
    for (int i = 0; i < samples; ++i) {
        const std::wstring title = spotifyWindowTitle();
        json << L"    {\"t_ms\": " << (i * intervalMs)
             << L", \"spotify_title\": " << (title.empty() ? L"null" : L"\"" + jsonEscape(title) + L"\"")
             << L"}";
        if (i + 1 < samples) json << L",";
        json << L"\n";
        if (i + 1 < samples) Sleep(static_cast<UINT>(intervalMs));
    }
    json << L"  ]\n}\n";
    const std::wstring dir = std::wstring(argv[1]) + L"\\.local\\scr";
    CreateDirectoryW(argv[1], nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring text = json.str();
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), bytes, nullptr, nullptr);
    std::string pathA(static_cast<size_t>(dir.size()), '\0');
    WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), static_cast<int>(dir.size()), pathA.data(), static_cast<int>(pathA.size()), nullptr, nullptr);
    std::ofstream file(pathA + "\\baseline.json", std::ios::binary);
    file << utf8;
    std::printf("SCR-01 baseline written: %ls\n", (dir + L"\\baseline.json").c_str());
    return 0;
}