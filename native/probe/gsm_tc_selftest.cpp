// SPDX-License-Identifier: Apache-2.0
// Probe self-test: a MediaPlayer in this process activates a GSMTC session,
// proving the enumeration code path sees sessions at all.
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Media.Control.h>
#include <cstdio>
#include <thread>

namespace {
std::wstring W(const winrt::hstring& h) { return std::wstring(h.c_str(), h.size()); }
}  // namespace

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment();
    std::wstring path(argv[1]);
    for (auto& ch : path) if (ch == L'\\') ch = L'/';
    winrt::hstring uriStr((L"file:///" + path).c_str());
    winrt::Windows::Foundation::Uri uri{ uriStr };
    auto source = winrt::Windows::Media::Core::MediaSource::CreateFromUri(uri);
    auto player = winrt::Windows::Media::Playback::MediaPlayer();
    player.Source(source);
    player.Play();
    std::this_thread::sleep_for(std::chrono::seconds(15));
    auto mgr = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    auto sessions = mgr.GetSessions();
    unsigned total = 0;
    for (auto session : sessions) {
        ++total;
        std::wprintf(L"session: %ls\n", W(session.SourceAppUserModelId()).c_str());
    }
    std::printf("sessions: %u\n", total);
    player.Pause();
    return 0;
}