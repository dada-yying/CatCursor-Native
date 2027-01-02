#pragma once
// Roaming: the cat lives on the desktop instead of following the pointer. Platform-free. The shared controller always
// walks to "the pointer"; CatRoam invents one of its own and only now and then hands over the real one.

#include "cat_acts.h"
#include "../src/cat_controller.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace catlinux {

// A window on the desktop, in the cat's coordinates (DIPs on its monitor). Lists are ordered bottom to top.
struct RoamWindow {
    uint32_t id = 0;
    double left = 0, top = 0, right = 0, bottom = 0;
};

class CatRoam {
public:
    enum class Mood { Rest, Stroll, Zoom, Climb, Perch, Fall, Yarn, Butterfly, Approach, Follow };
    enum class Toy { Nothing, TakeYarn, DropYarn };

    struct Input {
        double w = 0, h = 0;            // the cat's monitor
        double floor = 0;               // upper edge of a bottom panel, or h
        double catX = 0, catY = 0;      // ground position
        double scale = 1.0;
        std::string_view state;         // CatController's state name
        double ptrX = 0, ptrY = 0;      // real pointer
        bool ptrHere = true;            // it is on the cat's monitor
        bool ptrMoved = false;          // since the last update
        bool ptrHeld = false;           // a button is down, or the cat is in the middle of something with the pointer
        bool busy = false;              // the user reads, selects or types: leave them alone
        bool toys = true, yarn = true;
        bool acting = false;            // an act is playing or was asked for: stay put
        const std::vector<RoamWindow>* windows = nullptr;
    };
    struct Output {
        bool follow = false;            // true: use the real pointer, x / y are meaningless
        double x = 0, y = 0;            // where the controller's pointer is
        double shiftX = 0, shiftY = 0;  // carry the cat along without walking (riding a window, falling)
        Toy toy = Toy::Nothing;
        bool swat = false;              // at the butterfly
        Act request = Act::None;
    };

    explicit CatRoam(uint32_t seed = 1) : rng_(seed | 1u) {}

    Mood mood() const { return mood_; }
    bool following() const { return mood_ == Mood::Follow; }
    bool settled() const { return mood_ == Mood::Rest || mood_ == Mood::Perch; } // time for an act
    uint32_t perchId() const { return mood_ == Mood::Perch ? perch_.id : 0; }

    // The butterfly the cat hunts across the desktop
    bool butterfly() const { return mood_ == Mood::Butterfly || flyAway_ > 0.0; }
    double flyX() const { return flyX_; }
    double flyY() const { return flyY_; }
    double flyTime() const { return clock_; }
    double flyAlpha() const { return flyAway_ > 0.0 ? std::min(1.0, flyAway_ / 0.5) : std::min(1.0, t_ / 0.5); }

    // Starts where the cat's pointer is now.
    void start(double x, double y) {
        x_ = x; y_ = y;
        flyAway_ = 0.0;
        drop_ = false;
        near_ = 0.0;
        asked_ = true; // off it goes, although the pointer is right here
        rest(2.0);
    }

    // The user clicked. True when that was the cat, which now turns to the pointer.
    bool press(const Input& in) {
        if (mood_ == Mood::Follow) { span_ = std::max(span_, t_ + 8.0); return true; }
        if (mood_ == Mood::Fall || !in.ptrHere || pointerDistance(in) > reach(in)) return false;
        enter(Mood::Follow, 14.0 + roll(8));
        return true;
    }

    void summon() { enter(Mood::Follow, 25.0); }

    Output update(const Input& in, double dt) {
        dt = std::clamp(dt, 0.0, 0.05);
        Output out;
        t_ += dt;
        clock_ += dt;
        sinceVisit_ += dt;
        ptrIdle_ = in.ptrMoved || in.ptrHeld ? 0.0 : ptrIdle_ + dt;
        if (flyAway_ > 0.0) { // over the top of the screen
            flyAway_ -= dt;
            flyY_ -= 190.0 * dt;
            flyX_ += 60.0 * std::sin(clock_ * 5.0) * dt;
        }
        notice(in, dt);
        if (in.acting && mood_ != Mood::Follow && mood_ != Mood::Fall && mood_ != Mood::Perch && mood_ != Mood::Rest) rest(3.0);

        switch (mood_) {
            case Mood::Rest: if (!in.acting && t_ >= span_) next(in); break;
            case Mood::Stroll: stroll(in, dt); break;
            case Mood::Zoom: zoom(in, dt); break;
            case Mood::Climb: climb(in, dt); break;
            case Mood::Perch: sitOnWindow(in, dt, out); break;
            case Mood::Fall: fall(in, dt, out); break;
            case Mood::Yarn: playYarn(in, dt); break;
            case Mood::Butterfly: hunt(in, dt, out); break;
            case Mood::Approach: approach(in, dt); break;
            case Mood::Follow:
                if (in.ptrHeld) span_ = std::max(span_, t_ + 3.0);
                x_ = in.ptrX; y_ = in.ptrY;
                if (t_ >= span_ || ptrIdle_ > 40.0) { // lost interest
                    sinceVisit_ = 0.0;
                    if (in.acting) break;
                    x_ = std::clamp(x_, 0.0, in.w); y_ = std::clamp(y_, 0.0, in.h);
                    walkTo(randomSpot(in, 200.0));
                }
                break;
        }
        if (takeYarn_) { out.toy = Toy::TakeYarn; takeYarn_ = false; }
        else if (drop_) { out.toy = Toy::DropYarn; drop_ = false; }
        x_ += out.shiftX; y_ += out.shiftY;
        out.follow = mood_ == Mood::Follow;
        out.x = x_; out.y = y_;
        return out;
    }

private:
    struct Pt { double x, y; };
    static constexpr double kFlat = cat::CatController::DV; // the desktop is seen at an angle: up and down looks shorter

    uint32_t random() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return rng_;
    }
    double roll(double max) { return max * (random() % 1000) / 1000.0; }

    void enter(Mood m, double seconds) {
        if (mood_ == Mood::Yarn && m != Mood::Yarn) { drop_ = !takeYarn_; takeYarn_ = false; }
        if (mood_ == Mood::Butterfly && m != Mood::Butterfly) flyAway_ = 2.2;
        mood_ = m;
        t_ = 0.0;
        span_ = seconds;
    }
    void rest(double seconds) { enter(Mood::Rest, seconds); }
    void walkTo(Pt p) { dest_ = p; enter(Mood::Stroll, 40.0); pause_ = 0.0; nextPause_ = 3.0 + roll(6.0); }

    static double leash(const Input& in) { return cat::kBaseDistance * in.scale; }
    static double reach(const Input& in) { return 52.0 * in.scale + 14.0; }
    static double pointerDistance(const Input& in) { return std::hypot(in.ptrX - in.catX, in.ptrY - (in.catY - 34.0 * in.scale)); }

    // Moves the invisible pointer; returns how far it still has to go. Speeds are in the cat's own units.
    double go(const Input& in, Pt to, double speed, double dt, double sway = 0.35) {
        double dx = to.x - x_, dz = (to.y - y_) / kFlat, d = std::hypot(dx, dz), step = speed * in.scale * dt;
        if (d <= step || d < 0.5) { x_ = to.x; y_ = to.y; return 0.0; }
        double bend = sway * std::sin(clock_ * 0.9) * std::min(1.0, d / 260.0); // nobody walks dead straight
        double ux = dx / d - bend * dz / d, uz = dz / d + bend * dx / d, n = std::hypot(ux, uz);
        x_ = std::clamp(x_ + step * ux / n, 0.0, in.w);
        y_ = std::clamp(y_ + step * uz / n * kFlat, 0.0, in.h);
        return d;
    }
    // ... but not further ahead than the cat can see.
    bool catLags(const Input& in) const {
        return std::hypot(x_ - in.catX, (y_ - in.catY) / kFlat) > leash(in) + 70.0 * in.scale;
    }

    // Somewhere on the screen, away from the pointer. Mostly near the edges, where the cat is in nobody's way.
    Pt randomSpot(const Input& in, double away) {
        double side = 60.0 * in.scale + 20.0, top = std::min(in.h * 0.5, 130.0 * in.scale + 20.0), bottom = in.floor - 14.0;
        Pt p{};
        for (int i = 0; i < 12; ++i) {
            p = {side + roll(std::max(1.0, in.w - 2.0 * side)), top + roll(std::max(1.0, bottom - top))};
            switch (random() % 4) {
                case 0: p.y = bottom - roll(50.0); break;
                case 1: if (random() % 2) p.x = side * 0.5; else p.x = in.w - side * 0.5; p.y = std::max(p.y, 150.0 * in.scale); break;
                default: break;
            }
            if (!in.ptrHere || std::hypot(p.x - in.ptrX, p.y - in.ptrY) > away) break;
        }
        return p;
    }

    // ---- Choosing ----

    void next(const Input& in) {
        bool visit = ptrIdle_ < 30.0 && !in.busy && sinceVisit_ > 25.0;
        const RoamWindow* win = pickWindow(in);
        struct { Mood m; int weight; } odds[] = {
            {Mood::Stroll, 5}, {Mood::Climb, win ? 4 : 0}, {Mood::Zoom, 1}, {Mood::Approach, visit ? 3 : 0},
            {Mood::Yarn, in.toys && in.yarn ? 2 : 0}, {Mood::Butterfly, in.toys ? 2 : 0}};
        int sum = 0;
        for (auto& o : odds) sum += o.m == last_ && o.m != Mood::Stroll ? (o.weight = 0) : o.weight;
        int r = static_cast<int>(random() % static_cast<uint32_t>(sum));
        Mood m = Mood::Stroll;
        for (const auto& o : odds) if ((r -= o.weight) < 0) { m = o.m; break; }
        last_ = m;
        switch (m) {
            case Mood::Climb: perch_ = *win; enter(m, 30.0); break;
            case Mood::Zoom: laps_ = 3 + static_cast<int>(random() % 3); dest_ = randomSpot(in, 0.0); enter(m, 15.0); break;
            case Mood::Approach: enter(m, 20.0); break;
            case Mood::Yarn: enter(m, 9.0 + roll(7.0)); takeYarn_ = true; dest_ = randomSpot(in, 120.0); break;
            case Mood::Butterfly:
                enter(m, 16.0 + roll(8.0));
                flyAway_ = 0.0;
                flyX_ = in.catX < in.w * 0.5 ? in.w + 12.0 : -12.0;
                flyY_ = std::clamp(in.catY - 120.0, 60.0, in.h);
                fly_ = {in.catX, in.catY - 70.0};
                hits_ = 0; swatIn_ = 1.0; dart_ = 0.0;
                break;
            default: walkTo(randomSpot(in, 160.0));
        }
    }

    // Long naps from time to time, otherwise just long enough for an act or two.
    double restTime() { return random() % 5 == 0 ? 50.0 + roll(50.0) : 7.0 + roll(12.0); }

    // ---- The user ----

    void notice(const Input& in, double dt) {
        if (mood_ == Mood::Follow || mood_ == Mood::Fall || mood_ == Mood::Approach) { near_ = 0.0; asked_ = true; return; }
        double d = in.ptrHere ? pointerDistance(in) : 1e9;
        if (d > reach(in) * 2.0) { asked_ = false; near_ = 0.0; }
        if (d > reach(in)) { near_ = std::max(0.0, near_ - dt); return; }
        // Passing by is not a visit, and a cat that walks over a resting pointer was not called either.
        if (ptrIdle_ < 0.4) near_ += dt;
        if (asked_ || near_ < (in.busy ? 0.35 : 0.55)) return;
        asked_ = true;
        near_ = 0.0;
        if (in.busy) walkTo(randomSpot(in, 260.0)); // in the way: step aside
        else if (random() % 4 != 0) enter(Mood::Follow, 10.0 + roll(8.0));
        else { laps_ = 1; dest_ = randomSpot(in, 300.0); enter(Mood::Zoom, 8.0); } // catch me
    }

    void approach(const Input& in, double dt) {
        if (!in.ptrHere) { enter(Mood::Follow, 12.0); return; } // on another screen: the cat runs over there
        if (in.busy || t_ > span_) { walkTo(randomSpot(in, 200.0)); return; }
        if (catLags(in)) return;
        if (go(in, {in.ptrX, in.ptrY}, 150.0, dt) < 30.0) enter(Mood::Follow, 9.0 + roll(12.0));
    }

    // ---- Alone ----

    void stroll(const Input& in, double dt) {
        if (t_ > span_) { rest(restTime()); return; }
        if (pause_ > 0.0) { pause_ -= dt; return; } // stops to look around
        if (catLags(in)) return;
        if ((nextPause_ -= dt) <= 0.0) { pause_ = 0.6 + roll(1.2); nextPause_ = 4.0 + roll(7.0); }
        if (go(in, dest_, 135.0, dt) == 0.0) rest(restTime());
    }

    void zoom(const Input& in, double dt) {
        if (std::hypot(x_ - in.catX, (y_ - in.catY) / kFlat) > leash(in) + 260.0 * in.scale) return;
        if (go(in, dest_, 560.0, dt, 0.6) > 0.0 && t_ < span_) return;
        if (--laps_ <= 0 || t_ >= span_) rest(5.0 + roll(8.0));
        else dest_ = randomSpot(in, 0.0);
    }

    void playYarn(const Input& in, double dt) {
        if (t_ > span_) { rest(6.0 + roll(8.0)); return; }
        if (t_ < 0.7) return; // takes hold of it first
        double speed = 170.0 + 110.0 * std::sin(clock_ * 1.3);
        if (go(in, dest_, speed, dt, 0.9) < 20.0) dest_ = randomSpot(in, 0.0);
    }

    // ---- Butterfly ----

    void hunt(const Input& in, double dt, Output& out) {
        if (t_ > span_ || hits_ >= 4) {
            out.request = Act::Puzzled;
            rest(5.0 + roll(5.0));
            return;
        }
        // Flutters from place to place and sits in the air for a moment in between.
        double dx = fly_.x - flyX_, dy = fly_.y - flyY_, d = std::hypot(dx, dy);
        double speed = dart_ > 0.0 ? 420.0 : 130.0;
        dart_ = std::max(0.0, dart_ - dt);
        if (d > 6.0) {
            flyX_ += dx / d * std::min(d, speed * dt) + 34.0 * std::sin(clock_ * 4.1) * dt;
            flyY_ += dy / d * std::min(d, speed * dt) + 46.0 * std::cos(clock_ * 5.3) * dt;
            hover_ = 1.6 + roll(1.4);
        } else if ((hover_ -= dt) <= 0.0) {
            nextFlower(in, 160.0 + roll(260.0));
        }
        // The cat runs to the spot below it.
        double under = 62.0 * in.scale;
        Pt below{std::clamp(flyX_, 0.0, in.w), std::clamp(flyY_ + under, 0.0, in.floor)};
        if (!catLags(in) || t_ > 2.0) go(in, below, 330.0, dt, 0.1);
        double gap = std::hypot(below.x - in.catX, (below.y - in.catY) / kFlat);
        swatIn_ -= dt;
        bool up = in.state == "idle" || in.state == "sit";
        if (swatIn_ <= 0.0 && up && gap < leash(in) + 26.0 * in.scale && d <= 40.0) {
            out.swat = true;
            ++hits_;
            swatIn_ = 1.5;
            dart_ = 0.9;
            nextFlower(in, 200.0 + roll(200.0));
        }
    }

    void nextFlower(const Input& in, double far) {
        double a = roll(cat::TAU), top = 70.0 * in.scale + 30.0;
        for (int i = 0; i < 8; ++i, a += 0.8) {
            fly_ = {flyX_ + far * std::cos(a), flyY_ + 0.6 * far * std::sin(a)};
            if (fly_.x > 50.0 && fly_.x < in.w - 50.0 && fly_.y > top && fly_.y < in.floor - 90.0 * in.scale) return;
        }
        fly_ = {in.w * (0.3 + roll(0.4)), top + roll(std::max(1.0, in.floor * 0.5 - top))};
    }

    // ---- Windows ----

    static bool roomOnTop(const Input& in, const RoamWindow& w) {
        return w.right - w.left > 200.0 * in.scale && w.top > 105.0 * in.scale + 10.0 && w.top < in.floor - 60.0 &&
               std::min(w.right, in.w) - std::max(w.left, 0.0) > 200.0 * in.scale;
    }

    // Is this part of the window's upper edge hidden behind another window?
    static bool covered(const Input& in, const RoamWindow& w, double x) {
        bool above = false;
        for (const auto& o : *in.windows) {
            if (o.id == w.id) { above = true; continue; }
            if (above && x > o.left && x < o.right && w.top > o.top && w.top < o.bottom) return true;
        }
        return false;
    }

    static std::pair<double, double> ledge(const Input& in, const RoamWindow& w) {
        double m = 55.0 * in.scale;
        return {std::max(w.left, 0.0) + m, std::min(w.right, in.w) - m};
    }

    const RoamWindow* pickWindow(const Input& in) {
        if (!in.windows) return nullptr;
        const RoamWindow* best = nullptr;
        uint32_t n = 0;
        for (const auto& w : *in.windows) {
            if (!roomOnTop(in, w)) continue;
            auto [a, b] = ledge(in, w);
            double x = a + roll(b - a);
            if (covered(in, w, x)) continue;
            if (random() % ++n == 0) { best = &w; spot_ = x; }
        }
        return best;
    }

    const RoamWindow* perchNow(const Input& in) const {
        if (!in.windows) return nullptr;
        for (const auto& w : *in.windows) if (w.id == perch_.id) return &w;
        return nullptr;
    }

    void climb(const Input& in, double dt) {
        const RoamWindow* w = perchNow(in);
        if (!w || !roomOnTop(in, *w) || t_ > span_) { rest(3.0 + roll(4.0)); return; }
        spot_ += w->left - perch_.left;
        perch_ = *w;
        auto [a, b] = ledge(in, *w);
        spot_ = std::clamp(spot_, a, b);
        if (catLags(in)) return;
        // Resting, the cat sits to the upper right of its pointer.
        Pt to{spot_ - 0.7 * leash(in), w->top + 0.7 * leash(in) * kFlat};
        if (go(in, to, 150.0, dt) > 0.0) { arrived_ = 0.0; return; }
        if ((arrived_ += dt) > 1.2 && (in.state == "sit" || in.state == "lieDown" || in.state == "sleep"))
            enter(Mood::Perch, 25.0 + roll(50.0));
    }

    void sitOnWindow(const Input& in, double dt, Output& out) {
        const RoamWindow* w = perchNow(in);
        double left = in.catX - 20.0 * in.scale, right = in.catX + 20.0 * in.scale;
        // Snapped or tiled windows jump: nobody could hold on.
        bool gone = !w || std::hypot(w->left - perch_.left, w->top - perch_.top) > 160.0;
        if (!gone) {
            // Rides along when the window is dragged
            out.shiftX = w->left - perch_.left;
            out.shiftY = w->top - perch_.top;
            left += out.shiftX; right += out.shiftX;
            perch_ = *w;
            gone = right < w->left || left > w->right || w->top < 60.0 * in.scale || w->top > in.h - 4.0 || covered(in, *w, in.catX + out.shiftX) ||
                   in.catX + out.shiftX < 0.0 || in.catX + out.shiftX > in.w;
        }
        if (gone) {
            out.shiftX = out.shiftY = 0.0;
            vy_ = 0.0;
            land_ = std::min(in.floor - 12.0, in.catY + 150.0 + roll(120.0));
            enter(Mood::Fall, 4.0);
            return;
        }
        // Settle exactly on the edge
        auto [a, b] = ledge(in, *w);
        double f = 1.0 - std::exp(-dt / 0.12);
        out.shiftY += (w->top + 2.0 - in.catY - out.shiftY) * f;
        double over = std::clamp(in.catX, std::min(a, b), std::max(a, b)) - in.catX;
        out.shiftX += over * f;
        if (!in.acting && t_ >= span_) walkTo(randomSpot(in, 160.0));
    }

    void fall(const Input& in, double dt, Output& out) {
        double room = land_ - in.catY;
        vy_ += 2100.0 * dt;
        out.shiftY = std::min(std::max(0.0, room), vy_ * dt);
        if (room > 0.5 && t_ < span_) return;
        out.request = vy_ > 300.0 ? Act::Puzzled : Act::None;
        rest(6.0 + roll(6.0));
    }

    Mood mood_ = Mood::Rest, last_ = Mood::Rest;
    uint32_t rng_;
    double x_ = 0, y_ = 0, t_ = 0, span_ = 0, clock_ = 0;
    double sinceVisit_ = 0, ptrIdle_ = 0, near_ = 0;
    bool asked_ = false;
    Pt dest_{}, fly_{};
    double pause_ = 0, nextPause_ = 0;
    int laps_ = 0, hits_ = 0;
    double flyX_ = 0, flyY_ = 0, flyAway_ = 0, hover_ = 0, swatIn_ = 0, dart_ = 0;
    RoamWindow perch_;
    double spot_ = 0, arrived_ = 0, vy_ = 0, land_ = 0;
    bool takeYarn_ = false, drop_ = false;
};

} // namespace catlinux
