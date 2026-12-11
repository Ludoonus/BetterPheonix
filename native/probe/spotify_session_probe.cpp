// SPDX-License-Identifier: Apache-2.0
// SC-A Windows transport probe: enumerate Global System Media Transport
// Controls sessions, identify Spotify, and report the metadata, playback
// state, timeline and advertised controls a local player panel can rely on.
// Research output only: prints a report and exits; no plugin surface.
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Foundation.h>
#include <cstdio>

namespace {

const wchar_t* HResultStr(HRESULT hr) {
    static wchar_t buf[32];
    swprintf(buf, 32, L"0x%08X", static_cast<unsigned>(hr));
    return buf;
}

std::wstring W(const winrt::hstring& h) { return std::wstring(h.c_str(), h.size()); }

}  // namespace

int wmain() {
    winrt::init_apartment();
    auto mgr = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    auto sessions = mgr.GetSessions();
    unsigned total = 0;
    for (auto session : sessions) (void)session, ++total;
    std::printf("sessions: %u\n", total);
    unsigned index = 0;
    for (auto session : sessions) {
        const auto source = session.SourceAppUserModelId();
        std::wprintf(L"\n[%u] source: %ls\n", index++, W(source).c_str());
        try {
            auto playback = session.GetPlaybackInfo();
            std::printf("  playback status: %d  (0 closed,1 active,2 closed-active)\n",
                static_cast<int>(playback.PlaybackStatus()));
            const auto controls = playback.Controls();
            std::printf("  controls: play=%d pause=%d stop=%d next=%d prev=%d seek=%d shuffle=%d repeat=%d\n",
                controls.IsPlayEnabled(), controls.IsPauseEnabled(), controls.IsStopEnabled(),
                controls.IsNextEnabled(), controls.IsPreviousEnabled(),
                controls.IsPlaybackPositionEnabled(), controls.IsShuffleEnabled(), controls.IsRepeatEnabled());
            auto timeline = session.GetTimelineProperties();
            const double position = timeline.Position().count();
            const double seekPos = timeline.MinSeekTime().count();
            const double duration = timeline.EndTime().count();
            const double buffered = timeline.MaxSeekTime().count();
            std::printf("  timeline: position=%.0fms seek-pos=%.0fms duration=%.0fms buffered=%.0fms\n",
                position, seekPos, duration, buffered);
            winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionMediaProperties media =
                session.TryGetMediaPropertiesAsync().get();
            std::wprintf(L"  title: %ls\n", W(media.Title()).c_str());
            std::wprintf(L"  artist: %ls\n", W(media.Artist()).c_str());
            std::wprintf(L"  album: %ls\n", W(media.AlbumTitle()).c_str());
            std::wprintf(L"  album artist: %ls\n", W(media.AlbumArtist()).c_str());
        } catch (const winrt::hresult_error& e) {
            std::wprintf(L"  probe failed: %ls\n", W(e.message()).c_str());
        }
    }
    return 0;
}