// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bp::music {
constexpr UINT changed = WM_APP + 41;
enum class Action : unsigned { previous, play, pause, next, seek, shuffle, repeat, volume };
enum class Repeat { unknown, off, track, list };

struct Cover {
    static constexpr int size = 80;
    std::array<uint32_t, size * size> pixels{};

};

struct State {
    std::shared_ptr<const Cover> cover;
    std::vector<std::wstring> sources;
    std::wstring selected; // Empty selects the Spotify desktop app only.
    std::wstring source, title, artist, album, message;
    uint64_t revision{};
    bool playing{}, shuffle{}, pending{};
    Repeat repeat = Repeat::unknown;
    unsigned capabilities{};
    int volume = -1;
    uint64_t sampledMs{};
    int64_t elapsed() const {
        if (!playing || !sampledMs || position >= duration) return position;
        const auto delta = static_cast<int64_t>(GetTickCount64() - sampledMs);
        return delta >= duration - position ? duration : position + delta;
    }
    int64_t position{}, duration{}; // milliseconds
    bool supports(Action action) const {
        return !pending && (capabilities & (1u << static_cast<unsigned>(action)));
    }
    bool accepts(Action action, int64_t value) const {
        if (!supports(action)) return false;
        switch (action) {
        case Action::seek: return value >= 0 && value <= duration;
        case Action::volume: return value >= 0 && value <= 100;
        case Action::shuffle: return value == 0 || value == 1;
        case Action::repeat: return value >= 0 && value <= 2;
        default: return value == 0;
        }
    }
    Action transport() const { return playing ? Action::pause : Action::play; }
};

bool isSpotify(const std::wstring& source);
int resolve(const std::vector<std::wstring>& sources, const std::wstring& selected);
std::wstring clockText(int64_t milliseconds);

// Owned by the UI thread. The background apartment alone owns WinRT sessions.
// The manager gets a wakeup and reads a snapshot, never a player pointer.
class Player {
public:
    explicit Player(HWND notify);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    void select(std::wstring source);
    State state() const;
    bool request(const State& displayed, Action action, int64_t value = 0);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bp::music
