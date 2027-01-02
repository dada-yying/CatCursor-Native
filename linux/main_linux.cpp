// CatCursor Native - Linux (Ubuntu) front end.
// Shares the C++20 renderer and 22-clip state machine with Windows / macOS; everything here is platform glue.

#include "../src/app_version.h"
#include "../src/canvas2d.h"
#include "../src/cat_clips.h"
#include "../src/cat_controller.h"
#include "../src/cat_pose.h"
#include "../src/cat_rig.h"
#include "../src/laser.h"
#include "../src/yarn.h"

#include "cat_acts.h"
#include "cat_roam.h"
#include "linux_bus.h"
#include "linux_png.h"
#include "linux_x11.h"
#include "pawprints.h"
#include "updater.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

using namespace catlinux;

double nowMs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

std::string envStr(const char* k) {
    const char* v = std::getenv(k);
    return v ? v : "";
}

std::string selfExe() {
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    std::string s = ec ? std::string("catcursor") : p.string();
    static const std::string gone = " (deleted)"; // the file was replaced by an update
    if (s.size() > gone.size() && s.compare(s.size() - gone.size(), gone.size(), gone) == 0) s.resize(s.size() - gone.size());
    return s;
}

std::string configHome() {
    std::string x = envStr("XDG_CONFIG_HOME");
    return !x.empty() ? x : envStr("HOME") + "/.config";
}

bool isWaylandSession() {
    std::string t = envStr("XDG_SESSION_TYPE");
    if (t == "x11") return false;
    return t == "wayland" || !envStr("WAYLAND_DISPLAY").empty();
}

bool isSystemChinese() {
    for (const char* k : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        std::string v = envStr(k);
        if (!v.empty()) return v.rfind("zh", 0) == 0;
    }
    return false;
}

double residentMb() {
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("RssAnon:", 0) == 0) return std::atof(line.c_str() + 8) / 1024.0;
    }
    return 0.0;
}

// ---- Autostart (XDG) ----

std::string autostartPath() { return configHome() + "/autostart/catcursor.desktop"; }

bool isAutoStartEnabled() {
    std::error_code ec;
    return fs::exists(autostartPath(), ec);
}

void setAutoStart(bool on) {
    std::error_code ec;
    if (!on) {
        fs::remove(autostartPath(), ec);
        return;
    }
    fs::create_directories(configHome() + "/autostart", ec);
    std::string exec = "\"";
    for (char c : selfExe()) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') exec += "\\\\"; // desktop-entry string + Exec quoting
        if (c == '%') exec += '%';
        exec += c;
    }
    exec += "\"";
    std::ofstream(autostartPath(), std::ios::trunc)
        << "[Desktop Entry]\nType=Application\nName=CatCursor\nExec=" << exec
        << "\nIcon=catcursor\nTerminal=false\nX-GNOME-Autostart-Delay=2\n";
}

void spawnDetached(const std::vector<std::string>& args) {
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            setsid();
            sigset_t none;
            sigemptyset(&none);
            sigprocmask(SIG_SETMASK, &none, nullptr);
            std::vector<char*> av;
            for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
            av.push_back(nullptr);
            execvp(av[0], av.data());
        }
        _exit(0);
    }
    if (pid > 0) waitpid(pid, nullptr, 0);
}

enum class YarnMode : int { Always = 0, HideOnFileDrag = 1, Disabled = 2 };
enum class LangMode : int { Auto = 0, Zh = 1, En = 2 };

struct SpriteBox { double dipSize, anchorX, anchorY, yarnDip; };

SpriteBox spriteBoxForSize(int sizeVal) {
    if (sizeVal <= 55) return {200.0, 100.0, 127.0, 180.0};
    if (sizeVal <= 78) return {240.0, 120.0, 152.0, 220.0};
    return {300.0, 150.0, 190.0, 300.0};
}

enum Cmd : int {
    CMD_COAT = 1000,        // + CatCoat
    CMD_SIZE = 1100,        // + 55 / 78 / 116
    CMD_CURSOR = 1300,      // + CursorStyle
    CMD_YARN = 1400,        // + YarnMode
    CMD_LANG = 1500,        // + LangMode
    CMD_FPS = 1600,         // + 0 / 30 / 60
    CMD_AUTO_FS = 1701,
    CMD_FUN_ANIMS,
    CMD_PAW_PADS,
    CMD_PAWPRINTS,
    CMD_TEXT_FADE,
    CMD_AVOID_CURSOR,
    CMD_AUTOSTART,
    CMD_CHECK_UPDATES,
    CMD_ROAM,
    CMD_COME_HERE,
    CMD_OPEN_REPO,
    CMD_TOGGLE,
    CMD_EXIT,
    CMD_ACT = 1800,         // + Act
    CMD_OPACITY = 2000,     // + percent
    CMD_FOLLOW = 3000,      // + speed percent or kFollowSpeedClassic
    CMD_DISTANCE = 3500,    // + distance percent
};

struct Settings {
    cat::CatCoat coat = cat::CatCoat::Calico;
    int sizeVal = 78;
    int fpsCap = 0; // 0 = auto
    cat::CursorStyle cursorStyle = cat::CursorStyle::CatnipWand;
    bool autoPauseFullscreen = true;
    YarnMode yarnMode = YarnMode::HideOnFileDrag;
    int hideFromCapture = 0; // unsupported on Linux; kept so preferences.txt stays portable across platforms
    bool funAnimations = true;
    bool fadeOnTextSelect = true;
    LangMode langMode = LangMode::Auto;
    int opacityPct = 100;
    int followSpeed = cat::kFollowSpeedDefault;
    bool showPawprints = false;
    bool showPawPads = true;
    int pauseHotkey = 0;     // not available on Linux; kept for the same reason as hideFromCapture
    int followDistance = cat::kDistanceDefault;
    bool avoidCursor = true;
    bool roaming = false;    // Linux only: kept on a named line at the end, clear of the shared numbers

    bool operator==(const Settings&) const = default;

    // Same line-based format as Windows / macOS.
    bool load(const std::string& path) {
        std::ifstream f(path);
        std::string c;
        int s = 0;
        if (!f || !std::getline(f, c) || !(f >> s)) return false;
        if (c.find("orange") != std::string::npos) coat = cat::CatCoat::Orange;
        else if (c.find("black") != std::string::npos) coat = cat::CatCoat::Black;
        else if (c.find("jianzhou") != std::string::npos) coat = cat::CatCoat::Jianzhou;
        else coat = cat::CatCoat::Calico;
        if (s == 55 || s == 78 || s == 116) sizeVal = s;
        auto next = [&](auto valid, auto store) { int v = 0; if (f >> v && valid(v)) store(v); };
        auto range = [](int lo, int hi) { return [lo, hi](int v) { return v >= lo && v <= hi; }; };
        next([](int v) { return v == 0 || v == 30 || v == 60; }, [&](int v) { fpsCap = v; });
        next([](int v) { return (v >= 0 && v <= 4) || v == kMouseCursorStyle; }, [&](int v) {
            cursorStyle = v == 2 ? cat::CursorStyle::CatnipWand : static_cast<cat::CursorStyle>(v);
        });
        next(range(0, 1), [&](int v) { autoPauseFullscreen = v; });
        next(range(0, 2), [&](int v) { yarnMode = static_cast<YarnMode>(v); });
        next(range(0, 1), [&](int v) { hideFromCapture = v; });
        next(range(0, 1), [&](int v) { funAnimations = v; });
        next(range(0, 1), [&](int v) { fadeOnTextSelect = v; });
        next(range(0, 2), [&](int v) { langMode = static_cast<LangMode>(v); });
        next(range(20, 100), [&](int v) { opacityPct = v; });
        next(range(0, cat::kFollowSpeedMaxPct), [&](int v) { followSpeed = cat::normalizeFollowSpeed(v); });
        next(range(0, 1), [&](int v) { showPawprints = v; });
        next(range(0, 1), [&](int v) { showPawPads = v; });
        next([](int) { return true; }, [&](int v) { pauseHotkey = v; });
        next([](int) { return true; }, [&](int v) { followDistance = cat::normalizeDistance(v); });
        next(range(0, 1), [&](int v) { avoidCursor = v; });
        f.clear();
        for (std::string line; std::getline(f, line);) if (line == "linux-roaming") roaming = true;
        return true;
    }

    bool save(const std::string& path) const {
        std::ofstream f(path, std::ios::trunc);
        static const char* names[] = {"black", "orange", "calico", "jianzhou"};
        int ci = coat == cat::CatCoat::Black ? 0 : coat == cat::CatCoat::Orange ? 1 : coat == cat::CatCoat::Calico ? 2 : 3;
        f << names[ci] << "\n" << sizeVal << "\n" << fpsCap << "\n" << static_cast<int>(cursorStyle) << "\n"
          << autoPauseFullscreen << "\n" << static_cast<int>(yarnMode) << "\n" << hideFromCapture << "\n"
          << funAnimations << "\n" << fadeOnTextSelect << "\n" << static_cast<int>(langMode) << "\n"
          << opacityPct << "\n" << followSpeed << "\n" << showPawprints << "\n" << showPawPads << "\n"
          << pauseHotkey << "\n" << followDistance << "\n" << avoidCursor << "\n";
        if (roaming) f << "linux-roaming\n";
        f.flush();
        return f.good();
    }
};

struct App {
    X11Display x;
    SessionBus bus;
    Settings cfg;
    bool keepPrefs = true; // off in the self-test: it must not touch the user's settings

    cat::RasterScratch scratch;
    LayeredSprite catWin, yarnWin, flyWin;
    LayeredSprite yarnBack; // shows the ball while it is behind the cat, see prepareBelow()
    CursorOverlay cursor;
    cat::CatRig rig;
    std::unique_ptr<cat::CatController> ctrl;
    cat::YarnBall yarn;

    struct PawSlot {
        LayeredSprite win;
        bool active = false;
        double bornMs = 0, px = 0, py = 0;
        uint8_t alpha = 0;
    };
    static constexpr double PAW_LIFE_MS = 1450.0;
    std::array<PawSlot, 6> paws;
    size_t pawNext = 0;
    bool pawsReady = false;
    Pawprints pawprints;

    // Session
    bool wayland = false;       // running through XWayland
    bool bridge = false;        // GNOME Shell bridge extension answered
    BridgeState bridgeState;
    bool haveBridgeState = false;
    double bridgeDeadlineMs = 0; // when to tell the user that the enabled extension never answered
    int sentBridge = -1;        // last mode * 2 + hide pushed to the bridge
    bool cursorHidden = false;  // XFixesHideCursor currently held (X11 sessions)
    bool closing = false, suspended = false, userPaused = false, autoPaused = false;

    // Monitor
    std::vector<Monitor> monitors;
    Monitor mon;
    bool haveMon = false;
    double scale = 1.0;
    double viewW = 1920.0, viewH = 1080.0;

    // Pointer / drag state
    PointerSample ptr;
    bool hasPrevPt = false;
    double prevX = 0, prevY = 0, lastMoveMs = 0;
    bool hasOrigin = false, suppressYarn = false, dndSincePress = false;
    double originX = 0, originY = 0;
    int resizeKind = -1;
    bool originIsText = false, textSelecting = false;
    bool dragging = false, filePush = false, filePushGrabbed = false, resizeTug = false, resizeTugGrabbed = false;
    bool yarnActive = false, yarnHeld = false, yarnGrabbed = false, yarnInFront = false;
    double yarnReleasedMs = 0, yarnGripTime = 0;

    // Fading
    SystemCursorState sysCursor;
    SystemCursorState shellCursor; // Wayland: the cursor as the shell extension reports it
    bool overXWindow = false;      // Wayland: the pointer is over a window that runs through XWayland
    double xPtrX = 0, xPtrY = 0, sinceXMotion = 0, lastPtrX = 0, lastPtrY = 0;
    double lastBusyMs = -1e9, busySinceMs = 0, textHoverSinceMs = 0, textLeftSinceMs = 0, lastKeyMs = -1e9, lastKeyPollMs = 0;
    bool textHover = false, prevPaste = false;
    double catAlpha = 255.0, catAlphaTarget = 255.0;

    // Elastic wand
    bool wandInited = false;
    double wLastX = 0, wLastY = 0, wVx = 0, wVy = 0, wBx = 0, wBy = 0, wBvx = 0, wBvy = 0, wSwapMs = 0;
    int wQx = 0, wQy = 0;
    double wandHitIn = 0, wandHitDir = 1;

    // Little mouse pointer
    MousePlay mouse;

    // Idle acts, treats and toys
    CatActs acts{static_cast<uint32_t>(time(nullptr))};

    // Roaming: the cat has a will of its own
    CatRoam roam{static_cast<uint32_t>(time(nullptr)) ^ 0x5bd1e995u};
    bool roamOn = false, roamFollowed = false; // roamFollowed: what the controller was last set up for
    std::vector<RoamWindow> roamWindows;    // on the cat's monitor
    std::vector<BridgeWindow> shellWindows; // Wayland: as reported by the shell
    double roamTickMs = 0, nextWindowsMs = 0, roamPrevX = 0, roamPrevY = 0;
    int sentWatch = -1;

    double catDrop = 0.0, catDropTarget = 0.0; // DIPs the cat is drawn lower so that it does not cover the pointer

    // Timing
    double lastTickMs = 0, nextFrameMs = 0, nextSlowMs = 0, nextRaiseMs = 0, lastOverlayMs = 0;
    double avgRenderMs = 2.0, fpsStartMs = 0, fpsWorstMs = 0, liveFps = 0, liveWorstMs = 0;
    int fpsFrames = 0;
    bool lowPower = false, throttled = false;

    // Update (a child process, only on request)
    int updateFd = -1;
    pid_t updatePid = -1;
    std::string updateOut, updateTag;

    // Our own file, to notice when a package manager replaces it
    struct stat exeStat{};
    bool haveExeStat = false;
    double exeChangedMs = 0, nextExeCheckMs = 0;
    bool restart = false;

    bool en() const { return cfg.langMode == LangMode::En || (cfg.langMode == LangMode::Auto && !isSystemChinese()); }
    std::string tr(const char* zh, const char* e) const { return en() ? e : zh; }
    double maxAlpha() const { return 255.0 * std::clamp(cfg.opacityPct, 20, 100) / 100.0; }
    bool mouseActive() const { return cfg.cursorStyle == static_cast<cat::CursorStyle>(kMouseCursorStyle); }
    bool wandActive() const { return cfg.cursorStyle == cat::CursorStyle::CatnipWand; }

    // ---- Preferences: preferences.txt next to the binary wins (portable), otherwise ~/.config/catcursor ----

    static std::string prefsPath() {
        std::error_code ec;
        fs::path portable = fs::path(selfExe()).parent_path() / "preferences.txt";
        if (fs::exists(portable, ec) && access(portable.c_str(), W_OK) == 0) return portable.string();
        return configHome() + "/catcursor/preferences.txt";
    }

    void savePrefs() const {
        if (!keepPrefs) return;
        std::error_code ec;
        fs::path p = prefsPath();
        fs::create_directories(p.parent_path(), ec);
        cfg.save(p.string());
    }

    // ---- Coordinates: globals are physical X pixels, the controller works in monitor-local DIPs ----

    double dipX(double px) const { return (px - mon.rect.left) / scale; }
    double dipY(double py) const { return (py - mon.rect.top) / scale; }

    double currentScale() const {
        if (bridge && haveBridgeState && envStr("CATCURSOR_SCALE").empty()) {
            // XWayland may render at a higher resolution than the shell's own coordinate space.
            return std::clamp(bridgeState.scale * bridgeRatio(), 1.0, 4.0);
        }
        return x.sessionScale();
    }

    double rootW = 0, rootH = 0;
    double bridgeRatio() const {
        return (bridgeState.stageW > 0 && rootW > 0) ? rootW / bridgeState.stageW : 1.0;
    }

    void samplePointer() {
        if (bridge) {
            if (!haveBridgeState) return;
            double r = bridgeRatio();
            ptr = {bridgeState.x * r, bridgeState.y * r, bridgeState.buttons, bridgeState.shellUi};
        } else {
            ptr = x.queryPointer();
        }
    }

    void reloadMonitors() {
        monitors = x.monitors();
        x.rootSize(rootW, rootH);
        if (withPointer() || !haveMon) updateMonitor(ptr.x, ptr.y, true);
        else updateMonitor((mon.rect.left + mon.rect.right) * 0.5, (mon.rect.top + mon.rect.bottom) * 0.5, true);
    }

    void updateMonitor(double px, double py, bool force = false) {
        if (!force && haveMon && mon.rect.contains(px, py)) return;
        const Monitor* hit = nullptr;
        double best = 1e18;
        for (const auto& m : monitors) {
            double dx = std::max({m.rect.left - px, 0.0, px - m.rect.right + 1});
            double dy = std::max({m.rect.top - py, 0.0, py - m.rect.bottom + 1});
            if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; hit = &m; }
        }
        if (!hit) return;
        double ns = currentScale();
        bool same = haveMon && hit->rect == mon.rect && std::fabs(ns - scale) < 1e-4;
        Monitor old = mon;
        double oldScale = scale;
        bool had = haveMon;
        mon = *hit;
        if (same) return;
        haveMon = true;
        scale = ns;
        viewW = mon.rect.width() / scale;
        viewH = mon.rect.height() / scale;
        if (ctrl) {
            if (had) ctrl->remapMonitor(old.rect.left, old.rect.top, oldScale, mon.rect.left, mon.rect.top, scale, viewW, viewH);
            else ctrl->setBounds(viewW, viewH);
        }
        if (yarnActive) {
            yarn.x = (yarn.x * oldScale + old.rect.left - mon.rect.left) / scale;
            yarn.z = (yarn.z * cat::YarnBall::SE * oldScale + old.rect.top - mon.rect.top) / scale / cat::YarnBall::SE;
            yarn.setBounds(0.0, viewW, 0.0, viewH, cfg.sizeVal / 100.0, false);
        }
        wandInited = false;
    }

    int phys(double dip) const { return std::max(16, static_cast<int>(std::lround(dip * scale))); }

    void ensureController(double now) {
        if (ctrl) return;
        ctrl = std::make_unique<cat::CatController>(dipX(ptr.x), dipY(ptr.y), cfg.sizeVal / 100.0, false, cfg.followDistance);
        ctrl->setAvoidCursor(cfg.avoidCursor);
        ctrl->setBounds(viewW, viewH);
        ctrl->setFollowSpeed(cfg.followSpeed);
        ctrl->setFunAnimations(cfg.funAnimations);
        lastTickMs = now - 16.0;
    }

    // ---- Roaming ----

    // The cat is where the pointer is: always, unless it roams and has something better to do.
    bool withPointer() const { return !roamOn || roam.following(); }

    CatRoam::Input roamInput(double now, bool moved) {
        CatRoam::Input in;
        const auto& p = ctrl->update(0.0, now);
        in.w = viewW; in.h = viewH;
        in.floor = mon.rect.bottom - mon.work.bottom >= 16.0 ? dipY(mon.work.bottom) : viewH;
        in.catX = p.x; in.catY = p.y; in.scale = p.scale;
        in.state = p.state;
        in.ptrX = dipX(ptr.x); in.ptrY = dipY(ptr.y);
        in.ptrHere = mon.rect.contains(ptr.x, ptr.y) && !ptr.overShellUi;
        in.ptrMoved = moved;
        in.ptrHeld = hasOrigin || dragging || mouse.holding() || (roam.following() && std::string_view(p.state) == "purr360");
        in.busy = textHover || typing(now) || (ptr.buttons & (Button1Mask | Button2Mask | Button3Mask)) != 0;
        in.toys = cfg.funAnimations;
        in.yarn = cfg.yarnMode != YarnMode::Disabled;
        in.acting = acts.playing() || acts.wanted() != Act{};
        in.windows = &roamWindows;
        return in;
    }

    void updateRoamWindows(double now) {
        if (wayland ? !bridge : now < nextWindowsMs) return;
        roamWindows.clear();
        auto add = [&](uint32_t id, double l, double t, double r, double b) {
            roamWindows.push_back({id, dipX(l), dipY(t), dipX(r), dipY(b)});
        };
        if (wayland) {
            double k = bridgeRatio();
            for (const auto& w : shellWindows) add(w.id, w.x * k, w.y * k, (w.x + w.w) * k, (w.y + w.h) * k);
        } else {
            // While the cat sits on a window, it has to keep up with it.
            nextWindowsMs = now + (roam.perchId() ? 0.0 : 400.0);
            for (const auto& [id, w] : x.windows()) add(id, w.left, w.top, w.right, w.bottom);
        }
    }

    void syncRoamWatch() {
        int want = roamOn && !suspended && !closing;
        if (!bridge || want == sentWatch) return;
        sentWatch = want;
        if (!want) shellWindows.clear();
        bus.watchBridgeWindows(want != 0);
    }

    void setRoaming(bool on) {
        if (on == roamOn) return;
        if (on) {
            endMouseGame();
            dropYarn();
            resetDrag();
            if (ctrl) roam.start(dipX(ptr.x), dipY(ptr.y));
        } else {
            if (yarnActive) dropYarn();
            flyWin.hide(true);
            hasPrevPt = false; // back to the pointer
        }
        roamOn = on;
        roamFollowed = false;
        if (ctrl) ctrl->setFollowDistance(withPointer() ? cfg.followDistance : cat::kDistanceDefault);
        roamTickMs = 0.0;
        syncRoamWatch();
    }

    // Lets the cat decide where it goes. Returns true when the real pointer is to be used as usual.
    bool roamTick(double now, bool moved) {
        double dt = roamTickMs > 0.0 ? (now - roamTickMs) / 1000.0 : 0.016;
        roamTickMs = now;
        updateRoamWindows(now);
        CatRoam::Output o = roam.update(roamInput(now, moved), dt);
        if (o.follow != roamFollowed) changeCompany(o.follow);
        if (o.shiftX != 0.0 || o.shiftY != 0.0) ctrl->remapMonitor(o.shiftX, o.shiftY, 1.0, 0.0, 0.0, 1.0, viewW, viewH);
        if (!o.follow && (o.x != roamPrevX || o.y != roamPrevY)) {
            roamPrevX = o.x; roamPrevY = o.y;
            ctrl->pointerMove(o.x, o.y, now);
        }
        if (o.toy == CatRoam::Toy::TakeYarn) {
            double s = cfg.sizeVal / 100.0;
            yarn.beginAt(o.x, o.y, viewW, viewH, s);
            yarnActive = yarnHeld = true;
            yarnGripTime = 0.0;
            yarnGrabbed = ctrl->grab(yarn.r * 1.45 / s, yarn.r * cat::YarnBall::CE);
        } else if (o.toy == CatRoam::Toy::DropYarn && yarnHeld) {
            ctrl->drop();
            yarnHeld = false;
            yarnReleasedMs = now;
            yarn.releaseVelocity();
        }
        if (o.swat) ctrl->trigger((static_cast<int>(now) & 1) ? cat::ClipId::PawLeft : cat::ClipId::PawRight);
        if (o.request != Act{} && cfg.funAnimations) acts.request(o.request);
        return o.follow;
    }

    // The cat joins the pointer, or leaves it.
    void changeCompany(bool follow) {
        roamFollowed = follow;
        endMouseGame();
        resetDrag();
        acts.letGo();
        ctrl->setFollowDistance(follow ? cfg.followDistance : cat::kDistanceDefault);
        hasPrevPt = false;
    }

    // A click or the wheel: does it concern the cat?
    bool pointerConcernsCat(double now, bool click) {
        if (!roamOn) return true;
        if (!ctrl) return false;
        if (!click) return roam.following();
        if (!roam.press(roamInput(now, false))) return false;
        if (!roamFollowed) {
            if (yarnActive) dropYarn();
            changeCompany(true);
        }
        return true;
    }

    void renderButterfly() {
        if (!roamOn || !roam.butterfly() || roam.flyAlpha() <= 0.0) {
            if (flyWin.visible()) flyWin.hide(true);
            return;
        }
        constexpr double box = 40.0;
        double k = std::max(0.8, cfg.sizeVal / 78.0), fx = roam.flyX(), fy = roam.flyY(), left = std::round(fx) - box * k * 0.5, top = std::round(fy) - box * k * 0.5;
        bool was = flyWin.visible();
        paint(flyWin, box * k, left, top, [&](cat::Canvas2D& c) {
            c.translate(left + box * k * 0.5, top + box * k * 0.5);
            c.scale(k, k);
            ActArt::flyingButterfly(c, 0.0, 0.0, roam.flyTime());
        });
        flyWin.present(mon.rect.left + left * scale, mon.rect.top + top * scale,
                       static_cast<uint8_t>(std::lround(std::clamp(roam.flyAlpha(), 0.0, 1.0) * maxAlpha())));
        if (!was) restack();
    }

    // ---- Native cursor visibility ----

    bool canReplaceCursor() const { return !wayland || bridge; }

    bool wantCursorReplaced() const {
        return !closing && !suspended && canReplaceCursor() && cfg.cursorStyle != cat::CursorStyle::SystemNative;
    }

    void syncCursorVisibility() {
        bool want = wantCursorReplaced();
        if (bridge) {
            int mode = closing ? 0 : suspended ? 1 : 2;
            int key = mode * 2 + (want ? 1 : 0);
            if (key != sentBridge) {
                sentBridge = key;
                bus.setBridgeMode(static_cast<uint32_t>(mode), want);
            }
        }
        bool hideX = want && !wayland && !ptr.overShellUi;
        if (hideX != cursorHidden) {
            // Bound to this X connection: the server restores the cursor by itself if we crash or get killed.
            if (hideX) XFixesHideCursor(x.dpy, x.root);
            else XFixesShowCursor(x.dpy, x.root);
            cursorHidden = hideX;
        }
        if (!want || ptr.overShellUi) cursor.hide();
    }

    // What the pointer is for right now, in CursorOverlay's numbers; -1 = show the chosen style.
    int pointerKind() const {
        if (resizeTug) return std::max(0, resizeKind);
        if (sysCursor.resizeKind >= 0) return sysCursor.resizeKind;
        if (sysCursor.special >= 0) return sysCursor.special;
        // A selection that began on text keeps the bar when it is dragged past the edge of the text.
        return sysCursor.isText || (textSelecting && originIsText) ? CursorOverlay::kTextPointer : -1;
    }

    void updateCursorOverlay() {
        syncCursorVisibility();
        if (!wantCursorReplaced() || ptr.overShellUi) return;
        int kind = pointerKind();
        if (dragging && kind < 0) {
            cursor.hide();
            return;
        }
        bool wasVisible = cursor.sprite().visible();
        if (mouseActive() && kind < 0) cursor.updateMouse(mouse.holding() ? nullptr : &mouse.pose(), mouse.frameKey(), ptr.x, ptr.y, scale);
        else cursor.update(cfg.cursorStyle, wQx, wQy, kind, ptr.x, ptr.y, scale);
        if (!wasVisible) restack();
    }

    void restack() {
        std::vector<::Window> order{cursor.sprite().window(), flyWin.window()};
        if (yarnActive) order.push_back(yarnWin.window());
        order.push_back(catWin.window());
        order.push_back(yarnBack.window());
        for (auto& p : paws) if (p.active) order.push_back(p.win.window());
        XRaiseWindow(x.dpy, order[0]);
        XRestackWindows(x.dpy, order.data(), static_cast<int>(order.size()));
    }

    // ---- Drag gestures ----

    void beginYarn() {
        double s = cfg.sizeVal / 100.0;
        dragging = true;
        yarn.beginAt(dipX(ptr.x), dipY(ptr.y), viewW, viewH, s);
        yarnActive = yarnHeld = true;
        yarnGripTime = 0.0;
        yarnGrabbed = ctrl && ctrl->grab(yarn.r * 1.45 / s, yarn.r * cat::YarnBall::CE);
    }

    void dropYarnNow() {
        dragging = yarnHeld = yarnActive = yarnGrabbed = false;
        hideYarn();
    }

    void dropYarn() { // also lets go of the ball the cat is holding
        if (ctrl) ctrl->drop();
        dropYarnNow();
    }

    void beginFilePush() {
        filePush = true;
        filePushGrabbed = ctrl && ctrl->grab(0.0, 0.0);
    }

    void beginResizeTug() {
        resizeTug = true;
        resizeTugGrabbed = ctrl && ctrl->setResizeTug(true);
    }

    void resetDrag() {
        hasOrigin = suppressYarn = dndSincePress = originIsText = textSelecting = false;
        resizeKind = -1;
        if (resizeTug && ctrl) ctrl->setResizeTug(false);
        if (filePush && ctrl) ctrl->drop();
        resizeTug = resizeTugGrabbed = filePush = filePushGrabbed = false;
    }

    void onLeftDown(double now) {
        if (!pointerConcernsCat(now, true)) return;
        updateMonitor(ptr.x, ptr.y);
        ensureController(now);
        lastMoveMs = now;
        resetDrag();
        endMouseGame();
        if (cfg.funAnimations && !textHover) mouse.onClick();
        hasOrigin = true;
        originX = ptr.x;
        originY = ptr.y;
        resizeKind = sysCursor.resizeKind;
        originIsText = resizeKind < 0 && cfg.fadeOnTextSelect && sysCursor.isText;
        ctrl->press(cat::PawSide::Left, dipX(ptr.x), dipY(ptr.y), now);
    }

    void onLeftUp(double now) {
        resetDrag();
        if (!dragging) return;
        dragging = false;
        updateMonitor(ptr.x, ptr.y);
        ensureController(now);
        ctrl->pointerMove(dipX(ptr.x), dipY(ptr.y), now);
        if (yarnHeld) {
            ctrl->drop();
            yarnHeld = false;
            yarnReleasedMs = now;
            yarn.releaseVelocity();
        }
    }

    void onButton(int button, bool down, double now) {
        if (suspended || closing) return;
        if (ptr.overShellUi && down) return;
        if (button == 1) {
            if (down) onLeftDown(now);
            else if (hasOrigin || dragging) onLeftUp(now);
        } else if (down && (button == 2 || button == 3) && pointerConcernsCat(now, true)) {
            updateMonitor(ptr.x, ptr.y);
            ensureController(now);
            lastMoveMs = now;
            endMouseGame();
            if (cfg.funAnimations && !textHover) mouse.onClick();
            ctrl->press(button == 3 ? cat::PawSide::Right : cat::PawSide::Both, dipX(ptr.x), dipY(ptr.y), now);
        }
        wake(now);
    }

    void onScroll(int button, double now) {
        if (suspended || !ctrl || ptr.overShellUi || !pointerConcernsCat(now, false)) return;
        endMouseGame();
        static constexpr double d[4][2] = {{0, -120}, {0, 120}, {-120, 0}, {120, 0}};
        ctrl->scroll(d[button - 4][0], d[button - 4][1], now);
        lastMoveMs = now;
        wake(now);
    }

    void wake(double now) {
        if (lowPower) {
            lowPower = false;
            nextFrameMs = now;
        }
    }

    void trackDrag(double now) {
        if (!hasOrigin) return;
        if (!(ptr.buttons & Button1Mask)) { // release happened where we could not see it
            onLeftUp(now);
            return;
        }
        if (dragging) {
            if (sysCursor.resizeKind >= 0 && sysCursor.resizeKind != 4) {
                resizeKind = sysCursor.resizeKind;
                suppressYarn = true;
                dropYarnNow();
                beginResizeTug();
            } else if (cfg.fadeOnTextSelect && sysCursor.isText) {
                textSelecting = suppressYarn = true;
                dropYarn();
            } else if (cfg.yarnMode == YarnMode::HideOnFileDrag && dndSincePress) {
                suppressYarn = true;
                dropYarnNow();
                beginFilePush();
            }
            return;
        }
        if (filePush || resizeTug || textSelecting || suppressYarn) return;
        double dx = (ptr.x - originX) / scale, dy = (ptr.y - originY) / scale, d2 = dx * dx + dy * dy;
        if (resizeKind >= 0) {
            if (d2 >= 4.0) { suppressYarn = true; beginResizeTug(); }
        } else if (originIsText) {
            if (d2 >= 4.0) textSelecting = suppressYarn = true;
        } else if (cfg.yarnMode == YarnMode::Disabled) {
            if (d2 >= 9.0) { suppressYarn = true; beginFilePush(); }
        } else if (cfg.yarnMode == YarnMode::HideOnFileDrag) {
            // Toolkits only announce a drag after ~8 px; wait slightly longer so the ball never flashes first.
            if (dndSincePress) { suppressYarn = true; beginFilePush(); }
            else if (d2 >= 144.0) beginYarn();
        } else if (d2 >= 9.0) {
            beginYarn();
        }
    }

    void pollPointer(double now) {
        bool fresh = !ctrl;
        if (fresh || withPointer()) updateMonitor(ptr.x, ptr.y);
        ensureController(now);
        if (roamOn) {
            if (fresh) roam.start(dipX(ptr.x), dipY(ptr.y));
            bool moved = std::fabs(prevX - ptr.x) > 0.05 || std::fabs(prevY - ptr.y) > 0.05;
            if (!roamTick(now, moved)) {
                if (moved) lastMoveMs = now;
                prevX = ptr.x; prevY = ptr.y;
                ctrl->setScale(cfg.sizeVal / 100.0);
                pollKeys(now);
                return;
            }
            updateMonitor(ptr.x, ptr.y);
        }
        if (!hasPrevPt || std::fabs(prevX - ptr.x) > 0.05 || std::fabs(prevY - ptr.y) > 0.05) {
            hasPrevPt = true;
            prevX = ptr.x;
            prevY = ptr.y;
            lastMoveMs = now;
            ctrl->setScale(cfg.sizeVal / 100.0);
            ctrl->pointerMove(dipX(ptr.x), dipY(ptr.y), now);
        }
        trackDrag(now);
        pollKeys(now);
    }

    void pollKeys(double now) {
        if (!wayland && now - lastKeyPollMs >= 33.0) {
            lastKeyPollMs = now;
            auto k = x.queryKeys();
            if (k.anyKey) lastKeyMs = now;
            if (k.ctrlV && !prevPaste && cfg.funAnimations) ctrl->onClipboardPaste(now);
            prevPaste = k.ctrlV;
        }
    }

    // ---- Elastic wand (same spring-damper as Windows / macOS) ----

    bool wandSettling() const {
        return wandActive() && !dragging && (wQx || wQy || std::fabs(wBx) > 0.03 || std::fabs(wBy) > 0.03 ||
                                             std::fabs(wBvx) > 0.08 || std::fabs(wBvy) > 0.08);
    }

    void resetWand() {
        wVx = wVy = wBx = wBy = wBvx = wBvy = 0.0;
        wQx = wQy = 0;
        wandInited = false;
    }

    void updateWand(double px, double py, double dt, double now) {
        if (dragging || !wandActive()) { wandInited = false; return; }
        if (!wandInited) {
            wandInited = true;
            wLastX = px; wLastY = py;
            wVx = wVy = 0.0;
            return;
        }
        double inv = 1.0 / std::max(dt, 0.004), vf = 1.0 - std::exp(-dt / 0.035);
        wVx += (std::clamp((px - wLastX) * inv, -4000.0, 4000.0) - wVx) * vf;
        wVy += (std::clamp((py - wLastY) * inv, -4000.0, 4000.0) - wVy) * vf;
        wLastX = px; wLastY = py;
        double tx = std::fabs(wVx) < 30.0 ? 0.0 : std::tanh(wVx / 620.0);
        double ty = std::fabs(wVy) < 30.0 ? 0.0 : std::tanh(wVy / 620.0);
        constexpr double om = 24.0, ze = 0.46;
        int sub = std::max(1, static_cast<int>(std::ceil(dt / 0.008)));
        double h = dt / sub;
        for (int i = 0; i < sub; ++i) {
            wBvx += (om * om * (tx - wBx) - 2.0 * ze * om * wBvx) * h;
            wBvy += (om * om * (ty - wBy) - 2.0 * ze * om * wBvy) * h;
            wBx = std::clamp(wBx + wBvx * h, -1.0, 1.0);
            wBy = std::clamp(wBy + wBvy * h, -1.0, 1.0);
        }
        if (tx == 0.0 && std::fabs(wBx) < 0.025 && std::fabs(wBvx) < 0.08) wBx = wBvx = 0.0;
        if (ty == 0.0 && std::fabs(wBy) < 0.025 && std::fabs(wBvy) < 0.08) wBy = wBvy = 0.0;
        using LC = cat::LaserCursor;
        int qx = std::clamp(static_cast<int>(std::lround(wBx * LC::QX_HALF)), -LC::QX_HALF, LC::QX_HALF);
        int qy = std::clamp(static_cast<int>(std::lround(wBy * LC::QY_HALF)), -LC::QY_HALF, LC::QY_HALF);
        bool toRest = qx == 0 && qy == 0;
        if ((qx != wQx || qy != wQy) && (toRest || now - wSwapMs >= 32.0)) {
            wQx = qx; wQy = qy;
            wSwapMs = now;
        }
    }

    // ---- Little mouse ----

    void endMouseGame() {
        if (mouse.cancel() && ctrl) ctrl->drop();
    }

    void updateCatDrop(const cat::CatController::FrameOut& p, double dt) {
        const double room = std::max(0.0, viewH - 6.0 - p.y);
        if (yarnActive && yarnHeld) {
            // The ball it pushes up the screen is behind it: let the upper half show above the ears.
            double u = std::clamp((-std::cos(p.pose.root.yaw) - 0.6) / 0.35, 0.0, 1.0);
            catDropTarget = std::min(u * u * (3.0 - 2.0 * u) * 56.0 * p.scale, room);
        } else {
            bool chasing = withPointer() && !dragging && !yarnActive && !filePush && !resizeTug;
            double away = chasing ? catAway(p.pose.root.yaw, p.state) : 0.0;
            catDropTarget = std::min(catDropFor(away, p.scale, cfg.followDistance / 100.0), room);
        }
        catDrop += (catDropTarget - catDrop) * (1.0 - std::exp(-dt / 0.11));
        if (std::fabs(catDrop - catDropTarget) < 0.3) catDrop = catDropTarget;
    }

    // Parked further off than its paws reach (long follow distance), the cat must not swat at thin air.
    bool inReach(const cat::CatController::FrameOut& p) const {
        double d = std::hypot(dipX(ptr.x) - p.x, (dipY(ptr.y) - p.y) / cat::CatController::DV);
        return d <= (cat::kBaseDistance + kReachSlack) * p.scale;
    }

    void updateMouse(const cat::CatController::FrameOut& p, double dt, double now) {
        if (!mouseActive()) return;
        MousePlay::Input in;
        in.x = dipX(ptr.x); in.y = dipY(ptr.y);
        in.catX = p.x; in.catY = p.y;
        in.catScale = p.scale;
        in.catState = p.state;
        in.away = inReach(p) ? catAway(p.pose.root.yaw, p.state) : 1.0;
        in.play = withPointer() && cfg.funAnimations && canReplaceCursor() && !hasOrigin && !dragging && !yarnActive && !textHover &&
                  !typing(now) && !ptr.overShellUi && sysCursor.resizeKind < 0 && sysCursor.special < 0 && !acts.playing();
        switch (mouse.update(in, dt)) {
            case MousePlay::Action::SwatLeft: ctrl->trigger(cat::ClipId::PawLeft); break;
            case MousePlay::Action::SwatRight: ctrl->trigger(cat::ClipId::PawRight); break;
            case MousePlay::Action::Hold: ctrl->grab(0.0, 0.0); break;
            case MousePlay::Action::LetGo: ctrl->drop(); break;
            case MousePlay::Action::Nothing: break;
        }
    }

    // ---- Acts ----

    cat::CatPose updateActs(const cat::CatController::FrameOut& p, double dt, double now) {
        bool busy = dragging || yarnActive || filePush || resizeTug || textSelecting || mouse.holding() || p.clipNoteAlpha > 0.01;
        CatActs::Input in;
        in.state = p.state;
        in.x = dipX(ptr.x); in.y = dipY(ptr.y);
        in.requests = !busy && !typing(now);
        in.idle = in.requests && cfg.funAnimations && !ptr.overShellUi && sysCursor.resizeKind < 0;
        in.quiet = textHover; // the cat is see-through there
        in.press = hasOrigin && cfg.funAnimations && !busy && !originIsText && resizeKind < 0 && !textHover;
        in.batPointer = canReplaceCursor() && !mouseActive() && cfg.cursorStyle != cat::CursorStyle::SystemNative && sysCursor.special < 0;
        in.unreachable = !wandActive();
        in.away = catAway(p.pose.root.yaw, p.state);
        in.reach = inReach(p);
        if (!withPointer()) { // the pointer is none of its business now
            in.x = p.hotX; in.y = p.hotY;
            in.requests = !busy;
            in.idle = !busy && cfg.funAnimations && roam.settled();
            in.quiet = in.press = in.batPointer = false;
        }
        switch (acts.update(in, dt)) {
            case CatActs::Command::KeepSitting: ctrl->trigger(cat::ClipId::Sit); break;
            case CatActs::Command::SwatLeft: ctrl->trigger(cat::ClipId::PawLeft); wandHitIn = 0.17; wandHitDir = 1.0; break;
            case CatActs::Command::SwatRight: ctrl->trigger(cat::ClipId::PawRight); wandHitIn = 0.17; wandHitDir = -1.0; break;
            case CatActs::Command::Nothing: break;
        }
        if (wandHitIn > 0.0 && (wandHitIn -= dt) <= 0.0 && wandActive()) { // the feather swings when the paw lands
            wBvx += 22.0 * wandHitDir;
            wBvy -= 9.0;
        }
        return acts.apply(p.pose);
    }

    // ---- Pawprints ----

    bool pawsActive() const {
        return std::any_of(paws.begin(), paws.end(), [](const PawSlot& p) { return p.active; });
    }

    void clearPaws() {
        for (auto& p : paws) { p.active = false; p.win.destroy(); }
        pawsReady = false;
    }

    void blank(LayeredSprite& w) {
        w.ensureSize(16, 16);
        w.canvas().clear();
        w.present(mon.rect.left, mon.rect.top, 0);
    }

    void hideYarn() {
        yarnWin.hide(true);
        if (yarnBack.visible()) blank(yarnBack);
    }

    // GNOME ignores restack() for windows like ours: whatever appears last is on top. So everything that belongs below
    // the cat (pawprints, then the yarn ball behind it) appears before the cat and stays there, fully transparent
    // while unused.
    void prepareBelow() {
        bool fresh = false;
        if (cfg.showPawprints && !pawsReady) {
            pawsReady = fresh = true;
            for (auto& s : paws) if (s.win.create(x, "CatCursor pawprint")) blank(s.win);
            yarnBack.hide();
        }
        if (!yarnBack.visible()) {
            blank(yarnBack);
            fresh = true;
        }
        if (!fresh || !catWin.visible()) return;
        for (LayeredSprite* w : {&catWin, &yarnWin, &flyWin, &cursor.sprite()}) w->hide(); // this frame shows them again
    }

    void spawnPaw(const cat::CatController::FootprintOut& fp, double now) {
        PawSlot& s = paws[pawNext];
        pawNext = (pawNext + 1) % paws.size();
        if (!s.win.window()) return;
        double box = cfg.sizeVal <= 55 ? 22.0 : cfg.sizeVal <= 78 ? 26.0 : 32.0;
        int sz = phys(box);
        auto& c = s.win.canvas();
        c.setScratch(&scratch);
        s.win.ensureSize(sz, sz);
        c.resetState();
        c.clear();
        c.save();
        c.scale(scale, scale);
        cat::CatRig::drawPawprint(c, box * 0.5, box * 0.5, fp.angle, fp.scale);
        c.restore();
        s.px = mon.rect.left + (fp.x - box * 0.5) * scale;
        s.py = mon.rect.top + (fp.y + catDrop - box * 0.5) * scale;
        s.bornMs = now;
        s.active = true;
        s.alpha = static_cast<uint8_t>(std::clamp(22.0 * catAlpha / 255.0, 4.0, 128.0));
        s.win.present(s.px, s.py, s.alpha);
        restack();
    }

    void updatePaws(double now) {
        double ceiling = 136.0 * std::clamp(catAlpha / 255.0, 0.0, 1.0);
        for (auto& s : paws) {
            if (!s.active) continue;
            double age = now - s.bornMs;
            if (age >= PAW_LIFE_MS) {
                s.active = false;
                s.win.present(s.px, s.py, s.alpha = 0);
                continue;
            }
            double env = 1.0;
            if (age < 70.0) {
                double u = std::max(0.0, age / 70.0);
                env = u * u * (3.0 - 2.0 * u);
            } else if (age > 300.0) {
                double u = (age - 300.0) / (PAW_LIFE_MS - 300.0);
                env = (1.0 - u) * (1.0 - u) * (1.0 + 0.35 * u);
            }
            auto a = static_cast<uint8_t>(std::lround(std::clamp(env * ceiling, 0.0, 148.0)));
            if (a != s.alpha) {
                s.alpha = a;
                s.win.present(s.px, s.py, a);
            }
        }
    }

    // ---- Frame ----

    template <typename Fn>
    void paint(LayeredSprite& win, double dip, double left, double top, Fn&& fn) {
        int sz = phys(dip);
        auto& c = win.canvas();
        c.setScratch(&scratch);
        win.ensureSize(sz, sz);
        c.resetState();
        c.clear();
        c.save();
        c.scale(scale, scale);
        c.translate(-left, -top);
        fn(c);
        c.restore();
    }

    bool monitorAt(double px, double py) const {
        return std::any_of(monitors.begin(), monitors.end(), [&](const Monitor& m) { return m.rect.contains(px, py); });
    }

    void updateAmbient(const cat::CatController::FrameOut& p) {
        bool perch = false;
        int wall = 0;
        if (cfg.funAnimations) {
            if (mon.rect.bottom - mon.work.bottom >= 16.0) {
                double edge = dipY(mon.work.bottom);
                perch = std::fabs(p.hotY - edge) <= 55.0 && p.hotY <= edge + 22.0;
            }
            double zone = std::max(54.0, 68.0 * p.scale), slack = zone + 48.0 * p.scale;
            double probeY = std::clamp(mon.rect.top + p.y * scale, mon.rect.top + 10.0, mon.rect.bottom - 10.0);
            if (p.y >= 140.0 * p.scale) {
                if (p.hotX <= zone && p.x <= slack && !monitorAt(mon.rect.left - 16.0, probeY)) wall = -1;
                else if (p.hotX >= viewW - zone && p.x >= viewW - slack && !monitorAt(mon.rect.right + 16.0, probeY)) wall = 1;
            }
        }
        ctrl->setEdgePerch(perch);
        ctrl->setWallEdge(acts.playing() ? 0 : wall);
    }

    // XWayland waits for the compositor to paint a cursor before it hands over the next one, so while we hide the
    // cursor the shell is stuck with an old picture for every X11 window. The X server itself does know the cursor.
    // It sees the pointer move only over such windows, which tells us whom to ask.
    void updateSystemCursor() {
        if (!wayland) {
            sysCursor = x.cursorState();
            return;
        }
        if (!bridge) return;
        PointerSample q = x.queryPointer();
        trackXPointer(q.x, q.y);
        sysCursor = overXWindow ? x.cursorState() : shellCursor;
    }

    void trackXPointer(double qx, double qy) {
        sinceXMotion += std::hypot(ptr.x - lastPtrX, ptr.y - lastPtrY);
        lastPtrX = ptr.x; lastPtrY = ptr.y;
        if (qx != xPtrX || qy != xPtrY) {
            xPtrX = qx; xPtrY = qy;
            sinceXMotion = 0.0;
            overXWindow = true;
        } else if (sinceXMotion > 6.0) {
            overXWindow = false;
        }
    }

    void updateBusyAndText(double now) {
        if (sysCursor.isBusy) lastBusyMs = now;
        // An animated cursor is not recognised in every single phase: bridge short gaps.
        if (cfg.funAnimations && (sysCursor.isBusy || (busySinceMs > 0.0 && now - lastBusyMs < 400.0))) {
            if (busySinceMs == 0.0) busySinceMs = now;
            ctrl->setSystemLoading(now - busySinceMs >= 150.0);
        } else {
            busySinceMs = 0.0;
            ctrl->setSystemLoading(false);
        }
        if (!cfg.fadeOnTextSelect) {
            textHoverSinceMs = textLeftSinceMs = 0.0;
            textHover = textSelecting = false;
        } else if (sysCursor.isText) {
            textLeftSinceMs = 0.0;
            if (textHoverSinceMs == 0.0) textHoverSinceMs = now;
            if (now - textHoverSinceMs >= 160.0) textHover = true;
        } else {
            textHoverSinceMs = 0.0;
            if (textHover) {
                if (textLeftSinceMs == 0.0) textLeftSinceMs = now;
                if (now - textLeftSinceMs >= 240.0) textHover = false;
            }
        }
    }

    bool typing(double now) const { return now - lastKeyMs < 1400.0 && now - lastMoveMs > 150.0; }

    void renderFrame(double now) {
        if (suspended || closing || !ctrl) return;
        trackFps(now);
        double t0 = nowMs();
        double dt = std::clamp((now - lastTickMs) / 1000.0, 0.001, 0.05);
        lastTickMs = now;

        ctrl->setScale(cfg.sizeVal / 100.0);
        updateBusyAndText(now);
        const auto& p = ctrl->update(dt, now);
        updateAmbient(p);
        updateWand(dipX(ptr.x), dipY(ptr.y), dt, now);
        updateCatDrop(p, dt);
        updateMouse(p, dt, now);
        const cat::CatPose pose = updateActs(p, dt, now);

        // A roaming cat only fades when it is in front of what the user reads.
        bool inTheWay = withPointer() || std::hypot(dipX(ptr.x) - p.x, dipY(ptr.y) - p.y) < 190.0 * p.scale + 30.0;
        double context = !cfg.fadeOnTextSelect || !inTheWay ? 255.0 : textSelecting ? 58.0 : typing(now) ? 78.0 : textHover ? 125.0 : 255.0;
        catAlphaTarget = std::min(maxAlpha(), context);
        catAlpha += (catAlphaTarget - catAlpha) * (1.0 - std::exp(-dt / (textSelecting ? 0.045 : 0.085)));
        if (std::fabs(catAlpha - catAlphaTarget) < 0.6) catAlpha = catAlphaTarget;

        SpriteBox box = spriteBoxForSize(cfg.sizeVal);
        double left = std::round(p.x) - box.anchorX, top = std::round(p.y + catDrop) - box.anchorY;
        paint(catWin, box.dipSize, left, top, [&](cat::Canvas2D& c) {
            // A mouse held down belongs under the paws. GNOME keeps its own stacking order for windows like ours,
            // so it is painted into the cat's picture instead (the pointer window stays, but empty).
            if (mouseActive() && mouse.holding()) MouseSprite::draw(c, dipX(ptr.x), dipY(ptr.y), 1.0, mouse.pose());
            cat::CatRig::DrawOpts o;
            o.x = p.x; o.y = p.y + catDrop; o.scale = p.scale;
            o.coat = cfg.coat;
            o.hasView = true;
            o.view[0] = 0.0; o.view[1] = 0.0; o.view[2] = viewW; o.view[3] = viewH;
            o.showPawPads = cfg.showPawPads;
            o.clipNoteAlpha = p.clipNoteAlpha;
            o.clipNoteToss = p.clipNoteToss;
            rig.draw(c, pose, o);
            if (acts.playing()) {
                c.save();
                c.translate(o.x, o.y);
                c.scale(o.scale, o.scale);
                ActArt::props(c, acts.current(), acts.time(), pose, acts.weight());
                c.restore();
            }
        });
        prepareBelow();
        catWin.present(mon.rect.left + left * scale, mon.rect.top + top * scale,
                       static_cast<uint8_t>(std::lround(std::clamp(catAlpha, 24.0, 255.0))));

        if (filePush && !filePushGrabbed) filePushGrabbed = ctrl->grab(0.0, 0.0);
        if (resizeTug && !resizeTugGrabbed) resizeTugGrabbed = ctrl->setResizeTug(true);
        if (yarnActive) renderYarn(p, box, dt, now);
        renderButterfly();

        const auto& prints = pawprints.update(p, dt);
        if (cfg.showPawprints && !textSelecting && !typing(now)) {
            for (const auto& fp : prints) spawnPaw(fp, now);
        }
        updatePaws(now);
        updateCursorOverlay();

        if (now >= nextRaiseMs) {
            nextRaiseMs = now + 2500.0;
            restack();
        }
        XFlush(x.dpy);
        avgRenderMs = avgRenderMs * 0.9 + std::min(100.0, nowMs() - t0) * 0.1;
    }

    void renderYarn(const cat::CatController::FrameOut& p, const SpriteBox& box, double dt, double now) {
        if (yarnHeld) {
            if (!yarnGrabbed) yarnGrabbed = ctrl->grab(yarn.r * 1.45 / p.scale, yarn.r * cat::YarnBall::CE);
            yarnGripTime += dt;
            double g = p.grip.valid ? p.grip.g : 0.0, a = p.pose.root.yaw;
            double hx = p.hotX, hy = p.hotY + yarn.r * cat::YarnBall::CE;
            double tx = hx + g * ((p.grip.valid ? p.grip.x : 0.0) + std::sin(a) * yarn.r * 0.85 - hx);
            double ty = hy + g * ((p.grip.valid ? p.grip.y : 0.0) + std::cos(a) * yarn.r * 0.85 * cat::YarnBall::SE - hy);
            double b = std::max(1.0 - std::exp(-dt / 0.035), std::min(1.0, yarnGripTime / 0.3));
            yarn.carry(yarn.x + (tx - yarn.x) * b, yarn.z + (ty / cat::YarnBall::SE - yarn.z) * b, dt);
        } else if (now - yarnReleasedMs >= 900.0) {
            yarnActive = false;
            hideYarn();
            return;
        }
        yarn.step(dt, yarnHeld);
        double groundY = yarn.z * cat::YarnBall::SE, half = box.yarnDip * 0.5;
        double left = std::round(yarn.x) - half, top = std::round(groundY) - half;
        paint(yarnWin, box.yarnDip, left, top, [&](cat::Canvas2D& c) { yarn.draw(c); });
        double op = yarnHeld ? 1.0 : std::clamp((900.0 - (now - yarnReleasedMs)) / 500.0, 0.0, 1.0);
        bool front = groundY > p.y + yarn.r * 0.35 + (yarnInFront ? -2.5 : 2.5);
        yarnInFront = front;
        const auto alpha = static_cast<uint8_t>(std::lround(std::clamp(op * catAlpha, 0.0, 255.0)));
        const auto& ball = yarnWin.canvas();
        const double px = mon.rect.left + left * scale, py = mon.rect.top + top * scale;
        const bool appeared = !yarnWin.visible();
        yarnWin.present(px, py, front ? alpha : 0);
        yarnBack.presentPixels(ball.pixels(), ball.width(), ball.height(), px, py, front ? 0 : alpha, !front);
        if (appeared) restack();
    }

    void trackFps(double now) {
        if (fpsStartMs == 0.0) { fpsStartMs = now; return; }
        ++fpsFrames;
        fpsWorstMs = std::max(fpsWorstMs, now - lastTickMs);
        if (now - fpsStartMs < 3500.0) return;
        liveFps = 1000.0 * fpsFrames / (now - fpsStartMs);
        liveWorstMs = fpsWorstMs;
        fpsStartMs = now;
        fpsFrames = 0;
        fpsWorstMs = 0.0;
        bus.setToolTip(statusLine());
    }

    std::string statusLine() const {
        if (userPaused) return tr("猫猫光标 · 已暂停", "CatCursor · Paused");
        if (autoPaused) return tr("猫猫光标 · 全屏自动静默中", "CatCursor · Fullscreen Silent");
        if (!canReplaceCursor()) return tr("猫猫光标 · 等待 GNOME 扩展启用", "CatCursor · Waiting for GNOME extension");
        if (liveFps < 0.5) return tr("猫猫光标", "CatCursor");
        char b[96];
        std::snprintf(b, sizeof(b), tr("猫猫光标 · %.1f fps (峰值 %.1f ms)", "CatCursor · %.1f fps (worst %.1f ms)").c_str(),
                      liveFps, liveWorstMs);
        return b;
    }

    void scheduleNext(double now) {
        bool fading = std::fabs(catAlpha - catAlphaTarget) > 1.5;
        int tier = (ctrl && !yarnActive && !(roamOn && roam.butterfly()) && !wandSettling() && !(mouseActive() && mouse.lively()) && catDrop == catDropTarget && !fading && now - lastMoveMs > 350.0) ? ctrl->motionTier() : 0;
        if (acts.playing() || pawsActive()) tier = std::min(tier, 1);
        int cap = mon.hz >= 100 ? 120 : 60;
        double slow = cap == 120 ? 7.0 : 13.0, ok = cap == 120 ? 4.8 : 9.5;
        if (!throttled && avgRenderMs > slow) throttled = true;
        else if (throttled && avgRenderMs < ok) throttled = false;
        int active = cfg.fpsCap > 0 ? std::min(cfg.fpsCap, cap) : throttled ? cap / 2 : cap;
        int hz = tier == 2 ? std::min(30, active) : tier == 1 ? std::min(60, active) : active;
        lowPower = hz < active;
        double period = 1000.0 / hz;
        nextFrameMs = std::max(nextFrameMs + period, now); // deadline paced, never builds a backlog
        if (nextFrameMs > now + period) nextFrameMs = now + period;
    }

    // ---- Pause / resume ----

    void syncActiveState() {
        bool want = userPaused || (cfg.autoPauseFullscreen && autoPaused);
        bool changed = want != suspended;
        suspended = want; // before the menu is rebuilt: it depends on this
        bus.setToolTip(statusLine());
        bus.menuChanged();
        if (!changed) return;
        resetDrag();
        dropYarnNow();
        clearPaws();
        resetWand();
        mouse.reset();
        acts.reset();
        flyWin.hide(true);
        roamTickMs = 0.0;
        syncRoamWatch();
        catDrop = catDropTarget = 0.0;
        hasPrevPt = textHover = false;
        textHoverSinceMs = textLeftSinceMs = 0.0;
        catAlpha = catAlphaTarget = maxAlpha();
        if (suspended) {
            ctrl.reset();
            catWin.hide();
            yarnBack.hide(true);
            if (!wayland || !bridge) x.selectRawInput(false);
            syncCursorVisibility();
        } else {
            resumeInput();
            double now = nowMs();
            samplePointer();
            updateMonitor(ptr.x, ptr.y, true);
            pollPointer(now); // a new controller: starts at the pointer, roaming or not
            if (cfg.funAnimations) ctrl->meow(0.65);
            fpsStartMs = fpsWorstMs = 0.0;
            fpsFrames = 0;
            nextFrameMs = now;
        }
        XFlush(x.dpy);
    }

    void resumeInput() {
        x.invalidateCursor();
        x.selectRawInput(!bridge);
        syncCursorVisibility();
        syncRoamWatch();
    }

    void checkFullscreen() {
        bool full = false;
        if (cfg.autoPauseFullscreen) full = bridge ? bridgeState.fullscreen : x.isFullscreenActiveOn(mon.rect);
        if (full != autoPaused) {
            autoPaused = full;
            syncActiveState();
        }
    }

    // ---- Menu ----

    MenuItem updateItem() const {
        MenuItem m{CMD_CHECK_UPDATES, tr("检查并安装更新", "Check for and Install Updates") + " (v" + cat::kAppVersion + ")", true, -1, false, {}};
        if (updateFd >= 0) {
            m.label = updateTag.empty() ? tr("正在检查更新…", "Checking for Updates…") : tr("正在更新到 ", "Updating to ") + updateTag + "…";
            m.enabled = false;
        }
        return m;
    }

    MenuItem buildMenu() const {
        auto radio = [](std::string l, int id, bool on) { return MenuItem{id, std::move(l), true, on ? 1 : 0, true, {}}; };
        auto check = [](std::string l, int id, bool on) { return MenuItem{id, std::move(l), true, on ? 1 : 0, false, {}}; };
        auto plain = [](std::string l, int id) { return MenuItem{id, std::move(l), true, -1, false, {}}; };
        auto header = [](std::string l) { return MenuItem{0, std::move(l), false, -1, false, {}}; };
        auto sub = [](std::string l, std::vector<MenuItem> c) { return MenuItem{0, std::move(l), true, -1, false, std::move(c)}; };
        const MenuItem sep{};

        std::vector<MenuItem> coats;
        const std::pair<cat::CatCoat, std::string> coatNames[] = {
            {cat::CatCoat::Black, tr("黑猫", "Black")}, {cat::CatCoat::Orange, tr("橘猫", "Orange")},
            {cat::CatCoat::Calico, tr("三花猫", "Calico")}, {cat::CatCoat::Jianzhou, tr("简州猫", "Jianzhou")}};
        for (const auto& [c, n] : coatNames) coats.push_back(radio(n, CMD_COAT + static_cast<int>(c), cfg.coat == c));

        std::vector<MenuItem> opacity;
        for (int v : {100, 90, 80, 70, 60, 50, 40, 30, 20}) {
            opacity.push_back(radio(std::to_string(v) + "%", CMD_OPACITY + v, cfg.opacityPct == v));
        }
        std::vector<MenuItem> behave{header(tr("跟随指针速度", "Follow Speed"))};
        for (int v : {50, 100, 150, 200, 250, 300}) {
            char b[16];
            std::snprintf(b, sizeof(b), "%.1f×", v / 100.0);
            behave.push_back(radio(b, CMD_FOLLOW + v, cfg.followSpeed == v));
        }
        behave.push_back(radio(tr("经典跟手", "Classic"), CMD_FOLLOW + cat::kFollowSpeedClassic,
                               cfg.followSpeed == cat::kFollowSpeedClassic));
        behave.push_back(sep);
        behave.push_back(header(tr("跟随指针距离", "Follow Distance")));
        for (int v : {50, 75, 100, 150, 200, 250, 300}) {
            char b[16];
            std::snprintf(b, sizeof(b), "%.2f×", v / 100.0);
            behave.push_back(radio(b, CMD_DISTANCE + v, cfg.followDistance == v));
        }
        behave.push_back(check(tr("静止防遮挡", "Avoid Cursor at Rest"), CMD_AVOID_CURSOR, cfg.avoidCursor));
        behave.push_back(sep);
        behave.push_back(header(tr("拖动毛线球", "Drag Yarn Ball")));
        auto yarnItem = [&](std::string l, YarnMode m) { return radio(std::move(l), CMD_YARN + int(m), cfg.yarnMode == m); };
        behave.push_back(yarnItem(tr("拖动文件时隐藏", "Hide on File Drag"), YarnMode::HideOnFileDrag));
        behave.push_back(yarnItem(tr("始终显示", "Always Show"), YarnMode::Always));
        behave.push_back(yarnItem(tr("仅伸爪推动", "Off (Push Pose Only)"), YarnMode::Disabled));

        auto act = [&](std::string l, Act a) { MenuItem m = plain(std::move(l), CMD_ACT + int(a)); m.enabled = !suspended; return m; };
        MenuItem comeHere = plain(tr("叫它过来 (漫游模式)", "Call the Cat (Roaming)"), CMD_COME_HERE);
        comeHere.enabled = !suspended && cfg.roaming;
        auto cur = [&](std::string l, cat::CursorStyle s) { return radio(std::move(l), CMD_CURSOR + int(s), cfg.cursorStyle == s); };
        auto size = [&](std::string l, int v) { return radio(std::move(l), CMD_SIZE + v, cfg.sizeVal == v); };
        auto fps = [&](std::string l, int v) { return radio(std::move(l), CMD_FPS + v, cfg.fpsCap == v); };
        auto lang = [&](std::string l, LangMode m) { return radio(std::move(l), CMD_LANG + int(m), cfg.langMode == m); };

        MenuItem root;
        root.children = {
            header(statusLine()),
            sep,
            sub(tr("猫咪花色", "Cat Coat"), coats),
            sub(tr("猫咪尺寸", "Cat Size"), {size(tr("小", "Small"), 55), size(tr("中", "Medium"), 78), size(tr("大", "Large"), 116)}),
            sub(tr("全局透明度", "Opacity"), opacity),
            sub(tr("指针样式", "Cursor Style"), {
                cur(tr("绿色逗猫棒", "Catnip Wand"), cat::CursorStyle::CatnipWand),
                cur(tr("小老鼠", "Little Mouse"), static_cast<cat::CursorStyle>(kMouseCursorStyle)),
                cur(tr("小红点激光笔", "Red Laser Dot"), cat::CursorStyle::LaserDot),
                cur(tr("黑色圆点", "Black Dot"), cat::CursorStyle::Dot),
                cur(tr("保留系统指针", "Native Cursor"), cat::CursorStyle::SystemNative)}),
            sep,
            sub(tr("逗猫", "Play with the Cat"), {
                act(tr("喂小鱼干", "Feed a Dried Fish"), Act::Fish),
                act(tr("放蝴蝶", "Release a Butterfly"), Act::Butterfly),
                sep,
                act(tr("翻肚皮", "Belly Up"), Act::Belly),
                act(tr("招手", "Wave"), Act::Wave),
                act(tr("跳舞", "Dance"), Act::Dance),
                act(tr("踩奶", "Make Biscuits"), Act::Knead),
                sep,
                comeHere}),
            check(tr("漫游模式", "Roaming"), CMD_ROAM, cfg.roaming),
            sub(tr("互动与跟随", "Behavior & Follow"), behave),
            sub(tr("设置", "Settings"), {
                header(tr("刷新率上限", "Frame Rate Cap")),
                fps(tr("自动高刷", "Auto (Adaptive)"), 0), fps("60 FPS", 60), fps("30 FPS", 30),
                sep,
                check(tr("全屏/游戏自动静默", "Auto-Pause in Fullscreen"), CMD_AUTO_FS, cfg.autoPauseFullscreen),
                check(tr("趣味互动彩蛋", "Playful Animations"), CMD_FUN_ANIMS, cfg.funAnimations),
                check(tr("小粉肉垫", "Pink Paw Pads"), CMD_PAW_PADS, cfg.showPawPads),
                check(tr("走路脚印", "Walking Pawprints"), CMD_PAWPRINTS, cfg.showPawprints),
                check(tr("选字/输入时自动半透明", "Auto-Fade on Text Select"), CMD_TEXT_FADE, cfg.fadeOnTextSelect),
                check(tr("开机自启动", "Launch at Login"), CMD_AUTOSTART, isAutoStartEnabled()),
                sep,
                header(tr("语言 / Language", "Language / 语言")),
                lang(tr("跟随系统", "Auto (System)"), LangMode::Auto), lang("简体中文", LangMode::Zh), lang("English", LangMode::En),
                sep,
                updateItem(),
                plain(tr("项目主页 (GitHub)", "GitHub Repository"), CMD_OPEN_REPO)}),
            sep,
            plain(userPaused ? tr("恢复猫猫", "Resume Cat") : tr("暂停猫猫", "Pause Cat"), CMD_TOGGLE),
            plain(tr("退出", "Quit"), CMD_EXIT),
        };
        return root;
    }

    void onCommand(int id) {
        auto in = [&](int base, int span) { return id >= base && id < base + span; };
        if (id == CMD_EXIT) { closing = true; return; }
        if (id == CMD_TOGGLE) { userPaused = !userPaused; syncActiveState(); return; }
        if (id == CMD_CHECK_UPDATES) { startUpdate(); return; }
        if (id == CMD_COME_HERE) {
            if (roamOn && ctrl) {
                roam.summon();
                wake(nowMs());
            }
            return;
        }
        if (id == CMD_OPEN_REPO) { spawnDetached({"xdg-open", kLinuxRepoUrl}); return; }
        if (in(CMD_ACT + 1, static_cast<int>(Act::Count) - 1)) { acts.request(static_cast<Act>(id - CMD_ACT)); wake(nowMs()); return; }
        if (id == CMD_AUTOSTART) { setAutoStart(!isAutoStartEnabled()); bus.menuChanged(); return; }

        if (in(CMD_COAT, 4)) cfg.coat = static_cast<cat::CatCoat>(id - CMD_COAT);
        else if (id == CMD_SIZE + 55 || id == CMD_SIZE + 78 || id == CMD_SIZE + 116) cfg.sizeVal = id - CMD_SIZE;
        else if (in(CMD_CURSOR, kMouseCursorStyle + 1)) {
            endMouseGame();
            mouse.reset();
            cfg.cursorStyle = static_cast<cat::CursorStyle>(id - CMD_CURSOR);
            resetWand();
        }
        else if (in(CMD_YARN, 3)) {
            cfg.yarnMode = static_cast<YarnMode>(id - CMD_YARN);
            if (cfg.yarnMode == YarnMode::Disabled && yarnActive) {
                if (yarnHeld && ctrl) ctrl->drop();
                dropYarnNow();
            }
        }
        else if (in(CMD_LANG, 3)) cfg.langMode = static_cast<LangMode>(id - CMD_LANG);
        else if (in(CMD_FPS, 61)) cfg.fpsCap = id - CMD_FPS;
        else if (in(CMD_OPACITY + 20, 81)) cfg.opacityPct = id - CMD_OPACITY;
        else if (in(CMD_FOLLOW, cat::kFollowSpeedMaxPct + 1)) {
            cfg.followSpeed = cat::normalizeFollowSpeed(id - CMD_FOLLOW);
            if (ctrl) ctrl->setFollowSpeed(cfg.followSpeed);
        }
        else if (in(CMD_DISTANCE + cat::kDistanceMin, cat::kDistanceMax - cat::kDistanceMin + 1)) {
            cfg.followDistance = cat::normalizeDistance(id - CMD_DISTANCE);
            if (ctrl && withPointer()) ctrl->setFollowDistance(cfg.followDistance);
        }
        else if (id == CMD_AVOID_CURSOR) { cfg.avoidCursor = !cfg.avoidCursor; if (ctrl) ctrl->setAvoidCursor(cfg.avoidCursor); }
        else if (id == CMD_AUTO_FS) { cfg.autoPauseFullscreen = !cfg.autoPauseFullscreen; checkFullscreen(); }
        else if (id == CMD_FUN_ANIMS) { cfg.funAnimations = !cfg.funAnimations; if (ctrl) ctrl->setFunAnimations(cfg.funAnimations); }
        else if (id == CMD_ROAM) { cfg.roaming = !cfg.roaming; setRoaming(cfg.roaming); }
        else if (id == CMD_PAW_PADS) cfg.showPawPads = !cfg.showPawPads;
        else if (id == CMD_PAWPRINTS) { cfg.showPawprints = !cfg.showPawprints; if (!cfg.showPawprints) clearPaws(); }
        else if (id == CMD_TEXT_FADE) cfg.fadeOnTextSelect = !cfg.fadeOnTextSelect;
        else return;
        savePrefs();
        bus.setToolTip(statusLine());
        bus.menuChanged();
        if (!suspended) {
            updateCursorOverlay();
            nextFrameMs = nowMs();
        }
    }

    // ---- Update: see updater.h ----

    void startUpdate() {
        if (updateFd >= 0) return;
        int p[2];
        if (pipe2(p, O_CLOEXEC) != 0) return;
        std::string exe = selfExe();
        updatePid = fork();
        if (updatePid == 0) {
            sigset_t none;
            sigemptyset(&none);
            sigprocmask(SIG_SETMASK, &none, nullptr);
            dup2(p[1], STDOUT_FILENO);
            execl(exe.c_str(), exe.c_str(), "--update", static_cast<char*>(nullptr));
            _exit(1);
        }
        ::close(p[1]);
        if (updatePid < 0) { ::close(p[0]); return; }
        updateFd = p[0];
        updateOut.clear();
        updateTag.clear();
        bus.menuChanged();
    }

    void readUpdate() {
        char buf[1024];
        ssize_t n = read(updateFd, buf, sizeof(buf));
        if (n > 0) {
            updateOut.append(buf, static_cast<size_t>(n));
            for (size_t e; (e = updateOut.find('\n')) != std::string::npos; updateOut.erase(0, e + 1)) onUpdateStage(updateOut.substr(0, e));
            return;
        }
        ::close(updateFd);
        updateFd = -1;
        int st = 0;
        waitpid(updatePid, &st, 0);
        bus.menuChanged();
        onUpdateDone(WIFEXITED(st) ? static_cast<UpdateResult>(WEXITSTATUS(st)) : UpdateResult::Failed);
    }

    void onUpdateStage(const std::string& line) {
        if (line.rfind("found ", 0) != 0) return;
        updateTag = line.substr(6);
        bus.menuChanged();
        if (Updater::kindOf(selfExe(), envStr("HOME")) != Updater::Kind::Other) {
            bus.notify(tr("正在下载 ", "Downloading ") + updateTag,
                       tr("安装完成后小猫会自动重启。如果弹出密码框，那是系统在确认安装。",
                          "The cat restarts by itself when it is installed. Your system may ask for your password."));
        }
    }

    void onUpdateDone(UpdateResult r) {
        std::string cur = std::string("v") + cat::kAppVersion;
        switch (r) {
            case UpdateResult::Installed:
                restart = closing = true;
                break;
            case UpdateResult::UpToDate:
                bus.notify(tr("当前已是最新版本", "You're Up to Date"), "CatCursor " + cur);
                break;
            case UpdateResult::Cancelled:
                bus.notify(tr("已取消更新", "Update Cancelled"), tr("当前版本 ", "Current version: ") + cur);
                break;
            case UpdateResult::Offline:
                bus.notify(tr("暂时无法连接到 GitHub", "Could Not Reach GitHub"), tr("请检查网络后再试。", "Check your connection and try again."));
                break;
            case UpdateResult::Manual:
                bus.notify(tr("发现新版本 ", "New version available: ") + updateTag,
                           tr("这份程序不是用安装包装的，请在打开的页面中下载。", "This copy was not installed from a package. Download it from the page that opens."));
                spawnDetached({"xdg-open", kLinuxReleasesUrl});
                break;
            default:
                bus.notify(tr("更新没有成功", "The Update Did Not Succeed"),
                           tr("小猫仍是原来的版本。可以在打开的页面中手动下载。", "You still have the old version. You can download the new one from the page that opens."));
                spawnDetached({"xdg-open", kLinuxReleasesUrl});
        }
    }

    // A package manager may also replace us from a terminal. Start the new version once the files are at rest.
    void watchOwnFile(double now) {
        if (updateFd >= 0 || now < nextExeCheckMs) return;
        nextExeCheckMs = now + 2000.0;
        struct stat st{};
        if (stat(selfExe().c_str(), &st) != 0) return; // being replaced, or uninstalled
        bool same = haveExeStat && st.st_ino == exeStat.st_ino && st.st_mtime == exeStat.st_mtime && st.st_size == exeStat.st_size;
        if (!haveExeStat) {
            haveExeStat = true;
            exeStat = st;
        } else if (!same) {
            exeStat = st;
            exeChangedMs = now;
        } else if (exeChangedMs > 0.0 && now - exeChangedMs >= 3000.0) {
            restart = closing = true;
        }
    }

    // ---- Events ----

    // The app under the pointer just selected text: covers text areas that use a cursor we cannot recognise.
    void onPrimarySelection(double now) {
        if (!hasOrigin || !cfg.fadeOnTextSelect || suspended || resizeTug || filePush || textSelecting) return;
        textSelecting = suppressYarn = true;
        if (dragging) dropYarn();
        wake(now);
    }

    void onSelection(bool dnd, double now) {
        if (dnd) {
            dndSincePress = hasOrigin;
        } else if (ctrl && cfg.funAnimations && !suspended) {
            ctrl->onClipboardCopy(now);
            wake(now);
        }
    }

    void followPointer(double now) {
        if (now - lastOverlayMs < 3.0) return; // plenty for 240 Hz panels, bounded for 8 kHz mice
        lastOverlayMs = now;
        bool wasShell = ptr.overShellUi;
        if (!bridge) samplePointer();
        if (ptr.overShellUi != wasShell) updateCursorOverlay();
        else cursor.moveTo(ptr.x, ptr.y);
        if (std::fabs(ptr.x - prevX) > 0.5 || std::fabs(ptr.y - prevY) > 0.5) wake(now);
    }

    void onBridge(const BridgeState& st) {
        if (!bridge) return;
        double now = nowMs();
        uint32_t old = haveBridgeState ? bridgeState.buttons : 0;
        bool resized = !haveBridgeState || st.stageW != bridgeState.stageW || st.stageH != bridgeState.stageH ||
                       st.scale != bridgeState.scale;
        bridgeState = st;
        haveBridgeState = true;
        samplePointer();
        if (resized) reloadMonitors();
        if (suspended) return;
        followPointer(now);
        for (int b = 1; b <= 3; ++b) {
            uint32_t bit = 1u << (7 + b);
            if ((st.buttons ^ old) & bit) onButton(b, (st.buttons & bit) != 0, now);
        }
    }

    void onBridgeAvailable(bool ok) {
        if (!wayland || ok == bridge) return;
        bridge = ok;
        haveBridgeState = false;
        sysCursor = shellCursor = {};
        overXWindow = false;
        sentBridge = sentWatch = -1;
        shellWindows.clear();
        if (!suspended) resumeInput();
        else if (ok) syncCursorVisibility();
        bus.menuChanged();
        nextFrameMs = nowMs();
    }

    void drainX() {
        bool moved = false;
        while (XPending(x.dpy)) {
            XEvent ev;
            XNextEvent(x.dpy, &ev);
            double now = nowMs();
            if (ev.type == GenericEvent && ev.xcookie.extension == x.xiOpcode) {
                if (!XGetEventData(x.dpy, &ev.xcookie)) continue;
                int type = ev.xcookie.evtype;
                int button = type == XI_RawMotion ? 0 : static_cast<XIRawEvent*>(ev.xcookie.data)->detail;
                XFreeEventData(x.dpy, &ev.xcookie);
                if (type == XI_RawMotion) {
                    moved = true;
                } else if (button >= 1 && button <= 3) {
                    samplePointer();
                    onButton(button, type == XI_RawButtonPress, now);
                } else if (button >= 4 && button <= 7 && type == XI_RawButtonPress) {
                    onScroll(button, now);
                }
            } else if (ev.type == Expose) {
                for (LayeredSprite* s : {&catWin, &yarnWin, &yarnBack, &flyWin, &cursor.sprite()}) {
                    if (s->window() == ev.xexpose.window && ev.xexpose.count == 0) s->onExpose();
                }
                for (auto& p : paws) if (p.win.window() == ev.xexpose.window) p.win.onExpose();
            } else if (ev.type == x.xfixesEvent + XFixesCursorNotify) {
                x.invalidateCursor();
            } else if (ev.type == x.xfixesEvent + XFixesSelectionNotify) {
                auto* se = reinterpret_cast<XFixesSelectionNotifyEvent*>(&ev);
                // In bridge sessions the shell reports selections itself; avoid double triggers.
                if (se->owner != None && se->selection == x.aPrimary) onPrimarySelection(now);
                else if (se->owner != None && !bridge) onSelection(se->selection == x.aXdndSelection, now);
            } else if (ev.type == x.randrEvent + RRScreenChangeNotify) {
                XRRUpdateConfiguration(&ev);
                reloadMonitors();
            }
        }
        if (moved && !suspended) followPointer(nowMs());
        XFlush(x.dpy);
    }

    void slowTick(double now) { // twice a second
        nextSlowMs = now + 500.0;
        watchOwnFile(now);
        x.refreshCompositor();
        if (!bridge) samplePointer();
        reloadMonitors();
        checkFullscreen();
        if (bridgeDeadlineMs > 0.0 && now > bridgeDeadlineMs) {
            bridgeDeadlineMs = 0.0;
            if (!bridge) {
                bus.notify(tr("当前 GNOME 版本无法加载猫猫光标扩展", "This GNOME version cannot load the CatCursor extension"),
                           tr("Wayland 会话需要 GNOME 45 或更新版本。请在登录界面选择 “Ubuntu on Xorg” 会话。",
                              "Wayland sessions need GNOME 45 or newer. Choose the \"Ubuntu on Xorg\" session on the login screen."));
            }
        }
        XFlush(x.dpy);
    }

    bool init() {
        wayland = isWaylandSession();
        if (!x.open()) return false;
        if (!catWin.create(x, "CatCursor") || !yarnWin.create(x, "CatCursor yarn") || !yarnBack.create(x, "CatCursor yarn behind") || !flyWin.create(x, "CatCursor butterfly") || !cursor.create(x)) return false;
        catAlpha = catAlphaTarget = maxAlpha();
        samplePointer();
        reloadMonitors();
        setRoaming(cfg.roaming);
        return true;
    }

    void connectBus() {
        if (!bus.open()) {
            std::fprintf(stderr, "catcursor: no D-Bus session bus, running without tray icon\n");
            return;
        }
        bus.menuProvider = [this] { return buildMenu(); };
        bus.onCommand = [this](int id) { onCommand(id); };
        bus.onActivate = [this] { onCommand(CMD_TOGGLE); };
        bus.onBridgeState = [this](const BridgeState& st) { onBridge(st); };
        bus.onBridgeSelection = [this](int kind) { if (bridge) onSelection(kind == 1, nowMs()); };
        bus.onBridgeCursor = [this](int w, int h, int hx, int hy, const uint8_t* alpha) {
            if (!bridge) return;
            shellCursor = x.classifyOutline(w, h, hx, hy, alpha);
            if (!suspended) wake(nowMs());
        };
        bus.onBridgeWindows = [this](std::vector<BridgeWindow> w) { if (roamOn) shellWindows = std::move(w); };
        bus.onBridgeAvailable = [this](bool ok) { onBridgeAvailable(ok); };
        bus.startTray();
        if (std::string from = envStr("CATCURSOR_UPDATED_FROM"); !from.empty()) {
            unsetenv("CATCURSOR_UPDATED_FROM");
            if (from != cat::kAppVersion) bus.notify(tr("小猫已更新到 v", "CatCursor Was Updated to v") + cat::kAppVersion, tr("原来是 v", "It was v") + from);
        }
        if (!wayland) return;
        bus.startBridge();
        bool known = bus.enableBridgeExtension();
        bus.refreshBridge();
        bus.setBridgeMode(2, false); // probe; onBridgeAvailable() pushes the real mode
        if (known) bridgeDeadlineMs = nowMs() + 5000.0;
        if (!known) {
            std::fprintf(stderr, "catcursor: GNOME Shell extension %s is not loaded yet; log out and back in once\n", kBridgeUuid);
            bus.notify(tr("猫猫光标还差一步", "CatCursor needs one more step"),
                       tr("请注销并重新登录一次，让 GNOME 加载猫猫光标扩展；在此之前小猫无法跟随 Wayland 窗口上的鼠标。",
                          "Log out and back in once so GNOME can load the CatCursor extension. Until then the cat cannot follow the mouse over Wayland windows."));
        }
    }

    int run() {
        sigset_t sigs;
        sigemptyset(&sigs);
        for (int s : {SIGINT, SIGTERM, SIGHUP, SIGUSR1}) sigaddset(&sigs, s);
        sigprocmask(SIG_BLOCK, &sigs, nullptr);
        signal(SIGPIPE, SIG_IGN);
        int sfd = signalfd(-1, &sigs, SFD_CLOEXEC | SFD_NONBLOCK);

        connectBus();
        checkFullscreen();
        if (!suspended) resumeInput();
        nextFrameMs = nextSlowMs = nowMs();

        while (!closing) {
            double now = nowMs();
            double next = suspended ? nextSlowMs : std::min(nextFrameMs, nextSlowMs);
            // Events Xlib already pulled off the socket would not wake poll().
            double wait = XEventsQueued(x.dpy, QueuedAlready) ? 0.0 : std::max(0.0, next - now);
            timespec ts{static_cast<time_t>(wait / 1000.0), static_cast<long>(std::fmod(wait, 1000.0) * 1e6)};
            pollfd fds[4] = {{ConnectionNumber(x.dpy), POLLIN, 0}, {sfd, POLLIN, 0},
                             {bus.fd(), bus.events(), 0}, {updateFd, POLLIN, 0}};
            ppoll(fds, 4, &ts, nullptr);

            signalfd_siginfo si{};
            while (read(sfd, &si, sizeof(si)) == static_cast<ssize_t>(sizeof(si))) {
                if (si.ssi_signo == SIGUSR1) onCommand(CMD_TOGGLE);
                else closing = true;
            }
            drainX();
            bus.dispatch();
            if (updateFd >= 0 && (fds[3].revents & (POLLIN | POLLHUP))) readUpdate();
            if (closing) break;

            now = nowMs();
            if (now >= nextSlowMs) slowTick(now);
            if (!suspended && now >= nextFrameMs) {
                if (!bridge) samplePointer();
                updateSystemCursor();
                pollPointer(now);
                renderFrame(now);
                scheduleNext(now);
            }
        }
        shutdown();
        ::close(sfd);
        return 0;
    }

    void shutdown() {
        closing = true;
        syncCursorVisibility();
        cursor.destroy();
        clearPaws();
        yarnWin.destroy();
        yarnBack.destroy();
        flyWin.destroy();
        catWin.destroy();
        XSync(x.dpy, False);
        bus.close();
    }
};

// ---- Offline tools ----

void drawPose(cat::Canvas2D& c, cat::CatCoat coat, cat::ClipId clip, double t, double yawDeg,
              double dpi, double px, double py, double sc) {
    c.resetState();
    c.clear();
    c.save();
    c.scale(dpi, dpi);
    cat::CatPose pose = cat::CatClips::instance().eval(clip, t, yawDeg * cat::DEG);
    pose.root.yaw += yawDeg * cat::DEG;
    cat::CatRig::DrawOpts o;
    o.x = px; o.y = py; o.scale = sc; o.coat = coat;
    cat::CatRig rig;
    rig.draw(c, pose, o);
    c.restore();
}

constexpr std::pair<const char*, cat::CatCoat> kCoats[] = {{"black", cat::CatCoat::Black}, {"orange", cat::CatCoat::Orange},
                                                           {"calico", cat::CatCoat::Calico}, {"jianzhou", cat::CatCoat::Jianzhou}};

int renderSamples(const std::string& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    constexpr int S = 450;
    cat::Canvas2D c;
    c.resize(S, S, nullptr);
    struct Shot { const char* name; cat::ClipId clip; double t, yaw; };
    const Shot shots[] = {{"idle", cat::ClipId::Idle, 0.25, -45}, {"run", cat::ClipId::Run, 0.30, 75},
                          {"sleep", cat::ClipId::Sleep, 0.50, -35}, {"paw", cat::ClipId::PawLeft, 0.40, -45},
                          {"purr", cat::ClipId::Purr360, 0.50, -45}, {"meow", cat::ClipId::Meow, 0.45, -35}};
    bool ok = true;
    for (const auto& [name, coat] : kCoats) {
        for (const auto& s : shots) {
            drawPose(c, coat, s.clip, s.t, s.yaw, 2.0, 112.5, 146.0, 1.05);
            ok &= savePremulArgbAsPng(dir + "/" + name + "_" + s.name + ".png", c.pixels(), S, S, true);
        }
    }
    cat::YarnBall yb;
    yb.beginAt(110.0, 120.0, 300.0, 300.0, 1.3);
    yb.carry(125.0, yb.z + 30.0, 0.016);
    yb.step(0.016, true);
    c.resetState();
    c.clear();
    c.save();
    c.scale(2.0, 2.0);
    yb.draw(c);
    c.restore();
    ok &= savePremulArgbAsPng(dir + "/yarn.png", c.pixels(), S, S, true);
    const std::pair<const char*, MouseMood> moods[] = {
        {"calm", MouseMood::Calm}, {"alert", MouseMood::Alert}, {"hit", MouseMood::Hit}, {"caught", MouseMood::Caught},
        {"escaping", MouseMood::Escaping}, {"friends", MouseMood::Friends}, {"asleep", MouseMood::Asleep}};
    for (const auto& [name, mood] : moods) {
        MousePose p;
        p.mood = mood;
        p.time = 1.1;
        p.moodTime = 0.6;
        if (mood == MouseMood::Caught) { p.squash = 0.45; p.crawl = 11.0; }
        c.resetState();
        c.clear();
        MouseSprite::draw(c, S * 0.5, S * 0.5, 4.0, p);
        ok &= savePremulArgbAsPng(dir + "/mouse_" + name + ".png", c.pixels(), S, S, true);
    }
    for (int i = 1; i < static_cast<int>(Act::Count); ++i) {
        Act a = static_cast<Act>(i);
        double t = a == Act::Nuzzle ? 1.5 : actMeta(a).seconds * 0.4;
        cat::CatPose base = cat::CatClips::instance().eval(a == Act::Dream ? cat::ClipId::Sleep : cat::ClipId::Sit, 0.1);
        base.root.yaw -= 45.0 * cat::DEG;
        cat::CatPose p = ActArt::pose(a, t, base);
        cat::CatRig::DrawOpts o;
        o.x = S * 0.5; o.y = S * 0.7; o.scale = 2.0; o.coat = cat::CatCoat::Calico;
        cat::CatRig rig;
        c.resetState();
        c.clear();
        rig.draw(c, p, o);
        c.save();
        c.translate(o.x, o.y);
        c.scale(o.scale, o.scale);
        ActArt::props(c, a, t, p, 1.0);
        c.restore();
        ok &= savePremulArgbAsPng(dir + "/act_" + actMeta(a).name + ".png", c.pixels(), S, S, true);
    }
    std::printf("%s %s\n", ok ? "Rendered samples to" : "FAILED writing samples to", dir.c_str());
    return ok ? 0 : 1;
}

int renderIcon(const std::string& path, int size) {
    cat::Canvas2D c;
    c.resize(size, size, nullptr);
    double dpi = size / 128.0;
    drawPose(c, cat::CatCoat::Calico, cat::ClipId::Idle, 0.25, -35.0, dpi, 62.0, 96.0, 1.0);
    return savePremulArgbAsPng(path, c.pixels(), size, size, false) ? 0 : 1;
}

int selfTest() {
    int fails = 0;
    auto check = [&](bool ok, const std::string& name) {
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name.c_str());
        if (!ok) ++fails;
    };

    cat::Canvas2D c;
    c.resize(480, 480, nullptr);
    for (const auto& [name, coat] : kCoats) {
        drawPose(c, coat, cat::ClipId::Idle, 0.25, -45.0, 2.0, 120.0, 152.0, 0.78);
        int opaque = 0, empty = 0;
        for (int i = 0; i < 480 * 480; ++i) {
            uint32_t a = c.pixels()[i] >> 24;
            opaque += a == 255;
            empty += a == 0;
        }
        check(opaque > 2000 && empty > 150000, std::string("Coat renders: ") + name);
    }

    bool finite = true;
    for (int i = 0; i < static_cast<int>(cat::ClipId::Count); ++i) {
        cat::CatPose p = cat::CatClips::instance().eval(static_cast<cat::ClipId>(i), 0.45, -45.0 * cat::DEG);
        double f[cat::CatPose::TOTAL_FIELDS];
        p.packAll(f);
        for (double v : f) finite &= std::isfinite(v);
    }
    check(finite, "All clips evaluate to finite poses");

    Settings a, b;
    a.coat = cat::CatCoat::Jianzhou; a.sizeVal = 116; a.fpsCap = 60; a.cursorStyle = static_cast<cat::CursorStyle>(kMouseCursorStyle);
    a.yarnMode = YarnMode::Disabled; a.langMode = LangMode::En; a.opacityPct = 70; a.followSpeed = 180;
    a.showPawprints = true; a.showPawPads = false; a.hideFromCapture = 1; a.fadeOnTextSelect = false;
    a.pauseHotkey = 65617; a.followDistance = 155; a.avoidCursor = false; a.roaming = true;
    char tmp[] = "/tmp/catcursor-selftest-XXXXXX";
    int tfd = mkstemp(tmp);
    check(tfd >= 0 && a.save(tmp) && b.load(tmp) && a == b, "Preferences round-trip");
    std::ofstream(tmp, std::ios::trunc) << "calico\n78\n0\n0\n1\n1\n0\n1\n1\n0\n100\n180\n0\n1\n"; // written by 1.3.0
    Settings old;
    check(old.load(tmp) && old.followSpeed == 180 && old.followDistance == cat::kDistanceDefault && old.avoidCursor,
          "Preferences of older versions get the default follow distance");
    if (tfd >= 0) { ::close(tfd); unlink(tmp); }

    check(classifyCursorName("xterm").isText && classifyCursorName("watch").isBusy &&
          classifyCursorName("bottom_right_corner").resizeKind == 0 && classifyCursorName("left_ptr").resizeKind == -1,
          "Cursor name classification");
    {
        auto shape = [](std::vector<std::string> rows) {
            int w = static_cast<int>(rows[0].size()), h = static_cast<int>(rows.size());
            std::vector<uint8_t> alpha;
            for (const auto& r : rows) for (char c : r) alpha.push_back(c == '#' ? 255 : 0);
            return looksLikeTextCursor(w, h, w / 2, h / 2, alpha.data());
        };
        check(shape({"#######", "#######", "..###..", "..###..", "..###..", "..###..", "..###..", "..###..", "..###..",
                     "..###..", "..###..", "#######", "#######"}) &&
              !shape({"...#...", "..###..", ".#####.", "#######", "..###..", "..###..", "..###..", "..###..", "..###..",
                      "#######", ".#####.", "..###..", "...#..."}),
              "Cursor shape: I-beam recognised, resize arrow is not");
        auto arrow = [](bool diagonal, int hotX = 15, int hotY = 15, bool split = false) { // a theme nobody has: a plain double arrow drawn here
            constexpr int N = 32;
            std::vector<uint8_t> a(N * N, 0);
            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    double px = x - 15.5, py = y - 15.5;
                    double u = diagonal ? (px + py) * 0.7071 : px, v = std::fabs(diagonal ? (px - py) * 0.7071 : py);
                    double au = std::fabs(u);
                    if (au < 13.0 && !(split && au < 2.5) && v < (au > 6.0 ? (13.0 - au) * 0.75 : 1.6)) a[size_t(y * N + x)] = 255;
                }
            }
            return CursorOutline::of(N, N, hotX, hotY, [&](int x, int y) { return int(a[size_t(y * N + x)]); }).resizeKind();
        };
        check(arrow(false) == 2 && arrow(true) == 0, "Cursor shape: resize arrows of an unknown theme");
        check(arrow(false, 24, 15, true) == 2 && arrow(true, 11, 11, true) == 0,
              "Cursor shape: window edge arrows with the hotspot on one head");
    }
    check(cat::compareSemVer("1.1.4", "v1.1.5") == -1 &&
          cat::extractTagFromReleaseUrl("https://github.com/a/b/releases/tag/v1.2.0") == "v1.2.0", "Update tag parsing");

    const std::string hash(64, 'a'), sums = std::string(64, 'b') + "  other.deb\n" + hash + "  catcursor_1.4.0_amd64.deb\n";
    check(Updater::validTag("v1.4.0") && Updater::validTag("v1.12.10") && !Updater::validTag("1.4.0") && !Updater::validTag("v1.4") &&
          !Updater::validTag("v1..40") && !Updater::validTag("v1.4.0;x") && !Updater::validTag("v1.4/../0"), "Update: release names");
    check(Updater::checksumFor(sums, "catcursor_1.4.0_amd64.deb") == hash && Updater::checksumFor(sums, "missing.deb").empty() &&
          Updater::checksumFor("abc  x.deb\n", "x.deb").empty(), "Update: checksum file");
    check(Updater::kindOf("/usr/bin/catcursor", "/home/u") == Updater::Kind::Package &&
          Updater::kindOf("/home/u/.local/bin/catcursor", "/home/u") == Updater::Kind::Home &&
          Updater::kindOf("/home/u/src/catcursor", "/home/u") == Updater::Kind::Other, "Update: how this copy was installed");

    if (envStr("DISPLAY").empty()) {
        std::printf("[SKIP] X11 window tests (no DISPLAY)\n");
    } else {
        App app;
        app.keepPrefs = false;
        app.cfg.langMode = LangMode::En;
        bool ok = app.init();
        check(ok, "X11 display, ARGB visual, XFixes and click-through windows");
        if (ok) {
            check(app.x.xiOpcode >= 0, "XInput2 raw events available");
            // Drive the gesture pipeline with synthetic pointer samples: no real input is touched.
            app.ptr = {app.mon.rect.left + 300, app.mon.rect.top + 300, Button1Mask, false};
            double t = nowMs(), frame = 16.0;
            auto step = [&](double dx) {
                app.ptr.x += dx;
                t += frame;
                app.pollPointer(t);
                app.renderFrame(t);
            };
            step(0);
            app.onButton(1, true, t);
            step(20);
            step(20);
            check(app.dragging && app.yarnActive && app.yarnWin.visible(), "Blank-area drag launches the yarn ball");
            {
                const double y0 = app.ptr.y;
                bool sides[2] = {}, one = true;
                for (int i = 0; i < 120; ++i) { // pushed down the screen, then up
                    app.ptr.y += (i < 50 ? 4 : -4) * app.scale;
                    step(0);
                    const auto& c = app.ctrl->update(0.0, t);
                    const double ballY = app.yarn.z * cat::YarnBall::SE - c.y;
                    if (std::fabs(ballY) < 15.0) continue; // beside the cat: either will do
                    const bool front = ballY > 0.0;
                    sides[front] = true;
                    one &= (app.yarnWin.alpha() > 0) == front && (app.yarnBack.alpha() > 0) == !front;
                }
                // At rest, a good part of the ball shows above the cat.
                for (int i = 0; i < 60; ++i) step(0);
                int shown = 0, all = 0;
                auto& ball = app.yarnWin.canvas();
                auto& cat = app.catWin.canvas();
                const int dx = int(std::lround(app.yarnWin.x() - app.catWin.x())), dy = int(std::lround(app.yarnWin.y() - app.catWin.y()));
                for (int y = 0; y < ball.height(); ++y) {
                    for (int x = 0; x < ball.width(); ++x) {
                        if ((ball.pixels()[y * ball.width() + x] >> 24) < 200) continue;
                        ++all;
                        const int cx = x + dx, cy = y + dy;
                        shown += cx < 0 || cy < 0 || cx >= cat.width() || cy >= cat.height() || (cat.pixels()[cy * cat.width() + cx] >> 24) < 128;
                    }
                }
                check(app.yarnBack.alpha() > 0 && shown > all * 0.35, "Yarn ball: shows above the ears of a cat that pushes it up the screen");
                check(sides[0] && sides[1] && one, "Yarn ball: in front of a cat that faces us, behind one that faces away");
                app.ptr.y = y0;
                step(0);
            }
            app.dndSincePress = true;
            step(5);
            check(!app.yarnActive && app.filePush, "File drag switches yarn ball to push pose");
            app.ptr.buttons = 0;
            app.onButton(1, false, t);
            check(!app.filePush && !app.hasOrigin, "Release ends the drag");
            app.ptr.buttons = Button1Mask;
            app.sysCursor.isText = true;
            app.onButton(1, true, t);
            step(20);
            for (int i = 0; i < 30; ++i) step(1);
            check(app.textSelecting && !app.yarnActive && app.catAlpha < 64.0, "Text selection fades the cat, no yarn ball");
            bool bar = app.pointerKind() == CursorOverlay::kTextPointer;
            app.sysCursor.isText = false;
            bar &= app.pointerKind() == CursorOverlay::kTextPointer; // dragged past the edge of the text
            app.onButton(1, false, t);
            app.sysCursor = {};
            app.onButton(1, true, t);
            step(20);
            bool ball = app.yarnActive;
            bar &= app.pointerKind() == -1;
            check(bar, "Text: the pointer is a bar over text and while selecting, and only then");
            app.onPrimarySelection(t);
            check(ball && app.textSelecting && !app.yarnActive, "Selection made by an app removes a launched yarn ball");
            app.onButton(1, false, t);
            app.ptr.buttons = Button1Mask;
            app.sysCursor.resizeKind = 2;
            app.onButton(1, true, t);
            step(5);
            check(app.resizeTug && !app.yarnActive, "Window border drag becomes tug-of-war");
            app.onButton(1, false, t);
            app.sysCursor = {};
            app.ptr.buttons = 0;

            // The mouse game, with the real cat: it catches a resting mouse, and lets go when the mouse runs.
            app.cfg.cursorStyle = static_cast<cat::CursorStyle>(kMouseCursorStyle);
            bool swatted = false, caught = false, friends = false, escaped = false;
            auto rest = [&](int frames) {
                for (int i = 0; i < frames; ++i) {
                    step(0);
                    MouseMood m = app.mouse.pose().mood;
                    swatted |= m == MouseMood::Hit;
                    caught |= m == MouseMood::Caught;
                    friends |= m == MouseMood::Friends;
                    escaped |= m == MouseMood::Escaping;
                }
            };
            for (int i = 0; i < 40; ++i) step(5);
            rest(560);
            check(app.mouseActive() && swatted && caught && friends && !escaped && !app.mouse.holding(),
                  "Mouse game: resting mouse is swatted, held, then let go as a friend");
            app.mouse.reset();
            caught = friends = escaped = false;
            for (int i = 0; i < 40; ++i) step(-5);
            for (int i = 0; i < 400 && !app.mouse.holding(); ++i) rest(1);
            bool held = app.mouse.holding();
            for (int i = 0; i < 12; ++i) step(8);
            rest(1);
            check(held && escaped && !app.mouse.holding(), "Mouse game: a held mouse escapes when the pointer moves");
            app.ptr.y = app.mon.rect.top + 700;
            rest(200);
            app.endMouseGame();
            app.mouse.reset();
            swatted = false;
            for (int i = 0; i < 45; ++i) { app.ptr.y -= 9; step(0); }
            double lowest = app.catDrop; // it may crouch before the sprint, so watch it until it arrives
            bool early = false;
            for (int i = 0; i < 400 && !swatted; ++i) {
                rest(1);
                lowest = std::max(lowest, app.catDrop);
                early |= swatted && app.catDrop > 20.0;
            }
            check(lowest > 50.0 && swatted && !early,
                  "Mouse chase up the screen: cat stays below the mouse, swats only from the side");
            app.lastPtrX = app.ptr.x; app.lastPtrY = app.ptr.y;
            app.xPtrX = app.xPtrY = app.sinceXMotion = 0.0;
            app.ptr.x += 4; app.trackXPointer(app.ptr.x, app.ptr.y); // both move: over an X11 window
            bool overX = app.overXWindow;
            app.ptr.x += 4; app.trackXPointer(app.xPtrX, app.xPtrY); // the X server lags behind a little
            overX &= app.overXWindow;
            app.ptr.x += 4; app.trackXPointer(app.xPtrX, app.xPtrY); // it does not follow: a Wayland window
            check(overX && !app.overXWindow, "XWayland: tells X11 windows from Wayland ones");

            app.endMouseGame();
            bool ahead = true;
            for (auto style : {cat::CursorStyle::CatnipWand, cat::CursorStyle::LaserDot, cat::CursorStyle::Dot, cat::CursorStyle::SystemNative}) {
                app.cfg.cursorStyle = style;
                app.ptr.y = app.mon.rect.top + 700;
                rest(300);
                double low = 0.0;
                for (int i = 0; i < 45; ++i) { app.ptr.y -= 9; step(0); low = std::max(low, app.catDrop); }
                for (int i = 0; i < 60; ++i) { rest(1); low = std::max(low, app.catDrop); }
                rest(120);
                ahead &= low > 50.0 && app.catDrop < 20.0;
            }
            app.cfg.cursorStyle = static_cast<cat::CursorStyle>(kMouseCursorStyle);
            check(ahead, "Chase up the screen: the cat does not cover any pointer style");

            // Follow distance and avoiding the resting pointer, as set from the menu.
            bool parked = true, covered = false;
            auto gap = [&] {
                const auto& p = app.ctrl->update(0.0, t);
                return std::hypot(app.dipX(app.ptr.x) - p.x, (app.dipY(app.ptr.y) - p.y) / cat::CatController::DV) / p.scale;
            };
            auto coversPointer = [&] { // the tip of an arrow or its shaft
                auto& c = app.catWin.canvas();
                auto at = [&](double dx, double dy) {
                    int px = static_cast<int>(std::lround(app.ptr.x - app.catWin.x() + dx * app.scale));
                    int py = static_cast<int>(std::lround(app.ptr.y - app.catWin.y() + dy * app.scale));
                    return px >= 0 && py >= 0 && px < c.width() && py < c.height() && (c.pixels()[py * c.width() + px] >> 24) > 40;
                };
                return at(0, 0) || at(4, 9);
            };
            app.cfg.cursorStyle = cat::CursorStyle::SystemNative;
            for (int pct : {50, 100, 200, 300}) {
                app.onCommand(CMD_DISTANCE + pct);
                app.ptr.y = app.mon.rect.top + 700;
                rest(300);
                for (int i = 0; i < 45; ++i) { app.ptr.y -= 9; step(0); }
                int n = 0;
                for (int i = 0; i < 300; ++i) { rest(1); n += coversPointer(); }
                if (std::getenv("CATCURSOR_DEBUG")) std::printf("distance %d: gap %.1f, covered %d/300\n", pct, gap(), n);
                parked &= app.cfg.followDistance == pct && std::fabs(gap() - cat::kBaseDistance * pct / 100.0) < 4.0;
                covered |= pct >= 100 && coversPointer();
            }
            check(parked && !covered, "Follow distance: the cat rests as far away as the menu says and does not cover the pointer");
            auto swats = [&](int pct, cat::CursorStyle style) {
                app.cfg.cursorStyle = style;
                app.onCommand(CMD_DISTANCE + pct);
                app.acts.reset();
                app.mouse.reset();
                for (int i = 0; i < 60; ++i) step(i < 30 ? 7 : -5);
                bool any = false;
                for (int i = 0; i < 300; ++i) {
                    step(0);
                    any |= std::string_view(app.ctrl->update(0.0, t).state).substr(0, 3) == "paw" || app.mouse.holding();
                }
                app.endMouseGame();
                return any;
            };
            const auto mouseStyle = static_cast<cat::CursorStyle>(kMouseCursorStyle);
            check(swats(100, cat::CursorStyle::CatnipWand) && swats(100, mouseStyle) &&
                  !swats(200, cat::CursorStyle::CatnipWand) && !swats(200, mouseStyle),
                  "Follow distance: the cat swats only at what its paws can reach");
            app.onCommand(CMD_DISTANCE + cat::kDistanceDefault);
            app.onCommand(CMD_AVOID_CURSOR);
            bool off = !app.cfg.avoidCursor;
            app.onCommand(CMD_AVOID_CURSOR);
            check(off && app.cfg.avoidCursor, "Menu: avoiding the resting pointer can be switched off and on");
            app.cfg.cursorStyle = mouseStyle;
            app.textHover = app.sysCursor.isText = true;
            app.mouse.reset();
            caught = swatted = false;
            for (int i = 0; i < 40; ++i) step(5);
            rest(300);
            check(!caught && !swatted, "Mouse game: the cat leaves the mouse alone over text");

            // Acts, with the real cat underneath.
            app.textHover = false;
            app.sysCursor = {};
            app.cfg.cursorStyle = cat::CursorStyle::SystemNative;
            app.ptr = {app.mon.rect.left + 500, app.mon.rect.top + 500, 0, false};
            auto settle = [&] { app.acts.reset(); app.ptr.x = app.mon.rect.left + 300; step(0); for (int i = 0; i < 40; ++i) step(5); };
            bool all = true, steady = true;
            auto watch = [&](int frames) { // no jump between two frames of an act
                cat::CatPose last = app.acts.apply(app.ctrl->update(0.0, t).pose);
                for (int i = 0; i < frames; ++i) {
                    step(0);
                    cat::CatPose cur = app.acts.apply(app.ctrl->update(0.0, t).pose);
                    if (app.acts.playing()) steady &= std::hypot(cur.head.x - last.head.x, cur.head.y - last.head.y, cur.head.z - last.head.z) < 7.0;
                    last = cur;
                }
            };
            for (int i = 1; i < static_cast<int>(Act::Nuzzle); ++i) {
                if (static_cast<Act>(i) == Act::Dream) continue;
                settle();
                app.onCommand(CMD_ACT + i);
                bool seen = false;
                for (int k = 0; k < 1000 && !(seen && !app.acts.playing()); ++k) {
                    watch(1);
                    seen |= app.acts.current() == static_cast<Act>(i) && app.acts.weight() >= 1.0;
                }
                all &= seen && !app.acts.playing();
            }
            check(all && steady, "Acts: everything in the menu plays to its end without jumps");
            settle();
            app.onCommand(CMD_ACT + static_cast<int>(Act::Dance));
            for (int i = 0; i < 400 && !(app.acts.playing() && app.acts.time() > 0.8); ++i) rest(1);
            bool dancing = app.acts.current() == Act::Dance;
            for (int i = 0; i < 20; ++i) step(6);
            bool stopped = !app.acts.playing() && app.acts.wanted() == Act::Dance;
            for (int i = 0; i < 400 && !app.acts.playing(); ++i) rest(1);
            check(dancing && stopped && app.acts.current() == Act::Dance, "Acts: moving the pointer interrupts one from the menu, resting resumes it");
            settle();
            // Counts what it does by itself, from start to end, in the given time; `text`: with the pointer resting on text.
            auto watchRest = [&](int seconds, bool text, int* seen) {
                int n = 0;
                Act last{};
                double lastT = 0.0;
                for (int i = 0; i < seconds * 20; ++i) {
                    app.sysCursor.isText = text;
                    step(0);
                    Act a = app.acts.current();
                    if (a != last && last != Act{} && lastT >= actMeta(last).seconds) { ++seen[static_cast<int>(last)]; n += last != Act::Dream; }
                    last = a;
                    lastT = app.acts.time();
                }
                app.sysCursor = {};
                return n;
            };
            int seen[static_cast<int>(Act::Count)] = {}, onText[static_cast<int>(Act::Count)] = {};
            app.acts = CatActs(20);
            settle();
            frame = 50.0; // minutes of rest, in coarse steps
            int early1 = watchRest(40, false, seen), late = watchRest(160, false, seen);
            check(early1 >= 2 && late >= 2 && seen[int(Act::Dream)] > 0 && seen[int(Act::Fish)] == 0,
                  "Acts: a resting cat keeps itself busy before and after it falls asleep (" + std::to_string(early1) + " + " + std::to_string(late) + ")");
            frame = 16.0;
            settle();
            frame = 50.0;
            int reading = watchRest(120, true, onText);
            check(reading >= 3 && !onText[int(Act::Dance)] && !onText[int(Act::Butterfly)], "Acts: over text too, but only the quiet ones (" + std::to_string(reading) + ")");
            frame = 16.0;
            int brief = 0;
            for (int k = 0; k < 8; ++k) {
                for (int i = 0; i < 40; ++i) step(k % 2 ? 5 : -5);
                frame = 50.0;
                brief += watchRest(9, false, seen);
                frame = 16.0;
            }
            check(brief >= 2, "Acts: short breaks are enough (" + std::to_string(brief) + " in 8)");
            settle();
            app.cfg.funAnimations = false;
            app.ctrl->setFunAnimations(false);
            bool quiet = true;
            frame = 50.0;
            for (int i = 0; i < 20 * 60; ++i) { step(0); quiet &= !app.acts.playing(); }
            app.cfg.funAnimations = true;
            app.ctrl->setFunAnimations(true);
            frame = 16.0;
            check(quiet, "Acts: none by itself with playful animations off");
            settle();
            rest(40);
            app.ptr.buttons = Button1Mask;
            app.onButton(1, true, t);
            bool nuzzled = false;
            for (int i = 0; i < 400; ++i) { step(0); nuzzled |= app.acts.current() == Act::Nuzzle && app.acts.weight() >= 1.0; }
            nuzzled &= app.acts.playing();
            app.ptr.buttons = 0;
            app.onButton(1, false, t);
            rest(20);
            check(nuzzled && !app.acts.playing(), "Long press: the cat nuzzles the pointer until the button is released");
            app.cfg.cursorStyle = cat::CursorStyle::LaserDot;
            settle();
            bool swat = false, puzzled = false;
            for (int i = 0; i < 400; ++i) {
                step(0);
                swat |= std::string_view(app.ctrl->update(0.0, t).state).substr(0, 3) == "paw";
                puzzled |= app.acts.current() == Act::Puzzled;
            }
            check(swat && puzzled, "Laser dot: swatted at, and the cat wonders why it cannot be caught");
            app.cfg.cursorStyle = cat::CursorStyle::CatnipWand;
            settle();
            bool swung = false;
            for (int i = 0; i < 60; ++i) step(0);
            for (int i = 0; i < 300; ++i) { step(0); swung |= app.wQx != 0; }
            check(swung && !app.wandSettling(), "Wand: the feather swings when it is swatted, then comes to rest");

            // Pawprints, switched on while the cat is on screen
            app.textHover = app.textSelecting = false;
            app.sysCursor = {};
            app.onCommand(CMD_PAWPRINTS);
            int prints = 0;
            bool below = true;
            for (int i = 0; i < 240; ++i) {
                step(i % 120 < 60 ? 9 : -9);
                for (auto& s : app.paws) { prints += s.active; below &= s.win.visible(); }
                if (i % 20 != 19) continue;
                ::Window rootRet = 0, parent = 0, *kids = nullptr;
                unsigned n = 0;
                XQueryTree(app.x.dpy, app.x.root, &rootRet, &parent, &kids, &n); // bottom to top
                auto at = [&](::Window w) { return std::find(kids, kids + n, w) - kids; };
                for (auto& s : app.paws) below &= at(s.win.window()) < at(app.catWin.window());
                if (kids) XFree(kids);
            }
            // A quick flick makes the cat dash. Keep the pointer moving so that the dash never ends.
            app.ptr.x = app.mon.rect.left + 200;
            app.ptr.y = app.mon.rect.top + 400;
            rest(200);
            for (int i = 0; i < 6; ++i) step(70);
            int during = 0, shared = 0;
            size_t slot = app.pawNext;
            for (int i = 0; i < 500; ++i) {
                double a = i * 0.02;
                app.ptr.y = app.mon.rect.top + 400 + 200 * std::sin(a) * app.scale;
                step(-4.0 * std::sin(a) * app.scale);
                shared += app.ctrl->update(0.0, t).footprintCount;
                during += slot != app.pawNext;
                slot = app.pawNext;
            }
            check(shared <= 3 && during >= 20, "Pawprints: come back after a dash although the pointer keeps moving");
            app.onCommand(CMD_PAWPRINTS);
            check(prints > 0 && below && app.catWin.visible() && !app.pawsReady, "Pawprints: always on screen before the cat, and below it");

            // Roaming, with a window of our own making.
            app.textHover = false;
            app.sysCursor = {};
            app.ptr = {app.mon.rect.left + 120, app.mon.rect.top + 120, 0, false};
            rest(200);
            app.onCommand(CMD_ROAM);
            app.roam = CatRoam(5);
            app.roam.start(300, 300);
            app.nextWindowsMs = 1e18;
            frame = 30.0;
            using Mood = CatRoam::Mood;
            bool moods[10] = {}, smooth = true, inside = true;
            double x0 = 1e9, x1 = -1e9, lastX = 0, lastY = 0;
            auto live = [&](double seconds, auto&& until) {
                for (int i = 0; i < seconds * 1000.0 / frame; ++i) {
                    step(0);
                    const auto& p = app.ctrl->update(0.0, t);
                    smooth &= i == 0 || app.roam.mood() == Mood::Fall || std::hypot(p.x - lastX, p.y - lastY) < 30.0;
                    lastX = p.x; lastY = p.y;
                    x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
                    inside &= p.x > -20.0 && p.x < app.viewW + 20.0 && p.y > 40.0 && p.y < app.viewH + 5.0;
                    moods[static_cast<int>(app.roam.mood())] = true;
                    if (until()) return true;
                }
                return false;
            };
            app.roamWindows = {{7, 420, 300, 1000, 640}};
            live(240, [] { return false; });
            check(app.cfg.roaming && moods[int(Mood::Stroll)] && moods[int(Mood::Climb)] && moods[int(Mood::Yarn)] && moods[int(Mood::Butterfly)] &&
                  x1 - x0 > 400.0 && smooth && inside, "Roaming: wanders, climbs and plays while the pointer rests elsewhere");

            bool up = live(600, [&] { return app.roam.mood() == Mood::Perch && !app.acts.playing(); });
            live(1.5, [] { return false; });
            double edge = std::fabs(lastY - app.roamWindows[0].top), fromX = lastX;
            for (int i = 0; i < 20; ++i) { // the user drags the window
                for (double* v : {&app.roamWindows[0].left, &app.roamWindows[0].right}) *v -= 6.0;
                for (double* v : {&app.roamWindows[0].top, &app.roamWindows[0].bottom}) *v += 2.0;
                step(0);
            }
            live(1.0, [] { return false; });
            bool rides = app.roam.mood() == Mood::Perch && std::fabs(lastX - (fromX - 120.0)) < 12.0 && std::fabs(lastY - 340.0) < 6.0;
            app.roamWindows.clear();
            double high = lastY;
            live(2.5, [] { return false; });
            check(up && edge < 6.0 && rides && moods[int(Mood::Fall)] && lastY > high + 100.0 && app.roam.mood() == Mood::Rest,
                  "Roaming: sits on a window, rides along when it is dragged, drops when it closes");

            auto point = [&](double dx, double dy) { app.ptr.x = app.mon.rect.left + (lastX + dx) * app.scale; app.ptr.y = app.mon.rect.top + (lastY + dy) * app.scale; };
            live(2.0, [] { return false; });
            app.endMouseGame();
            point(300, -200);
            app.ptr.buttons = Button1Mask;
            app.onButton(1, true, t);
            bool ignored = !app.roam.following() && !app.hasOrigin;
            app.ptr.buttons = 0;
            app.onButton(1, false, t);
            point(0, -25);
            app.ptr.buttons = Button1Mask;
            app.onButton(1, true, t);
            app.ptr.buttons = 0;
            bool joined = app.roam.following();
            app.onButton(1, false, t);
            for (int i = 0; i < 60; ++i) step(4);
            live(1.0, [] { return false; });
            joined &= std::hypot(app.dipX(app.ptr.x) - lastX, app.dipY(app.ptr.y) - lastY) < 90.0;
            bool left = live(60, [&] { return !app.roam.following(); });
            check(ignored && joined && left, "Roaming: a click on the cat brings it to the pointer for a while, others do not");

            point(0, -25);
            app.textHover = true;
            bool stepsAside = false;
            for (int i = 0; i < 400 && !stepsAside; ++i) {
                app.sysCursor.isText = true;
                step(i % 2 ? 0.5 : -0.5);
                live(0.0, [] { return false; });
                const auto& p = app.ctrl->update(0.0, t);
                stepsAside = std::hypot(app.dipX(app.ptr.x) - p.x, app.dipY(app.ptr.y) - p.y) > 150.0;
            }
            app.sysCursor = {};
            check(stepsAside && !app.roam.following(), "Roaming: steps aside when it sits on what the user reads");
            app.onCommand(CMD_COME_HERE);
            live(5.0, [] { return false; });
            const auto& here = app.ctrl->update(0.0, t);
            bool called = app.roam.following() && std::hypot(app.dipX(app.ptr.x) - here.x, app.dipY(app.ptr.y) - here.y) < 90.0;
            app.onCommand(CMD_ROAM);
            frame = 16.0;
            rest(200);
            const auto& back2 = app.ctrl->update(0.0, t);
            check(called && !app.cfg.roaming && !app.roamOn && app.withPointer() && !app.flyWin.visible() &&
                  std::hypot(app.dipX(app.ptr.x) - back2.x, app.dipY(app.ptr.y) - back2.y) < 90.0, "Roaming: comes when called, follows again when switched off");
            app.cfg.cursorStyle = static_cast<cat::CursorStyle>(kMouseCursorStyle);
            app.bus.menuProvider = [&app] { return app.buildMenu(); };
            auto fishEnabled = [&app] { const MenuItem* m = app.bus.menuEntry(CMD_ACT + static_cast<int>(Act::Fish)); return m && m->enabled; };
            app.onCommand(CMD_TOGGLE);
            bool greyed = !fishEnabled();
            app.onCommand(CMD_TOGGLE);
            bool back = fishEnabled();
            app.autoPaused = true;
            app.syncActiveState();
            greyed &= !fishEnabled();
            app.autoPaused = false;
            app.syncActiveState();
            check(greyed && back && fishEnabled(), "Menu: play entries are off while paused and back on afterwards");
            app.shutdown();
            check(!app.cursorHidden, "Native cursor restored on shutdown");
        }
    }
    std::printf("RESULT: %s (fails=%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}

int bench(int seconds) {
    App app;
    if (!app.init()) {
        std::fprintf(stderr, "catcursor: cannot open X display\n");
        return 1;
    }
    app.cfg.cursorStyle = cat::CursorStyle::SystemNative; // never hide the user's pointer for a benchmark
    std::vector<double> ms;
    double start = nowMs(), sim = start, ang = 0.0;
    while (nowMs() < start + seconds * 1000.0) {
        double t0 = nowMs();
        ang += 0.08;
        sim += 8.33;
        app.ptr = {app.mon.rect.left + (400.0 + std::cos(ang) * 220.0) * app.scale,
                   app.mon.rect.top + (300.0 + std::sin(ang) * 140.0) * app.scale, 0, false};
        app.pollPointer(sim);
        app.renderFrame(sim);
        XSync(app.x.dpy, False);
        ms.push_back(nowMs() - t0);
    }
    app.shutdown();
    std::sort(ms.begin(), ms.end());
    double sum = 0.0;
    for (double v : ms) sum += v;
    std::printf("Bench %ds @ %.2fx: frames=%zu avg=%.2fms p50=%.2fms p99=%.2fms | private memory=%.1f MB\n", seconds,
                app.scale, ms.size(), sum / double(ms.size()), ms[ms.size() / 2], ms[ms.size() * 99 / 100], residentMb());
    return 0;
}

std::string lockPath() {
    std::string dir = envStr("XDG_RUNTIME_DIR");
    if (dir.empty()) dir = "/tmp";
    return dir + "/catcursor-" + std::to_string(getuid()) + ".lock";
}

// Signals the running instance (the lock file holds its pid).
int signalRunning(int sig) {
    int fd = ::open(lockPath().c_str(), O_RDWR | O_CLOEXEC);
    char buf[32] = {};
    bool running = fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0 && read(fd, buf, sizeof(buf) - 1) > 0;
    if (fd >= 0) ::close(fd);
    pid_t pid = running ? static_cast<pid_t>(std::atoi(buf)) : 0;
    if (pid <= 1 || kill(pid, sig) != 0) {
        std::fprintf(stderr, "catcursor: not running\n");
        return 1;
    }
    return 0;
}

int usage() {
    std::printf("CatCursor v%s - native desktop cat cursor\n\n"
                "  catcursor                      start (tray icon in the top bar)\n"
                "  catcursor --toggle             pause / resume the running cat\n"
                "  catcursor --quit               quit the running cat and restore the cursor\n"
                "  catcursor --update             download and install the latest release\n"
                "  catcursor --self-test          run automated checks\n"
                "  catcursor --bench [seconds]    measure frame time and memory\n"
                "  catcursor --render-samples DIR export pose images\n"
                "  catcursor --render-icon FILE [SIZE]\n"
                "  catcursor --version\n\n"
                "Environment: CATCURSOR_SCALE=1.5 overrides the detected display scale.\n"
                "             CATCURSOR_DEBUG=1 prints every system cursor and what it was recognised as.\n", cat::kAppVersion);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    std::string cmd = argc > 1 ? argv[1] : "";
    std::string arg = argc > 2 ? argv[2] : "";
    if (cmd == "--help" || cmd == "-h") return usage();
    if (cmd == "--version") { std::printf("%s\n", cat::kAppVersion); return 0; }
    if (cmd == "--self-test") return selfTest();
    if (cmd == "--bench") return bench(std::clamp(arg.empty() ? 4 : std::atoi(arg.c_str()), 1, 60));
    if (cmd == "--render-samples" && !arg.empty()) return renderSamples(arg);
    if (cmd == "--render-icon" && !arg.empty()) return renderIcon(arg, argc > 3 ? std::clamp(std::atoi(argv[3]), 16, 1024) : 256);
    if (cmd == "--update") return static_cast<int>(Updater(selfExe()).run());
    if (cmd == "--toggle") return signalRunning(SIGUSR1);
    if (cmd == "--quit" || cmd == "--restore") return signalRunning(SIGTERM);
    if (!cmd.empty()) { usage(); return 2; }

    int lock = ::open(lockPath().c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        std::fprintf(stderr, "catcursor: already running\n");
        return 2;
    }
    std::string pid = std::to_string(getpid()) + "\n";
    if (ftruncate(lock, 0) != 0 || write(lock, pid.c_str(), pid.size()) < 0) return 1;

    App app;
    app.cfg.load(App::prefsPath());
    if (!app.init()) {
        std::fprintf(stderr, "catcursor: cannot open an X11 / XWayland display with a 32-bit visual\n");
        return 1;
    }
    int rc = app.run();
    if (app.restart) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        signal(SIGPIPE, SIG_DFL);
        setenv("CATCURSOR_UPDATED_FROM", cat::kAppVersion, 1);
        std::string exe = selfExe();
        execl(exe.c_str(), exe.c_str(), static_cast<char*>(nullptr)); // the lock file closes with this program
        std::perror("catcursor: restart");
        return 1;
    }
    return rc;
}
