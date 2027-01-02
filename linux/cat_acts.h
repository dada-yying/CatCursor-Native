#pragma once
// Extra things the cat does on Linux, on top of the shared state machine in src/. Platform-free: CatActs decides
// when an act runs and replaces the controller's pose while the cat rests; the controller itself is not modified.

#include "../src/canvas2d.h"
#include "../src/cat_clips.h"
#include "../src/cat_pose.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace catlinux {

enum class Act : int { None = 0, Yawn, Scratch, Wave, Knead, Belly, Dance, Butterfly, Fish, Dream, Puzzled, Nuzzle, Count };

struct ActMeta {
    double seconds;
    bool idle;       // the cat does this by itself while it sits
    const char* name;
};

inline const ActMeta& actMeta(Act a) {
    static constexpr ActMeta m[] = {{0, false, "none"}, {2.8, true, "yawn"}, {2.8, true, "scratch"}, {3.0, true, "wave"},
                                    {5.0, true, "knead"}, {5.2, true, "belly"}, {4.8, true, "dance"}, {8.0, true, "butterfly"},
                                    {6.0, false, "fish"}, {6.0, false, "dream"}, {2.6, false, "puzzled"}, {1e9, false, "nuzzle"}};
    static_assert(std::size(m) == static_cast<size_t>(Act::Count));
    return m[static_cast<size_t>(a)];
}

// Poses and props. `t` is in seconds since the act started.
class ActArt {
public:
    // A butterfly in the air, for the cat to hunt across the desktop
    static void flyingButterfly(cat::Canvas2D& c, double x, double y, double t) { butterfly(c, x, y, t, 0.0, 1.0); }

    static cat::CatPose pose(Act a, double t, const cat::CatPose& base) {
        const double q = std::clamp(t / actMeta(a).seconds, 0.0, 1.0);
        cat::CatPose p = base;
        if (a != Act::Dream && a != Act::Nuzzle) {
            p = cat::CatClips::instance().eval(cat::ClipId::Sit, std::fmod(t / 4.0, 1.0));
            p.eyes.open = 1.0;
            p.root.yaw += base.root.yaw;
        }
        switch (a) {
            case Act::Yawn: yawn(p, q); break;
            case Act::Scratch: scratch(p, q, t); break;
            case Act::Wave: wave(p, q, t); break;
            case Act::Knead: knead(p, q, t); break;
            case Act::Belly: belly(p, q, t); break;
            case Act::Dance: dance(p, q, t); break;
            case Act::Butterfly: watchButterfly(p, t); break;
            case Act::Fish: eat(p, t); break;
            case Act::Dream: dream(p, q, t); break;
            case Act::Puzzled: puzzled(p, q); break;
            case Act::Nuzzle: nuzzle(p, t); break;
            default: break;
        }
        return p;
    }

    // Props, in the cat's own units with its ground point at the origin. Drawn over the cat.
    static void props(cat::Canvas2D& c, Act a, double t, const cat::CatPose& p, double alpha) {
        const double q = std::clamp(t / actMeta(a).seconds, 0.0, 1.0);
        c.save();
        c.setGlobalAlpha(alpha);
        switch (a) {
            case Act::Butterfly: {
                Pt b = butterflyAt(t, p);
                butterfly(c, b.x, b.y, t, landed(t), alpha * win(t, 0.0, 8.0, 0.35));
                break;
            }
            case Act::Fish: fishProp(c, t, p, alpha); break;
            case Act::Dance:
                for (int i = 0; i < 3; ++i) {
                    double u = std::fmod(t / 1.6 + i / 3.0, 1.0), side = i == 1 ? -1.0 : 1.0;
                    Pt h = headAt(p);
                    note(c, h.x + side * (30.0 + 8.0 * u), h.y - 6.0 - 30.0 * u, 1.0, i, alpha * std::min(1.0, 4.0 * std::min(u, 1.0 - u)) * win(q, 0.05, 0.95, 0.08));
                }
                break;
            case Act::Dream: dreamBubble(c, t, p, alpha * win(q, 0.08, 0.94, 0.07)); break;
            case Act::Puzzled: {
                Pt h = headAt(p);
                question(c, h.x + 24.0, h.y - 32.0, alpha * win(q, 0.12, 0.92, 0.08));
                break;
            }
            default: break;
        }
        c.restore();
    }

private:
    using Pose = cat::CatPose;
    using RGBA = cat::RGBA;
    struct Pt { double x, y; };
    static constexpr double D = cat::DEG;

    static double ss(double a, double b, double x) {
        double u = std::clamp((x - a) / (b - a), 0.0, 1.0);
        return u * u * (3.0 - 2.0 * u);
    }
    static double win(double x, double a, double b, double g) { return ss(a, a + g, x) * (1.0 - ss(b - g, b, x)); }
    static double bump(double x, double c, double r) { return win(x, c - r, c + r, r); }
    static double mix(double a, double b, double t) { return a + (b - a) * t; }
    static void mixLeg(Pose::Leg& l, Pose::Leg to, double w) {
        l.x = mix(l.x, to.x, w); l.y = mix(l.y, to.y, w); l.z = mix(l.z, to.z, w); l.curl = mix(l.curl, to.curl, w);
    }
    static Pose stand(double t) { return cat::CatClips::instance().eval(cat::ClipId::Idle, std::fmod(t / 4.0, 1.0)); }

    // ---- Poses ----

    static void yawn(Pose& p, double q) {
        double big = win(q, 0.14, 0.70, 0.17), smack = win(q, 0.74, 0.96, 0.05);
        p.head.y += 4.0 * big; p.head.z -= 3.0 * big;
        p.head.pitch -= 20.0 * D * big;
        p.head.roll += 5.0 * D * big;
        p.chest.y += 2.0 * big;
        p.earL.pitch += 24.0 * D * big; p.earR.pitch += 24.0 * D * big;
        p.earL.splay += 16.0 * D * big; p.earR.splay += 16.0 * D * big;
        p.tail.lift += 14.0 * D * big;
        p.mouth.open = 1.05 * big + 0.16 * smack * (0.5 + 0.5 * std::sin(q * 90.0));
        p.eyes.open = 1.0 - ss(0.1, 0.24, q) * (1.0 - ss(0.86, 0.98, q));
        p.eyes.happy = 0.8 * win(q, 0.70, 0.98, 0.06);
    }

    // +1 when the cat's left side (positive x) is the one the viewer sees, -1 for the right side
    static double nearSide(const Pose& p) { return std::sin(p.root.yaw) > 0.0 ? -1.0 : 1.0; }

    static void scratch(Pose& p, double q, double t) {
        double up = win(q, 0.06, 0.92, 0.13), s = std::sin(t * 34.0) * win(q, 0.2, 0.82, 0.05), m = nearSide(p);
        p.pelvis.roll -= m * 9.0 * D * up;
        p.chest.roll += m * 9.0 * D * up;
        p.chest.x -= m * 5.0 * up;
        p.head.x += m * 3.0 * up; p.head.y -= 5.0 * up; p.head.z += 4.0 * up;
        p.head.roll += m * (26.0 + 5.0 * s) * D * up;
        p.head.pitch += 8.0 * D * up;
        Pose::Leg& hind = m > 0.0 ? p.legBL : p.legBR;
        mixLeg(hind, {m * (25.0 + 3.0 * s), 33.0 + 10.0 * s, 15.0 + 4.0 * s, 0.2}, up);
        (m > 0.0 ? p.earL : p.earR).splay += (22.0 + 10.0 * s) * D * up;
        p.eyes.happy = ss(0.3, 0.6, up);
        p.tail.side += 10.0 * D * std::sin(t * 9.0) * up;
    }

    // Beckons like a lucky cat
    static void wave(Pose& p, double q, double t) {
        double up = win(q, 0.05, 0.94, 0.13), w = 0.5 - 0.5 * std::cos(t * 9.0);
        w *= win(q, 0.18, 0.84, 0.06);
        p.chest.y += 2.0 * up;
        double m = nearSide(p); // the paw on the far side is the one next to the face
        p.head.roll -= m * (7.0 + 3.0 * w) * D * up;
        p.head.pitch -= 4.0 * D * up;
        mixLeg(m > 0.0 ? p.legFR : p.legFL, {m * -21.0, 50.0 - 11.0 * w, 21.0 + 5.0 * w, 0.15 + 0.6 * w}, up);
        p.eyes.happy = ss(0.3, 0.7, up);
        p.mouth.open = 0.34 * win(q, 0.3, 0.62, 0.06);
        p.tail.curlSide += 20.0 * D * std::sin(t * 5.0) * up;
    }

    static void knead(Pose& p, double q, double t) {
        double in = win(q, 0.0, 1.0, 0.1), push = std::sin(t * 6.2) * win(q, 0.08, 0.92, 0.05);
        Pose k = stand(t);
        k.root.yaw = p.root.yaw;
        k.pelvis.y = 17.0; k.pelvis.z = -14.0;
        k.chest.y = 21.0; k.chest.z = 11.0;
        k.head.y = 42.0; k.head.z = 21.0; k.head.pitch = 7.0 * D;
        k.chest.roll = 6.0 * D * push; k.chest.x = 1.8 * push;
        k.head.roll = 5.0 * D * push; k.head.x = 2.2 * push;
        k.legFL = {9.0, std::max(0.0, push) * 9.0, 23.0 + 3.0 * push, 0.5 * std::max(0.0, push)};
        k.legFR = {-9.0, std::max(0.0, -push) * 9.0, 23.0 - 3.0 * push, 0.5 * std::max(0.0, -push)};
        k.eyes.open = 0.0; k.eyes.happy = 1.0;
        k.earL.splay = k.earR.splay = 8.0 * D;
        k.tail.lift = 30.0 * D; k.tail.side = 12.0 * D * std::sin(t * 2.4);
        k.fx.purr = 1.0; k.fx.hearts = 0.9; k.fx.phase = std::fmod(t / 2.2, 1.0);
        p = Pose::lerp(p, k, in);
    }

    static void belly(Pose& p, double q, double t) {
        // flop onto the side, over onto the back, wriggle, roll back
        double flop = ss(0.02, 0.13, q) * (1.0 - ss(0.86, 0.98, q)), over = ss(0.10, 0.22, q) * (1.0 - ss(0.80, 0.90, q));
        double wr = std::sin(t * 5.0) * over;
        Pose k = stand(t);
        k.root.yaw = p.root.yaw;
        k.root.roll = (88.0 * flop + 82.0 * over + 7.0 * wr) * D;
        k.root.y = 9.0 * flop + 2.0 * over;
        k.chest.y = 25.0; k.chest.z = 12.0; k.pelvis.y = 24.0; k.pelvis.z = -13.0;
        k.head.x = -3.0 * flop; k.head.y = mix(40.0, 33.0, over); k.head.z = 27.0;
        k.head.pitch = mix(35.0, 46.0, over) * D; k.head.yaw = -14.0 * D * over + 6.0 * D * wr;
        double a = std::sin(t * 7.0) * over, b = std::sin(t * 7.0 + 2.1) * over;
        k.legFL = {mix(11.0, 14.0, over), -4.0 - 9.0 * over + 4.0 * a, 19.0 + 4.0 * b, 0.55 * over};
        k.legFR = {mix(-7.0, -14.0, over), -5.0 - 8.0 * over + 4.0 * b, 20.0 - 4.0 * a, 0.55 * over};
        k.legBL = {mix(12.0, 19.0, over), -5.0 - 6.0 * over - 3.0 * b, -20.0 + 3.0 * a, 0.2 * over};
        k.legBR = {mix(-7.0, -19.0, over), -6.0 - 5.0 * over - 3.0 * a, -21.0 - 3.0 * b, 0.2 * over};
        k.tail.lift = 20.0 * D; k.tail.curlUp = 20.0 * D; k.tail.curlSide = 40.0 * D * std::sin(t * 3.0);
        k.eyes.open = 1.0 - over; k.eyes.happy = over;
        k.fx.purr = over; k.fx.hearts = over; k.fx.phase = std::fmod(t / 2.2, 1.0);
        p = Pose::lerp(p, k, flop);
    }

    static void dance(Pose& p, double q, double t) {
        double in = win(q, 0.0, 1.0, 0.09), ph = t * cat::TAU / 1.0, s = std::sin(ph) * win(q, 0.06, 0.94, 0.05);
        double hop = std::fabs(std::cos(ph)) * win(q, 0.06, 0.94, 0.05);
        Pose k = stand(t);
        k.root.yaw = p.root.yaw + 14.0 * D * s;
        k.root.y = 3.5 * hop;
        k.root.squash = 1.0 + 0.05 * (hop - 0.5);
        k.pelvis.x = -5.0 * s; k.pelvis.roll = -11.0 * D * s;
        k.chest.x = 5.0 * s; k.chest.roll = 9.0 * D * s;
        k.head.x = 7.0 * s; k.head.roll = 15.0 * D * s; k.head.y += 2.0 * hop;
        k.legFL.y = 15.0 * std::max(0.0, -s); k.legFL.curl = 0.5 * std::max(0.0, -s);
        k.legFR.y = 15.0 * std::max(0.0, s); k.legFR.curl = 0.5 * std::max(0.0, s);
        k.legBR.y = 7.0 * std::max(0.0, -s); k.legBL.y = 7.0 * std::max(0.0, s);
        k.tail.lift = 62.0 * D; k.tail.side = -34.0 * D * s; k.tail.curlSide = -40.0 * D * s;
        k.eyes.open = 1.0; k.eyes.happy = win(q, 0.08, 0.92, 0.05);
        p = Pose::lerp(p, k, in);
    }

    // Butterfly: flutters in, is swatted at twice, settles on the cat's head, and leaves.
    static double landed(double t) { return win(t, 4.5, 6.9, 0.35); }

    static Pt butterflyPath(double t, const Pose& p) { // from the side the cat faces
        double in = ss(0.0, 1.3, t), out = ss(6.7, 8.0, t);
        double x = mix(-112.0, -40.0, in) + 13.0 * std::sin(t * 2.3) + 92.0 * out;
        double y = mix(-118.0, -74.0, in) + 8.0 * std::sin(t * 3.9 + 1.0) - 78.0 * out;
        for (double hit : {2.0, 3.3}) { // dodges the paw
            y -= 26.0 * bump(t, hit + 0.12, 0.42);
            x += (hit < 3.0 ? -16.0 : 20.0) * bump(t, hit + 0.12, 0.42);
        }
        return {x * nearSide(p), y};
    }
    static Pt butterflyAt(double t, const Pose& p) {
        Pt b = butterflyPath(t, p), h = headAt(p);
        double l = landed(t);
        return {mix(b.x, h.x, l), mix(b.y, h.y - 25.0, l)};
    }

    static void watchButterfly(Pose& p, double t) {
        double in = win(t, 0.1, 7.8, 0.5), sat = landed(t), h1 = bump(t, 2.0, 0.34), h2 = bump(t, 3.3, 0.34);
        Pt b = butterflyPath(t, p);
        double look = std::clamp(b.x / 70.0, -1.0, 1.0) * (1.0 - sat);
        // The head turns towards the insect as seen on the screen, whichever way the cat sits.
        double want = look * 42.0 * D - std::remainder(p.root.yaw, cat::TAU) * 0.55;
        p.head.yaw += std::clamp(want, -50.0 * D, 50.0 * D) * in * (1.0 - sat);
        p.head.pitch -= 15.0 * D * in * (1.0 - 0.3 * sat);
        p.eyes.open = 1.0 + 0.2 * in;
        p.eyes.lookX = look * in; p.eyes.lookY = mix(0.5, 1.0, sat) * in;
        p.earL.pitch -= 6.0 * D * in; p.earR.pitch -= 6.0 * D * in;
        p.earL.splay += 16.0 * D * sat * std::max(0.0, std::sin(t * 9.0));
        p.head.roll += 4.0 * D * std::sin(t * 2.6) * sat;
        p.chest.y += 4.0 * (h1 + h2); p.head.y += 5.0 * (h1 + h2);
        mixLeg(p.legFL, {13.0, 54.0, 31.0, 0.1}, h1);
        mixLeg(p.legFR, {-13.0, 54.0, 31.0, 0.1}, h2);
        p.tail.side += 16.0 * D * std::sin(t * 6.0) * in;
        p.tail.curlSide += 18.0 * D * std::sin(t * 6.0 - 0.8) * in;
    }

    // Fish: drops at 0.5 s, four bites from 1.4 s on, then the cat licks its lips.
    static int bites(double t) { return std::clamp(static_cast<int>(std::floor((t - 1.55) / 0.62)) + 1, 0, 4); }
    static constexpr double kFishX = 2.0, kFishZ = 41.0;

    static void eat(Pose& p, double t) {
        double notice = win(t, 0.1, 1.3, 0.3), down = win(t, 1.05, 4.1, 0.3), after = win(t, 4.1, 5.9, 0.25);
        double chew = std::sin(t * cat::TAU / 0.31);
        p.head.pitch -= 10.0 * D * notice * (1.0 - ss(0.35, 0.8, t));
        p.eyes.open = 1.0 + 0.2 * notice;
        p.chest.y -= 9.0 * down; p.chest.z += 5.0 * down;
        p.head.y -= (29.0 + 1.6 * chew) * down; p.head.z += 11.0 * down;
        p.head.pitch += 22.0 * D * down;
        p.head.roll += 5.0 * D * std::sin(t * 5.0) * down;
        p.legFL.x += 4.0 * down; p.legFR.x -= 4.0 * down;
        p.mouth.open = std::max(0.0, 0.3 + 0.25 * chew) * down + 0.2 * after * std::max(0.0, std::sin(t * 13.0)) * (1.0 - ss(4.9, 5.1, t));
        p.eyes.happy = std::max(down, after);
        p.tail.lift += 26.0 * D * std::max(down, after); p.tail.side += 16.0 * D * std::sin(t * 7.0) * std::max(down, after);
        p.fx.hearts = after; p.fx.phase = std::fmod((t - 4.1) / 2.2 + 1.0, 1.0);
    }

    static void dream(Pose& p, double q, double t) {
        double on = win(q, 0.1, 0.92, 0.1), run = std::max(0.0, std::sin(t * 1.9)) * on;
        p.legFL.z += 3.2 * std::sin(t * 17.0) * run; p.legFL.y += 1.8 * std::max(0.0, std::sin(t * 17.0)) * run;
        p.legFR.z -= 3.2 * std::sin(t * 17.0) * run; p.legFR.y += 1.8 * std::max(0.0, -std::sin(t * 17.0)) * run;
        p.earL.splay += 16.0 * D * std::max(0.0, std::sin(t * 11.0)) * run;
        p.earR.splay += 16.0 * D * std::max(0.0, std::sin(t * 11.0 + 2.0)) * run;
        p.tail.curlSide += 9.0 * D * std::sin(t * 8.0) * run;
        p.mouth.open = 0.16 * std::max(0.0, std::sin(t * 6.0)) * on;
        p.fx.zzz *= 1.0 - on;
    }

    static void puzzled(Pose& p, double q) {
        double a = win(q, 0.06, 0.52, 0.12), b = win(q, 0.46, 0.94, 0.12);
        p.head.roll += (24.0 * a - 24.0 * b) * D;
        p.head.x += 3.0 * a - 3.0 * b;
        p.head.pitch += 6.0 * D * std::max(a, b);
        p.earL.splay += 14.0 * D * a; p.earR.splay += 14.0 * D * b;
        p.eyes.open = 1.0 + 0.2 * std::max(a, b) - 1.0 * bump(q, 0.49, 0.03);
    }

    // Leans its cheek against the pointer. Added to whatever the cat does, so it works sitting and standing.
    static void nuzzle(Pose& p, double t) {
        double on = ss(0.0, 0.35, t), s = std::sin(t * 4.2);
        p.chest.z += 4.0 * on; p.chest.y -= 3.0 * on;
        p.head.z += 8.0 * on; p.head.y -= (7.0 - 2.0 * s * s) * on;
        p.head.x += 5.5 * s * on;
        p.head.roll += 19.0 * D * s * on;
        p.head.yaw += 15.0 * D * s * on;
        p.head.pitch += 9.0 * D * on;
        p.earL.pitch += 12.0 * D * on; p.earR.pitch += 12.0 * D * on;
        p.eyes.happy = on; p.eyes.open = 1.0 - on;
        p.tail.lift = mix(p.tail.lift, 70.0 * D, on); p.tail.curlSide += 14.0 * D * std::sin(t * 9.0) * on;
        p.fx.purr = on; p.fx.hearts = ss(0.4, 0.8, t); p.fx.zzz = 0.0; p.fx.phase = std::fmod(t / 2.2, 1.0);
    }

    // ---- Props ----

    // A point in the cat's own space on the flat picture (22 degrees of elevation, as in CatRig)
    static Pt project(const Pose& p, double x, double y, double z) {
        double cs = std::cos(p.root.yaw), sn = std::sin(p.root.yaw);
        return {x * cs + z * sn, (z * cs - x * sn) * 0.3746065934 - (y + p.root.y) * 0.9271838546};
    }
    static Pt headAt(const Pose& p) { return project(p, p.head.x, p.head.y, p.head.z); }

    static void blob(cat::Canvas2D& c, double x, double y, double rx, double ry, uint32_t col, double rot = 0.0) {
        c.setFillStyle(RGBA::fromHex(col));
        c.beginPath();
        c.ellipse(x, y, rx, ry, rot, 0.0, cat::TAU);
        c.fill();
    }

    static void butterfly(cat::Canvas2D& c, double x, double y, double t, double rest, double alpha) {
        // Wings beat fast in the air and open and close slowly once it sits.
        double flap = mix(0.55 + 0.45 * std::sin(t * 30.0), 0.62 + 0.38 * std::sin(t * 4.0), rest);
        c.save();
        c.setGlobalAlpha(alpha);
        c.translate(x, y);
        c.rotate(mix(-0.25 + 0.2 * std::sin(t * 3.1), 0.0, rest));
        for (int pass = 0; pass < 2; ++pass) {
            double r = pass ? 0.0 : 1.5;
            for (double side : {-1.0, 1.0}) {
                blob(c, side * 5.6 * flap, -3.6, 5.4 * flap + r, 5.6 + r, pass ? 0x6FA8F5 : 0xFFFFFF, side * 0.35);
                blob(c, side * 4.4 * flap, 3.6, 3.9 * flap + r, 3.9 + r, pass ? 0x8FC1FF : 0xFFFFFF, side * -0.3);
                if (pass) blob(c, side * 6.2 * flap, -4.0, 2.0 * flap, 2.1, 0xFFE08A);
            }
            blob(c, 0.0, 0.0, 1.3 + r, 5.4 + r, pass ? 0x3B3F4A : 0xFFFFFF);
        }
        c.setStrokeStyle(RGBA::fromHex(0x3B3F4A));
        c.setLineWidth(0.9);
        for (double side : {-1.0, 1.0}) {
            c.beginPath();
            c.moveTo(0.0, -4.5);
            c.quadraticCurveTo(side * 1.5, -8.5, side * 3.6, -9.5);
            c.stroke();
        }
        c.restore();
    }

    // A little dried fish lying left to right; `left` counts how much of it is still there (4 = whole).
    static void fish(cat::Canvas2D& c, double left) {
        double cut = -11.0 + (4.0 - left) * 6.5; // eaten from the head
        for (int pass = 0; pass < 2; ++pass) {
            double r = pass ? 0.0 : 1.7;
            c.setFillStyle(RGBA::fromHex(pass ? 0xE79A4B : 0xFFFFFF));
            c.beginPath(); // tail
            c.moveTo(8.0 - r, 0.0);
            c.lineTo(16.0 + r, -5.5 - r);
            c.lineTo(13.5 + r, 0.0);
            c.lineTo(16.0 + r, 5.5 + r);
            c.closePath();
            c.fill();
            if (cut < 9.0) { // body, with the eaten end cut off
                c.beginPath();
                bool first = true;
                auto pt = [&](double x, double y) { if (first) c.moveTo(x, y); else c.lineTo(x, y); first = false; };
                for (int i = 0; i <= 24; ++i) {
                    double x = mix(std::max(cut, -11.0) - r, 10.0 + r, i / 24.0), u = x / (11.0 + r);
                    pt(x, -(5.6 + r) * std::sqrt(std::max(0.0, 1.0 - u * u)) * (x > 0 ? 1.0 - 0.45 * x / 11.0 : 1.0));
                }
                for (int i = 24; i >= 0; --i) {
                    double x = mix(std::max(cut, -11.0) - r, 10.0 + r, i / 24.0), u = x / (11.0 + r);
                    pt(x, (5.6 + r) * std::sqrt(std::max(0.0, 1.0 - u * u)) * (x > 0 ? 1.0 - 0.45 * x / 11.0 : 1.0));
                }
                c.closePath();
                c.fill();
            }
        }
        if (left > 3.5) blob(c, -6.5, -1.2, 1.1, 1.1, 0x4A2F1A);
        c.setStrokeStyle(RGBA::fromHex(0xB96F2C));
        c.setLineWidth(1.0);
        for (double x : {-2.0, 2.0, 6.0}) {
            if (x < cut + 2.0) continue;
            c.beginPath();
            c.moveTo(x, -2.6);
            c.quadraticCurveTo(x + 1.8, 0.0, x, 2.6);
            c.stroke();
        }
    }

    static void fishProp(cat::Canvas2D& c, double t, const Pose& p, double alpha) {
        int b = bites(t);
        if (b >= 4) return;
        Pt at = project(p, kFishX, 0.0, kFishZ);
        double fall = std::clamp(t / 0.55, 0.0, 1.0), drop = 95.0 * (1.0 - fall * fall);
        double bounce = t > 0.55 ? 7.0 * std::fabs(std::sin((t - 0.55) * 9.0)) * std::exp(-(t - 0.55) * 6.0) : 0.0;
        c.save();
        c.setGlobalAlpha(alpha * ss(0.0, 0.2, t));
        c.translate(at.x, at.y + 4.0 - drop - bounce);
        c.rotate(-0.25 + 2.0 * (1.0 - fall));
        fish(c, 4.0 - b);
        c.restore();
    }

    static void note(cat::Canvas2D& c, double x, double y, double s, int kind, double alpha) {
        if (alpha < 0.02) return;
        static constexpr uint32_t cols[] = {0xF0587A, 0x3E9BE8, 0xF2A32E};
        c.save();
        c.setGlobalAlpha(alpha);
        c.translate(x, y);
        c.scale(s, s);
        for (int pass = 0; pass < 2; ++pass) {
            double r = pass ? 0.0 : 1.4;
            uint32_t col = pass ? cols[kind % 3] : 0xFFFFFF;
            c.setStrokeStyle(RGBA::fromHex(col));
            c.setLineWidth(1.9 + 2.0 * r);
            c.beginPath();
            c.moveTo(2.6, 4.0);
            c.lineTo(2.6, -7.5);
            c.quadraticCurveTo(4.0, -4.5, 7.5, -3.5);
            c.stroke();
            blob(c, 0.0, 4.6, 3.3 + r, 2.5 + r, col, -0.35);
        }
        c.restore();
    }

    static void question(cat::Canvas2D& c, double x, double y, double alpha) {
        if (alpha < 0.02) return;
        c.save();
        c.setGlobalAlpha(alpha);
        for (int pass = 0; pass < 2; ++pass) {
            c.setStrokeStyle(RGBA::fromHex(pass ? 0x3E7BD6 : 0xFFFFFF));
            c.setLineWidth(pass ? 2.6 : 5.6);
            c.beginPath();
            c.moveTo(x - 4.6, y - 5.0);
            c.bezierCurveTo(x - 4.6, y - 12.5, x + 6.4, y - 12.0, x + 5.0, y - 5.0);
            c.bezierCurveTo(x + 4.2, y - 1.5, x, y - 1.8, x, y + 2.6);
            c.stroke();
            blob(c, x, y + 7.2, pass ? 1.6 : 3.1, pass ? 1.6 : 3.1, pass ? 0x3E7BD6 : 0xFFFFFF);
        }
        c.restore();
    }

    static void dreamBubble(cat::Canvas2D& c, double t, const Pose& p, double alpha) {
        if (alpha < 0.02) return;
        Pt h = headAt(p);
        double x = h.x + 36.0, y = h.y - 50.0 + 1.5 * std::sin(t * 1.8);
        c.save();
        c.setGlobalAlpha(alpha);
        for (int pass = 0; pass < 2; ++pass) { // grey rim, then the white cloud
            uint32_t col = pass ? 0xFFFFFF : 0xA9B4C6;
            double r = pass ? 0.0 : 1.5;
            blob(c, h.x + 12.0, h.y - 20.0, 2.2 + r, 2.2 + r, col);
            blob(c, h.x + 18.0, h.y - 27.0, 3.4 + r, 3.2 + r, col);
            blob(c, x, y, 20.0 + r, 13.0 + r, col);
            blob(c, x - 13.0, y + 2.0, 11.0 + r, 9.5 + r, col);
            blob(c, x + 13.0, y + 2.0, 11.0 + r, 9.5 + r, col);
            blob(c, x - 5.0, y - 7.0, 11.0 + r, 9.0 + r, col);
            blob(c, x + 7.0, y - 6.0, 10.0 + r, 8.0 + r, col);
        }
        c.translate(x - 1.5, y);
        c.rotate(0.14 * std::sin(t * 5.0));
        c.scale(0.95, 0.95);
        fish(c, 4.0);
        c.restore();
    }
};

// Chooses and times the acts.
class CatActs {
public:
    struct Input {
        std::string_view state;     // CatController's state name
        double x = 0, y = 0;        // pointer, DIPs
        bool idle = true;           // the cat may start something by itself
        bool quiet = false;         // ... but nothing that catches the eye: the pointer rests on text
        bool requests = true;       // it may do what the menu asked for
        bool press = false;         // a button is held down without dragging
        bool batPointer = false;    // the pointer is a toy (wand, laser, dot)
        bool unreachable = false;   // ... that cannot be caught: the cat wonders where it went
        double away = 0.0;          // 1 = the cat shows its back
        bool reach = true;          // the pointer is close enough to touch
    };
    enum class Command { Nothing, KeepSitting, SwatLeft, SwatRight };

    explicit CatActs(uint32_t seed = 1) : rng_(seed | 1u) { nextIdle_ = 1.0; }

    Act current() const { return act_; }
    bool playing() const { return act_ != Act::None; }
    double weight() const { return weight_; }
    double time() const { return t_; }
    void request(Act a) { wanted_ = a; wantedFor_ = 0.0; }
    Act wanted() const { return wanted_; }

    // Whatever the paws were up to with the pointer is over.
    void letGo() { swats_ = 0; wonder_ = false; travelled_ = 0.0; }

    void reset() {
        act_ = wanted_ = Act::None;
        weight_ = sat_ = slept_ = held_ = still_ = travelled_ = t_ = 0.0;
        leaving_ = inited_ = false;
        swats_ = 0;
        batCooldown_ = 0.0;
        wonder_ = false;
        nextIdle_ = 1.0;
    }

    Command update(const Input& in, double dt) {
        dt = std::clamp(dt, 0.0, 0.05);
        if (!inited_) { inited_ = true; x_ = in.x; y_ = in.y; }
        double d = std::hypot(in.x - x_, in.y - y_);
        if (d > 5.0) {
            travelled_ += d;
            x_ = in.x; y_ = in.y;
            still_ = 0.0;
        } else {
            still_ += dt;
        }
        bool sleeping = in.state == "sleep", resting = sleeping || in.state == "sit" || in.state == "lieDown";
        sat_ = in.state == "sit" ? sat_ + dt : 0.0;
        slept_ = sleeping ? slept_ + dt : 0.0;
        held_ = in.press && still_ > 0.0 ? held_ + dt : 0.0;
        batCooldown_ = std::max(0.0, batCooldown_ - dt);
        nextIdle_ -= dt;
        if (wanted_ != Act::None && (wantedFor_ += dt) > 30.0) wanted_ = Act::None;

        if (playing()) return play(in, resting, dt);

        if (held_ > 0.65 && in.reach && (resting || in.state == "idle" || in.state == "walk")) return start(Act::Nuzzle);
        if (in.press) return Command::Nothing;
        if (wanted_ != Act::None && in.requests && resting && still_ > 0.3) {
            running_ = wanted_;
            wanted_ = Act::None;
            return start(running_);
        }
        if (!in.idle || wanted_ != Act::None) { swats_ = 0; return Command::Nothing; }
        if (Command c = in.quiet ? Command::Nothing : bat(in, dt); c != Command::Nothing) return c;
        if (wonder_ && sat_ > 0.1) { wonder_ = false; return start(Act::Puzzled); }
        // The controller lies down a moment after it sat down. While the user has only just stopped, the cat stays up
        // instead and does a few things before it sleeps; later it gets up now and then, and in the end it only dreams.
        if (sat_ > 0.1) {
            if (nextIdle_ <= 0.0) return start(pick(in.quiet));
            if (still_ < kAwake && (sat_ - dt <= 0.1 || (keep_ += dt) > 0.9)) {
                keep_ = 0.0;
                return Command::KeepSitting;
            }
        }
        if (slept_ > 4.0 && nextIdle_ <= 0.0) return start(still_ > kDrowsy || random() % 3 == 0 ? Act::Dream : pick(in.quiet));
        return Command::Nothing;
    }

    // Replaces the cat's pose by the act's one.
    cat::CatPose apply(const cat::CatPose& base) const {
        if (!playing()) return base;
        double w = weight_ * weight_ * (3.0 - 2.0 * weight_);
        cat::CatPose a = ActArt::pose(act_, t_, base);
        cat::CatPose p = cat::CatPose::lerp(base, a, w);
        // Phases are not amounts: never run through the values in between.
        p.fx.phase = w > 0.5 ? a.fx.phase : base.fx.phase;
        p.eyes.phase = base.eyes.phase;
        p.spinner = base.spinner;
        return p;
    }

private:
    static constexpr double kAwake = 40.0, kDrowsy = 300.0; // seconds without moving the pointer

    uint32_t random() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return rng_;
    }

    // Every act once in random order before any of them comes again.
    Act pick(bool quiet) {
        for (;;) {
            size_t n = 0;
            std::array<size_t, static_cast<size_t>(Act::Count)> ok{};
            for (size_t i = 0; i < left_; ++i) {
                bool loud = bag_[i] == Act::Dance || bag_[i] == Act::Butterfly;
                if (bag_[i] != last_ && !(quiet && loud)) ok[n++] = i;
            }
            if (n > 0) {
                size_t i = ok[random() % n];
                Act a = bag_[i];
                bag_[i] = bag_[--left_];
                return a;
            }
            left_ = 0;
            for (int i = 1; i < static_cast<int>(Act::Count); ++i) {
                if (actMeta(static_cast<Act>(i)).idle) bag_[left_++] = static_cast<Act>(i);
            }
        }
    }

    Command start(Act a) {
        act_ = last_ = a;
        t_ = weight_ = keep_ = 0.0;
        leaving_ = false;
        startX_ = x_; startY_ = y_;
        return a == Act::Dream || a == Act::Nuzzle ? Command::Nothing : Command::KeepSitting;
    }

    Command play(const Input& in, bool resting, double dt) {
        t_ += dt;
        bool stay = act_ == Act::Nuzzle ? in.press && (resting || in.state == "idle" || in.state == "walk")
                  : act_ == Act::Dream ? in.state == "sleep" && !in.press
                                       : resting && !in.press;
        if (std::hypot(in.x - startX_, in.y - startY_) > 7.0) stay = false;
        if (!in.requests) stay = false;
        if (!stay && !leaving_) {
            leaving_ = true;
            // What the menu asked for starts over if the user only nudged the mouse.
            if (act_ == running_ && t_ < 0.5 * actMeta(act_).seconds) request(act_);
        }
        bool over = t_ >= actMeta(act_).seconds;
        if (leaving_ || over) weight_ -= dt / (leaving_ ? 0.16 : 0.25);
        else weight_ = std::min(1.0, weight_ + dt / 0.28);
        if (weight_ <= 0.0) {
            weight_ = 0.0;
            act_ = running_ = Act::None;
            nextIdle_ = (still_ < kAwake ? 5.0 : 14.0) + random() % 7;
            return Command::Nothing;
        }
        // The controller must not wash itself (0.45 s after it was told to sit) or doze off underneath.
        if (act_ == Act::Dream || leaving_ || over || (keep_ += dt) < 0.3) return Command::Nothing;
        if (act_ == Act::Nuzzle && in.state != "sit") return Command::Nothing; // still standing: as soon as it sits
        keep_ = 0.0;
        return Command::KeepSitting;
    }

    // Two swats at a toy that has stopped moving
    Command bat(const Input& in, double dt) {
        bool ready = in.state == "idle" || in.state == "sit";
        if (!in.batPointer || !in.reach) { swats_ = 0; return Command::Nothing; }
        if (swats_ == 0) {
            if (!ready || batCooldown_ > 0.0 || travelled_ < 160.0 || still_ < 0.55 || in.away > 0.1) return Command::Nothing;
            swats_ = 1;
            since_ = 0.0;
            return Command::SwatLeft;
        }
        since_ += dt;
        if (still_ < 0.2) { swats_ = 0; travelled_ = 0.0; batCooldown_ = 3.0; return Command::Nothing; }
        if (since_ < 0.5) return Command::Nothing;
        swats_ = 0;
        travelled_ = 0.0;
        batCooldown_ = 12.0 + random() % 8;
        wonder_ = in.unreachable;
        return Command::SwatRight;
    }

    Act act_ = Act::None, wanted_ = Act::None, running_ = Act::None, last_ = Act::None;
    std::array<Act, static_cast<size_t>(Act::Count)> bag_{};
    size_t left_ = 0;
    uint32_t rng_;
    double t_ = 0, weight_ = 0, keep_ = 0, wantedFor_ = 0;
    double x_ = 0, y_ = 0, startX_ = 0, startY_ = 0, still_ = 0, travelled_ = 0;
    double sat_ = 0, slept_ = 0, held_ = 0, nextIdle_ = 0;
    double batCooldown_ = 0, since_ = 0;
    int swats_ = 0;
    bool wonder_ = false, leaving_ = false, inited_ = false;
};

} // namespace catlinux
