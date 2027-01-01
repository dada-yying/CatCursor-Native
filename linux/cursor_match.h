#pragma once
// Recognises what a system cursor means from its outline alone. Wayland compositors and some toolkits hand out
// cursors without a name, so the picture is compared with the installed cursor themes, whatever its size.

#include <X11/Xcursor/Xcursor.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace catlinux {

// Size-independent outline: the opaque part, stretched to a fixed grid.
struct CursorOutline {
    static constexpr int N = 20;
    std::array<float, N * N> cell{};
    double aspect = 1.0, hotX = 0.0, hotY = 0.0; // width / height; hotspot relative to the opaque part
    bool valid = false;

    template <typename AlphaAt>
    static CursorOutline of(int w, int h, double hx, double hy, AlphaAt&& alphaAt) {
        CursorOutline o;
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                if (alphaAt(x, y) < 110) continue; // leaves soft shadows out
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
        }
        int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
        if (bw < 5 || bh < 5) return o;
        for (int gy = 0; gy < N; ++gy) {
            for (int gx = 0; gx < N; ++gx) {
                double sum = 0.0;
                constexpr int SUB = 3;
                for (int s = 0; s < SUB * SUB; ++s) {
                    double u = x0 + (gx + (s % SUB + 0.5) / SUB) * bw / N, v = y0 + (gy + (s / SUB + 0.5) / SUB) * bh / N;
                    sum += alphaAt(std::min(w - 1, int(u)), std::min(h - 1, int(v))) >= 110 ? 1.0 : 0.0;
                }
                o.cell[size_t(gy * N + gx)] = float(sum / (SUB * SUB));
            }
        }
        o.aspect = double(bw) / bh;
        o.hotX = (hx - x0 + 0.5) / bw;
        o.hotY = (hy - y0 + 0.5) / bh;
        o.valid = true;
        return o;
    }

    // 0 = identical, 1 = nothing in common
    double distance(const CursorOutline& b) const {
        if (!valid || !b.valid) return 1.0;
        double ratio = aspect > b.aspect ? aspect / b.aspect : b.aspect / aspect;
        if (ratio > 1.3 || std::fabs(hotX - b.hotX) > 0.2 || std::fabs(hotY - b.hotY) > 0.2) return 1.0;
        double d = 0.0;
        for (size_t i = 0; i < cell.size(); ++i) d += std::fabs(cell[i] - b.cell[i]);
        return d / double(cell.size()) + 0.15 * (ratio - 1.0);
    }

    // For themes that are not installed here (sandboxed apps bring their own): reads a resize cursor from its shape.
    // 0..3 like the resize arrows, or -1. Text cursors must have been ruled out before.
    int resizeKind() const {
        if (!valid) return -1;
        int k = doubleArrowKind();
        if (k < 0) k = splitterKind();
        if (k < 0) k = edgeKind();
        if (k < 0) k = cornerKind();
        return k;
    }

private:
    double at(int x, int y) const { return cell[size_t(y * N + x)]; }
    double rowFill(int y) const { double c = 0; for (int x = 0; x < N; ++x) c += at(x, y); return c / N; }
    double colFill(int x) const { double c = 0; for (int y = 0; y < N; ++y) c += at(x, y); return c / N; }

    // Share of the picture that changes under a symmetry.
    template <typename Map>
    double asymmetry(Map&& map) const {
        double diff = 0.0, mass = 0.0;
        for (int y = 0; y < N; ++y) {
            for (int x = 0; x < N; ++x) {
                diff += std::fabs(at(x, y) - map(x, y));
                mass += at(x, y);
            }
        }
        return mass > 0.0 ? diff / mass : 1.0;
    }

    double turned() const { return asymmetry([&](int x, int y) { return at(N - 1 - x, N - 1 - y); }); }

    // Two heads pointing apart, joined or not. The hotspot may sit on one of them, but always on the axis.
    int doubleArrowKind() const {
        double mass = 0.0, xx = 0.0, yy = 0.0, xy = 0.0;
        for (int y = 0; y < N; ++y) {
            for (int x = 0; x < N; ++x) {
                double c = at(x, y), px = ((x + 0.5) / N - 0.5) * aspect, py = (y + 0.5) / N - 0.5;
                mass += c; xx += c * px * px; yy += c * py * py; xy += c * px * py;
            }
        }
        if (mass / (N * N) > 0.74 || turned() > 0.28) return -1;
        double mean = (xx + yy) / 2.0, diff = std::hypot((xx - yy) / 2.0, xy);
        if (mean - diff <= 0.0 || (mean + diff) / (mean - diff) < 2.4) return -1;
        double ang = 0.5 * std::atan2(2.0 * xy, xx - yy), deg = ang * 180.0 / 3.14159265358979; // screen Y down
        double hx = (hotX - 0.5) * aspect, hy = hotY - 0.5, size = std::max(aspect, 1.0);
        double along = (hx * std::cos(ang) + hy * std::sin(ang)) / size, off = (hy * std::cos(ang) - hx * std::sin(ang)) / size;
        bool diagonal = std::fabs(std::fabs(deg) - 45.0) < 15.0;
        if (std::fabs(off) > 0.17 || std::fabs(along) > (diagonal ? 0.5 : 0.4)) return -1; // a pencil's hotspot is its tip
        // Arrows end in tips, an hourglass is flat.
        if (std::fabs(deg) < 15.0) return std::max(colFill(0), colFill(N - 1)) < 0.75 ? 2 : -1;
        if (std::fabs(deg) > 75.0) return std::max(rowFill(0), rowFill(N - 1)) < 0.75 ? 3 : -1;
        return diagonal ? (deg > 0.0 ? 0 : 1) : -1;
    }

    // A bar through the middle with arrows on both sides
    int splitterKind() const {
        if (turned() > 0.2 || std::fabs(hotX - 0.5) > 0.16 || std::fabs(hotY - 0.5) > 0.16) return -1;
        double col = std::max(colFill(N / 2 - 1), colFill(N / 2)), row = std::max(rowFill(N / 2 - 1), rowFill(N / 2));
        double corners = 0.0;
        for (int y = 0; y < 5; ++y) for (int x = 0; x < 7; ++x) corners += at(x, y) + at(y, x);
        if (corners > 8.0) return -1;
        // The bar reaches both ends at full width; the arrows taper towards their tips.
        double barV = std::min(at(N / 2, 0) + at(N / 2 - 1, 0), at(N / 2, N - 1) + at(N / 2 - 1, N - 1));
        bool vertical = col > 0.9 && barV > 0.8 && colFill(N / 4) > rowFill(N / 4) * 1.25;
        bool horizontal = row > 0.9 && rowFill(N / 4) > colFill(N / 4) * 1.25;
        if (vertical == horizontal) return -1;
        return vertical ? 2 : 3;
    }

    // One arrow against a bar
    int edgeKind() const {
        auto sided = [&](auto fill) { // fill(i): coverage of the line i steps away from the bar
            double bar = std::max(fill(0), fill(1)), gap = 1.0;
            for (int i = 2; i < 10; ++i) gap = std::min(gap, fill(i));
            return bar > 0.88 && gap < 0.62 && fill(N - 1) < 0.75;
        };
        bool mirrorLR = asymmetry([&](int x, int y) { return at(N - 1 - x, y); }) < 0.2;
        bool mirrorTB = asymmetry([&](int x, int y) { return at(x, N - 1 - y); }) < 0.2;
        if (mirrorLR && !mirrorTB) {
            if (sided([&](int i) { return rowFill(i); }) || sided([&](int i) { return rowFill(N - 1 - i); })) return 3;
        }
        if (mirrorTB && !mirrorLR) {
            if (sided([&](int i) { return colFill(i); }) || sided([&](int i) { return colFill(N - 1 - i); })) return 2;
        }
        return -1;
    }

    // An arrow pointing into a right angle
    int cornerKind() const {
        double mass = 0.0;
        for (float c : cell) mass += c;
        if (aspect < 0.8 || aspect > 1.25) return -1;
        auto bar = [&](auto fill, bool end) { return std::max(fill(end ? N - 1 : 0), fill(end ? N - 2 : 1)); };
        auto row = [&](int i) { return rowFill(i); };
        auto col = [&](int i) { return colFill(i); };
        bool top = bar(row, false) > 0.82, bottom = bar(row, true) > 0.82, left = bar(col, false) > 0.82, right = bar(col, true) > 0.82;
        if (top == bottom || left == right) return -1;
        bool main = top == left; // the angle sits top left or bottom right
        if (mass / (N * N) > 0.74) {
            // Small heavy drawings fill up and resemble a closed hand (hotspot in the middle) or an arrow with a
            // badge (hotspot on the very tip): here the hotspot lies just inside the angle.
            double ix = left ? hotX : 1.0 - hotX, iy = top ? hotY : 1.0 - hotY;
            if (std::max(ix, iy) > 0.36 || std::min(ix, iy) < 0.0) return -1;
        }
        double a = main ? asymmetry([&](int x, int y) { return at(y, x); })
                        : asymmetry([&](int x, int y) { return at(N - 1 - y, N - 1 - x); });
        return a < 0.25 ? (main ? 0 : 1) : -1;
    }
};

class CursorMatcher {
public:
    // The name of the closest cursor in the themes, or "" when nothing resembles it. A perfect match in any theme
    // wins (apps do not always follow the active theme), otherwise the active theme goes first.
    std::string match(const CursorOutline& o) const {
        for (const auto& theme : themes_) {
            for (const auto& t : theme) if (t.outline.distance(o) < 0.008) return t.name;
        }
        for (const auto& theme : themes_) {
            std::string name = matchIn(theme, o);
            if (!name.empty()) return name;
        }
        return {};
    }
    void loadOnce(const char* activeTheme) {
        if (loaded_) return;
        loaded_ = true;
        std::vector<std::string> themes;
        for (const char* t : {activeTheme, "Yaru", "Adwaita"}) {
            if (t && std::find(themes.begin(), themes.end(), t) == themes.end()) themes.push_back(t);
        }
        // The everyday cursors are in the list so that they win over a similar special one.
        for (const auto& theme : themes) {
            themes_.emplace_back();
            for (const char* n : {"default", "pointer", "text", "vertical-text", "grab", "grabbing", "help", "copy", "alias",
                                  "context-menu", "zoom-in", "zoom-out", "move", "all-scroll", "ew-resize", "ns-resize",
                                  "nwse-resize", "nesw-resize", "col-resize", "row-resize", "n-resize", "s-resize", "e-resize",
                                  "w-resize", "nw-resize", "ne-resize", "sw-resize", "se-resize", "not-allowed",
                                  "crosshair", "cell", "wait", "progress"}) {
                for (int size : {24, 32, 48}) { // small pictures are drawn separately and differ a little
                    XcursorImages* imgs = XcursorLibraryLoadImages(n, theme.c_str(), size);
                    if (!imgs) continue;
                    int step = std::max(1, imgs->nimage / 12); // animated ones: a dozen phases are enough
                    for (int i = 0; i < imgs->nimage; i += step) add(n, *imgs->images[i]);
                    XcursorImagesDestroy(imgs);
                }
            }
        }
    }

private:
    struct Known { std::string name; CursorOutline outline; };
    using Theme = std::vector<Known>;

    static std::string matchIn(const Theme& theme, const CursorOutline& o) {
        double best = 0.085, busy = 1.0, forbidden = 1.0;
        const std::string* name = nullptr;
        for (const auto& t : theme) {
            double d = t.outline.distance(o);
            if (d < best) { best = d; name = &t.name; }
            if (t.name == "wait" || t.name == "progress") busy = std::min(busy, d);
            if (t.name == "not-allowed") forbidden = std::min(forbidden, d);
        }
        if (!name) return {};
        // Some themes draw both as the same disc and differ in colour only: better no guess than a wrong one.
        if (std::min(busy, forbidden) == best && std::fabs(busy - forbidden) < 0.015) return {};
        return *name;
    }

    void add(const char* name, const XcursorImage& im) {
        int w = int(im.width), h = int(im.height);
        CursorOutline o = CursorOutline::of(w, h, im.xhot, im.yhot, [&](int x, int y) { return int(im.pixels[y * w + x] >> 24); });
        if (!o.valid) return;
        for (const auto& k : themes_.back()) if (k.name == name && k.outline.distance(o) < 0.01) return;
        themes_.back().push_back({name, o});
    }

    std::vector<Theme> themes_;
    bool loaded_ = false;
};

} // namespace catlinux
