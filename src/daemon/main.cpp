// huipadd -- the keypad daemon. M1 (s002) READ, M2 (s003) ACT.
//
// Finds the KD100 by name (never by node number), reads every hidraw
// interface it has plus the kernel's evdev Dial node, decodes keys and dial
// through model/Kd100, looks each one up in the keymap (model/Keymap: the
// System profile, overridden per app), and acts: keystrokes and wheel through
// a uinput virtual device, commands through sh -c. The kernel's own Pad and
// Dial nodes are grabbed so keys 1-9 and the dial don't also fire on their own.
//
//   huipadd                 run; Ctrl+C to stop
//   huipadd -v              also log every raw report / evdev event (trace)
//
// Keys and dial both act from hidraw; the evdev Pad and Dial nodes are opened
// only to grab them.
//   huipadd --list          print what discovery finds, then exit
//   huipadd --dry-run       decide and log actions, send nothing, grab nothing
//   huipadd --app ID        act as if app ID had focus (overrides the focus file)
//   huipadd --listen        grab and log, send nothing (s008: for probe runs)
//   --sysfs DIR --dev DIR   look somewhere other than /sys and /dev (testing)
//
// Files:
//   $XDG_CONFIG_HOME/huipad/keymap.json   the keymap; written with the starter
//                                         profiles if missing (also when deleted
//                                         while running); reloaded on save
//   $XDG_RUNTIME_DIR/huipad/focus         the focused app's ids, one per line,
//                                         best first; written by the Huipad
//                                         Shell extension on every focus change
//                                         -- or by hand to test
//   $XDG_RUNTIME_DIR/huipad/hint          written when a key switches profile
//                                         by hand (s007): the profile's name,
//                                         then a counter; the extension shows
//                                         it on screen
//   (s011: while Huipad itself has focus, keys only reach the press file --
//    the app selects them to edit -- except a profile switch)
//   $XDG_RUNTIME_DIR/huipad/press         every key press / dial step (s011):
//                                         the control, then a counter; the app
//                                         lights it on the drawn pad (also
//                                         with --listen and --dry-run)
//   $XDG_RUNTIME_DIR/huipad/request       the top-bar menu asks for a switch
//                                         (s015): next / auto / a name, then
//                                         a counter
//   $XDG_RUNTIME_DIR/huipad/active        the profile in charge now, then
//                                         "pinned" or "auto" (s007), then all
//                                         profile names (s015); the app
//                                         marks it and follows a hand switch
//
// Unplug and replug is handled: a vanished node closes everything and the
// daemon goes back to looking every 2 s.

#ifndef HUIPAD_VERSION
#define HUIPAD_VERSION "dev"
#endif
#ifndef HUIPAD_SESSION
#define HUIPAD_SESSION "dev"
#endif
#include "Log.hpp"
#include "model/Kd100.hpp"
#include "model/Keymap.hpp"

#include <linux/input.h>
#include <linux/uinput.h>

#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace kd = huipad::model::kd100;
namespace km = huipad::model::keymap;
namespace hlog = huipad::log;
namespace fs = std::filesystem;

namespace {

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

struct Options {
    std::string sysfs = "/sys", dev = "/dev";
    bool verbose = false, list_only = false, dry_run = false;
    bool listen = false;   // --listen (s008): log what each key would do, send nothing, but grab
    std::string app;   // --app: fixed context
};
Options g_opt;
// s008: --listen. Scott's probe runs press every key in turn; with System's
// bindings that means Super, workspace switches, screenshots, Ctrl+C in the
// terminal running huipadd, screen recording... The keys are still grabbed
// and logged, but nothing is sent. (The dongle's reports turned out to be
// the same as the cable's, so it acts like the cable otherwise.)
bool g_listen_only = false;

std::shared_ptr<spdlog::logger> L() { return hlog::get(hlog::Area::Device); }

// ── Paths ───────────────────────────────────────────────────────────────────
fs::path config_dir() {
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return fs::path(x) / "huipad";
    const char* home = std::getenv("HOME");
    return fs::path(home ? home : ".") / ".config" / "huipad";
}
fs::path runtime_dir() {
    if (const char* x = std::getenv("XDG_RUNTIME_DIR"); x && *x) return fs::path(x) / "huipad";
    return fs::temp_directory_path() / ("huipad-" + std::to_string(getuid()));
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// ── uinput: the virtual keyboard + wheel everything is sent through ────────
class Output {
public:
    bool open() {
        fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd_ < 0) {
            L()->error("cannot open /dev/uinput ({}) -- keys will be logged, not sent. "
                       "Re-run: sudo ./install-udev.sh, then log out and in.", std::strerror(errno));
            return false;
        }
        bool ok = ioctl(fd_, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(fd_, UI_SET_EVBIT, EV_REL) == 0 &&
                  ioctl(fd_, UI_SET_EVBIT, EV_SYN) == 0 && ioctl(fd_, UI_SET_RELBIT, REL_WHEEL) == 0 &&
                  ioctl(fd_, UI_SET_RELBIT, REL_WHEEL_HI_RES) == 0;
        for (int code : km::all_key_codes()) ok = ok && ioctl(fd_, UI_SET_KEYBIT, code) == 0;
        uinput_setup us{};
        us.id.bustype = BUS_VIRTUAL;
        us.id.vendor = kd::kVendor;
        us.id.product = 0x0001;
        std::strncpy(us.name, "huipad virtual keypad", UINPUT_MAX_NAME_SIZE - 1);
        ok = ok && ioctl(fd_, UI_DEV_SETUP, &us) == 0 && ioctl(fd_, UI_DEV_CREATE) == 0;
        if (!ok) {
            L()->error("uinput setup failed: {} -- keys will be logged, not sent", std::strerror(errno));
            ::close(fd_);
            fd_ = -1;
            return false;
        }
        L()->info("uinput device \"huipad virtual keypad\" created");
        return true;
    }
    ~Output() {
        if (fd_ >= 0) { ioctl(fd_, UI_DEV_DESTROY); ::close(fd_); }
    }

    void keys(const std::vector<int>& codes, bool down) {
        if (down) for (int c : codes) emit(EV_KEY, c, 1);
        else for (auto it = codes.rbegin(); it != codes.rend(); ++it) emit(EV_KEY, *it, 0);
        emit(EV_SYN, SYN_REPORT, 0);
    }
    void wheel(int n) {
        emit(EV_REL, REL_WHEEL, n);
        emit(EV_REL, REL_WHEEL_HI_RES, n * 120);
        emit(EV_SYN, SYN_REPORT, 0);
    }

private:
    void emit(int type, int code, int value) {
        if (fd_ < 0) return;
        input_event e{};
        e.type = static_cast<__u16>(type);
        e.code = static_cast<__u16>(code);
        e.value = value;
        if (::write(fd_, &e, sizeof e) != static_cast<ssize_t>(sizeof e))
            L()->warn("uinput write: {}", std::strerror(errno));
    }
    int fd_ = -1;
};

// sh -c, as the user, detached (double fork: no zombies, no waiting).
void run_command(const std::string& cmd) {
    const pid_t pid = fork();
    if (pid < 0) { L()->error("fork: {}", std::strerror(errno)); return; }
    if (pid == 0) {
        setsid();
        if (fork() == 0) {
            execl("/bin/sh", "sh", "-c", cmd.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
        _exit(0);
    }
    waitpid(pid, nullptr, 0);
}

// ── The keymap and the focused app ─────────────────────────────────────────
struct Context {
    km::Keymap keymap = km::defaults();
    std::string focus;   // from the focus file

    std::string pinned;  // a profile switched to by hand (s007); "" = follow focus
    unsigned hints = 0;

    std::string app() const { return g_opt.app.empty() ? focus : g_opt.app; }

    // The profile in charge: the pinned one, else the focused app's.
    const km::Profile* current() const {
        if (!pinned.empty())
            for (const auto& p : keymap.profiles) if (p.name == pinned) return &p;
        return keymap.profile_for(app());
    }
    // Layered lookup in the profile in charge (an app profile falls back to System).
    const km::Action* resolve(std::string_view control) const { return keymap.resolve_in(current(), control); }

    // The profile in charge, for the app: "<name>\n<pinned|auto>\n", then
    // every profile's name for the top-bar menu (s015).
    std::string published;
    void publish() {
        const km::Profile* p = current();
        const std::string text = km::active_text(keymap, p ? p->name : "", !pinned.empty());   // s015: + the list
        if (text == published) return;
        published = text;
        std::error_code ec;
        const fs::path dir = runtime_dir();
        fs::create_directories(dir, ec);
        const fs::path f = dir / "active", tmp = dir / "active.tmp";
        { std::ofstream(tmp) << text; }
        fs::rename(tmp, f, ec);
    }

    // s015: the top-bar menu asks for a switch ("request": target, counter).
    // The file as last seen: one write can raise more than one event (GIO's
    // replace), and "next" must not run twice. Read once at start, unacted:
    // a request left from before isn't a new one.
    std::string last_request;
    void prime_request() { last_request = slurp(runtime_dir() / "request"); }
    void load_request() {
        const std::string text = slurp(runtime_dir() / "request");
        if (text == last_request) return;
        last_request = text;
        const std::string t = km::request_target(text);
        if (t.empty()) return;
        bool known = t == "next" || t == "auto";
        for (const auto& p : keymap.profiles) known |= p.name == t;
        if (!known) { L()->warn("top bar asked for profile \"{}\", which isn't in the keymap", t); return; }
        L()->info("top bar: switch to {}", t);
        switch_profile(t);
    }

    // Every press and dial step, for the app's live pad (s011).
    unsigned presses = 0;
    void press(std::string_view control) {
        std::error_code ec;
        const fs::path dir = runtime_dir();
        fs::create_directories(dir, ec);
        const fs::path f = dir / "press", tmp = dir / "press.tmp";
        { std::ofstream(tmp) << km::press_text(control, ++presses); }
        fs::rename(tmp, f, ec);
    }

    // A "profile" action: pin / cycle / back to Auto, and tell the screen.
    void switch_profile(const std::string& target) {
        pinned = km::next_pin(keymap, pinned, target);
        const km::Profile* p = current();
        const std::string shown = pinned.empty() ? "Auto (" + std::string(p ? p->name : "none") + ")" : pinned;
        L()->info("profile switched by hand: {}", shown);
        publish();   // before the hint: the app reads "active" when the hint comes
        std::error_code ec;
        const fs::path dir = runtime_dir();
        fs::create_directories(dir, ec);
        const fs::path f = dir / "hint", tmp = dir / "hint.tmp";
        { std::ofstream(tmp) << shown << "\n" << ++hints << "\n"; }
        fs::rename(tmp, f, ec);
    }

    void load_keymap() {
        const fs::path f = config_dir() / "keymap.json";
        std::error_code ec;
        if (!fs::exists(f, ec)) {
            fs::create_directories(f.parent_path(), ec);
            const fs::path tmp = f.string() + ".tmp";
            { std::ofstream(tmp) << km::serialize(km::defaults()); }
            fs::rename(tmp, f, ec);
            if (ec) L()->error("could not write {}: {}", f.string(), ec.message());
            else L()->info("wrote the starter keymap: {}", f.string());
        }
        std::string err;
        if (auto k = km::parse(slurp(f), err)) {
            keymap = std::move(*k);
            std::string names;
            for (const auto& p : keymap.profiles) names += (names.empty() ? "" : ", ") + p.name;
            L()->info("keymap loaded: {} ({})", f.string(), names);
            if (!pinned.empty() && !current()) pinned.clear();   // the pinned profile is gone
            publish();
        } else {
            L()->error("keymap {} not loaded, keeping the previous one: {}", f.string(), err);
        }
    }

    // One candidate id per line, best first (the extension writes the desktop
    // id, Flatpak id, GTK app id and window class).
    void load_focus() {
        std::string s = slurp(runtime_dir() / "focus");
        while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
        if (s == focus) return;
        focus = s;
        std::string shown = focus;
        for (auto& c : shown) if (c == '\n') c = ',';
        const auto* p = keymap.profile_for(app());
        L()->info("focus: {} -> profile {}{}", shown.empty() ? "(none)" : shown, p ? p->name : "(none)",
                  pinned.empty() ? "" : " (but " + pinned + " is pinned by hand)");
        publish();
    }
};

// ── Device sources ─────────────────────────────────────────────────────────
enum class Kind { Hid, Dial, Pad };

struct Source {
    int fd = -1;
    std::string path;
    std::string tag;      // "hidraw6", "event18" -- for the log
    Kind kind = Kind::Hid;
    kd::Held held = 0;
};

void close_all(std::vector<Source>& src) {
    for (auto& s : src)
        if (s.fd >= 0) ::close(s.fd);   // closing releases any grab
    src.clear();
}

std::string open_all(std::vector<Source>& src) {
    const kd::Nodes n = kd::find(g_opt.sysfs, g_opt.dev);
    if (n.hidraw.empty()) return "KD100 not found (no hidraw node 256c:006d named KD100, nor the unnamed dongle) -- waiting";

    std::string denied;
    auto add = [&](const std::string& path, Kind kind) {
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            if (!denied.empty()) denied += ", ";
            denied += path + " (" + std::strerror(errno) + ")";
            return;
        }
        src.push_back({fd, path, fs::path(path).filename().string(), kind, 0});
    };
    for (const auto& h : n.hidraw) add(h, Kind::Hid);
    if (n.dial) add(*n.dial, Kind::Dial);
    if (n.pad && !g_opt.dry_run) add(*n.pad, Kind::Pad);
    // s008: every other evdev node of the KD100's HID devices (the dongle's
    // have generic names): grabbed, and logged with -v, never acted on.
    std::vector<std::string> extra;
    for (const auto& g : n.grab)
        if (g != n.dial.value_or("") && g != n.pad.value_or("")) extra.push_back(g);
    if (!g_opt.dry_run) for (const auto& g : extra) add(g, Kind::Pad);

    std::string found;
    for (const auto& h : n.hidraw) found += h + " ";
    found += n.dial ? *n.dial + " (dial)" : "(no Dial evdev node)";
    if (n.pad) found += " " + *n.pad + " (pad)";
    for (const auto& g : extra) found += " " + g;
    if (n.unnamed) found += " [wireless dongle: no product name, matched by id 256c:006d]";
    g_listen_only = g_opt.listen;
    if (g_listen_only) L()->warn("--listen: keys and the dial are logged, nothing is sent");

    if (!denied.empty()) {
        close_all(src);
        return "KD100 found: " + found + " -- cannot open " + denied +
               ". Install the udev rule once: sudo ./install-udev.sh, then replug the keypad.";
    }
    // Grab the kernel's own nodes so they don't fire alongside us.
    if (!g_opt.dry_run) {
        for (auto& s : src) {
            if (s.kind == Kind::Hid) continue;
            if (ioctl(s.fd, EVIOCGRAB, 1) == 0) L()->info("grabbed {} ({})", s.tag, s.kind == Kind::Pad ? "pad" : "dial");
            else L()->warn("could not grab {}: {} -- its keys may fire twice", s.tag, std::strerror(errno));
        }
    }
    for (const auto& o : n.other_inputs) L()->debug("other KD100 evdev node: {}", o);
    return "reading " + found;
}

// ── Acting ─────────────────────────────────────────────────────────────────
class Actor {
public:
    Actor(Context& ctx, Output& out) : ctx_(ctx), out_(out) {}

    void control(int id, bool down) {
        const std::string key = km::control_key(id);
        if (!down) {
            // Release exactly what was pressed, even if the keymap or the
            // focused app changed while the key was held.
            if (auto it = held_.find(id); it != held_.end()) {
                out_.keys(it->second, false);
                held_.erase(it);
            }
            return;
        }
        ctx_.press(key);
        const km::Action* a = ctx_.resolve(key);
        if (!a) { L()->info("{} -> (unbound){}", key, app_note()); return; }
        L()->info("{} -> {}{}", key, describe(*a), app_note());
        if (g_listen_only) return;   // the dongle: log only (s008)
        if (a->kind == km::Action::Kind::Profile) { ctx_.switch_profile(a->profile); return; }
        if (km::is_huipad_focus(ctx_.app())) return;   // s011: the app picks the key to edit, nothing is sent
        if (g_opt.dry_run) return;
        switch (a->kind) {
            case km::Action::Kind::Keys:    out_.keys(a->codes, true); held_[id] = a->codes; break;
            case km::Action::Kind::Wheel:   out_.wheel(a->wheel); break;
            case km::Action::Kind::Command: run_command(a->command); break;
            case km::Action::Kind::Profile: break;
        }
    }

    void dial(int step) {
        const std::string_view key = step > 0 ? km::kDialCw : km::kDialCcw;
        ctx_.press(key);
        const km::Action* a = ctx_.resolve(key);
        if (!a) { L()->info("{} -> (unbound){}", key, app_note()); return; }
        L()->info("{} -> {}{}", key, describe(*a), app_note());
        if (g_listen_only) return;   // the dongle: log only (s008)
        if (a->kind == km::Action::Kind::Profile) { ctx_.switch_profile(a->profile); return; }
        if (km::is_huipad_focus(ctx_.app())) return;   // s011: the app picks the key to edit, nothing is sent
        if (g_opt.dry_run) return;
        switch (a->kind) {
            case km::Action::Kind::Keys:    out_.keys(a->codes, true); out_.keys(a->codes, false); break;
            case km::Action::Kind::Wheel:   out_.wheel(a->wheel); break;
            case km::Action::Kind::Command: run_command(a->command); break;
            case km::Action::Kind::Profile: break;
        }
    }

    void release_all() {
        for (const auto& [id, codes] : held_) out_.keys(codes, false);
        held_.clear();
    }

private:
    static std::string describe(const km::Action& a) {
        if (!a.label.empty()) {   // s013: "keys b (Brush)"
            km::Action bare = a;
            bare.label.clear();
            return describe(bare) + " (" + a.label + ")";
        }
        switch (a.kind) {
            case km::Action::Kind::Keys:    return "keys " + a.keys;
            case km::Action::Kind::Wheel:   return "wheel " + std::to_string(a.wheel);
            case km::Action::Kind::Command: return "command `" + a.command + "`";
            case km::Action::Kind::Profile: return "profile " + a.profile;
        }
        return "?";
    }
    std::string app_note() const {
        const auto* p = ctx_.current();
        return std::string(" [") + (p ? p->name : "no profile") + (ctx_.pinned.empty() ? "" : ", pinned") + "]";
    }
    Context& ctx_;
    Output& out_;
    std::map<int, std::vector<int>> held_;
};

void on_hid(Source& s, std::span<const std::uint8_t> r, Actor& act) {
    L()->trace("{} raw: {}", s.tag, kd::hex(r));
    const kd::Decoded d = kd::decode(r);
    if (d.is_dial_report) {
        // The dial acts from hidraw (s003): one stream for keys and dial.
        // The evdev Dial node stays grabbed only to keep it quiet.
        L()->debug("{} dial {:+}", s.tag, d.dial);
        for (int i = 0; i < std::abs(d.dial); ++i) act.dial(d.dial > 0 ? 1 : -1);
        return;
    }
    if (!d.is_key_report) {
        L()->info("{} unknown report ({} bytes): {}", s.tag, r.size(), kd::hex(r));
        return;
    }
    for (const auto& c : kd::diff(s.held, d.held)) {
        L()->debug("{} {} {}", s.tag, kd::control_name(c.control), c.down ? "down" : "up");
        act.control(c.control, c.down);
    }
    s.held = d.held;
    for (const auto& u : d.unmapped)
        L()->warn("{} unmapped bit(s) b{}:{:02x} in {}", s.tag, u.byte, u.bits, kd::hex(r));
}

void on_evdev(Source& s, const input_event& e, Actor& act) {
    L()->trace("{} evdev type {} code {} value {}", s.tag, e.type, e.code, e.value);
    // Pad and Dial are grabbed only to silence them: hidraw carries every
    // key and, since s003, the dial. Their events are traced above, nothing more.
    (void)s; (void)e; (void)act;
}

// Drain one fd. Returns false when the node is gone (unplug).
bool read_source(Source& s, Actor& act) {
    if (s.kind == Kind::Hid) {
        std::array<std::uint8_t, 256> buf{};
        for (;;) {
            const ssize_t n = ::read(s.fd, buf.data(), buf.size());
            if (n > 0) { on_hid(s, std::span(buf.data(), static_cast<std::size_t>(n)), act); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) return true;
            return false;
        }
    }
    std::array<input_event, 32> ev{};
    for (;;) {
        const ssize_t n = ::read(s.fd, ev.data(), sizeof ev);
        if (n > 0) {
            for (std::size_t i = 0; i < static_cast<std::size_t>(n) / sizeof(input_event); ++i)
                on_evdev(s, ev[i], act);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return true;
        return false;
    }
}

// ── Watching the keymap and focus files ────────────────────────────────────
struct Watch {
    int fd = -1, config_wd = -1, runtime_wd = -1;

    void open() {
        std::error_code ec;
        fs::create_directories(config_dir(), ec);
        fs::create_directories(runtime_dir(), ec);
        fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (fd < 0) { L()->warn("inotify: {} -- keymap edits need a restart", std::strerror(errno)); return; }
        // IN_DELETE: deleting keymap.json brings the current starter back at
        // once (load_keymap writes it when missing) -- no restart needed.
        config_wd = inotify_add_watch(fd, config_dir().c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE);
        runtime_wd = inotify_add_watch(fd, runtime_dir().c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE);
    }
    // Drain; report which files changed.
    void read(bool& keymap, bool& focus, bool& request) {
        alignas(inotify_event) std::array<char, 4096> buf{};
        for (;;) {
            const ssize_t n = ::read(fd, buf.data(), buf.size());
            if (n <= 0) return;
            for (ssize_t i = 0; i < n;) {
                const auto* e = reinterpret_cast<const inotify_event*>(buf.data() + i);
                const std::string name = e->len ? e->name : "";
                if (e->wd == config_wd && name == "keymap.json") keymap = true;
                if (e->wd == runtime_wd && name == "focus") focus = true;
                if (e->wd == runtime_wd && name == "request") request = true;   // s015
                i += static_cast<ssize_t>(sizeof(inotify_event) + e->len);
            }
        }
    }
};

int list() {
    const kd::Nodes n = kd::find(g_opt.sysfs, g_opt.dev);
    std::cout << "KD100 hidraw:";
    if (n.hidraw.empty()) std::cout << " (none)";
    for (const auto& h : n.hidraw) std::cout << " " << h;
    std::cout << "\nKD100 dial:   " << (n.dial ? *n.dial : "(none)") << "\n";
    std::cout << "KD100 pad:    " << (n.pad ? *n.pad : "(none)") << "\n";
    for (const auto& o : n.other_inputs) std::cout << "other evdev:  " << o << "\n";
    std::cout << "keymap:       " << (config_dir() / "keymap.json").string() << "\n";
    std::cout << "focus file:   " << (runtime_dir() / "focus").string() << "\n";
    return n.hidraw.empty() ? 1 : 0;
}

void usage() {
    std::cout << "usage: huipadd [-v] [--list] [--dry-run] [--app ID]\n"
                 "  -v          trace: log every raw report and evdev event\n"
                 "  --list      print the KD100 nodes and files, then exit\n"
                 "  --dry-run   log what each key would do; send nothing, grab nothing\n"
                 "  --app ID    act as if app ID had focus (e.g. --app krita)\n"
                 "  --listen    grab the keypad and log every key, send nothing (probe runs)\n"
                 "  --sysfs DIR, --dev DIR   look elsewhere than /sys, /dev (testing)\n";
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-v" || a == "--verbose") g_opt.verbose = true;
        else if (a == "--list") g_opt.list_only = true;
        else if (a == "--dry-run") g_opt.dry_run = true;
        else if (a == "--listen") g_opt.listen = true;
        else if (a == "--app" && i + 1 < argc) g_opt.app = argv[++i];
        else if (a == "--sysfs" && i + 1 < argc) g_opt.sysfs = argv[++i];
        else if (a == "--dev" && i + 1 < argc) g_opt.dev = argv[++i];
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else { usage(); return 2; }
    }
    if (g_opt.list_only) return list();

    hlog::init();
    // Flush every line: under systemd stdout is a pipe to the journal, and a
    // buffered log would show nothing until it filled.
    L()->flush_on(spdlog::level::trace);
    if (g_opt.verbose) hlog::set_level(hlog::Area::Device, spdlog::level::trace);

    struct sigaction sa {};
    sa.sa_handler = on_signal;   // no SA_RESTART: poll() returns EINTR and we exit
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    L()->info("huipadd " HUIPAD_VERSION " (" HUIPAD_SESSION "){}{} -- Ctrl+C to stop", g_opt.dry_run ? ", dry run" : "",
              g_opt.app.empty() ? "" : ", app fixed to " + g_opt.app);

    Context ctx;
    Watch watch;
    watch.open();
    ctx.load_keymap();
    ctx.load_focus();
    ctx.prime_request();
    Output out;
    if (!g_opt.dry_run) out.open();
    Actor act(ctx, out);

    std::vector<Source> src;
    std::string status;
    while (!g_stop) {
        if (src.empty()) {
            const std::string now = open_all(src);
            if (now != status) {
                if (src.empty()) L()->warn("{}", now); else L()->info("{}", now);
                status = now;
            }
        }

        std::vector<pollfd> fds;
        if (watch.fd >= 0) fds.push_back({watch.fd, POLLIN, 0});
        const std::size_t first = fds.size();
        for (const auto& s : src) fds.push_back({s.fd, POLLIN, 0});
        const int r = ::poll(fds.data(), fds.size(), src.empty() ? 2000 : -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            L()->error("poll: {}", std::strerror(errno));
            break;
        }
        if (first && (fds[0].revents & POLLIN)) {
            bool k = false, f = false, q = false;
            watch.read(k, f, q);
            if (k) ctx.load_keymap();
            if (f) ctx.load_focus();
            if (q) ctx.load_request();
        }
        bool gone = false;
        for (std::size_t i = first; i < fds.size(); ++i) {
            if (fds[i].revents & POLLIN) gone |= !read_source(src[i - first], act);
            if (fds[i].revents & (POLLHUP | POLLERR | POLLNVAL)) gone = true;
        }
        if (gone) {
            L()->warn("KD100 went away -- closing and looking again");
            act.release_all();
            close_all(src);
            status.clear();
            ::poll(nullptr, 0, 1000);   // let udev settle; never spin on a node that keeps failing
        }
    }
    act.release_all();
    close_all(src);
    L()->info("huipadd stopped");
    return 0;
}
