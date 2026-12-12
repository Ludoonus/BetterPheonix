// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <string>

namespace phoenix_status {
// The reader expires a session after 5 s. Keep room for a missed write,
// but don't serialize all frame diagnostics on every watcher tick.
struct Heartbeat {
    static constexpr std::uint64_t intervalMs = 2000;

    bool due(std::uint64_t now, std::uint64_t generation, const std::string& phase, const std::string& message) const {
        return !sent_ || now - last_ >= intervalMs || generation != generation_ || phase != phase_ || message != message_;
    }
    void published(std::uint64_t now, std::uint64_t generation, const std::string& phase, const std::string& message) {
        sent_ = true;
        last_ = now;
        generation_ = generation;
        phase_ = phase;
        message_ = message;
    }
private:
    bool sent_ = false;
    std::uint64_t last_ = 0, generation_ = 0;
    std::string phase_, message_;
};
}
