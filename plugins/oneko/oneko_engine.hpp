// SPDX-License-Identifier: Apache-2.0 (host glue) / MIT (engine below)
//
// Oneko engine, transcribed from the pinned original source:
//   https://github.com/adryd325/oneko.js/blob/c4ee66353b11a44e4a5b7e914a81f8d33111555e/oneko.js
//   License: MIT (see assets/oneko-LICENSE.txt), author adryd325.
//
// This header is the pure state machine only - no Win32, no GDI. The plugin
// DLL (oneko.cpp) and the parity tests (oneko_parity_tests.cpp) both include
// it, so the tested logic is the shipped logic. Every constant, threshold,
// sprite-set entry and state transition mirrors the original file 1:1; the
// only adaptations are the ones docs/research/PRIORITY_PLUGINS.md requires:
// the pointer is sampled from the client window instead of DOM mousemove
// (coordinates freeze while the pointer is outside, like the original's
// missing mousemove events), the viewport is the client rectangle, and
// reduced-motion is honored via the system animation setting instead of the
// Vencord wrapper's forced animation.
#pragma once

#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace oneko {

// Sprite-sheet coordinates in 32px cells, exactly as spriteSets in oneko.js.
// background-position is (x * 32, y * 32); the native adapter draws the cell
// at (-x * 32, -y * 32) from the 256x128 sheet.
struct SpriteCell { int x; int y; };

enum class Direction { N, NE, E, SE, S, SW, W, NW, COUNT };
enum class IdleAnim { None, Sleeping, ScratchSelf, ScratchWallN, ScratchWallS, ScratchWallE, ScratchWallW };

// spriteSets from the original engine, verbatim.
inline const SpriteCell* spriteSet(Direction d) {
    static const SpriteCell N[]  = {{-1, -2}, {-1, -3}};
    static const SpriteCell NE[] = {{0, -2}, {0, -3}};
    static const SpriteCell E[]  = {{-3, 0}, {-3, -1}};
    static const SpriteCell SE[] = {{-5, -1}, {-5, -2}};
    static const SpriteCell S[]  = {{-6, -3}, {-7, -2}};
    static const SpriteCell SW[] = {{-5, -3}, {-6, -1}};
    static const SpriteCell W[]  = {{-4, -2}, {-4, -3}};
    static const SpriteCell NW[] = {{-1, 0}, {-1, -1}};
    static const SpriteCell* sets[] = {N, NE, E, SE, S, SW, W, NW};
    return sets[static_cast<int>(d)];
}
inline int spriteSetLength(Direction d) {
    static const int lens[] = {2, 2, 2, 2, 2, 2, 2, 2};
    return lens[static_cast<int>(d)];
}

enum class FrameKind { Walk, Idle, Alert, Tired, Sleeping, Scratch };

struct Frame {
    FrameKind kind = FrameKind::Idle;
    Direction direction = Direction::N;  // valid for Walk
    IdleAnim scratch = IdleAnim::None;   // valid for Scratch
    int index = 0;                       // frame index within the set
    double posX = 0;
    double posY = 0;
};

// Deterministic random draws mirroring Math.floor(Math.random() * n).
using RandomDraw = std::function<int(int)>;

struct Engine {
    // Original initial state (oneko.js lines 12-23).
    double nekoPosX = 32;
    double nekoPosY = 32;
    double mousePosX = 0;
    double mousePosY = 0;
    int frameCount = 0;
    int idleTime = 0;
    IdleAnim idleAnimation = IdleAnim::None;
    int idleAnimationFrame = 0;
    // What the original setSprite() last drew (pre-increment index), so the
    // adapter renders exactly the frame the original would show.
    FrameKind drawnKind = FrameKind::Idle;
    int drawnIndex = 0;
    static constexpr double nekoSpeed = 10;

    // resetIdleAnimation()
    void resetIdleAnimation() { idleAnimation = IdleAnim::None; idleAnimationFrame = 0; }

    // idle() - original lines 143-197. viewportWidth/Height stand in for
    // window.innerWidth/innerHeight.
    void idle(int viewportWidth, int viewportHeight, const RandomDraw& random) {
        idleTime += 1;

        // every ~ 20 seconds
        if (idleTime > 10 && random(200) == 0 && idleAnimation == IdleAnim::None) {
            std::string avalibleIdleAnimations = "sleeping,scratchSelf";
            if (nekoPosX < 32) avalibleIdleAnimations += ",scratchWallW";
            if (nekoPosY < 32) avalibleIdleAnimations += ",scratchWallN";
            if (nekoPosX > viewportWidth - 32) avalibleIdleAnimations += ",scratchWallE";
            if (nekoPosY > viewportHeight - 32) avalibleIdleAnimations += ",scratchWallS";
            // Split on commas and pick like the original array indexing.
            std::vector<std::string> options;
            std::string current;
            for (char c : avalibleIdleAnimations) {
                if (c == ',') { options.push_back(current); current.clear(); }
                else current += c;
            }
            options.push_back(current);
            const int pick = random(static_cast<int>(options.size()));
            const std::string& name = options[pick];
            if (name == "sleeping") idleAnimation = IdleAnim::Sleeping;
            else if (name == "scratchSelf") idleAnimation = IdleAnim::ScratchSelf;
            else if (name == "scratchWallN") idleAnimation = IdleAnim::ScratchWallN;
            else if (name == "scratchWallS") idleAnimation = IdleAnim::ScratchWallS;
            else if (name == "scratchWallE") idleAnimation = IdleAnim::ScratchWallE;
            else if (name == "scratchWallW") idleAnimation = IdleAnim::ScratchWallW;
        }

        switch (idleAnimation) {
        case IdleAnim::Sleeping:
            if (idleAnimationFrame < 8) {
                drawnKind = FrameKind::Tired; drawnIndex = 0;  // setSprite("tired", 0);
                break;
            }
            drawnKind = FrameKind::Sleeping;
            drawnIndex = idleAnimationFrame / 4;  // setSprite("sleeping", floor(i/4))
            if (idleAnimationFrame > 192) resetIdleAnimation();
            break;
        case IdleAnim::ScratchWallN:
        case IdleAnim::ScratchWallS:
        case IdleAnim::ScratchWallE:
        case IdleAnim::ScratchWallW:
        case IdleAnim::ScratchSelf:
            drawnKind = FrameKind::Scratch;  // setSprite(idleAnimation, i)
            drawnIndex = idleAnimationFrame;
            if (idleAnimationFrame > 9) resetIdleAnimation();
            break;
        default:
            drawnKind = FrameKind::Idle; drawnIndex = 0;  // setSprite("idle", 0); return;
            return;
        }
        idleAnimationFrame += 1;
    }

    // frame() - original lines 199-236. Returns the sprite to show and the
    // updated neko position; the adapter applies both.
    Frame frame(int viewportWidth, int viewportHeight, const RandomDraw& random) {
        frameCount += 1;
        const double diffX = nekoPosX - mousePosX;
        const double diffY = nekoPosY - mousePosY;
        const double distance = std::sqrt(diffX * diffX + diffY * diffY);

        Frame out;
        out.posX = nekoPosX;
        out.posY = nekoPosY;

        if (distance < nekoSpeed || distance < 48) {
            idle(viewportWidth, viewportHeight, random);
            out.kind = drawnKind;
            out.index = drawnIndex;
            out.scratch = idleAnimation;
            return out;
        }

        idleAnimation = IdleAnim::None;
        idleAnimationFrame = 0;

        if (idleTime > 1) {
            // setSprite("alert", 0); count down after being alerted
            drawnKind = FrameKind::Alert;
            drawnIndex = 0;
            out.kind = FrameKind::Alert;
            out.index = 0;
            idleTime = idleTime < 7 ? idleTime : 7;
            idleTime -= 1;
            return out;
        }

        // Direction from the same predicates as the original string concat.
        std::string direction;
        direction += (diffY / distance > 0.5) ? "N" : "";
        direction += (diffY / distance < -0.5) ? "S" : "";
        direction += (diffX / distance > 0.5) ? "W" : "";
        direction += (diffX / distance < -0.5) ? "E" : "";
        Direction d = Direction::N;
        if (direction == "N") d = Direction::N;
        else if (direction == "NE") d = Direction::NE;
        else if (direction == "E") d = Direction::E;
        else if (direction == "SE") d = Direction::SE;
        else if (direction == "S") d = Direction::S;
        else if (direction == "SW") d = Direction::SW;
        else if (direction == "W") d = Direction::W;
        else if (direction == "NW") d = Direction::NW;
        out.kind = FrameKind::Walk;
        out.direction = d;
        out.index = frameCount;  // setSprite(direction, frameCount)
        drawnKind = FrameKind::Walk;
        drawnIndex = frameCount;

        nekoPosX -= (diffX / distance) * nekoSpeed;
        nekoPosY -= (diffY / distance) * nekoSpeed;

        nekoPosX = nekoPosX < 16 ? 16 : nekoPosX;
        const double maxX = static_cast<double>(viewportWidth) - 16;
        nekoPosX = nekoPosX > maxX ? maxX : nekoPosX;
        nekoPosY = nekoPosY < 16 ? 16 : nekoPosY;
        const double maxY = static_cast<double>(viewportHeight) - 16;
        nekoPosY = nekoPosY > maxY ? maxY : nekoPosY;

        out.posX = nekoPosX;
        out.posY = nekoPosY;
        return out;
    }
};

} // namespace oneko