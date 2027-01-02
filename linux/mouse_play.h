#pragma once
// The "little mouse" pointer and the game the cat plays with it. Platform-free, like src/: the app feeds in the
// pointer and what the cat is doing, and gets back the mouse's pose plus requests for the cat (swat, hold, let go).

#include "../src/canvas2d.h"
#include "../src/cat_controller.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace catlinux {

// Style id stored in the preferences; the shared styles in src/laser.h use 0..4.
inline constexpr int kMouseCursorStyle = 10;

// How much of its back the cat shows for a yaw: 0 = not at all, 1 = it faces up the screen. Spins and rolls do not count.
inline double catAway(double yaw, std::string_view state) {
    if (state != "walk" && state != "run" && state != "idle" && state.substr(0, 3) != "paw" && state != "meow") return 0.0;
    double u = std::clamp((-std::cos(yaw) - 0.1) / 0.65, 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

// Seen from behind, the cat's body rises over the spot in front of its paws and covers the pointer. Drawing the cat
// this much lower keeps the pointer just ahead of its ears. Measured from the rendered silhouettes. `distance` is the
// follow distance (1 = default): a cat that stays further back anyway needs less of it.
inline double catDropFor(double away, double catScale, double distance) {
    double further = (distance - 1.0) * cat::kBaseDistance * cat::CatController::DV * catScale;
    return away * std::max(0.0, 80.0 * catScale + 14.0 - further);
}

// How much further off than usual the cat may sit so that a swat still looks like a hit, in the cat's own units.
inline constexpr double kReachSlack = 12.0;

enum class MouseMood { Calm, Alert, Hit, Caught, Escaping, Friends, Asleep };

struct MousePose {
    static constexpr double REST_HEADING = -2.2; // up and to the left, like an ordinary arrow
    double heading = REST_HEADING; // direction the nose points to, radians, 0 = right, screen Y down
    double gait = 0.0;        // leg cycle
    double run = 0.0;         // 0 = standing, 1 = running
    double squash = 0.0;      // 0..1, flattened by a paw
    double crawl = 0.0;       // DIPs the mouse pokes out from under the paws while it is held
    double time = 0.0;        // seconds, drives tail, breathing and effects
    double moodTime = 0.0;    // seconds since the mood started
    MouseMood mood = MouseMood::Calm;
};

class MousePlay {
public:
    enum class Action { Nothing, SwatLeft, SwatRight, Hold, LetGo };

    struct Input {
        double x = 0, y = 0;       // pointer, DIPs
        double catX = 0, catY = 0; // cat's ground position, DIPs
        double catScale = 1.0;
        std::string_view catState; // CatController's state name
        double away = 0.0;         // 1 = out of paw's reach: the cat shows its back (mouse further up the screen) or is too far off
        bool play = true;          // false: the cat only follows (game switched off, or the user is reading / typing)
    };

    const MousePose& pose() const { return pose_; }
    bool holding() const { return holding_; }

    // Something else needs the cat or the pointer. Returns true when the caller must make the cat let go.
    bool cancel() {
        bool was = holding_;
        holding_ = false;
        swats_ = 0;
        armed_ = false;
        setMood(MouseMood::Calm);
        return was;
    }

    void reset() {
        cancel();
        inited_ = false;
        vx_ = vy_ = swing_ = swingV_ = turn_ = 0.0;
        hitIn_ = swatCooldown_ = holdCooldown_ = 0.0;
        pose_ = {};
    }

    // A click: the cat's paw lands on the mouse a moment later, or just scares it when it is out of reach.
    void onClick() {
        if (holding_) return;
        if (!near_ || away_ > 0.3) setMood(MouseMood::Alert);
        else hitIn_ = kPawTravel;
    }


    Action update(const Input& in, double dt) {
        dt = std::clamp(dt, 0.001, 0.05);
        pose_.time += dt;
        away_ = in.away;
        near_ = std::hypot(in.x - in.catX, in.y - in.catY) < kNear * std::max(0.5, in.catScale);
        pose_.moodTime += dt;
        holdCooldown_ = std::max(0.0, holdCooldown_ - dt);
        swatCooldown_ = std::max(0.0, swatCooldown_ - dt);
        if (!inited_) {
            inited_ = true;
            lastX_ = in.x; lastY_ = in.y;
            stillX_ = in.x; stillY_ = in.y;
        }
        move(in, dt);

        if (hitIn_ > 0.0 && (hitIn_ -= dt) <= 0.0) {
            hitIn_ = 0.0;
            pose_.squash = 1.0;
            if (!holding_) setMood(MouseMood::Hit);
        }
        double squashTo = holding_ ? 0.45 : 0.0;
        pose_.squash += (squashTo - pose_.squash) * (1.0 - std::exp(-dt / 0.13));
        if (std::fabs(pose_.squash - squashTo) < 0.01) pose_.squash = squashTo;

        Action a = decide(in);
        ageMood(in);
        return a;
    }

    // Needs a fresh frame soon (used for pacing and to skip identical repaints).
    bool lively() const {
        return pose_.run > 0.02 || swing_ != 0.0 || turn_ != 0.0 || pose_.crawl > 0.0 || pose_.squash > 0.0 || hitIn_ > 0.0 ||
               (pose_.mood != MouseMood::Calm && pose_.mood != MouseMood::Asleep);
    }

    // While the mouse is calm only the tail moves, so a few pictures per second are enough.
    long frameKey() const {
        double hz = lively() ? 60.0 : pose_.mood == MouseMood::Asleep ? 4.0 : 10.0;
        return std::lround(pose_.time * hz) * 2 + (lively() ? 1 : 0);
    }

private:
    static constexpr double kPawTravel = 0.17; // CatClips: a swat lands at 40% of 0.42 s
    static constexpr double kHoldSeconds = 2.8;
    static constexpr double kNear = 95.0;

    void setMood(MouseMood m) {
        if (pose_.mood == m && m != MouseMood::Hit) return;
        pose_.mood = m;
        pose_.moodTime = 0.0;
    }

    void move(const Input& in, double dt) {
        double dx = in.x - lastX_, dy = in.y - lastY_, step = std::hypot(dx, dy);
        lastX_ = in.x; lastY_ = in.y;
        double f = 1.0 - std::exp(-dt / 0.05);
        vx_ += (dx / dt - vx_) * f;
        vy_ += (dy / dt - vy_) * f;
        double speed = std::hypot(vx_, vy_);
        pose_.run += (std::min(1.0, speed / 220.0) - pose_.run) * (1.0 - std::exp(-dt / 0.07));
        if (pose_.run < 0.01) pose_.run = 0.0;
        pose_.gait = std::fmod(pose_.gait + std::min(step, 40.0) / 26.0, 1.0);
        // The direction stays put, so that it handles like an arrow; only the body swings back a little under way.
        double to = holding_ || speed < 40.0 ? 0.0 : 0.26 * std::tanh(vx_ / 900.0) - 0.13 * std::tanh(vy_ / 900.0);
        constexpr double om = 17.0, ze = 0.8;
        int sub = std::max(1, static_cast<int>(std::ceil(dt / 0.008)));
        for (int i = 0; i < sub; ++i) {
            swingV_ += (om * om * (to - swing_) - 2.0 * ze * om * swingV_) * dt / sub;
            swing_ += swingV_ * dt / sub;
        }
        // Held down, it faces away from the cat and tries to crawl out from under the paws.
        double f2 = 1.0 - std::exp(-dt / 0.07);
        turn_ += ((holding_ ? holdTurn_ : 0.0) - turn_) * f2;
        pose_.crawl += ((holding_ ? 2.0 + 16.0 * in.catScale : 0.0) - pose_.crawl) * f2;
        if (!holding_ && std::fabs(turn_) < 0.01) turn_ = 0.0;
        if (!holding_ && pose_.crawl < 0.1) pose_.crawl = 0.0;
        if (to == 0.0 && std::fabs(swing_) < 0.004 && std::fabs(swingV_) < 0.04) swing_ = swingV_ = 0.0;
        pose_.heading = MousePose::REST_HEADING + swing_ + turn_;
        if (std::hypot(in.x - stillX_, in.y - stillY_) > 6.0) {
            travelled_ += std::hypot(in.x - stillX_, in.y - stillY_);
            stillX_ = in.x; stillY_ = in.y;
            still_ = 0.0;
            if (travelled_ > 60.0) armed_ = true;
        } else {
            still_ += dt;
        }
    }

    Action decide(const Input& in) {
        if (holding_) {
            bool fled = std::hypot(in.x - holdX_, in.y - holdY_) > 26.0;
            if (!fled && in.play && pose_.moodTime < kHoldSeconds) return Action::Nothing;
            holding_ = false;
            swats_ = 0;
            travelled_ = 0.0;
            armed_ = fled; // it got away: the chase goes on
            holdCooldown_ = fled ? 1.5 : 20.0;
            swatCooldown_ = fled ? 0.4 : 6.0;
            setMood(fled ? MouseMood::Escaping : in.play ? MouseMood::Friends : MouseMood::Calm);
            return Action::LetGo;
        }
        bool ready = in.catState == "idle" || in.catState == "sit";
        if (!in.play || !armed_ || !near_ || !ready || hitIn_ > 0.0) return Action::Nothing;
        if (swats_ == 0 && (still_ < 0.35 || swatCooldown_ > 0.0 || in.away > 0.1)) return Action::Nothing;
        if (swats_ > 0 && still_ < 0.2) { // ran off between two swats
            swats_ = 0;
            swatCooldown_ = 0.4;
            setMood(MouseMood::Escaping);
            return Action::Nothing;
        }
        if (swats_ > 0 && pose_.moodTime < 0.55) return Action::Nothing;
        if (swats_ < 2) {
            hitIn_ = kPawTravel;
            return swats_++ == 0 ? Action::SwatLeft : Action::SwatRight;
        }
        swats_ = 0;
        travelled_ = 0.0;
        armed_ = false;
        swatCooldown_ = 6.0;
        if (holdCooldown_ > 0.0) return Action::Nothing;
        holding_ = true;
        holdX_ = in.x; holdY_ = in.y;
        holdTurn_ = std::remainder(std::atan2(in.y - in.catY, in.x - in.catX) - MousePose::REST_HEADING, cat::TAU);
        setMood(MouseMood::Caught);
        return Action::Hold;
    }

    void ageMood(const Input& in) {
        bool sleeping = in.catState == "sleep";
        switch (pose_.mood) {
            case MouseMood::Hit: if (pose_.moodTime > 0.8) setMood(MouseMood::Calm); break;
            case MouseMood::Escaping: if (pose_.moodTime > 1.5) setMood(MouseMood::Calm); break;
            case MouseMood::Friends: if (pose_.moodTime > 2.4) setMood(MouseMood::Calm); break;
            case MouseMood::Alert: if (in.catState != "pounceWiggle" && pose_.moodTime > 0.9) setMood(MouseMood::Calm); break;
            case MouseMood::Asleep: if (!sleeping || pose_.run > 0.0) setMood(MouseMood::Calm); break;
            case MouseMood::Calm:
                if (in.catState == "pounceWiggle") setMood(MouseMood::Alert);
                else if (sleeping && still_ > 1.0) setMood(MouseMood::Asleep);
                break;
            case MouseMood::Caught: break;
        }
    }

    MousePose pose_;
    bool inited_ = false, armed_ = false, holding_ = false;
    int swats_ = 0;
    double lastX_ = 0, lastY_ = 0, vx_ = 0, vy_ = 0;
    double stillX_ = 0, stillY_ = 0, still_ = 0, travelled_ = 0;
    double holdX_ = 0, holdY_ = 0;
    double swing_ = 0, swingV_ = 0, turn_ = 0, holdTurn_ = 0;
    double away_ = 0;
    bool near_ = false; // within the cat's reach
    double hitIn_ = 0, swatCooldown_ = 0, holdCooldown_ = 0;
};

// Flat-sticker mouse seen from above. The nose tip sits exactly on the hotspot (ox, oy) whenever the pointer moves,
// so pointing stays precise; the body trails behind it.
class MouseSprite {
public:
    static constexpr double CANVAS = 104.0; // DIPs, hotspot in the middle

    static void draw(cat::Canvas2D& c, double ox, double oy, double s, const MousePose& p) {
        c.save();
        c.translate(ox, oy);
        c.scale(s, s);
        c.save();
        double shiver = (p.mood == MouseMood::Alert || p.mood == MouseMood::Escaping) ? 0.05 * std::sin(p.time * 60.0)
                        : p.mood == MouseMood::Caught ? 0.10 * std::sin(p.time * 15.0) : 0.0;
        c.rotate(p.heading + shiver);
        c.translate(p.crawl, 0.0);
        c.scale(1.0 - 0.10 * p.squash, 1.0 + 0.32 * p.squash);
        body(c, p, 1.5); // white sticker rim
        body(c, p, 0.0);
        face(c, p);
        c.restore();
        effects(c, p);
        c.restore();
    }

private:
    using RGBA = cat::RGBA;

    static void blob(cat::Canvas2D& c, double x, double y, double rx, double ry, double rot = 0.0) {
        c.beginPath();
        c.ellipse(x, y, rx, ry, rot, 0.0, cat::TAU);
        c.fill();
    }

    static void body(cat::Canvas2D& c, const MousePose& p, double rim) {
        const bool white = rim > 0.0;
        const RGBA fur = RGBA::fromHex(white ? 0xFFFFFF : 0x9AA1AE);
        const RGBA pink = RGBA::fromHex(white ? 0xFFFFFF : 0xF2A0B2);
        const bool asleep = p.mood == MouseMood::Asleep;

        // Tail: whips while running, sways at rest, curls round the body when asleep
        double w = p.run * 3.6 * std::sin(p.gait * cat::TAU) + (1.0 - p.run) * 2.4 * std::sin(p.time * 2.1);
        if (p.mood == MouseMood::Caught) w = 3.5 * std::sin(p.time * 13.0);
        c.setStrokeStyle(pink);
        c.setLineWidth(1.7 + rim * 2.0);
        c.beginPath();
        c.moveTo(-19.0, 0.0);
        if (asleep) c.bezierCurveTo(-28.0, 2.0, -25.0, 11.5, -13.0, 10.0);
        else c.bezierCurveTo(-24.0, w, -28.0, -w * 1.3, -34.0, w * 0.9);
        c.stroke();

        // Feet
        c.setFillStyle(pink);
        for (int i = 0; i < 4; ++i) {
            double side = i % 2 ? 1.0 : -1.0, bx = i < 2 ? -8.5 : -16.5;
            double phase = p.gait * cat::TAU + ((i == 0 || i == 3) ? 0.0 : cat::PI);
            double reach = p.run * 2.6 * std::sin(phase);
            double spread = 6.0;
            if (p.mood == MouseMood::Caught) { // paddling with its legs spread
                reach = 1.8 * std::sin(p.time * 19.0 + i * 1.7);
                spread = 7.4;
            }
            blob(c, bx + reach, side * spread, 2.1 + rim, 1.5 + rim);
        }

        double breath = asleep ? 0.35 * std::sin(p.time * 2.2) : 0.0;
        c.setFillStyle(fur);
        blob(c, -13.5, 0.0, 8.3 + rim, 6.2 + breath + rim);
        // Head: a soft wedge ending in the nose
        c.beginPath();
        c.moveTo(0.4 + rim, 0.0);
        c.bezierCurveTo(-1.5, -3.2 - rim, -5.0, -5.4 - rim, -9.5, -5.2 - rim);
        c.lineTo(-9.5, 5.2 + rim);
        c.bezierCurveTo(-5.0, 5.4 + rim, -1.5, 3.2 + rim, 0.4 + rim, 0.0);
        c.closePath();
        c.fill();
        // Ears, folded back a little when it runs for its life
        double back = p.mood == MouseMood::Escaping ? 1.6 : 0.0;
        for (double side : {-1.0, 1.0}) {
            c.setFillStyle(fur);
            blob(c, -9.0 - back, side * 5.4, 3.5 + rim, 3.3 + rim);
            if (!white) {
                c.setFillStyle(pink);
                blob(c, -8.8 - back, side * 5.5, 2.1, 2.0);
            }
        }
        c.setFillStyle(pink);
        blob(c, 0.0, 0.0, 1.35 + rim * 0.7, 1.35 + rim * 0.7);
    }

    static void face(cat::Canvas2D& c, const MousePose& p) {
        const RGBA ink = RGBA::fromHex(0x23262D);
        c.setStrokeStyle(RGBA::fromHex(0x6C7380));
        c.setLineWidth(0.5);
        for (double side : {-1.0, 1.0}) {
            for (double back : {0.9, 2.5}) { // in front of the eyes
                c.beginPath();
                c.moveTo(-1.5, side * 1.4);
                c.lineTo(-back, side * 5.9);
                c.stroke();
            }
        }
        bool blink = p.mood == MouseMood::Calm && std::fmod(p.time, 3.7) < 0.12;
        bool squeezed = p.mood == MouseMood::Hit || p.mood == MouseMood::Caught;
        for (double side : {-1.0, 1.0}) {
            c.setStrokeStyle(ink);
            c.setLineWidth(0.95);
            c.beginPath();
            if (squeezed) { // > <
                c.moveTo(-5.9, side * 3.9);
                c.lineTo(-4.7, side * 1.7);
                c.lineTo(-3.5, side * 3.5);
                c.stroke();
            } else if (p.mood == MouseMood::Asleep || blink) { // lids down; the nose is up on the screen, so this reads as "u u"
                c.moveTo(-4.1, side * 1.3);
                c.quadraticCurveTo(-7.1, side * 2.5, -4.3, side * 4.0);
                c.stroke();
            } else if (p.mood == MouseMood::Friends) { // smiling: "^ ^"
                c.moveTo(-5.7, side * 1.2);
                c.quadraticCurveTo(-2.3, side * 2.4, -5.7, side * 4.0);
                c.stroke();
            } else {
                double r = p.mood == MouseMood::Alert || p.mood == MouseMood::Escaping ? 1.5 : 1.15;
                c.setFillStyle(ink);
                blob(c, -4.6, side * 2.5, r, r);
                c.setFillStyle(RGBA::fromHex(0xFFFFFF));
                blob(c, -4.2, side * 2.5 - 0.4, 0.42, 0.42);
            }
        }
    }

    // Comic marks, always upright. Strokes are drawn twice so that they read on any background.
    template <typename Path>
    static void mark(cat::Canvas2D& c, double width, RGBA col, double alpha, Path&& path) {
        c.save();
        c.setGlobalAlpha(alpha);
        for (int pass = 0; pass < 2; ++pass) {
            c.setStrokeStyle(pass ? col : RGBA::fromHex(0xFFFFFF));
            c.setLineWidth(pass ? width : width + 2.0);
            path();
        }
        c.restore();
    }

    static double fade(double t, double life) { return std::clamp(std::min(t / 0.08, (life - t) / 0.3), 0.0, 1.0); }

    static void effects(cat::Canvas2D& c, const MousePose& p) {
        double bx = -11.0 * std::cos(p.heading), by = -11.0 * std::sin(p.heading); // middle of the body
        switch (p.mood) {
            case MouseMood::Alert: exclaim(c, bx, by - 19.0, 1.0, 0xE5533D); break;
            case MouseMood::Hit: burst(c, bx, by, p.moodTime, fade(p.moodTime, 0.8)); break;
            case MouseMood::Caught: struggle(c, p); break;
            case MouseMood::Escaping: sweat(c, p, fade(p.moodTime, 1.5)); break;
            case MouseMood::Friends: hearts(c, bx, by, p.moodTime); break;
            case MouseMood::Asleep: zzz(c, p.moodTime); break;
            case MouseMood::Calm: break;
        }
    }

    static void exclaim(cat::Canvas2D& c, double x, double y, double alpha, uint32_t col) {
        mark(c, 2.4, RGBA::fromHex(col), alpha, [&] {
            c.beginPath(); c.moveTo(x, y - 6.5); c.lineTo(x, y); c.stroke();
            c.beginPath(); c.moveTo(x, y + 4.0); c.lineTo(x, y + 4.1); c.stroke();
        });
    }

    static void burst(cat::Canvas2D& c, double x, double y, double t, double alpha) {
        double r = 15.0 + 7.0 * (1.0 - std::exp(-t / 0.12));
        mark(c, 1.8, RGBA::fromHex(0xF2B134), alpha, [&] {
            for (int i = 0; i < 6; ++i) {
                double a = i * cat::TAU / 6.0 + 0.5;
                c.beginPath();
                c.moveTo(x + r * std::cos(a), y + r * std::sin(a));
                c.lineTo(x + (r + 4.5) * std::cos(a), y + (r + 4.5) * std::sin(a));
                c.stroke();
            }
        });
    }

    static void heart(cat::Canvas2D& c, double x, double y, double size, uint32_t col, double alpha) {
        c.save();
        c.setGlobalAlpha(alpha);
        for (int pass = 0; pass < 2; ++pass) {
            double r = pass ? size : size + 1.5;
            c.setFillStyle(RGBA::fromHex(pass ? col : 0xFFFFFF));
            c.beginPath();
            c.moveTo(x, y + r);
            c.bezierCurveTo(x - r * 1.7, y - r * 0.2, x - r * 0.9, y - r * 1.4, x, y - r * 0.4);
            c.bezierCurveTo(x + r * 0.9, y - r * 1.4, x + r * 1.7, y - r * 0.2, x, y + r);
            c.closePath();
            c.fill();
        }
        c.restore();
    }

    // Little drops flying off its head
    static void struggle(cat::Canvas2D& c, const MousePose& p) {
        double hx = (p.crawl - 4.0) * std::cos(p.heading), hy = (p.crawl - 4.0) * std::sin(p.heading);
        mark(c, 1.7, RGBA::fromHex(0x4DB2EC), fade(p.moodTime, 1e9), [&] {
            for (int i = 0; i < 4; ++i) {
                double u = std::fmod(p.moodTime * 2.2 + i * 0.37, 1.0), a = p.heading + (i - 1.5) * 0.8;
                double r = 11.0 + 7.0 * u;
                c.beginPath();
                c.moveTo(hx + r * std::cos(a), hy + r * std::sin(a));
                c.lineTo(hx + (r + 2.6) * std::cos(a), hy + (r + 2.6) * std::sin(a));
                c.stroke();
            }
        });
    }

    static void hearts(cat::Canvas2D& c, double x, double y, double t) {
        for (int i = 0; i < 3; ++i) {
            double u = (t - i * 0.45) / 1.4;
            if (u <= 0.0 || u >= 1.0) continue;
            heart(c, x + (i - 1) * 8.0 + 2.0 * std::sin(u * 7.0), y - 11.0 - 18.0 * u, 3.4, 0xF0587A,
                  std::min(1.0, 3.0 * (1.0 - u)));
        }
    }

    static void sweat(cat::Canvas2D& c, const MousePose& p, double alpha) {
        double back = p.heading + cat::PI;
        mark(c, 1.9, RGBA::fromHex(0x4DB2EC), alpha, [&] {
            for (int i = 0; i < 3; ++i) {
                double u = std::fmod(p.moodTime * 2.6 + i / 3.0, 1.0), a = back + (i - 1) * 0.75;
                double r = 21.0 + 11.0 * u;
                c.beginPath();
                c.moveTo(r * std::cos(a), r * std::sin(a));
                c.lineTo((r + 3.2) * std::cos(a), (r + 3.2) * std::sin(a));
                c.stroke();
            }
        });
    }

    // Small, and off the nose to the left: the cat naps on the other side with z's of its own.
    static void zzz(cat::Canvas2D& c, double t) {
        for (int i = 0; i < 2; ++i) {
            double u = std::fmod(t / 2.6 + i * 0.5, 1.0), s = 1.5 + 1.1 * u;
            double zx = -5.0 - 8.0 * u, zy = -5.0 - 14.0 * u;
            mark(c, 1.1, RGBA::fromHex(0x6F86C9), std::min(1.0, 3.5 * std::min(u, 1.0 - u)), [&] {
                c.beginPath();
                c.moveTo(zx - s, zy - s); c.lineTo(zx + s, zy - s);
                c.lineTo(zx - s, zy + s); c.lineTo(zx + s, zy + s);
                c.stroke();
            });
        }
    }
};

} // namespace catlinux
