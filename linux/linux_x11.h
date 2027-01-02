#pragma once

// X11 / XWayland layer: click-through ARGB sprites, monitor metrics, cursor classification, input polling.
// Pure CPU software pipeline (XPutImage) - no GL / Vulkan / toolkit is ever loaded.

#include "cursor_match.h"
#include "mouse_play.h"
#include "../src/canvas2d.h"
#include "../src/laser.h"

#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#undef Always // Xlib macro collides with our enums

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace catlinux {

struct Rect {
    double left = 0, top = 0, right = 0, bottom = 0;
    double width() const { return right - left; }
    double height() const { return bottom - top; }
    bool contains(double x, double y) const { return x >= left && x < right && y >= top && y < bottom; }
    bool operator==(const Rect&) const = default;
};

struct Monitor {
    Rect rect;
    Rect work;
    int hz = 60;
};

struct PointerSample {
    double x = 0, y = 0;
    unsigned buttons = 0;       // Button1Mask | Button2Mask | Button3Mask
    bool overShellUi = false;   // pointer is over gnome-shell chrome that stacks above every X11 window
};

struct SystemCursorState {
    bool isText = false;
    bool isBusy = false;
    int resizeKind = -1; // -1=none, 0=NWSE, 1=NESW, 2=WE, 3=NS, 4=ALL
    int special = -1;    // -1=none, 5=not allowed, 6=crosshair (continues the resize numbers for drawing)
};

inline SystemCursorState classifyCursorName(const std::string& n) {
    static const std::map<std::string, int> kinds = {
        {"nwse-resize", 0}, {"nw-resize", 0}, {"se-resize", 0}, {"size_fdiag", 0}, {"size-fdiag", 0}, {"bd_double_arrow", 0},
        {"top_left_corner", 0}, {"bottom_right_corner", 0},
        {"nesw-resize", 1}, {"ne-resize", 1}, {"sw-resize", 1}, {"size_bdiag", 1}, {"size-bdiag", 1}, {"fd_double_arrow", 1},
        {"top_right_corner", 1}, {"bottom_left_corner", 1},
        {"ew-resize", 2}, {"e-resize", 2}, {"w-resize", 2}, {"col-resize", 2}, {"size_hor", 2}, {"size-hor", 2},
        {"sb_h_double_arrow", 2}, {"h_double_arrow", 2}, {"left_side", 2}, {"right_side", 2}, {"split_h", 2},
        {"ns-resize", 3}, {"n-resize", 3}, {"s-resize", 3}, {"row-resize", 3}, {"size_ver", 3}, {"size-ver", 3}, {"double_arrow", 3},
        {"sb_v_double_arrow", 3}, {"v_double_arrow", 3}, {"top_side", 3}, {"bottom_side", 3}, {"split_v", 3},
        {"size_all", 4}, {"fleur", 4}, {"all-scroll", 4}, {"move", 4}, {"all-resize", 4},
        {"text", 10}, {"xterm", 10}, {"ibeam", 10}, {"vertical-text", 10},
        {"not-allowed", 20}, {"no-drop", 20}, {"forbidden", 20}, {"crossed_circle", 20}, {"circle", 20},
        {"dnd-none", 20}, {"dnd-no-drop", 20},
        {"crosshair", 21}, {"cross", 21}, {"tcross", 21}, {"cross_reverse", 21}, {"cell", 21}, {"plus", 21},
        {"wait", 11}, {"watch", 11}, {"progress", 11}, {"left_ptr_watch", 11}, {"half-busy", 11},
    };
    SystemCursorState st;
    auto it = kinds.find(n);
    if (it == kinds.end()) return st;
    if (it->second == 10) st.isText = true;
    else if (it->second == 11) st.isBusy = true;
    else if (it->second >= 20) st.special = it->second - 15;
    else st.resizeKind = it->second;
    return st;
}

// Recognises an I-beam (upright or rotated) by outline, for cursors that arrive without a name. Its ends are its
// widest part or as wide as the stem; resize arrows, the look-alike, taper towards their tips.
inline bool looksLikeTextCursor(int w, int h, int hotX, int hotY, const uint8_t* alpha) {
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (alpha[y * w + x] < 110) continue;
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            y0 = std::min(y0, y); y1 = std::max(y1, y);
        }
    }
    if (x1 < 0) return false;
    bool rotated = x1 - x0 > y1 - y0;
    int len = (rotated ? x1 - x0 : y1 - y0) + 1, wide = (rotated ? y1 - y0 : x1 - x0) + 1;
    double hotAlong = rotated ? hotX - x0 : hotY - y0, hotAcross = rotated ? hotY - y0 : hotX - x0;
    if (len < 8 || len < wide * 1.3) return false;
    if (std::fabs(hotAlong - len * 0.5) > len * 0.25 || std::fabs(hotAcross - wide * 0.5) > std::max(2.0, wide * 0.3)) return false;
    auto rowWidth = [&](int i) { // opaque extent across the long axis
        int a = wide, b = -1;
        for (int j = 0; j < wide; ++j) {
            int px = rotated ? x0 + i : x0 + j, py = rotated ? y0 + j : y0 + i;
            if (alpha[py * w + px] >= 110) { a = std::min(a, j); b = std::max(b, j); }
        }
        return b - a + 1;
    };
    int endRows = std::max(2, len / 8), head = 0, tail = 0, stem = 0;
    for (int i = 0; i < endRows; ++i) {
        head = std::max(head, rowWidth(i));
        tail = std::max(tail, rowWidth(len - 1 - i));
    }
    for (int i = len * 3 / 10; i < len * 7 / 10; ++i) {
        int r = rowWidth(i);
        if (r <= 0) return false;
        stem = std::max(stem, r);
    }
    if (head < wide * 0.7 || tail < wide * 0.7) return false;
    return stem <= wide * 0.72 || len >= wide * 3; // serifs, or a plain bar
}

class X11Display {
public:
    ::Display* dpy = nullptr;
    int screen = 0;
    ::Window root = 0;
    Visual* visual = nullptr;
    Colormap colormap = 0;
    int xiOpcode = -1;
    int xfixesEvent = 0;
    int randrEvent = 0;
    Atom aClipboard = 0, aPrimary = XA_PRIMARY, aXdndSelection = 0;

    ~X11Display() { close(); }

    bool open() {
        dpy = XOpenDisplay(nullptr);
        if (!dpy) return false;
        // Foreign windows can vanish between two requests; never let that abort the process.
        XSetErrorHandler([](::Display*, XErrorEvent*) { return 0; });
        screen = DefaultScreen(dpy);
        root = RootWindow(dpy, screen);

        XVisualInfo vi{};
        if (!XMatchVisualInfo(dpy, screen, 32, TrueColor, &vi)) return false;
        visual = vi.visual;
        colormap = XCreateColormap(dpy, root, visual, AllocNone);

        int ev = 0, err = 0;
        if (!XFixesQueryExtension(dpy, &xfixesEvent, &err)) return false;
        int major = 5, minor = 0;
        XFixesQueryVersion(dpy, &major, &minor);
        if (major < 4) return false; // XFixesHideCursor needs 4.0

        if (XQueryExtension(dpy, "XInputExtension", &xiOpcode, &ev, &err)) {
            int xiMaj = 2, xiMin = 2;
            if (XIQueryVersion(dpy, &xiMaj, &xiMin) != Success) xiOpcode = -1;
        } else {
            xiOpcode = -1;
        }
        if (XRRQueryExtension(dpy, &randrEvent, &err)) XRRSelectInput(dpy, root, RRScreenChangeNotifyMask);

        aClipboard = atom("CLIPBOARD");
        aXdndSelection = atom("XdndSelection");
        aCompositor_ = atom(("_NET_WM_CM_S" + std::to_string(screen)).c_str());
        XFixesSelectSelectionInput(dpy, root, aClipboard, XFixesSetSelectionOwnerNotifyMask);
        XFixesSelectSelectionInput(dpy, root, aPrimary, XFixesSetSelectionOwnerNotifyMask);
        XFixesSelectSelectionInput(dpy, root, aXdndSelection, XFixesSetSelectionOwnerNotifyMask);
        XFixesSelectCursorInput(dpy, root, XFixesDisplayCursorNotifyMask);
        for (KeySym ks : {XK_Shift_L, XK_Shift_R, XK_Control_L, XK_Control_R, XK_Alt_L, XK_Alt_R, XK_Super_L,
                          XK_Super_R, XK_Meta_L, XK_Meta_R, XK_Caps_Lock, XK_Num_Lock, XK_ISO_Level3_Shift}) {
            if (KeyCode kc = XKeysymToKeycode(dpy, ks)) modifierKeys_[kc / 8] |= static_cast<char>(1 << (kc % 8));
        }
        refreshCompositor();
        return true;
    }

    void close() {
        if (!dpy) return;
        XCloseDisplay(dpy);
        dpy = nullptr;
    }

    Atom atom(const char* name) const { return XInternAtom(dpy, name, False); }

    bool composited() const { return composited_; }

    void refreshCompositor() {
        composited_ = XGetSelectionOwner(dpy, aCompositor_) != None;
        overlayWin_ = 0;
        if (!composited_) return;
        // gnome-shell draws its panel / menus / overview in the Composite overlay window, which always
        // stacks above ordinary windows. Knowing its id lets us tell when the pointer is on shell UI.
        if (windowManagerName().find("GNOME Shell") != std::string::npos) {
            int e = 0, r = 0;
            if (XCompositeQueryExtension(dpy, &e, &r)) {
                overlayWin_ = XCompositeGetOverlayWindow(dpy, root);
                XCompositeReleaseOverlayWindow(dpy, root);
            }
        }
    }

    // Raw events are the only passive global mouse hook that keeps working while other clients hold grabs.
    void selectRawInput(bool enable) {
        if (xiOpcode < 0) return;
        unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};
        if (enable) {
            XISetMask(bits, XI_RawButtonPress);
            XISetMask(bits, XI_RawButtonRelease);
            XISetMask(bits, XI_RawMotion);
        }
        XIEventMask mask{XIAllMasterDevices, static_cast<int>(sizeof(bits)), bits};
        XISelectEvents(dpy, root, &mask, 1);
        XFlush(dpy);
    }

    PointerSample queryPointer() const {
        ::Window r = 0, child = 0;
        int rx = 0, ry = 0, wx = 0, wy = 0;
        unsigned mask = 0;
        PointerSample s;
        XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask);
        s.x = rx;
        s.y = ry;
        s.buttons = mask & (Button1Mask | Button2Mask | Button3Mask);
        s.overShellUi = overlayWin_ != 0 && child == overlayWin_;
        return s;
    }

    struct KeySample { bool anyKey = false; bool ctrlV = false; };
    // Only answers "is some key held" / "is Ctrl+V held": no key logging, no keyboard hook.
    KeySample queryKeys() const {
        char keys[32];
        XQueryKeymap(dpy, keys);
        auto down = [&](KeySym ks) {
            KeyCode kc = XKeysymToKeycode(dpy, ks);
            return kc != 0 && (keys[kc / 8] & (1 << (kc % 8))) != 0;
        };
        KeySample s;
        for (int i = 0; i < 32; ++i) if (keys[i] & ~modifierKeys_[static_cast<size_t>(i)]) s.anyKey = true;
        s.ctrlV = s.anyKey && (down(XK_Control_L) || down(XK_Control_R)) && down(XK_v);
        return s;
    }

    // Desktop UI scale as published by the session (GNOME / KDE / XFCE all maintain Xft.dpi).
    double sessionScale() const {
        if (const char* env = std::getenv("CATCURSOR_SCALE")) {
            double v = std::atof(env);
            if (v >= 0.5 && v <= 4.0) return v;
        }
        double scale = 1.0;
        // XResourceManagerString() is cached at connect time, so read the live property instead.
        std::string res = stringProperty(root, XA_RESOURCE_MANAGER, XA_STRING);
        size_t p = res.find("Xft.dpi:");
        if (p != std::string::npos) {
            double dpi = std::atof(res.c_str() + p + 8);
            if (dpi >= 48.0 && dpi <= 384.0) scale = dpi / 96.0;
        }
        return std::max(1.0, std::round(scale * 4.0) / 4.0);
    }

    std::vector<Monitor> monitors() const {
        std::vector<Monitor> out;
        int n = 0;
        XRRMonitorInfo* mi = XRRGetMonitors(dpy, root, True, &n);
        XRRScreenResources* res = mi ? XRRGetScreenResourcesCurrent(dpy, root) : nullptr;
        for (int i = 0; mi && i < n; ++i) {
            if (mi[i].width <= 0 || mi[i].height <= 0) continue;
            Monitor m;
            m.rect = {double(mi[i].x), double(mi[i].y), double(mi[i].x + mi[i].width), double(mi[i].y + mi[i].height)};
            m.work = m.rect;
            if (res && mi[i].noutput > 0) m.hz = outputHz(res, mi[i].outputs[0]);
            out.push_back(m);
        }
        if (res) XRRFreeScreenResources(res);
        if (mi) XRRFreeMonitors(mi);
        if (out.empty()) {
            Monitor m;
            m.rect = m.work = {0, 0, double(DisplayWidth(dpy, screen)), double(DisplayHeight(dpy, screen))};
            out.push_back(m);
        }
        applyWorkAreas(out);
        return out;
    }

    void rootSize(double& w, double& h) const {
        ::Window r = 0;
        int x = 0, y = 0;
        unsigned uw = 0, uh = 0, b = 0, d = 0;
        XGetGeometry(dpy, root, &r, &x, &y, &uw, &uh, &b, &d);
        w = uw;
        h = uh;
    }

    // True when the focused window is fullscreen on the monitor that contains the cat.
    bool isFullscreenActiveOn(const Rect& mon) const {
        std::vector<long> act = longProperty(root, atom("_NET_ACTIVE_WINDOW"), XA_WINDOW);
        if (act.empty() || act[0] == 0) return false;
        ::Window w = static_cast<::Window>(act[0]);
        Atom fs = atom("_NET_WM_STATE_FULLSCREEN");
        bool isFs = false;
        for (long a : longProperty(w, atom("_NET_WM_STATE"), XA_ATOM)) if (static_cast<Atom>(a) == fs) isFs = true;
        if (!isFs) return false;
        XWindowAttributes wa{};
        if (!XGetWindowAttributes(dpy, w, &wa) || wa.map_state != IsViewable) return false;
        int rx = 0, ry = 0;
        ::Window c = 0;
        XTranslateCoordinates(dpy, w, root, 0, 0, &rx, &ry, &c);
        return mon.contains(rx + wa.width * 0.5, ry + wa.height * 0.5);
    }

    // Visible application windows, bottom to top, as the user sees them: with the title bar, without soft shadows.
    std::vector<std::pair<uint32_t, Rect>> windows() const {
        std::vector<std::pair<uint32_t, Rect>> out;
        std::vector<long> desk = longProperty(root, atom("_NET_CURRENT_DESKTOP"), XA_CARDINAL);
        for (long id : longProperty(root, atom("_NET_CLIENT_LIST_STACKING"), XA_WINDOW)) {
            ::Window w = static_cast<::Window>(id);
            std::vector<long> on = longProperty(w, atom("_NET_WM_DESKTOP"), XA_CARDINAL);
            if (!desk.empty() && !on.empty() && on[0] != desk[0] && (on[0] & 0xFFFFFFFFL) != 0xFFFFFFFFL) continue;
            std::vector<long> type = longProperty(w, atom("_NET_WM_WINDOW_TYPE"), XA_ATOM);
            if (!type.empty() && static_cast<Atom>(type[0]) != atom("_NET_WM_WINDOW_TYPE_NORMAL") &&
                static_cast<Atom>(type[0]) != atom("_NET_WM_WINDOW_TYPE_DIALOG")) continue;
            Rect r;
            if (windowRect(w, r)) out.emplace_back(static_cast<uint32_t>(w), r);
        }
        return out;
    }

    bool windowRect(::Window w, Rect& r) const {
        for (long a : longProperty(w, atom("_NET_WM_STATE"), XA_ATOM)) if (static_cast<Atom>(a) == atom("_NET_WM_STATE_HIDDEN")) return false;
        XWindowAttributes wa{};
        if (!XGetWindowAttributes(dpy, w, &wa) || wa.map_state != IsViewable) return false;
        int rx = 0, ry = 0;
        ::Window c = 0;
        if (!XTranslateCoordinates(dpy, w, root, 0, 0, &rx, &ry, &c)) return false;
        r = {double(rx), double(ry), double(rx + wa.width), double(ry + wa.height)};
        double sign = -1.0; // client-side shadows lie inside the window, title bars of the window manager outside
        std::vector<long> e = longProperty(w, atom("_GTK_FRAME_EXTENTS"), XA_CARDINAL);
        if (e.size() < 4) { e = longProperty(w, atom("_NET_FRAME_EXTENTS"), XA_CARDINAL); sign = 1.0; }
        if (e.size() >= 4) {
            r.left -= sign * e[0]; r.right += sign * e[1];
            r.top -= sign * e[2]; r.bottom += sign * e[3];
        }
        return true;
    }

    void invalidateCursor() { cursorDirty_ = true; }

    // For cursors that arrive as a picture only (w * h alpha bytes).
    SystemCursorState classifyOutline(int w, int h, int hotX, int hotY, const uint8_t* alpha) {
        SystemCursorState st;
        if (w <= 0 || h <= 0) return st;
        if (looksLikeTextCursor(w, h, hotX, hotY, alpha)) {
            st.isText = true;
            return st;
        }
        CursorOutline o = CursorOutline::of(w, h, hotX, hotY, [&](int x, int y) { return int(alpha[y * w + x]); });
        matcher_.loadOnce(XcursorGetTheme(dpy));
        std::string name = matcher_.match(o);
        if (!name.empty()) st = classifyCursorName(name);
        else st.resizeKind = o.resizeKind();
        static const bool debug = std::getenv("CATCURSOR_DEBUG") != nullptr;
        if (debug) {
            std::printf("cursor %dx%d hotspot %d,%d -> %s, arrow %d, special %d\n", w, h, hotX, hotY,
                        name.empty() ? "(no theme match)" : name.c_str(), st.resizeKind, st.special);
            for (int y = 0; o.valid && y < CursorOutline::N; ++y) {
                for (int x = 0; x < CursorOutline::N; ++x) std::putchar(" .:+#"[int(o.cell[size_t(y * CursorOutline::N + x)] * 4.0f)]);
                std::putchar('\n');
            }
            std::fflush(stdout);
        }
        return st;
    }

    const SystemCursorState& cursorState() {
        if (!cursorDirty_) return cursorState_;
        cursorDirty_ = false;
        cursorState_ = {};
        XFixesCursorImage* ci = XFixesGetCursorImage(dpy);
        if (!ci) return cursorState_;
        std::string name = ci->name ? ci->name : "";
        // Chromium / Electron upload cursors without a name: match pixels against the active Xcursor theme.
        if (name.empty()) name = matchThemeCursor(*ci);
        cursorState_ = classifyCursorName(name);
        if (name.empty()) { // not from the theme at all: judge by shape
            std::vector<uint8_t> alpha(size_t(ci->width) * ci->height);
            for (size_t i = 0; i < alpha.size(); ++i) alpha[i] = static_cast<uint8_t>(ci->pixels[i] >> 24);
            cursorState_ = classifyOutline(ci->width, ci->height, ci->xhot, ci->yhot, alpha.data());
        }
        XFree(ci);
        return cursorState_;
    }

private:
    static int outputHzFromMode(const XRRModeInfo& mode) {
        double v = mode.vTotal;
        if (mode.modeFlags & RR_DoubleScan) v *= 2.0;
        if (mode.modeFlags & RR_Interlace) v /= 2.0;
        if (mode.hTotal == 0 || v <= 0.0) return 60;
        int hz = static_cast<int>(std::lround(static_cast<double>(mode.dotClock) / (mode.hTotal * v)));
        return (hz >= 24 && hz <= 1000) ? hz : 60;
    }

    int outputHz(XRRScreenResources* res, RROutput output) const {
        int hz = 60;
        XRROutputInfo* oi = XRRGetOutputInfo(dpy, res, output);
        if (!oi) return hz;
        if (XRRCrtcInfo* ci = oi->crtc ? XRRGetCrtcInfo(dpy, res, oi->crtc) : nullptr) {
            for (int i = 0; i < res->nmode; ++i) if (res->modes[i].id == ci->mode) hz = outputHzFromMode(res->modes[i]);
            XRRFreeCrtcInfo(ci);
        }
        XRRFreeOutputInfo(oi);
        return hz;
    }

    void applyWorkAreas(std::vector<Monitor>& mons) const {
        std::vector<long> desk = longProperty(root, atom("_NET_CURRENT_DESKTOP"), XA_CARDINAL);
        long d = desk.empty() ? 0 : desk[0];
        // GNOME publishes exact per-monitor work areas; other WMs only one global rectangle.
        std::vector<long> wa = longProperty(root, atom(("_GTK_WORKAREAS_D" + std::to_string(d)).c_str()), XA_CARDINAL);
        if (wa.empty() && mons.size() == 1) {
            std::vector<long> all = longProperty(root, atom("_NET_WORKAREA"), XA_CARDINAL);
            size_t off = static_cast<size_t>(std::max(0L, d)) * 4;
            if (all.size() >= off + 4) wa.assign(all.begin() + long(off), all.begin() + long(off) + 4);
        }
        for (size_t i = 0; i + 3 < wa.size(); i += 4) {
            Rect r{double(wa[i]), double(wa[i + 1]), double(wa[i] + wa[i + 2]), double(wa[i + 1] + wa[i + 3])};
            for (auto& m : mons) {
                if (m.rect.contains((r.left + r.right) * 0.5, (r.top + r.bottom) * 0.5)) m.work = r;
            }
        }
    }

    std::vector<long> longProperty(::Window w, Atom prop, Atom type) const {
        Atom t = 0;
        int fmt = 0;
        unsigned long n = 0, after = 0;
        unsigned char* data = nullptr;
        std::vector<long> out;
        if (XGetWindowProperty(dpy, w, prop, 0, 256, False, type, &t, &fmt, &n, &after, &data) == Success && data) {
            if (fmt == 32) out.assign(reinterpret_cast<long*>(data), reinterpret_cast<long*>(data) + n);
        }
        if (data) XFree(data);
        return out;
    }

    std::string stringProperty(::Window w, Atom prop, Atom type) const {
        Atom t = 0;
        int fmt = 0;
        unsigned long n = 0, after = 0;
        unsigned char* data = nullptr;
        std::string out;
        if (XGetWindowProperty(dpy, w, prop, 0, 65536, False, type, &t, &fmt, &n, &after, &data) == Success && data) {
            if (fmt == 8) out.assign(reinterpret_cast<char*>(data), n);
        }
        if (data) XFree(data);
        return out;
    }

    std::string windowManagerName() const {
        std::vector<long> chk = longProperty(root, atom("_NET_SUPPORTING_WM_CHECK"), XA_WINDOW);
        if (chk.empty()) return {};
        return stringProperty(static_cast<::Window>(chk[0]), atom("_NET_WM_NAME"), atom("UTF8_STRING"));
    }

    struct ThemeCursor { std::string name; int w, h, hx, hy; uint64_t hash; };

    template <typename T>
    static uint64_t hashPixels(const T* px, size_t n) {
        uint64_t h = 1469598103934665603ULL;
        for (size_t i = 0; i < n; ++i) h = (h ^ (static_cast<uint64_t>(px[i]) & 0xFFFFFFFFu)) * 1099511628211ULL;
        return h;
    }

    std::string matchThemeCursor(const XFixesCursorImage& ci) {
        if (themeCursors_.empty()) loadThemeCursors();
        uint64_t h = hashPixels(ci.pixels, size_t(ci.width) * ci.height);
        for (const auto& t : themeCursors_) {
            if (t.w == ci.width && t.h == ci.height && t.hx == ci.xhot && t.hy == ci.yhot && t.hash == h) return t.name;
        }
        return {};
    }

    void loadThemeCursors() {
        themeCursors_.push_back({}); // sentinel: only ever try once
        int def = XcursorGetDefaultSize(dpy);
        const char* theme = XcursorGetTheme(dpy);
        for (const char* n : {"text", "xterm", "wait", "watch", "progress", "ew-resize", "col-resize", "ns-resize",
                              "row-resize", "nwse-resize", "nesw-resize", "sb_h_double_arrow", "sb_v_double_arrow"}) {
            int lastNominal = 0;
            for (int sz : {def, 24, 32, 48, 64}) {
                XcursorImages* imgs = XcursorLibraryLoadImages(n, theme, sz);
                if (!imgs) continue;
                for (int i = 0; i < imgs->nimage; ++i) {
                    const XcursorImage* im = imgs->images[i];
                    if (static_cast<int>(im->size) == lastNominal) break;
                    themeCursors_.push_back({n, int(im->width), int(im->height), int(im->xhot), int(im->yhot),
                                             hashPixels(im->pixels, size_t(im->width) * im->height)});
                }
                if (imgs->nimage > 0) lastNominal = static_cast<int>(imgs->images[0]->size);
                XcursorImagesDestroy(imgs);
            }
        }
    }

    Atom aCompositor_ = 0;
    bool composited_ = false;
    ::Window overlayWin_ = 0;
    std::array<char, 32> modifierKeys_{};
    bool cursorDirty_ = true;
    CursorMatcher matcher_;
    SystemCursorState cursorState_;
    std::vector<ThemeCursor> themeCursors_;
};

// Click-through override-redirect ARGB window fed from a CPU canvas.
class LayeredSprite {
public:
    ~LayeredSprite() { destroy(); }

    bool create(X11Display& x, const char* title) {
        if (win_) return true;
        x_ = &x;
        XSetWindowAttributes a{};
        a.override_redirect = True;
        a.background_pixel = 0;
        a.border_pixel = 0;
        a.colormap = x.colormap;
        a.event_mask = ExposureMask;
        win_ = XCreateWindow(x.dpy, x.root, -100, -100, 16, 16, 0, 32, InputOutput, x.visual,
                             CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWColormap | CWEventMask, &a);
        if (!win_) return false;
        XStoreName(x.dpy, win_, title);
        XClassHint ch{const_cast<char*>("catcursor"), const_cast<char*>("CatCursor")};
        XSetClassHint(x.dpy, win_, &ch);
        Atom type = x.atom("_NET_WM_WINDOW_TYPE_DND");
        XChangeProperty(x.dpy, win_, x.atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<unsigned char*>(&type), 1);
        XserverRegion empty = XFixesCreateRegion(x.dpy, nullptr, 0);
        XFixesSetWindowShapeRegion(x.dpy, win_, ShapeInput, 0, 0, empty);
        XFixesDestroyRegion(x.dpy, empty);
        gc_ = XCreateGC(x.dpy, win_, 0, nullptr);
        return true;
    }

    void destroy() {
        if (win_ && x_ && x_->dpy) {
            XFreeGC(x_->dpy, gc_);
            XDestroyWindow(x_->dpy, win_);
        }
        win_ = 0;
        visible_ = false;
        freeBuffers();
    }

    void ensureSize(int w, int h) {
        if (canvas_.width() == w && canvas_.height() == h) return;
        canvas_.resize(w, h, nullptr);
    }

    void hide(bool dropBuffers = false) {
        if (win_ && visible_) {
            XUnmapWindow(x_->dpy, win_);
            visible_ = false;
        }
        if (dropBuffers) freeBuffers();
    }

    // Presents the sprite's own canvas with a global opacity multiplier.
    void present(double x, double y, uint8_t alpha = 255) {
        presentPixels(canvas_.pixels(), canvas_.width(), canvas_.height(), x, y, alpha, true);
    }

    // Re-uploads only when `changed`; otherwise it is a plain window move.
    void presentPixels(const uint32_t* px, int w, int h, double x, double y, uint8_t alpha, bool changed) {
        if (!win_ || !px || w <= 0 || h <= 0) return;
        int ix = static_cast<int>(std::lround(x)), iy = static_cast<int>(std::lround(y));
        if (w != outW_ || h != outH_) {
            outW_ = w;
            outH_ = h;
            out_.assign(static_cast<size_t>(w) * h, 0u);
            XMoveResizeWindow(x_->dpy, win_, ix, iy, static_cast<unsigned>(w), static_cast<unsigned>(h));
            dirtyTop_ = 0;
            dirtyBottom_ = h;
            changed = true;
        } else if (ix != posX_ || iy != posY_) {
            XMoveWindow(x_->dpy, win_, ix, iy);
        }
        posX_ = ix;
        posY_ = iy;
        if (!visible_) {
            XMapWindow(x_->dpy, win_);
            visible_ = true;
            changed = true;
            dirtyTop_ = 0;
            dirtyBottom_ = h;
        }
        if (changed || alpha != lastAlpha_) {
            composeRows(px, w, h, alpha);
            lastAlpha_ = alpha;
            upload(std::min(dirtyTop_, top_), std::max(dirtyBottom_, bottom_));
            dirtyTop_ = top_;
            dirtyBottom_ = bottom_;
            if (!x_->composited()) applyBoundingShape();
            else clearBoundingShape();
        }
    }

    // Repaint after Expose (only happens without a compositor or right after mapping).
    void onExpose() { if (visible_ && outH_ > 0) upload(0, outH_); }

    cat::Canvas2D& canvas() { return canvas_; }
    ::Window window() const { return win_; }
    bool visible() const { return visible_; }
    uint8_t alpha() const { return visible_ ? lastAlpha_ : 0; } // as last presented
    int width() const { return outW_; }
    double x() const { return posX_; }
    double y() const { return posY_; }

private:
    void freeBuffers() {
        canvas_.resize(0, 0, nullptr);
        std::vector<uint32_t>().swap(out_);
        outW_ = outH_ = 0;
    }

    void composeRows(const uint32_t* px, int w, int h, uint32_t alpha) {
        top_ = h;
        bottom_ = 0;
        uint32_t m = alpha + (alpha >> 7); // 0..256
        for (int y = 0; y < h; ++y) {
            const uint32_t* s = px + static_cast<size_t>(y) * w;
            uint32_t* d = out_.data() + static_cast<size_t>(y) * w;
            uint32_t any = 0;
            for (int x = 0; x < w; ++x) {
                uint32_t p = s[x];
                uint32_t rb = (((p & 0x00FF00FFu) * m) >> 8) & 0x00FF00FFu;
                uint32_t ag = (((p >> 8) & 0x00FF00FFu) * m) & 0xFF00FF00u;
                d[x] = rb | ag;
                any |= p;
            }
            if (any) {
                top_ = std::min(top_, y);
                bottom_ = y + 1;
            }
        }
        if (top_ >= bottom_) top_ = bottom_ = 0;
    }

    void upload(int y0, int y1) {
        if (y1 <= y0) return;
        XImage img{};
        img.width = outW_;
        img.height = outH_;
        img.format = ZPixmap;
        img.data = reinterpret_cast<char*>(out_.data());
        const uint16_t probe = 1;
        img.byte_order = *reinterpret_cast<const uint8_t*>(&probe) ? LSBFirst : MSBFirst;
        img.bitmap_bit_order = img.byte_order;
        img.bitmap_unit = 32;
        img.bitmap_pad = 32;
        img.depth = 32;
        img.bits_per_pixel = 32;
        img.bytes_per_line = outW_ * 4;
        if (!XInitImage(&img)) return;
        XPutImage(x_->dpy, win_, gc_, &img, 0, y0, 0, y0, static_cast<unsigned>(outW_), static_cast<unsigned>(y1 - y0));
    }

    // Without a compositor there is no per-pixel alpha: cut the window to the solid silhouette instead.
    void applyBoundingShape() {
        std::vector<XRectangle> rects;
        for (int y = top_; y < bottom_; ++y) {
            const uint32_t* row = out_.data() + static_cast<size_t>(y) * outW_;
            for (int x = 0; x < outW_;) {
                if ((row[x] >> 24) < 96u) { ++x; continue; }
                int s = x;
                while (x < outW_ && (row[x] >> 24) >= 96u) ++x;
                rects.push_back({short(s), short(y), static_cast<unsigned short>(x - s), 1});
            }
        }
        XserverRegion r = XFixesCreateRegion(x_->dpy, rects.data(), static_cast<int>(rects.size()));
        XFixesSetWindowShapeRegion(x_->dpy, win_, ShapeBounding, 0, 0, r);
        XFixesDestroyRegion(x_->dpy, r);
        shaped_ = true;
    }

    void clearBoundingShape() {
        if (!shaped_) return;
        XFixesSetWindowShapeRegion(x_->dpy, win_, ShapeBounding, 0, 0, None);
        shaped_ = false;
    }

    X11Display* x_ = nullptr;
    ::Window win_ = 0;
    GC gc_ = nullptr;
    cat::Canvas2D canvas_;
    std::vector<uint32_t> out_;
    int outW_ = 0, outH_ = 0;
    int posX_ = -100, posY_ = -100;
    int top_ = 0, bottom_ = 0;
    int dirtyTop_ = 0, dirtyBottom_ = 0;
    uint8_t lastAlpha_ = 255;
    bool visible_ = false;
    bool shaped_ = false;
};

// Draws the catnip wand / laser dot / little mouse / resize arrow at the pointer. Hiding the native cursor is the caller's job.
class CursorOverlay {
public:
    static constexpr double CANVAS = 36.0; // 32 logical units + 2 margin on each side
    static constexpr double PAD = 2.0;
    static constexpr int kTextPointer = 7;

    bool create(X11Display& x) { return sprite_.create(x, "CatCursor pointer"); }
    void destroy() { sprite_.destroy(); }
    void hide() { sprite_.hide(); }
    LayeredSprite& sprite() { return sprite_; }

    // kind: -1 = the style's own pointer, 0..4 = resize / move arrows, 5 = not allowed, 6 = crosshair, 7 = text
    void update(cat::CursorStyle style, int qx, int qy, int kind, double px, double py, double scale) {
        if (std::fabs(scale - scale_) > 0.001) {
            clearCache(scale);
        }
        int key;
        hotX_ = hotY_ = 16.0 + PAD;
        bool red = style == cat::CursorStyle::LaserDot;
        int tint = red ? 1 : style == cat::CursorStyle::Dot ? 2 : style == static_cast<cat::CursorStyle>(kMouseCursorStyle) ? 3 : 0;
        if (kind >= 0) {
            key = 100 + kind + tint * 10;
        } else if (red) {
            key = 200;
        } else if (style == cat::CursorStyle::Dot) {
            key = 201;
        } else {
            key = (qy + cat::LaserCursor::QY_HALF) * cat::LaserCursor::QX_CNT + qx + cat::LaserCursor::QX_HALF;
            hotX_ = cat::LaserCursor::HOT_X + PAD;
            hotY_ = cat::LaserCursor::HOT_Y + PAD;
        }
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            it = cache_.emplace(key, cat::Canvas2D{}).first;
            cat::Canvas2D& c = it->second;
            int phys = static_cast<int>(std::lround(CANVAS * scale));
            c.resize(phys, phys, nullptr);
            c.clear();
            double o = PAD * scale;
            if (kind == 5) drawNotAllowed(c, o + 16.0 * scale, o + 16.0 * scale, scale);
            else if (kind == 6) drawCrosshair(c, o + 16.0 * scale, o + 16.0 * scale, scale, cat::RGBA::fromHex(kTints[tint]));
            else if (kind == kTextPointer) drawTextBar(c, o + 16.0 * scale, o + 16.0 * scale, scale, cat::RGBA::fromHex(kTints[tint]));
            else if (kind >= 0) {
                cat::LaserCursor::drawResizeArrow(c, o, o, scale, kind, red);
                if (tint >= 2) recolorGreen(const_cast<uint32_t*>(c.pixels()), phys * phys, kTints[tint]);
            }
            else if (key == 200) cat::LaserCursor::drawLaserDot(c, o, o, scale);
            else if (key == 201) cat::LaserCursor::drawDot(c, o, o, scale);
            else cat::LaserCursor::drawCatnipWand(c, o, o, scale, double(qx) / cat::LaserCursor::QX_HALF,
                                                  double(qy) / cat::LaserCursor::QY_HALF);
        }
        const cat::Canvas2D& c = it->second;
        sprite_.presentPixels(c.pixels(), c.width(), c.height(), px - hotX_ * scale, py - hotY_ * scale, 255,
                              key != shownKey_ || shown_ != &c);
        shownKey_ = key;
        shown_ = &c;
    }

    // The little mouse is alive, so it is painted on demand instead of being cached. nullptr = show nothing for now.
    void updateMouse(const MousePose* pose, long frame, double px, double py, double scale) {
        if (std::fabs(scale - scale_) > 0.001) clearCache(scale);
        hotX_ = hotY_ = MouseSprite::CANVAS * 0.5;
        if (!pose) frame = -1;
        int phys = static_cast<int>(std::lround(MouseSprite::CANVAS * scale));
        bool repaint = shown_ != &mouse_ || frame != mouseFrame_ || mouse_.width() != phys;
        if (repaint) {
            if (mouse_.width() != phys) mouse_.resize(phys, phys, nullptr);
            mouse_.resetState();
            mouse_.clear();
            if (pose) MouseSprite::draw(mouse_, hotX_ * scale, hotY_ * scale, scale, *pose);
            mouseFrame_ = frame;
            shown_ = &mouse_;
            shownKey_ = -1;
        }
        sprite_.presentPixels(mouse_.pixels(), phys, phys, px - hotX_ * scale, py - hotY_ * scale, 255, repaint);
    }

    // Low-latency path: follow raw motion between animation frames without touching pixels.
    void moveTo(double px, double py) {
        if (!sprite_.visible() || !shown_) return;
        const cat::Canvas2D& c = *shown_;
        sprite_.presentPixels(c.pixels(), c.width(), c.height(), px - hotX_ * scale_, py - hotY_ * scale_, 255, false);
    }

private:
    static constexpr uint32_t kTints[4] = {0x189E43, 0xE82D35, 0x2B2E36, 0x7E8798}; // wand, laser, black dot, mouse

    static void drawNotAllowed(cat::Canvas2D& c, double x, double y, double s) {
        for (int pass = 0; pass < 2; ++pass) {
            c.setStrokeStyle(cat::RGBA::fromHex(pass ? 0xE03B3B : 0xFFFFFF));
            c.setLineWidth((pass ? 2.9 : 6.0) * s);
            c.beginPath();
            c.arc(x, y, 8.4 * s, 0.0, cat::TAU);
            c.closePath();
            c.stroke();
            c.beginPath();
            c.moveTo(x - 5.6 * s, y - 5.6 * s);
            c.lineTo(x + 5.6 * s, y + 5.6 * s);
            c.stroke();
        }
    }

    static void drawCrosshair(cat::Canvas2D& c, double x, double y, double s, cat::RGBA col) {
        for (int pass = 0; pass < 2; ++pass) {
            c.setStrokeStyle(pass ? col : cat::RGBA::fromHex(0xFFFFFF));
            c.setLineWidth((pass ? 1.9 : 4.6) * s);
            for (int i = 0; i < 2; ++i) {
                c.beginPath();
                c.moveTo(x - (i ? 0.0 : 10.0) * s, y - (i ? 10.0 : 0.0) * s);
                c.lineTo(x + (i ? 0.0 : 10.0) * s, y + (i ? 10.0 : 0.0) * s);
                c.stroke();
            }
        }
    }

    // I-beam with the hotspot in the middle of the stem
    static void drawTextBar(cat::Canvas2D& c, double x, double y, double s, cat::RGBA col) {
        for (int pass = 0; pass < 2; ++pass) {
            c.setStrokeStyle(pass ? col : cat::RGBA::fromHex(0xFFFFFF));
            c.setLineWidth((pass ? 1.9 : 4.4) * s);
            c.beginPath();
            c.moveTo(x, y - 8.0 * s);
            c.lineTo(x, y + 8.0 * s);
            c.stroke();
            for (double end : {-1.0, 1.0}) {
                c.beginPath();
                c.moveTo(x - 3.8 * s, y + end * 9.6 * s);
                c.quadraticCurveTo(x - 0.6 * s, y + end * 9.6 * s, x, y + end * 7.6 * s);
                c.quadraticCurveTo(x + 0.6 * s, y + end * 9.6 * s, x + 3.8 * s, y + end * 9.6 * s);
                c.stroke();
            }
        }
    }

    // The shared arrows come in green and red. Every green pixel is white mixed with 0x189E43, so the share of
    // green can be read off the red channel and given another colour (premultiplied ARGB).
    static void recolorGreen(uint32_t* px, int count, uint32_t rgb) {
        for (int i = 0; i < count; ++i) {
            double a = px[i] >> 24, r = (px[i] >> 16) & 255, g = (px[i] >> 8) & 255;
            if (a <= 0.0 || g - r < 2.0) continue;
            double k = std::clamp((a - r) / (a * (255.0 - 0x18) / 255.0), 0.0, 1.0);
            uint32_t out = uint32_t(a) << 24;
            for (int sh : {16, 8, 0}) {
                double target = double((rgb >> sh) & 255u) / 255.0;
                out |= uint32_t(std::lround(a * (1.0 - k + k * target))) << sh;
            }
            px[i] = out;
        }
    }

    void clearCache(double scale) {
        shown_ = nullptr;
        shownKey_ = -1;
        cache_.clear();
        scale_ = scale;
    }

    LayeredSprite sprite_;
    std::map<int, cat::Canvas2D> cache_;
    cat::Canvas2D mouse_;
    const cat::Canvas2D* shown_ = nullptr; // what the window shows now: a cached cursor or the mouse
    long mouseFrame_ = 0;
    double scale_ = 0.0;
    double hotX_ = 0.0, hotY_ = 0.0;
    int shownKey_ = -1;
};

} // namespace catlinux
