// SPDX-License-Identifier: Apache-2.0
//
// Oneko engine parity tests against the pinned original oneko.js engine
// (adryd325, MIT, commit c4ee66353b11a44e4a5b7e914a81f8d33111555e).
// These checks compare the native engine's state machine, sprite sets,
// direction predicates, clamping and idle-transition timings against the
// original semantics transcribed in oneko_engine.hpp. Compilation and DLL
// loading alone are not parity; this is the behavioral gate.
#include "oneko_engine.hpp"
#include <cstdio>
#include <vector>

namespace {

int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) { std::printf("FAIL: %s\n", what); failures++; }
}

oneko::RandomDraw scripted(std::vector<int> sequence) {
    return [sequence, i = 0](int) mutable {
        return i < static_cast<int>(sequence.size()) ? sequence[i++] : 0;
    };
}

} // namespace

int main() {
    using namespace oneko;

    // 1. Sprite sets match the pinned original table verbatim.
    {
        static const SpriteCell original[] = {
            {-1, -2}, {-1, -3},   // N
            {0, -2}, {0, -3},     // NE
            {-3, 0}, {-3, -1},    // E
            {-5, -1}, {-5, -2},   // SE
            {-6, -3}, {-7, -2},   // S
            {-5, -3}, {-6, -1},   // SW
            {-4, -2}, {-4, -3},   // W
            {-1, 0}, {-1, -1},    // NW
        };
        bool ok = true;
        for (int d = 0; d < 8; ++d) {
            const SpriteCell* set = spriteSet(static_cast<Direction>(d));
            if (set[0].x != original[d * 2].x || set[0].y != original[d * 2].y ||
                set[1].x != original[d * 2 + 1].x || set[1].y != original[d * 2 + 1].y) ok = false;
        }
        check(ok, "sprite sets match the pinned original table");
    }

    // 2. Constants: original nekoSpeed is 10.
    check(Engine::nekoSpeed == 10, "nekoSpeed is 10");

    // 3. Direction predicates reproduce the original string concat for all
    //    eight octants (diff = neko - mouse; the sprite set named by the
    //    concatenated direction string is shown).
    {
        struct Case { double dx, dy; Direction expected; };
        const Case cases[] = {
            {0, 100, Direction::S},      // mouse below: diffY < 0 -> S
            {71, 71, Direction::SE},     // mouse down-right
            {100, 0, Direction::E},      // mouse right: diffX < 0 -> E
            {71, -71, Direction::NE},    // mouse up-right
            {0, -100, Direction::N},     // mouse above: diffY > 0 -> N
            {-71, -71, Direction::NW},   // mouse up-left
            {-100, 0, Direction::W},     // mouse left: diffX > 0 -> W
            {-71, 71, Direction::SW},    // mouse down-left
        };
        for (const auto& c : cases) {
            Engine e;
            e.nekoPosX = 200; e.nekoPosY = 200;
            e.mousePosX = 200 + c.dx; e.mousePosY = 200 + c.dy;
            const Frame f = e.frame(800, 600, scripted({}));
            check(f.kind == FrameKind::Walk && f.direction == c.expected, "direction octant");
        }
    }

    // 4. Movement heads toward the pointer and clamps to [16, viewport-16].
    {
        Engine e;
        e.nekoPosX = 300; e.nekoPosY = 300;
        e.mousePosX = 300; e.mousePosY = 400;
        const Frame f = e.frame(800, 600, scripted({}));
        check(f.posY > 300, "cat moves toward the pointer");
        Engine clamp;
        clamp.nekoPosX = 30; clamp.nekoPosY = 30;
        clamp.mousePosX = 700; clamp.mousePosY = 500;
        const Frame far = clamp.frame(800, 600, scripted({}));
        check(far.posX >= 16 && far.posX <= 784 && far.posY >= 16 && far.posY <= 584,
              "position clamps to viewport inset by 16");
    }

    // 5. Alert: after idle time exceeds 1, the next far-mouse frame shows the
    //    alert sprite and counts idleTime down from min(idleTime, 7).
    {
        Engine e;
        e.nekoPosX = 300; e.nekoPosY = 300;
        e.mousePosX = 500; e.mousePosY = 300;
        e.idleTime = 20;
        const Frame first = e.frame(800, 600, scripted({}));
        check(first.kind == FrameKind::Alert, "alert frame after idle");
        check(e.idleTime == 6, "idleTime counts down from min(20,7)=7");
        const Frame second = e.frame(800, 600, scripted({}));
        check(second.kind == FrameKind::Alert && e.idleTime == 5, "alert countdown continues");
    }

    // 6. Idle -> sleeping: with the RNG gate forced open, the first option
    //    (sleeping) runs tired for 8 frames, then sleeping frames, then
    //    resets after idleAnimationFrame > 192.
    {
        Engine e;
        e.nekoPosX = 100; e.nekoPosY = 100;
        e.mousePosX = 100; e.mousePosY = 100;
        e.idleTime = 11;
        int tired = 0, sleeping = 0, idle = 0;
        const oneko::RandomDraw rng = scripted({});
        for (int i = 0; i < 210; ++i) {
            const Frame f = e.frame(800, 600, rng);
            if (f.kind == FrameKind::Tired) tired++;
            else if (f.kind == FrameKind::Sleeping) sleeping++;
            else if (f.kind == FrameKind::Idle) idle++;
        }
        // One tired burst of 8 frames, then sleeping frames until the
        // >192 reset; the re-rolled cycle then starts mid-burst (frame 1),
        // giving 7 tired frames before the loop ends - exactly as the
        // original's pre-increment setSprite timing produces.
        check(tired == 15, "sleeping tired bursts match original timing");
        check(sleeping > 100, "sleeping frames dominate the cycle");
        check(idle == 0, "no idle frame inside the sleeping cycle");
    }

    // 7. Scratch self: second option, 3 frames per cycle, reset after >9.
    {
        Engine e;
        e.nekoPosX = 100; e.nekoPosY = 100;
        e.mousePosX = 100; e.mousePosY = 100;
        e.idleTime = 11;
        int scratch = 0;
        bool resetHappened = false;
        const oneko::RandomDraw rng = scripted({0, 1});
        for (int i = 0; i < 30; ++i) {
            const Frame f = e.frame(800, 600, rng);
            if (f.kind == FrameKind::Scratch && f.scratch == IdleAnim::ScratchSelf) scratch++;
            else if (i >= 10) resetHappened = true;  // after the 10-frame cycle
        }
        check(scratch == 10, "scratchSelf cycles 10 frames then resets");
        check(resetHappened, "scratchSelf leaves the scratch state");
    }

    // 8. Wall scratch availability: near the west edge the option list gains
    //    scratchWallW (index 2 of 3).
    {
        Engine e;
        e.nekoPosX = 10; e.nekoPosY = 100;
        e.mousePosX = 10; e.mousePosY = 100;
        e.idleTime = 11;
        const Frame f = e.frame(800, 600, scripted({0, 2}));
        check(f.kind == FrameKind::Scratch && f.scratch == IdleAnim::ScratchWallW,
              "west-edge wall scratch is selectable");
    }

    // 9. Near-pointer frames never move the cat (idle path).
    {
        Engine e;
        e.nekoPosX = 200; e.nekoPosY = 200;
        e.mousePosX = 210; e.mousePosY = 200;  // distance 10 < 48
        const Frame f = e.frame(800, 600, scripted({}));
        check(f.kind == FrameKind::Idle && f.posX == 200 && f.posY == 200,
              "near pointer idles in place");
    }

    if (failures == 0) { std::printf("PASS\n"); return 0; }
    std::printf("%d failure(s)\n", failures);
    return 1;
}