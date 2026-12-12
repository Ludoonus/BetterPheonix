// SPDX-License-Identifier: Apache-2.0
#include "music.hpp"
#include "music_volume.hpp"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Media.Control.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace bp::music {
namespace {
namespace media = winrt::Windows::Media;
namespace control = media::Control;
using Session = control::GlobalSystemMediaTransportControlsSession;
using Manager = control::GlobalSystemMediaTransportControlsSessionManager;
using Status = control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
using Mode = media::MediaPlaybackAutoRepeatMode;
using Async = winrt::Windows::Foundation::AsyncStatus;
using namespace std::chrono_literals;

template<class Op>
auto result(const Op& op) {
    if (op.wait_for(1500ms) != Async::Completed) {
        op.Cancel();
        throw winrt::hresult_error(E_FAIL);
    }
    return op.GetResults();
}

std::shared_ptr<const Cover> artwork(const winrt::Windows::Storage::Streams::IRandomAccessStreamReference& file) {
    using namespace winrt::Windows::Graphics::Imaging;
    if (!file) return {};
    auto stream = result(file.OpenReadAsync());
    if (!stream || stream.Size() > 4 * 1024 * 1024) return {};
    auto decoder = result(BitmapDecoder::CreateAsync(stream));
    if (decoder.PixelWidth() > 4096 || decoder.PixelHeight() > 4096) return {};
    BitmapTransform scale;
    scale.ScaledWidth(Cover::size); scale.ScaledHeight(Cover::size);
    scale.InterpolationMode(BitmapInterpolationMode::Linear);
    auto data = result(decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore,
        scale, ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::DoNotColorManage));
    auto bytes = data.DetachPixelData();
    auto cover = std::make_shared<Cover>();
    if (bytes.size() != sizeof(cover->pixels)) return {};
    std::memcpy(cover->pixels.data(), bytes.data(), bytes.size());
    return cover;
}

struct Command { Action action; int64_t position; uint64_t revision; };
struct Queue {
    std::mutex lock;
    std::condition_variable wake;
    bool closing{}, list = true, update = true, metadata = true;
    std::wstring selected;
    std::optional<Command> command;
    State shown;
    auto signal(bool sessions, bool track, std::weak_ptr<Queue> weak) {
        return [weak, sessions, track](auto&&, auto&&) {
            if (auto queue = weak.lock()) {
                std::lock_guard guard(queue->lock);
                queue->list |= sessions;
                queue->metadata |= track;
                queue->update = true;
                queue->wake.notify_one();
            }
        };
    }
};

std::wstring label(const winrt::hstring& text) {
    std::wstring value(text.c_str(), std::min<size_t>(text.size(), 256));
    for (auto& ch : value) if (ch < L' ') ch = L' ';
    return value;
}

void playback(const Session& player, State& s) {
    s.capabilities &= 1u << static_cast<unsigned>(Action::volume);
    s.sampledMs = GetTickCount64();
    s.position = s.duration = 0;
    s.repeat = Repeat::unknown;
    s.shuffle = false;
    auto info = player.GetPlaybackInfo();
    if (!info) throw winrt::hresult_error(E_FAIL);
    const auto status = info.PlaybackStatus();
    s.playing = status == Status::Playing;
    const auto controls = info.Controls();
    if (!controls || status == Status::Closed) return;
    const auto allow = [&](Action a, bool enabled) {
        if (enabled) s.capabilities |= 1u << static_cast<unsigned>(a);
    };
    allow(Action::play, !s.playing && controls.IsPlayEnabled());
    allow(Action::pause, s.playing && controls.IsPauseEnabled());
    allow(Action::previous, controls.IsPreviousEnabled());
    allow(Action::next, controls.IsNextEnabled());
    if (auto shuffle = info.IsShuffleActive()) {
        s.shuffle = shuffle.Value();
        allow(Action::shuffle, controls.IsShuffleEnabled());
    }
    if (auto repeat = info.AutoRepeatMode()) {
        s.repeat = repeat.Value() == Mode::Track ? Repeat::track :
                   repeat.Value() == Mode::List ? Repeat::list : Repeat::off;
        allow(Action::repeat, controls.IsRepeatEnabled());
    }
    if (auto time = player.GetTimelineProperties()) {
        const auto end = time.EndTime().count();
        if (time.StartTime().count() == 0 && end > 0) {
            s.duration = end / 10000;
            s.position = std::clamp<int64_t>(time.Position().count() / 10000, 0, s.duration);
            if (s.playing && time.LastUpdatedTime().time_since_epoch().count() > 0) {
                const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(winrt::clock::now() - time.LastUpdatedTime()).count();
                if (age > 0 && age < s.duration) s.position = std::min(s.duration, s.position + age);
            }
            allow(Action::seek, s.duration > 0 && controls.IsPlaybackPositionEnabled());
        }
    }
}

bool send(const Session& session, const Command& command, const State& now) {
    if (!now.supports(command.action)) return false;
    switch (command.action) {
    case Action::volume: return false; // Handled by the app mixer.
    case Action::play: return result(session.TryPlayAsync());
    case Action::pause: return result(session.TryPauseAsync());
    case Action::previous: return result(session.TrySkipPreviousAsync());
    case Action::next: return result(session.TrySkipNextAsync());
    case Action::shuffle: return result(session.TryChangeShuffleActiveAsync(!now.shuffle));
    case Action::repeat:
        return result(session.TryChangeAutoRepeatModeAsync(now.repeat == Repeat::off ? Mode::List :
                      now.repeat == Repeat::list ? Mode::Track : Mode::None));
    case Action::seek: {
        if (command.position < 0 || command.position > now.duration) return false;
        const auto t = session.GetTimelineProperties();
        if (!t) return false;
        const auto ticks = command.position * 10000;
        if (ticks < t.MinSeekTime().count() || (t.MaxSeekTime().count() > 0 && ticks > t.MaxSeekTime().count())) return false;
        return result(session.TryChangePlaybackPositionAsync(ticks));
    }
    }
    return false;
}
} // namespace

bool isSpotify(const std::wstring& source) {
    if (source.find(L'\0') != std::wstring::npos) return false;
    return !_wcsicmp(source.c_str(), L"Spotify.exe") || !_wcsicmp(source.c_str(), L"Spotify") ||
           !_wcsicmp(source.c_str(), L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify");
}

int resolve(const std::vector<std::wstring>& sources, const std::wstring& selected) {
    int found = -1;
    for (size_t i = 0; i < sources.size(); ++i) {
        if (selected.empty() ? !isSpotify(sources[i]) : sources[i] != selected) continue;
        if (found >= 0) return -2;
        found = static_cast<int>(i);
    }
    return found;
}

std::wstring clockText(int64_t milliseconds) {
    const auto seconds = std::max<int64_t>(milliseconds, 0) / 1000;
    return std::to_wstring(seconds / 60) + (seconds % 60 < 10 ? L":0" : L":") + std::to_wstring(seconds % 60);
}

struct Player::Impl {
    HWND notify;
    std::shared_ptr<Queue> queue = std::make_shared<Queue>();
    std::thread worker;

    explicit Impl(HWND window) : notify(window), worker([this] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            try { monitor(); } catch (...) { unavailable(); }
            winrt::uninit_apartment();
        } catch (...) { unavailable(); }
    }) {}
    ~Impl() {
        {
            std::lock_guard guard(queue->lock);
            queue->closing = true;
            queue->wake.notify_one();
        }
        worker.join();
    }
    void publish(State s) {
        std::lock_guard guard(queue->lock);
        if (queue->closing || s.selected != queue->selected) return;
        s.revision = queue->shown.revision + 1;
        queue->shown = std::move(s);
        if (notify) PostMessageW(notify, changed, 0, 0);
    }
    void unavailable() {
        State s;
        { std::lock_guard guard(queue->lock); s.selected = queue->selected; }
        s.message = L"Windows media sessions are unavailable. Turn music off and on to retry.";
        publish(std::move(s));
    }
    bool superseded(const std::wstring& selected) const {
        std::lock_guard guard(queue->lock);
        return queue->closing || queue->selected != selected || queue->list;
    }
    void monitor() {
        auto manager = result(Manager::RequestAsync());
        if (!manager) throw winrt::hresult_error(E_FAIL);
        auto sessions = manager.SessionsChanged(winrt::auto_revoke, queue->signal(true, true, queue));
        Session player{nullptr};
        Session::PlaybackInfoChanged_revoker status;
        Session::TimelinePropertiesChanged_revoker timeline;
        Session::MediaPropertiesChanged_revoker properties;
        State current;
        std::wstring mixerId;
        for (;;) {
            std::unique_lock guard(queue->lock);
            queue->wake.wait(guard, [&] { return queue->closing || queue->update || queue->command.has_value(); });
            if (queue->closing) return;
            const bool scan = std::exchange(queue->list, false);
            bool metadata = std::exchange(queue->metadata, false);
            queue->update = false;
            const auto command = std::exchange(queue->command, std::nullopt);
            const auto selected = queue->selected;
            const auto displayed = queue->shown;
            guard.unlock();

            try {
                bool rebound = false;
                const bool mixerAction = command && command->action == Action::volume;
                if (scan || command) {
                    Session match{nullptr};
                    std::vector<Session> candidates;
                    std::vector<std::wstring> sources;
                    for (auto session : manager.GetSessions()) {
                        const auto raw = session.SourceAppUserModelId();
                        if (raw.empty()) continue;
                        const std::wstring id(raw.c_str(), raw.size());
                        sources.push_back(id);
                        candidates.push_back(session);
                    }
                    const int index = resolve(sources, selected);
                    if (index >= 0) match = candidates[index];
                    std::sort(sources.begin(), sources.end());
                    sources.erase(std::unique(sources.begin(), sources.end()), sources.end());
                    if (player != match || current.selected != selected) {
                        status.revoke(); timeline.revoke(); properties.revoke();
                        current = {};
                        player = match;
                        rebound = true;
                        if (player) {
                            current.source = player.SourceAppUserModelId().c_str();
                            status = player.PlaybackInfoChanged(winrt::auto_revoke, queue->signal(false, false, queue));
                            timeline = player.TimelinePropertiesChanged(winrt::auto_revoke, queue->signal(false, false, queue));
                            properties = player.MediaPropertiesChanged(winrt::auto_revoke, queue->signal(false, true, queue));
                            metadata = true;
                        }
                    }
                    current.selected = selected;
                    current.sources = std::move(sources);
                    if (scan || mixerAction || rebound) {
                        auto mixer = selected.empty() && index != -2 ? Mixer::find() : Mixer{};
                        bool declined = false;
                        if (mixerAction) {
                            declined = rebound || superseded(selected) || command->revision != displayed.revision ||
                                !mixer.set(mixerId, static_cast<int>(command->position));
                            mixer = Mixer::find();
                        }
                        mixerId = mixer.instance;
                        current.volume = mixer.value;
                        const auto bit = 1u << static_cast<unsigned>(Action::volume);
                        current.capabilities = (current.capabilities & ~bit) | (current.volume >= 0 ? bit : 0u);
                        if (declined) {
                            current.message = L"Spotify audio changed. Refresh and try again.";
                            publish(current);
                            continue;
                        }
                    }
                    if (!player) {
                        current.message = index == -2 ? L"Multiple sessions for this player. Close the extra sessions." :
                            selected.empty() ? L"No Spotify session. Start playback in Spotify or choose another player." :
                                               L"This player has stopped sharing its session.";
                        publish(current);
                        continue;
                    }
                }
                if (!player) continue;
                playback(player, current);
                if (command && !mixerAction) {
                    const bool stale = rebound || superseded(selected) || command->revision != displayed.revision || current.source != displayed.source ||
                        current.playing != displayed.playing || current.shuffle != displayed.shuffle ||
                        current.repeat != displayed.repeat || metadata;
                    if (stale) current.message = L"The player changed. Check the track and try again.";
                    else {
                        const bool accepted = send(player, *command, current);
                        current.message = accepted ? L"" : L"The player declined this action.";
                        playback(player, current);
                    }
                } else current.message.clear();
                if (metadata) {
                    current.title.clear(); current.artist.clear(); current.album.clear(); current.cover.reset();
                    try {
                        auto track = result(player.TryGetMediaPropertiesAsync());
                        if (!track) throw winrt::hresult_error(E_FAIL);
                        current.title = label(track.Title());
                        current.artist = label(track.Artist());
                        current.album = label(track.AlbumTitle());
                        if (superseded(selected)) continue;
                        try { current.cover = artwork(track.Thumbnail()); } catch (...) { current.cover.reset(); }
                    } catch (...) { current.message = L"Track details unavailable."; }
                }
                publish(current);
            } catch (...) {
                status.revoke(); timeline.revoke(); properties.revoke();
                player = nullptr;
                current = {};
                current.selected = selected;
                current.message = L"Player unavailable. Select a player again or refresh.";
                publish(current);
            }
        }
    }
};

Player::Player(HWND notify) : impl_(std::make_unique<Impl>(notify)) {}
Player::~Player() = default;

void Player::select(std::wstring source) {
    auto& q = *impl_->queue;
    std::lock_guard guard(q.lock);
    q.selected = std::move(source);
    // A selected source must publish a fresh snapshot before accepting actions.
    q.shown.pending = true;
    q.command.reset();
    q.list = q.update = q.metadata = true;
    q.wake.notify_one();
}

State Player::state() const {
    auto& q = *impl_->queue;
    std::lock_guard guard(q.lock);
    return q.shown;
}

bool Player::request(const State& displayed, Action action, int64_t seekMs) {
    auto& q = *impl_->queue;
    std::lock_guard guard(q.lock);
    if (action == Action::volume && (seekMs < 0 || seekMs > 100)) return false;
    if (displayed.revision != q.shown.revision || !q.shown.supports(action) ||
        (action == Action::seek && (seekMs < 0 || seekMs > q.shown.duration))) return false;
    q.command = Command{action, seekMs, displayed.revision};
    q.shown.pending = true;
    q.wake.notify_one();
    return true;
}
} // namespace bp::music
