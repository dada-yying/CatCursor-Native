#pragma once

// Session-bus layer (sd-bus only, no GTK / Qt / libappindicator):
//  - StatusNotifierItem tray icon + com.canonical.dbusmenu menu
//  - client for the GNOME Shell bridge extension used in Wayland sessions
//  - desktop notifications

#include "../src/canvas2d.h"

#include <systemd/sd-bus.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace catlinux {

struct MenuItem {
    int id = 0;               // command id; submenus and separators get structural ids
    std::string label;        // empty = separator
    bool enabled = true;
    int check = -1;           // -1 = plain, 0 / 1 = toggle state
    bool radio = false;
    std::vector<MenuItem> children;
};

struct BridgeState {
    double x = 0, y = 0;
    uint32_t buttons = 0;
    double stageW = 0, stageH = 0, scale = 1;
    bool fullscreen = false, shellUi = false;
};

// Outline of a window in the shell's coordinates
struct BridgeWindow {
    uint32_t id = 0;
    int x = 0, y = 0, w = 0, h = 0;
};

inline constexpr const char* kBridgeUuid = "catcursor@nemo-tutu.github.io";

class SessionBus {
public:
    std::function<MenuItem()> menuProvider;            // root item, built on demand
    std::function<void(int)> onCommand;
    std::function<void()> onActivate;                  // double click on the tray icon
    std::function<void(const BridgeState&)> onBridgeState;
    // Cursor outline: width, height, hotspot x / y, alpha bytes (0 x 0 when there is no cursor)
    std::function<void(int, int, int, int, const uint8_t*)> onBridgeCursor;
    std::function<void(int)> onBridgeSelection;        // 0 = clipboard, 1 = drag & drop started
    std::function<void(bool)> onBridgeAvailable;
    std::function<void(std::vector<BridgeWindow>)> onBridgeWindows; // bottom to top

    ~SessionBus() { close(); }

    bool open() {
        if (sd_bus_open_user(&bus_) < 0) {
            bus_ = nullptr;
            return false;
        }
        return true;
    }

    void close() {
        if (!bus_) return;
        sd_bus_flush(bus_);
        sd_bus_close(bus_);
        sd_bus_unref(bus_);
        bus_ = nullptr;
    }

    bool ok() const { return bus_ != nullptr; }
    int fd() const { return bus_ ? sd_bus_get_fd(bus_) : -1; }
    short events() const {
        int e = bus_ ? sd_bus_get_events(bus_) : 0;
        return static_cast<short>(e < 0 ? 0 : e);
    }

    void dispatch() {
        if (!bus_) return;
        for (;;) {
            int r = sd_bus_process(bus_, nullptr);
            if (r == 0) break;
            if (r < 0) { // session bus went away: keep the cat alive without tray
                sd_bus_unref(bus_);
                bus_ = nullptr;
                break;
            }
        }
    }

    // ---- Tray ----

    void startTray() {
        if (!bus_) return;
        static const sd_bus_vtable item[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_PROPERTY("Category", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Id", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Title", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Status", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("WindowId", "i", propZero, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("IconName", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("IconPixmap", "a(iiay)", propIcon, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("ToolTip", "(sa(iiay)ss)", propToolTip, 0, 0),
            SD_BUS_PROPERTY("ItemIsMenu", "b", propFalse, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Menu", "o", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_METHOD("Activate", "ii", "", methodActivate, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("SecondaryActivate", "ii", "", methodActivate, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("ContextMenu", "ii", "", methodNop, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("Scroll", "is", "", methodNop, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_SIGNAL("NewToolTip", "", 0),
            SD_BUS_SIGNAL("NewIcon", "", 0),
            SD_BUS_SIGNAL("NewStatus", "s", 0),
            SD_BUS_VTABLE_END};
        static const sd_bus_vtable menu[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_PROPERTY("Version", "u", propVersion, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("TextDirection", "s", propStr, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Status", "s", propMenuStatus, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("IconThemePath", "as", propEmptyArray, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", methodGetLayout, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("GetGroupProperties", "aias", "a(ia{sv})", methodGetGroup, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("GetProperty", "is", "v", methodGetProperty, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("Event", "isvu", "", methodEvent, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("EventGroup", "a(isvu)", "ai", methodEventGroup, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("AboutToShow", "i", "b", methodAboutToShow, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("AboutToShowGroup", "ai", "aiai", methodAboutToShowGroup, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_SIGNAL("ItemsPropertiesUpdated", "a(ia{sv})a(ias)", 0),
            SD_BUS_SIGNAL("LayoutUpdated", "ui", 0),
            SD_BUS_SIGNAL("ItemActivationRequested", "iu", 0),
            SD_BUS_VTABLE_END};
        rebuildMenu();
        sd_bus_add_object_vtable(bus_, nullptr, kItemPath, kItemIface, item, this);
        sd_bus_add_object_vtable(bus_, nullptr, kMenuPath, kMenuIface, menu, this);
        // The tray host may start after us (autostart) or restart: register whenever it shows up.
        sd_bus_match_signal_async(bus_, nullptr, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                  "org.freedesktop.DBus", "NameOwnerChanged", onNameOwnerChanged, nullptr, this);
        registerItem();
    }

    void setToolTip(const std::string& tip) {
        if (tip == tip_) return;
        tip_ = tip;
        if (bus_) sd_bus_emit_signal(bus_, kItemPath, kItemIface, "NewToolTip", "");
    }

    // The entry as the tray last got it, or nullptr
    const MenuItem* menuEntry(int id) const { return find(root_, id); }

    // Tell the host that check marks / labels changed.
    void menuChanged() {
        rebuildMenu();
        if (!bus_ || !menuProvider) return;
        sd_bus_emit_signal(bus_, kMenuPath, kMenuIface, "LayoutUpdated", "ui", ++revision_, 0);
    }

    // ---- GNOME Shell bridge ----

    void startBridge() {
        if (!bus_) return;
        sd_bus_match_signal_async(bus_, nullptr, "org.gnome.Shell", kBridgePath, kBridgeIface, nullptr,
                                  onBridgeSignal, nullptr, this);
    }

    // mode: 0 = off, 1 = only watch fullscreen, 2 = follow pointer. The reply tells us whether the bridge exists.
    void setBridgeMode(uint32_t mode, bool hideCursor) {
        if (!bus_) return;
        sd_bus_call_method_async(bus_, nullptr, "org.gnome.Shell", kBridgePath, kBridgeIface, "SetMode",
                                 onBridgeReply, this, "ub", mode, static_cast<int>(hideCursor));
    }

    // Older bridges do not know this call: then there are simply no windows.
    void watchBridgeWindows(bool on) {
        if (!bus_) return;
        sd_bus_call_method_async(bus_, nullptr, "org.gnome.Shell", kBridgePath, kBridgeIface, "WatchWindows",
                                 nullptr, nullptr, "b", static_cast<int>(on));
    }

    // Synchronous on purpose: runs once at startup. Returns false when gnome-shell does not know the extension yet.
    bool enableBridgeExtension() {
        if (!bus_) return false;
        sd_bus_error err = SD_BUS_ERROR_NULL;
        sd_bus_message* m = nullptr;
        int okFlag = 0;
        int r = sd_bus_call_method(bus_, "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell.Extensions",
                                   "EnableExtension", &err, &m, "s", kBridgeUuid);
        if (r >= 0) sd_bus_message_read(m, "b", &okFlag);
        sd_bus_message_unref(m);
        sd_bus_error_free(&err);
        return r >= 0 && okFlag;
    }

    // The files of the extension may be newer than what GNOME Shell loaded at login: have it look again.
    void refreshBridge() {
        if (!bus_) return;
        sd_bus_call_method_async(bus_, nullptr, "org.gnome.Shell", "/io/github/nemotutu/CatCursor/Loader",
                                 "io.github.nemotutu.CatCursor.Loader", "Refresh", nullptr, nullptr, "");
    }

    void notify(const std::string& title, const std::string& body) {
        if (!bus_) return;
        sd_bus_call_method_async(bus_, nullptr, "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                 "org.freedesktop.Notifications", "Notify", nullptr, nullptr, "susssasa{sv}i",
                                 "CatCursor", 0u, "catcursor", title.c_str(), body.c_str(), 0, 0, 8000);
    }

    // White cat head with a soft dark rim: readable on both dark and light panels.
    static void drawTrayIcon(cat::Canvas2D& c, int size) {
        c.resize(size, size, nullptr);
        c.clear();
        double s = size / 18.0;
        c.save();
        c.scale(s, s);
        auto silhouette = [&](double grow) {
            c.beginPath();
            c.moveTo(3.2 - grow, 8.6); c.lineTo(2.4 - grow, 2.2 - grow); c.lineTo(7.4 + grow, 5.2 - grow);
            c.closePath(); c.fill();
            c.beginPath();
            c.moveTo(14.8 + grow, 8.6); c.lineTo(15.6 + grow, 2.2 - grow); c.lineTo(10.6 - grow, 5.2 - grow);
            c.closePath(); c.fill();
            c.beginPath();
            c.ellipse(9.0, 10.6, 6.7 + grow, 5.4 + grow, 0.0, 0.0, cat::TAU);
            c.fill();
        };
        c.setFillStyle(cat::RGBA{30, 30, 34, 120});
        silhouette(0.6);
        c.setFillStyle(cat::RGBA{246, 246, 243, 255});
        silhouette(0.0);
        c.setFillStyle(cat::RGBA{30, 30, 34, 255});
        for (double ex : {6.4, 11.6}) {
            c.beginPath();
            c.ellipse(ex, 10.4, 1.1, 1.35, 0.0, 0.0, cat::TAU);
            c.fill();
        }
        c.restore();
    }

private:
    static constexpr const char* kItemPath = "/StatusNotifierItem";
    static constexpr const char* kItemIface = "org.kde.StatusNotifierItem";
    static constexpr const char* kMenuPath = "/MenuBar";
    static constexpr const char* kMenuIface = "com.canonical.dbusmenu";
    static constexpr const char* kWatcher = "org.kde.StatusNotifierWatcher";
    static constexpr const char* kBridgePath = "/io/github/nemotutu/CatCursor/Shell";
    static constexpr const char* kBridgeIface = "io.github.nemotutu.CatCursor.Shell";

    static SessionBus* self(void* u) { return static_cast<SessionBus*>(u); }

    void registerItem() {
        sd_bus_call_method_async(bus_, nullptr, kWatcher, "/StatusNotifierWatcher", kWatcher,
                                 "RegisterStatusNotifierItem", nullptr, nullptr, "s", kItemPath);
    }

    void rebuildMenu() {
        if (!menuProvider) return;
        root_ = menuProvider();
        root_.id = 0;
        int next = 1; // command ids start at 1000, structural ids stay below
        assignIds(root_, next);
    }

    static void assignIds(MenuItem& parent, int& next) {
        for (auto& c : parent.children) {
            if (c.id == 0) c.id = next++;
            assignIds(c, next);
        }
    }

    static const MenuItem* find(const MenuItem& it, int id) {
        if (it.id == id) return &it;
        for (const auto& c : it.children) if (const MenuItem* r = find(c, id)) return r;
        return nullptr;
    }

    static int appendProps(sd_bus_message* m, const MenuItem& it) {
        int r = sd_bus_message_open_container(m, 'a', "{sv}");
        if (it.id != 0 && it.label.empty()) {
            r = sd_bus_message_append(m, "{sv}", "type", "s", "separator");
        } else if (it.id != 0) {
            std::string esc; // '_' marks mnemonics in dbusmenu labels
            for (char ch : it.label) { esc += ch; if (ch == '_') esc += ch; }
            r = sd_bus_message_append(m, "{sv}", "label", "s", esc.c_str());
        }
        // Always sent, although "true" is the default: the GNOME tray keeps the old value of whatever is left out.
        if (it.id != 0) r = sd_bus_message_append(m, "{sv}", "enabled", "b", int(it.enabled));
        if (it.check >= 0) {
            r = sd_bus_message_append(m, "{sv}", "toggle-type", "s", it.radio ? "radio" : "checkmark");
            r = sd_bus_message_append(m, "{sv}", "toggle-state", "i", it.check);
        }
        if (!it.children.empty()) r = sd_bus_message_append(m, "{sv}", "children-display", "s", "submenu");
        if (r < 0) return r;
        return sd_bus_message_close_container(m);
    }

    static int appendLayout(sd_bus_message* m, const MenuItem& it, int depth) {
        sd_bus_message_open_container(m, 'r', "ia{sv}av");
        sd_bus_message_append(m, "i", it.id);
        appendProps(m, it);
        sd_bus_message_open_container(m, 'a', "v");
        if (depth != 0) {
            for (const auto& c : it.children) {
                sd_bus_message_open_container(m, 'v', "(ia{sv}av)");
                appendLayout(m, c, depth < 0 ? -1 : depth - 1);
                sd_bus_message_close_container(m);
            }
        }
        sd_bus_message_close_container(m);
        return sd_bus_message_close_container(m);
    }

    // ---- StatusNotifierItem ----

    static int propStr(sd_bus*, const char*, const char*, const char* prop, sd_bus_message* reply, void*, sd_bus_error*) {
        struct KV { const char* k; const char* v; };
        static constexpr KV vals[] = {{"Category", "ApplicationStatus"}, {"Id", "catcursor"}, {"Title", "CatCursor"},
                                      {"Status", "Active"}, {"IconName", ""}, {"TextDirection", "ltr"}};
        if (std::strcmp(prop, "Menu") == 0) return sd_bus_message_append(reply, "o", kMenuPath);
        for (const auto& kv : vals) if (std::strcmp(prop, kv.k) == 0) return sd_bus_message_append(reply, "s", kv.v);
        return sd_bus_message_append(reply, "s", "");
    }
    static int propMenuStatus(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        return sd_bus_message_append(r, "s", "normal");
    }
    static int propZero(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        return sd_bus_message_append(r, "i", 0);
    }
    static int propFalse(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        return sd_bus_message_append(r, "b", 0);
    }
    static int propVersion(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        return sd_bus_message_append(r, "u", 3u);
    }
    static int propEmptyArray(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        return sd_bus_message_append(r, "as", 0);
    }

    static int propIcon(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void*, sd_bus_error*) {
        sd_bus_message_open_container(r, 'a', "(iiay)");
        for (int size : {24, 48}) {
            cat::Canvas2D c;
            drawTrayIcon(c, size);
            std::vector<uint8_t> argb; // straight alpha, network byte order
            for (int i = 0; i < size * size; ++i) {
                uint32_t p = c.pixels()[i], a = p >> 24;
                argb.push_back(static_cast<uint8_t>(a));
                for (int sh : {16, 8, 0}) {
                    uint32_t v = (p >> sh) & 255u;
                    argb.push_back(static_cast<uint8_t>(a ? std::min(255u, v * 255u / a) : 0u));
                }
            }
            sd_bus_message_open_container(r, 'r', "iiay");
            sd_bus_message_append(r, "ii", size, size);
            sd_bus_message_append_array(r, 'y', argb.data(), argb.size());
            sd_bus_message_close_container(r);
        }
        return sd_bus_message_close_container(r);
    }

    static int propToolTip(sd_bus*, const char*, const char*, const char*, sd_bus_message* r, void* u, sd_bus_error*) {
        return sd_bus_message_append(r, "(sa(iiay)ss)", "", 0, self(u)->tip_.c_str(), "");
    }

    static int methodActivate(sd_bus_message* m, void* u, sd_bus_error*) {
        int r = sd_bus_reply_method_return(m, "");
        if (self(u)->onActivate) self(u)->onActivate();
        return r;
    }
    static int methodNop(sd_bus_message* m, void*, sd_bus_error*) { return sd_bus_reply_method_return(m, ""); }

    static int onNameOwnerChanged(sd_bus_message* m, void* u, sd_bus_error*) {
        const char *name = nullptr, *oldOwner = nullptr, *newOwner = nullptr;
        if (sd_bus_message_read(m, "sss", &name, &oldOwner, &newOwner) < 0) return 0;
        if (std::strcmp(name, kWatcher) == 0 && *newOwner) self(u)->registerItem();
        if (std::strcmp(name, "org.gnome.Shell") == 0 && !*newOwner && self(u)->onBridgeAvailable) {
            self(u)->onBridgeAvailable(false);
        }
        return 0;
    }

    // ---- dbusmenu ----

    static int methodGetLayout(sd_bus_message* m, void* u, sd_bus_error* e) {
        int parent = 0, depth = -1;
        int r = sd_bus_message_read(m, "ii", &parent, &depth);
        if (r < 0) return r;
        const MenuItem* it = find(self(u)->root_, parent);
        if (!it) return sd_bus_error_set(e, SD_BUS_ERROR_INVALID_ARGS, "unknown menu id");
        sd_bus_message* reply = nullptr;
        r = sd_bus_message_new_method_return(m, &reply);
        if (r < 0) return r;
        sd_bus_message_append(reply, "u", self(u)->revision_);
        appendLayout(reply, *it, depth);
        r = sd_bus_send(nullptr, reply, nullptr);
        sd_bus_message_unref(reply);
        return r;
    }

    static int methodGetGroup(sd_bus_message* m, void* u, sd_bus_error*) {
        std::vector<int> ids;
        int id = 0, r = sd_bus_message_enter_container(m, 'a', "i");
        while (r >= 0 && (r = sd_bus_message_read(m, "i", &id)) > 0) ids.push_back(id);
        if (r < 0) return r;
        if (ids.empty()) collectIds(self(u)->root_, ids);
        sd_bus_message* reply = nullptr;
        r = sd_bus_message_new_method_return(m, &reply);
        if (r < 0) return r;
        sd_bus_message_open_container(reply, 'a', "(ia{sv})");
        for (int want : ids) {
            const MenuItem* it = find(self(u)->root_, want);
            if (!it) continue;
            sd_bus_message_open_container(reply, 'r', "ia{sv}");
            sd_bus_message_append(reply, "i", want);
            appendProps(reply, *it);
            sd_bus_message_close_container(reply);
        }
        sd_bus_message_close_container(reply);
        r = sd_bus_send(nullptr, reply, nullptr);
        sd_bus_message_unref(reply);
        return r;
    }

    static void collectIds(const MenuItem& it, std::vector<int>& out) {
        out.push_back(it.id);
        for (const auto& c : it.children) collectIds(c, out);
    }

    static int methodGetProperty(sd_bus_message* m, void* u, sd_bus_error* e) {
        int id = 0;
        const char* name = nullptr;
        int r = sd_bus_message_read(m, "is", &id, &name);
        if (r < 0) return r;
        const MenuItem* it = find(self(u)->root_, id);
        if (it && std::strcmp(name, "label") == 0) return sd_bus_reply_method_return(m, "v", "s", it->label.c_str());
        if (it && std::strcmp(name, "enabled") == 0) return sd_bus_reply_method_return(m, "v", "b", int(it->enabled));
        if (it && std::strcmp(name, "toggle-state") == 0) return sd_bus_reply_method_return(m, "v", "i", it->check);
        return sd_bus_error_set(e, SD_BUS_ERROR_INVALID_ARGS, "unknown menu property");
    }

    void menuEvent(int id, const char* kind) {
        if (std::strcmp(kind, "clicked") == 0 && id >= 1000 && onCommand) onCommand(id);
    }

    static int methodEvent(sd_bus_message* m, void* u, sd_bus_error*) {
        int id = 0;
        const char* kind = nullptr;
        int r = sd_bus_message_read(m, "is", &id, &kind);
        if (r < 0) return r;
        std::string k = kind;
        r = sd_bus_reply_method_return(m, "");
        self(u)->menuEvent(id, k.c_str());
        return r;
    }

    static int methodEventGroup(sd_bus_message* m, void* u, sd_bus_error*) {
        std::vector<std::pair<int, std::string>> evs;
        int r = sd_bus_message_enter_container(m, 'a', "(isvu)");
        while (r >= 0 && (r = sd_bus_message_enter_container(m, 'r', "isvu")) > 0) {
            int id = 0;
            const char* kind = nullptr;
            if ((r = sd_bus_message_read(m, "is", &id, &kind)) < 0) break;
            evs.emplace_back(id, kind);
            sd_bus_message_skip(m, "vu");
            r = sd_bus_message_exit_container(m);
        }
        if (r < 0) return r;
        r = sd_bus_reply_method_return(m, "ai", 0);
        for (const auto& ev : evs) self(u)->menuEvent(ev.first, ev.second.c_str());
        return r;
    }

    static int methodAboutToShow(sd_bus_message* m, void* u, sd_bus_error*) {
        int id = 0;
        sd_bus_message_read(m, "i", &id);
        bool refresh = id == 0;
        if (refresh) { // refresh the live fps line
            self(u)->rebuildMenu();
            ++self(u)->revision_;
        }
        return sd_bus_reply_method_return(m, "b", int(refresh));
    }
    static int methodAboutToShowGroup(sd_bus_message* m, void*, sd_bus_error*) {
        return sd_bus_reply_method_return(m, "aiai", 0, 0);
    }

    // ---- Bridge ----

    static int onBridgeReply(sd_bus_message* m, void* u, sd_bus_error*) {
        if (self(u)->onBridgeAvailable) self(u)->onBridgeAvailable(!sd_bus_message_is_method_error(m, nullptr));
        return 0;
    }

    static int onBridgeSignal(sd_bus_message* m, void* u, sd_bus_error*) {
        SessionBus* s = self(u);
        const char* member = sd_bus_message_get_member(m);
        if (!member) return 0;
        if (std::strcmp(member, "State") == 0) {
            BridgeState st;
            int fs = 0, ui = 0;
            if (sd_bus_message_read(m, "ddudddbb", &st.x, &st.y, &st.buttons, &st.stageW, &st.stageH, &st.scale,
                                    &fs, &ui) >= 0 && s->onBridgeState) {
                st.fullscreen = fs != 0;
                st.shellUi = ui != 0;
                s->onBridgeState(st);
            }
        } else if (std::strcmp(member, "Cursor") == 0) {
            uint32_t w = 0, h = 0;
            int32_t hx = 0, hy = 0;
            const void* alpha = nullptr;
            size_t n = 0;
            if (sd_bus_message_read(m, "uuii", &w, &h, &hx, &hy) >= 0 &&
                sd_bus_message_read_array(m, 'y', &alpha, &n) >= 0 && w <= 256 && h <= 256 && n == size_t(w) * h &&
                s->onBridgeCursor) {
                s->onBridgeCursor(int(w), int(h), hx, hy, static_cast<const uint8_t*>(alpha));
            }
        } else if (std::strcmp(member, "Selection") == 0) {
            uint32_t kind = 0;
            if (sd_bus_message_read(m, "u", &kind) >= 0 && s->onBridgeSelection) {
                s->onBridgeSelection(static_cast<int>(kind));
            }
        } else if (std::strcmp(member, "Windows") == 0) {
            std::vector<BridgeWindow> list;
            BridgeWindow w;
            if (sd_bus_message_enter_container(m, 'a', "(uiiii)") < 0) return 0;
            while (list.size() < 256 && sd_bus_message_read(m, "(uiiii)", &w.id, &w.x, &w.y, &w.w, &w.h) > 0) list.push_back(w);
            if (s->onBridgeWindows) s->onBridgeWindows(std::move(list));
        } else if (std::strcmp(member, "Ready") == 0) {
            if (s->onBridgeAvailable) s->onBridgeAvailable(true);
        } else if (std::strcmp(member, "Gone") == 0) {
            if (s->onBridgeAvailable) s->onBridgeAvailable(false);
        }
        return 0;
    }

    sd_bus* bus_ = nullptr;
    MenuItem root_;
    uint32_t revision_ = 1;
    std::string tip_ = "CatCursor";
};

} // namespace catlinux
