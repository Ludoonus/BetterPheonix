// SPDX-License-Identifier: Apache-2.0
//
// Emits the native Oneko engine's per-tick sprite cell and position for a
// fixed scenario, as JSON, so scripts/oneko-differential.mjs can compare it
// against the retained original oneko.js executed in a deterministic stub.
#include "oneko_engine.hpp"
#include <cmath>
#include <cstdio>

namespace {
struct Scenario {
    static constexpr int kTicks = 80;
    static constexpr int kWidth = 800;
    static constexpr int kHeight = 600;
    // Mouse script shared with the differential runner.
    int mouse(int t) const {
        if (t < 15) return 200;
        if (t < 30) return 600;
        if (t < 45) return 200;
        if (t < 60) return 600;
        return 400;
    }
    int mouse(int t, bool y) const {
        if (t < 15) return y ? 200 : 200;
        if (t < 30) return y ? 400 : 600;
        if (t < 45) return y ? 400 : 200;
        if (t < 60) return y ? 200 : 600;
        return y ? 300 : 400;
    }
};

// RNG shared with the differential runner: call counter k, formula
// floor(((k*37+11)%200) * n / 200), matching Math.random() =
// ((k*37+11)%200)/200 in the JS stub.
int rngDraw(int n, int& k) {
    const int v = (k * 37 + 11) % 200;
    k += 1;
    return static_cast<int>(std::floor(static_cast<double>(v) * n / 200.0));
}

oneko::SpriteCell cellFor(oneko::FrameKind kind, oneko::Direction direction,
                          oneko::IdleAnim scratch, int index) {
    if (kind == oneko::FrameKind::Walk) {
        const oneko::SpriteCell* set = oneko::spriteSet(direction);
        return set[index % oneko::spriteSetLength(direction)];
    }
    if (kind == oneko::FrameKind::Alert) return {-7, -3};
    if (kind == oneko::FrameKind::Tired) return {-3, -2};
    if (kind == oneko::FrameKind::Idle) return {-3, -3};
    if (kind == oneko::FrameKind::Sleeping) {
        static const oneko::SpriteCell sleeping[] = {{-2, 0}, {-2, -1}};
        return sleeping[index % 2];
    }
    switch (scratch) {
    case oneko::IdleAnim::ScratchSelf: {
        static const oneko::SpriteCell s[] = {{-5, 0}, {-6, 0}, {-7, 0}};
        return s[index % 3];
    }
    case oneko::IdleAnim::ScratchWallN: {
        static const oneko::SpriteCell s[] = {{0, 0}, {0, -1}};
        return s[index % 2];
    }
    case oneko::IdleAnim::ScratchWallS: {
        static const oneko::SpriteCell s[] = {{-7, -1}, {-6, -2}};
        return s[index % 2];
    }
    case oneko::IdleAnim::ScratchWallE: {
        static const oneko::SpriteCell s[] = {{-2, -2}, {-2, -3}};
        return s[index % 2];
    }
    case oneko::IdleAnim::ScratchWallW: {
        static const oneko::SpriteCell s[] = {{-4, 0}, {-4, -1}};
        return s[index % 2];
    }
    default:
        return {-3, -3};
    }
}
} // namespace

int main() {
    Scenario scenario;
    oneko::Engine engine;
    int k = 0;
    const oneko::RandomDraw rng = [&k](int n) { return rngDraw(n, k); };
    std::printf("[");
    for (int t = 0; t < Scenario::kTicks; ++t) {
        engine.mousePosX = scenario.mouse(t, false);
        engine.mousePosY = scenario.mouse(t, true);
        const oneko::Frame f = engine.frame(Scenario::kWidth, Scenario::kHeight, rng);
        const oneko::SpriteCell cell = cellFor(f.kind, f.direction, f.scratch, f.index);
        std::printf("%s{\"cell\":[%d,%d],\"x\":%.6f,\"y\":%.6f}", t ? "," : "", cell.x * 32, cell.y * 32, f.posX, f.posY);
    }
    std::printf("]\n");
    return 0;
}