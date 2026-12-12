// SPDX-License-Identifier: Apache-2.0
#include "../plugins/music.hpp"
#include "../plugins/compat/js_compat.hpp"
#include "../plugins/compat/player_frame_test.hpp"
#include <shobjidl.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.Streams.h>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace bp::music;
using namespace winrt::Windows;
namespace streams = Storage::Streams;
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
template<class F>
void until(F condition, const char* reason) {
    const auto deadline = GetTickCount64() + 7000;
    while (!condition()) {
        check(GetTickCount64() < deadline, reason);
        Sleep(40);
    }
}

void offline() {
    check(resolve({}, L"") == -1, "Empty list");
    check(resolve({L"OtherPlayer", L"SpotifyHelper.exe", L"Spotify.exe.video"}, L"") == -1, "Unrelated player selected");
    check(resolve({L"OtherPlayer", L"Spotify.exe"}, L"") == 1, "Desktop app missing");
    check(resolve({L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify"}, L"") == 0, "Packaged app missing");
    check(resolve({L"Spotify", L"Spotify.exe"}, L"") == -2, "Ambiguous player");
    check(resolve({L"Spotify", L"OtherPlayer"}, L"OtherPlayer") == 1, "Explicit player lost");
    check(resolve({L"Spotify"}, L"OtherPlayer") == -1, "Fallback after session loss");
    check(resolve({L"OtherPlayer", L"OtherPlayer"}, L"OtherPlayer") == -2, "Duplicate source");
    check(clockText(-3) == L"0:00" && clockText(90350) == L"1:30", "Track time");
    State s;
    s.capabilities = 1u << static_cast<unsigned>(Action::play);
    check(s.supports(s.transport()) && !s.supports(Action::next), "Capabilities");
    s.pending = true;
    check(!s.supports(Action::play), "Command overlap");
    s.duration = 60000; s.position = 59000; s.sampledMs = GetTickCount64() - 2000;
    check(s.elapsed() == 59000, "Paused clock");
    s.playing = true;
    check(s.elapsed() == 60000, "Time past end");
    std::puts("PASS music-selection no-fallback duplicate-rejection capabilities clock");
}

streams::InMemoryRandomAccessStream memory(const std::vector<uint8_t>& bytes) {
    streams::InMemoryRandomAccessStream stream;
    streams::DataWriter writer(stream);
    writer.WriteBytes(bytes);
    writer.StoreAsync().get();
    writer.DetachStream();
    stream.Seek(0);
    return stream;
}

void live(const std::filesystem::path& bundle) {
    using namespace Media::Playback;
    using Playback = MediaPlaybackState;
    const auto id = L"BetterPhoenix.Test.Playback." + std::to_wstring(GetCurrentProcessId());
    winrt::check_hresult(SetCurrentProcessExplicitAppUserModelID(id.c_str()));
    winrt::init_apartment();
    constexpr unsigned length = 16000 * 120;
    std::vector<uint8_t> wav(44 + length);
    auto put = [&](int offset, uint32_t data) { std::memcpy(wav.data()+offset, &data, 4); };
    std::memcpy(wav.data(), "RIFF", 4);
    put(4, length + 36);
    std::memcpy(&wav[8], "WAVEfmt ", 8);
    put(16, 16); put(20, 0x10001); put(24, 8000); put(28, 16000); put(32, 0x100002);
    std::memcpy(&wav[36], "data", 4); put(40, length);
    MediaPlayer fixture;
    fixture.IsMuted(true);
    MediaPlaybackItem item(Media::Core::MediaSource::CreateFromStream(memory(wav), L"audio/wav"));
    auto details = item.GetDisplayProperties();
    details.Type(Media::MediaPlaybackType::Music);
    details.MusicProperties().Title(L"BetterPhoenix silent test");
    details.MusicProperties().Artist(L"Local fixture");
    // A 2 x 2, 24-bit solid-color BMP. Keep the fixture entirely in memory.
    std::vector<uint8_t> bitmap(70);
    bitmap[0] = 'B'; bitmap[1] = 'M'; bitmap[2] = 70; bitmap[10] = 54; bitmap[14] = 40;
    bitmap[18] = 2; bitmap[22] = 2; bitmap[26] = 1; bitmap[28] = 24;
    for (int offset : {54, 57, 62, 65}) {
        bitmap[offset] = 31; bitmap[offset + 1] = 87; bitmap[offset + 2] = 242;
    }
    details.Thumbnail(streams::RandomAccessStreamReference::CreateFromStream(memory(bitmap)));
    item.ApplyDisplayProperties(details);
    fixture.Source(item);
    auto service = std::make_shared<Player>(nullptr);
    auto& provider = *service;
    provider.select(id);
    struct OwnedWindow {
        HWND handle = CreateWindowExW(WS_EX_TOOLWINDOW, L"Static", L"Native media test", WS_POPUP,
            -32000, -32000, 640, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ~OwnedWindow() { if (handle) DestroyWindow(handle); }
    } client;
    check(client.handle != nullptr, "Creating test window");
    ShowWindow(client.handle, SW_SHOWNOACTIVATE);
    const HWND window = client.handle;
    bp::compat::JsCompatRuntime runtime(window, {}, bundle);
    runtime.enableNativePanel();
    check(runtime.start() && runtime.hasLifecycle(), "Loading the original plugin");
    runtime.connectMedia(service, true);
    check(runtime.invokeLifecycle("start"), "Starting the original component");
    fixture.Play();
    auto actual = fixture.PlaybackSession();
    until([&]{ const auto s = provider.state(); return s.source == id && !s.pending && s.playing &&
        s.supports(Action::pause) && s.title == L"BetterPhoenix silent test" && s.artist == L"Local fixture"; }, "Missing test session or metadata");
    const auto playing = provider.state();
    check(playing.cover && (playing.cover->pixels[0] & 0xFFFFFF) == 0xf2571f, "Missing or incorrect cover");
    check(!provider.request(playing, Action::seek, -1), "Negative seek");
    runtime.tick();
    check(runtime.debugRun(R"JS(
        globalThis.nodes = (n = document.body) => [n, ...(n.childNodes || []).flatMap(nodes)];
        nodes().some(n => n.textContent === "BetterPhoenix silent test") &&
            nodes().some(n => n.textContent === "Local fixture") &&
            nodes().some(n => n.props?.src === "betterphoenix:media/cover")
    )JS") == "true", "Original component metadata and pause");
    check(bp::test::checkPlayerFrame(runtime, true), "Native cover, text, track and SVG pixels");
    const auto menu = bp::test::openMenu(runtime, window, 27, 26);
    check(menu != nullptr, "Album menu for the owned session");
    bp::test::chooseMenuItem(runtime, menu, 80, 58);
    RECT bounds{};
    check(IsWindow(menu) && GetClientRect(menu,&bounds) && bounds.right==240 && bounds.bottom==240,
          "Album cover viewer size");
    const auto dc = CreateCompatibleDC(nullptr);
    const auto screen = GetDC(nullptr);
    const auto captureBitmap = CreateCompatibleBitmap(screen,240,240);
    ReleaseDC(nullptr,screen);
    const auto previous = SelectObject(dc,captureBitmap);
    SendMessageW(menu,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    const auto color = GetPixel(dc,120,120);
    SelectObject(dc,previous);
    DeleteObject(captureBitmap);
    DeleteDC(dc);
    check(color == RGB(242,87,31), "Album cover viewer did not display the original session artwork");
    SendMessageW(menu,WM_KEYDOWN,VK_ESCAPE,0);
    runtime.tick();
    check(!IsWindow(menu), "Dismiss album cover");
    std::puts("PASS original album menu, artwork pixels and dismissal");
    check(bp::test::clickPanel(runtime, window, 160, 127), "Pause hit test");
    until([&]{ return actual.PlaybackState() == Playback::Paused && provider.state().supports(Action::play); }, "Pause readback");
    check(!provider.request(playing, Action::pause), "Stale action");
    runtime.tick();
    check(bp::test::clickPanel(runtime, window, 86, 80), "Native seek bar at 25 percent");
    runtime.tick(); runtime.tick();
    until([&]{ return actual.Position().count() / 10000 == 30000 && !provider.state().pending; }, "Seek readback");
    runtime.tick();
    check(bp::test::clickPanel(runtime, window, 160, 127), "Original play button");
    until([&]{ return actual.PlaybackState() == Playback::Playing && provider.state().playing; }, "Play readback");
    fixture.Close();
    until([&]{ return provider.state().source.empty() && provider.state().title.empty() && !provider.state().cover && !provider.state().capabilities; }, "Retired session still visible");
    runtime.tick();
    check(runtime.debugRun("nodes().every(n => n.id !== 'vc-spotify-player')") == "true", "Original player remained after retirement");
    check(!bp::test::panelFor(window), "Retired player still visible");
    check(runtime.invokeLifecycle("stop"), "Original plugin cleanup");
    check(runtime.debugRun("document.body.childNodes.length === 0 && document.head.childNodes.length === 0") == "true", "Leaked nodes or styles");
    std::puts("PASS music-live original-component owned-silent-session metadata cover pause seek play retirement cleanup pixels native-input");
}
}

int wmain(int argc, wchar_t** argv) {
    try {
        offline();
        if (argc == 3 && std::wstring(argv[1]) == L"--live") live(argv[2]);
        else if (argc != 1) return 2;
        return 0;
    } catch (const winrt::hresult_error& e) {
        std::fprintf(stderr, "Media API error 0x%08x\n", static_cast<unsigned>(e.code().value));
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); }
    return 1;
}
