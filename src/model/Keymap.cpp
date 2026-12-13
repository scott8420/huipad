#include "model/Keymap.hpp"

#include <linux/input-event-codes.h>
#include "json.hpp"
#include "model/Look.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace huipad::model::keymap {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

// Names a chord may use. Letters, digits and F-keys are computed below.
const std::vector<std::pair<std::string_view, int>>& named_keys() {
    static const std::vector<std::pair<std::string_view, int>> k = {
        {"ctrl", KEY_LEFTCTRL}, {"control", KEY_LEFTCTRL}, {"rctrl", KEY_RIGHTCTRL},
        {"shift", KEY_LEFTSHIFT}, {"rshift", KEY_RIGHTSHIFT},
        {"alt", KEY_LEFTALT}, {"altgr", KEY_RIGHTALT},
        {"super", KEY_LEFTMETA}, {"meta", KEY_LEFTMETA}, {"win", KEY_LEFTMETA},
        {"space", KEY_SPACE}, {"tab", KEY_TAB}, {"enter", KEY_ENTER}, {"return", KEY_ENTER},
        {"esc", KEY_ESC}, {"escape", KEY_ESC}, {"backspace", KEY_BACKSPACE},
        {"delete", KEY_DELETE}, {"del", KEY_DELETE}, {"insert", KEY_INSERT},
        {"home", KEY_HOME}, {"end", KEY_END}, {"pageup", KEY_PAGEUP}, {"pagedown", KEY_PAGEDOWN},
        {"up", KEY_UP}, {"down", KEY_DOWN}, {"left", KEY_LEFT}, {"right", KEY_RIGHT},
        {"minus", KEY_MINUS}, {"-", KEY_MINUS}, {"equal", KEY_EQUAL}, {"=", KEY_EQUAL},
        {"bracketleft", KEY_LEFTBRACE}, {"[", KEY_LEFTBRACE},
        {"bracketright", KEY_RIGHTBRACE}, {"]", KEY_RIGHTBRACE},
        {"semicolon", KEY_SEMICOLON}, {";", KEY_SEMICOLON},
        {"apostrophe", KEY_APOSTROPHE}, {"'", KEY_APOSTROPHE},
        {"grave", KEY_GRAVE}, {"`", KEY_GRAVE},
        {"comma", KEY_COMMA}, {",", KEY_COMMA}, {"period", KEY_DOT}, {".", KEY_DOT},
        {"slash", KEY_SLASH}, {"/", KEY_SLASH}, {"backslash", KEY_BACKSLASH}, {"\\", KEY_BACKSLASH},
        {"printscreen", KEY_SYSRQ}, {"print", KEY_SYSRQ}, {"menu", KEY_COMPOSE},
        {"volumeup", KEY_VOLUMEUP}, {"volumedown", KEY_VOLUMEDOWN}, {"mute", KEY_MUTE},
        {"playpause", KEY_PLAYPAUSE}, {"next", KEY_NEXTSONG}, {"previous", KEY_PREVIOUSSONG},
        {"brightnessup", KEY_BRIGHTNESSUP}, {"brightnessdown", KEY_BRIGHTNESSDOWN},
        // s016: the number pad (Blender's views live there).
        {"kp0", KEY_KP0}, {"kp1", KEY_KP1}, {"kp2", KEY_KP2}, {"kp3", KEY_KP3}, {"kp4", KEY_KP4},
        {"kp5", KEY_KP5}, {"kp6", KEY_KP6}, {"kp7", KEY_KP7}, {"kp8", KEY_KP8}, {"kp9", KEY_KP9},
        {"kpplus", KEY_KPPLUS}, {"kpminus", KEY_KPMINUS}, {"kpasterisk", KEY_KPASTERISK},
        {"kpslash", KEY_KPSLASH}, {"kpperiod", KEY_KPDOT}, {"kpdot", KEY_KPDOT}, {"kpenter", KEY_KPENTER},
    };
    return k;
}

constexpr int kLetters[26] = {KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I,
                              KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R,
                              KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
constexpr int kDigits[10] = {KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
constexpr int kF[24] = {KEY_F1,  KEY_F2,  KEY_F3,  KEY_F4,  KEY_F5,  KEY_F6,  KEY_F7,  KEY_F8,
                        KEY_F9,  KEY_F10, KEY_F11, KEY_F12, KEY_F13, KEY_F14, KEY_F15, KEY_F16,
                        KEY_F17, KEY_F18, KEY_F19, KEY_F20, KEY_F21, KEY_F22, KEY_F23, KEY_F24};

}  // namespace

int key_code(std::string_view raw) {
    const std::string n = lower(trim(raw));
    if (n.size() == 1 && n[0] >= 'a' && n[0] <= 'z') return kLetters[n[0] - 'a'];
    if (n.size() == 1 && n[0] >= '0' && n[0] <= '9') return kDigits[n[0] - '0'];
    if (n.size() >= 2 && n[0] == 'f' && std::all_of(n.begin() + 1, n.end(), [](char c) { return c >= '0' && c <= '9'; }) && n.size() <= 3) {
        const int f = std::stoi(n.substr(1));
        if (f >= 1 && f <= 24) return kF[f - 1];
    }
    for (const auto& [name, code] : named_keys())
        if (name == n) return code;
    return 0;
}

std::optional<std::vector<int>> parse_chord(std::string_view chord, std::string* bad) {
    std::vector<int> codes;
    std::size_t pos = 0;
    while (true) {
        const std::size_t plus = chord.find('+', pos);
        const std::string_view part = chord.substr(pos, plus == std::string_view::npos ? std::string_view::npos : plus - pos);
        const int code = key_code(part);
        if (!code) {
            if (bad) *bad = trim(part);
            return std::nullopt;
        }
        if (std::find(codes.begin(), codes.end(), code) == codes.end()) codes.push_back(code);
        if (plus == std::string_view::npos) break;
        pos = plus + 1;
    }
    return codes;
}

std::string normalize_chord(std::string_view chord) {
    std::string out;
    std::size_t pos = 0;
    while (pos <= chord.size()) {
        std::size_t plus = chord.find('+', pos);
        if (plus == std::string_view::npos) plus = chord.size();
        if (!out.empty()) out += '+';
        out += lower(trim(chord.substr(pos, plus - pos)));
        pos = plus + 1;
    }
    return out;
}

std::vector<int> all_key_codes() {
    std::vector<int> out(std::begin(kLetters), std::end(kLetters));
    out.insert(out.end(), std::begin(kDigits), std::end(kDigits));
    out.insert(out.end(), std::begin(kF), std::end(kF));
    for (const auto& [name, code] : named_keys()) out.push_back(code);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string control_key(int control) {
    return control == 0 ? "dial-button" : "key" + std::to_string(control);
}

bool is_control_key(std::string_view n) {
    if (n == "dial-button" || n == kDialCw || n == kDialCcw) return true;
    if (n.size() < 4 || n.substr(0, 3) != "key") return false;
    const std::string_view num = n.substr(3);
    if (num.empty() || num.size() > 2 || num[0] == '0' ||
        !std::all_of(num.begin(), num.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return false;
    const int k = std::stoi(std::string(num));
    return k >= 1 && k <= 31;   // room for the 18th key and anything after; Held is 32 bits
}

const Profile* Keymap::system() const {
    for (const auto& p : profiles)
        if (p.apps.empty()) return &p;
    return nullptr;
}

const Profile* Keymap::profile_for(std::string_view app) const {
    // `app` may hold several candidate ids, one per line (the extension sends
    // the desktop id, Flatpak id, GTK app id and window class). The first
    // candidate any app profile lists wins.
    std::size_t pos = 0;
    while (pos <= app.size()) {
        std::size_t end = app.find('\n', pos);
        if (end == std::string_view::npos) end = app.size();
        const std::string a = lower(trim(app.substr(pos, end - pos)));
        if (!a.empty())
            for (const auto& p : profiles)
                for (const auto& x : p.apps)
                    if (lower(x) == a) return &p;
        pos = end + 1;
    }
    return system();
}

const Action* Keymap::resolve(std::string_view control, std::string_view app) const {
    return resolve_in(profile_for(app), control);
}

const Action* Keymap::resolve_in(const Profile* p, std::string_view control) const {
    const std::string c(control);
    if (p && !p->apps.empty()) {
        if (auto it = p->bindings.find(c); it != p->bindings.end()) return &it->second;
    }
    if (const Profile* s = system()) {
        if (auto it = s->bindings.find(c); it != s->bindings.end()) return &it->second;
    }
    return nullptr;
}

const Action* Keymap::hidden_system(const Profile* p, std::string_view control) const {
    if (!p || p->apps.empty()) return nullptr;
    const std::string c(control);
    if (!p->bindings.count(c)) return nullptr;
    const Profile* s = system();
    if (!s || s == p) return nullptr;
    auto it = s->bindings.find(c);
    return it == s->bindings.end() ? nullptr : &it->second;
}

// ── JSON ─────────────────────────────────────────────────────────────────────
using nlohmann::json;

namespace {
bool action_from(const json& j, Action& a, std::string& err) {
    if (!j.is_object()) { err = "an action is an object like {\"keys\": \"ctrl+z\"}"; return false; }
    if (j.contains("color")) {
        if (!j["color"].is_string() || !is_color(j["color"].get<std::string>())) {
            err = "color must look like \"#3b82f6\"";
            return false;
        }
        a.color = j["color"].get<std::string>();
    }
    if (j.contains("label")) {
        if (!j["label"].is_string() || !valid_label(trim(j["label"].get<std::string>()))) {
            err = "label must be one line of at most 24 characters";
            return false;
        }
        a.label = trim(j["label"].get<std::string>());
    }
    const int kinds = static_cast<int>(j.contains("keys")) + static_cast<int>(j.contains("wheel")) +
                      static_cast<int>(j.contains("command")) + static_cast<int>(j.contains("profile"));
    if (kinds != 1) { err = "an action has exactly one of keys / wheel / command / profile"; return false; }
    if (j.contains("keys")) {
        if (!j["keys"].is_string()) { err = "keys must be a string"; return false; }
        a.kind = Action::Kind::Keys;
        a.keys = j["keys"].get<std::string>();
        std::string bad;
        auto codes = parse_chord(a.keys, &bad);
        if (!codes) { err = "unknown key '" + bad + "'"; return false; }
        a.codes = *codes;
    } else if (j.contains("wheel")) {
        if (!j["wheel"].is_number_integer() || j["wheel"].get<int>() == 0) { err = "wheel must be a non-zero integer"; return false; }
        a.kind = Action::Kind::Wheel;
        a.wheel = j["wheel"].get<int>();
    } else if (j.contains("profile")) {
        if (!j["profile"].is_string() || trim(j["profile"].get<std::string>()).empty()) {
            err = "profile must be \"next\", \"auto\" or a profile's name";
            return false;
        }
        a.kind = Action::Kind::Profile;
        a.profile = trim(j["profile"].get<std::string>());
    } else {
        if (!j["command"].is_string() || trim(j["command"].get<std::string>()).empty()) { err = "command must be a non-empty string"; return false; }
        a.kind = Action::Kind::Command;
        a.command = j["command"].get<std::string>();
    }
    return true;
}

json action_to(const Action& a) {
    json j = json::object();
    switch (a.kind) {
        case Action::Kind::Keys:    j["keys"] = a.keys; break;
        case Action::Kind::Wheel:   j["wheel"] = a.wheel; break;
        case Action::Kind::Command: j["command"] = a.command; break;
        case Action::Kind::Profile: j["profile"] = a.profile; break;
    }
    if (!a.color.empty()) j["color"] = a.color;
    if (!a.label.empty()) j["label"] = a.label;
    return j;
}
}  // namespace

std::optional<Keymap> parse(std::string_view text, std::string& error) {
    const json j = json::parse(text, nullptr, /*allow_exceptions=*/false, /*ignore_comments=*/true);
    if (j.is_discarded()) { error = "not valid JSON"; return std::nullopt; }
    if (!j.is_object() || !j.contains("profiles") || !j["profiles"].is_array()) {
        error = "expected {\"version\": 1, \"profiles\": [...]}";
        return std::nullopt;
    }
    if (j.contains("version") && j["version"] != 1) { error = "unsupported version"; return std::nullopt; }
    Keymap km;
    int systems = 0;
    for (std::size_t i = 0; i < j["profiles"].size(); ++i) {
        const json& pj = j["profiles"][i];
        const std::string at = "profiles[" + std::to_string(i) + "]";
        if (!pj.is_object() || !pj.contains("name") || !pj["name"].is_string()) {
            error = at + ": a profile needs a \"name\"";
            return std::nullopt;
        }
        Profile p;
        p.name = pj["name"].get<std::string>();
        if (pj.contains("apps")) {
            if (!pj["apps"].is_array()) { error = at + ".apps: a list of app ids"; return std::nullopt; }
            for (const auto& a : pj["apps"]) {
                if (!a.is_string() || trim(a.get<std::string>()).empty()) { error = at + ".apps: app ids are non-empty strings"; return std::nullopt; }
                p.apps.push_back(trim(a.get<std::string>()));
            }
        }
        if (pj.contains("tint")) {
            if (!pj["tint"].is_string() || !look::is_tint(pj["tint"].get<std::string>())) {
                error = at + ".tint: one of the look's tints (indigo, magenta, teal, ...)";
                return std::nullopt;
            }
            p.tint = pj["tint"].get<std::string>();
        }
        for (const auto& q : km.profiles)
            if (q.name == p.name) { error = at + ": two profiles are called \"" + p.name + "\""; return std::nullopt; }
        if (p.apps.empty() && ++systems > 1) { error = at + ": only one profile may have no apps (the System profile)"; return std::nullopt; }
        if (pj.contains("bindings")) {
            if (!pj["bindings"].is_object()) { error = at + ".bindings: an object of control -> action"; return std::nullopt; }
            for (const auto& [ctl, aj] : pj["bindings"].items()) {
                if (!is_control_key(ctl)) { error = at + ".bindings." + ctl + ": unknown control"; return std::nullopt; }
                Action a;
                std::string why;
                if (!action_from(aj, a, why)) { error = at + ".bindings." + ctl + ": " + why; return std::nullopt; }
                p.bindings.emplace(ctl, std::move(a));
            }
        }
        km.profiles.push_back(std::move(p));
    }
    return km;
}

std::string serialize(const Keymap& km) {
    json j;
    j["version"] = 1;
    j["profiles"] = json::array();
    for (const auto& p : km.profiles) {
        json pj;
        pj["name"] = p.name;
        if (!p.apps.empty()) pj["apps"] = p.apps;
        if (!p.tint.empty()) pj["tint"] = p.tint;
        pj["bindings"] = json::object();
        for (const auto& [ctl, a] : p.bindings) pj["bindings"][ctl] = action_to(a);
        j["profiles"].push_back(pj);
    }
    return j.dump(2) + "\n";
}

std::string export_profile(const Profile& p) {
    Keymap one;
    one.profiles.push_back(p);
    return serialize(one);
}

std::optional<ImportFile> read_import(std::string_view text, std::string& error) {
    auto km = parse(text, error);
    if (!km) return std::nullopt;
    ImportFile f;
    for (auto& p : km->profiles) {
        if (p.apps.empty()) {
            f.notes.push_back("“" + p.name + "” is a System profile (no apps); yours stays, so it wasn't imported.");
            continue;
        }
        f.profiles.push_back(std::move(p));
    }
    if (f.profiles.empty()) {
        error = f.notes.empty() ? "there are no profiles in it" : "it has only a System profile -- import takes app profiles";
        return std::nullopt;
    }
    return f;
}

// ── For people ──────────────────────────────────────────────────────────────
std::string pretty_chord(std::string_view chord) {
    static const std::vector<std::pair<std::string_view, std::string_view>> names = {
        {"ctrl", "Ctrl"}, {"control", "Ctrl"}, {"rctrl", "Right Ctrl"}, {"shift", "Shift"},
        {"rshift", "Right Shift"}, {"alt", "Alt"}, {"altgr", "AltGr"}, {"super", "Super"},
        {"meta", "Super"}, {"win", "Super"}, {"space", "Space"}, {"tab", "Tab"},
        {"enter", "Enter"}, {"return", "Enter"}, {"esc", "Esc"}, {"escape", "Esc"},
        {"backspace", "Backspace"}, {"delete", "Delete"}, {"del", "Delete"},
        {"insert", "Insert"}, {"home", "Home"}, {"end", "End"}, {"pageup", "Page Up"},
        {"pagedown", "Page Down"}, {"up", "Up"}, {"down", "Down"}, {"left", "Left"},
        {"right", "Right"}, {"minus", "-"}, {"equal", "="}, {"bracketleft", "["},
        {"bracketright", "]"}, {"semicolon", ";"}, {"apostrophe", "'"}, {"grave", "`"},
        {"comma", ","}, {"period", "."}, {"slash", "/"}, {"backslash", "\\"},
        {"printscreen", "Print"}, {"print", "Print"}, {"menu", "Menu"},
        {"volumeup", "Volume Up"}, {"volumedown", "Volume Down"}, {"mute", "Mute"},
        {"playpause", "Play/Pause"}, {"next", "Next Track"}, {"previous", "Previous Track"},
        {"brightnessup", "Brightness Up"}, {"brightnessdown", "Brightness Down"},
        {"kp0", "Num 0"}, {"kp1", "Num 1"}, {"kp2", "Num 2"}, {"kp3", "Num 3"}, {"kp4", "Num 4"},
        {"kp5", "Num 5"}, {"kp6", "Num 6"}, {"kp7", "Num 7"}, {"kp8", "Num 8"}, {"kp9", "Num 9"},
        {"kpplus", "Num +"}, {"kpminus", "Num -"}, {"kpasterisk", "Num *"}, {"kpslash", "Num /"},
        {"kpperiod", "Num ."}, {"kpdot", "Num ."}, {"kpenter", "Num Enter"},
    };
    std::string out;
    std::size_t pos = 0;
    while (pos <= chord.size()) {
        std::size_t plus = chord.find('+', pos);
        if (plus == std::string_view::npos) plus = chord.size();
        const std::string part = lower(trim(chord.substr(pos, plus - pos)));
        std::string shown = part;
        for (const auto& [k, v] : names) if (k == part) { shown = std::string(v); break; }
        if (shown == part && !part.empty()) {
            if (part.size() == 1) shown = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(part[0]))));
            else if (part[0] == 'f') shown = "F" + part.substr(1);
        }
        if (!out.empty()) out += "+";
        out += shown;
        pos = plus + 1;
    }
    return out;
}

std::string describe(const Action& a) {
    switch (a.kind) {
        case Action::Kind::Keys: return pretty_chord(a.keys);
        case Action::Kind::Wheel: {
            const int n = a.wheel < 0 ? -a.wheel : a.wheel;
            return std::string(a.wheel < 0 ? "Scroll down" : "Scroll up") + (n == 1 ? "" : " " + std::to_string(n));
        }
        case Action::Kind::Command: return "Run: " + a.command;
        case Action::Kind::Profile:
            if (a.profile == "next") return "Next profile";
            if (a.profile == "auto") return "Profile: follow focus";
            return "Profile: " + a.profile;
    }
    return {};
}

std::string control_label(std::string_view c) {
    if (c == "dial-button") return "Dial button";
    if (c == kDialCw) return "Dial right";
    if (c == kDialCcw) return "Dial left";
    if (c.size() > 3 && c.substr(0, 3) == "key") return "Key " + std::string(c.substr(3));
    return std::string(c);
}

std::string key_name(int code) {
    for (int i = 0; i < 26; ++i) if (kLetters[i] == code) return std::string(1, static_cast<char>('a' + i));
    for (int i = 0; i < 10; ++i) if (kDigits[i] == code) return std::string(1, static_cast<char>('0' + i));
    for (int i = 0; i < 24; ++i) if (kF[i] == code) return "f" + std::to_string(i + 1);
    // The first name listed for a code is its canonical one.
    for (const auto& [name, c] : named_keys()) if (c == code) return std::string(name);
    return {};
}

bool is_modifier(int code) {
    return code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL || code == KEY_LEFTSHIFT ||
           code == KEY_RIGHTSHIFT || code == KEY_LEFTALT || code == KEY_RIGHTALT ||
           code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
}

std::string chord_from(bool ctrl, bool shift, bool alt, bool super, int code) {
    const std::string k = key_name(code);
    if (k.empty() || is_modifier(code)) return {};
    std::string out;
    if (ctrl) out += "ctrl+";
    if (alt) out += "alt+";
    if (shift) out += "shift+";
    if (super) out += "super+";
    return out + k;
}

const std::vector<Cell>& keypad_layout() {
    static const std::vector<Cell> cells = [] {
        std::vector<Cell> v;
        for (int k = 1; k <= 15; ++k)
            v.push_back({"key" + std::to_string(k), (k - 1) % 4, (k - 1) / 4, 1, 1});
        v.push_back({"key17", 3, 3, 1, 2});   // tall
        v.push_back({"key18", 0, 4, 2, 1});   // wide
        v.push_back({"key16", 2, 4, 1, 1});   // small bottom
        return v;
    }();
    return cells;
}

std::string dial_zone(double dx, double dy, double inner, double outer) {
    const double r = std::hypot(dx, dy);
    if (r <= inner) return "dial-button";
    if (r > outer) return {};
    return dx < 0 ? std::string(kDialCcw) : std::string(kDialCw);
}

std::string shown(const Action& a) { return a.label.empty() ? describe(a) : a.label; }

bool valid_label(std::string_view label) {
    if (label.find_first_of("\n\r\t") != std::string_view::npos) return false;
    // Count characters, not bytes (a name may be "Zoom ±" or in any language).
    std::size_t chars = 0;
    for (unsigned char c : label) if ((c & 0xC0) != 0x80) ++chars;
    return chars <= kMaxLabel;
}

bool is_color(std::string_view c) {
    if (c.size() != 7 || c[0] != '#') return false;
    return std::all_of(c.begin() + 1, c.end(), [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
    });
}

std::string profile_tint(const Keymap& km, const std::string& profile) {
    static const char* kApps[] = {"magenta", "teal", "orange", "green", "sky", "rose",
                                  "amber", "violet", "lime", "emerald"};
    for (const auto& p : km.profiles)
        if (p.name == profile && look::is_tint(p.tint)) return p.tint;
    int n = 0;
    for (const auto& p : km.profiles) {
        if (p.apps.empty()) { if (p.name == profile) return "indigo"; continue; }
        if (p.name == profile) return kApps[n % 10];
        ++n;
    }
    return "slate";
}

std::string press_text(std::string_view control, unsigned counter) {
    return std::string(control) + "\n" + std::to_string(counter) + "\n";
}

std::string active_text(const Keymap& km, const std::string& current, bool pinned) {
    std::string t = current + "\n" + (pinned ? "pinned" : "auto") + "\n";
    for (const auto& p : km.profiles) t += p.name + "\n";
    return t;
}

std::string request_target(std::string_view text) {
    const std::string t = trim(std::string(text.substr(0, text.find('\n'))));
    if (t == "next" || t == "auto") return t;
    return valid_profile_name(t) ? t : std::string();
}

bool is_huipad_focus(std::string_view focus) {
    std::string_view first = focus.substr(0, focus.find('\n'));
    while (!first.empty() && (first.back() == '\r' || first.back() == ' ')) first.remove_suffix(1);
    if (first.size() != kHuipadAppId.size()) return false;
    for (std::size_t i = 0; i < first.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(first[i])) != std::tolower(static_cast<unsigned char>(kHuipadAppId[i])))
            return false;
    return true;
}

std::string press_control(std::string_view text) {
    const std::string_view c = text.substr(0, text.find('\n'));
    return is_control_key(c) ? std::string(c) : std::string();
}

std::string next_pin(const Keymap& km, const std::string& pinned, const std::string& target) {
    if (target == "auto") return {};
    if (target != "next") {
        for (const auto& p : km.profiles) if (p.name == target) return target;
        return pinned;
    }
    if (km.profiles.empty()) return {};
    if (pinned.empty()) return km.profiles.front().name;
    for (std::size_t i = 0; i < km.profiles.size(); ++i)
        if (km.profiles[i].name == pinned) return i + 1 < km.profiles.size() ? km.profiles[i + 1].name : std::string();
    return {};   // the pinned profile is gone: back to Auto
}

bool valid_profile_name(std::string_view name) {
    if (name.empty() || name.find('\n') != std::string_view::npos || name.find('\r') != std::string_view::npos)
        return false;
    if (name.front() == ' ' || name.back() == ' ') return false;
    std::size_t chars = 0;
    for (unsigned char c : name) if ((c & 0xC0) != 0x80) ++chars;
    return chars <= 40 && name != "next" && name != "auto";
}

bool read_file(const std::string& path, std::string& out, std::string& why) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { why = "can't open it"; return false; }
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool write_file(const std::string& path, const std::string& text, std::string& why) {
    namespace fs = std::filesystem;
    const std::string tmp = path + ".tmp";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) { why = "can't write in that folder"; return false; }
        o << text;
        if (!o.flush()) { why = "the write failed"; return false; }
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) { why = ec.message(); fs::remove(tmp, ec); return false; }
    return true;
}

// s016: more starter profiles (Scott: GIMP, Inkscape, Blender), each app's
// stock shortcuts, named and coloured like the starter. Offered under
// Import profile... (one undo step), not put into a new keymap: System,
// Krita and Klimt stay the starter.
std::vector<Profile> starter_library() {
    struct B { const char* control; const char* chord; const char* label; const char* color; };
    const auto make = [](const char* name, std::vector<std::string> apps, const char* tint, std::initializer_list<B> bs) {
        Profile p{name, std::move(apps), {}, tint};
        for (const auto& b : bs) {
            Action a;
            if (std::string_view(b.chord).rfind("wheel:", 0) == 0) {
                a.kind = Action::Kind::Wheel;
                a.wheel = std::stoi(std::string(b.chord + 6));
            } else {
                a.kind = Action::Kind::Keys;
                a.keys = b.chord;
                a.codes = parse_chord(b.chord).value_or(std::vector<int>{});
            }
            a.label = b.label;
            a.color = b.color;
            p.bindings[b.control] = std::move(a);
        }
        return p;
    };
    const char* amber = "#f59e0b", *magenta = "#d946ef", *sky = "#0ea5e9", *orange = "#f97316",
              *teal = "#14b8a6", *emerald = "#10b981", *lime = "#84cc16", *violet = "#8b5cf6", *rose = "#f43f5e";
    std::vector<Profile> out;
    // GIMP 2.10 / 3.0 defaults.
    out.push_back(make("GIMP", {"org.gimp.GIMP", "gimp", "gimp-2.10", "gimp-3.0"}, "orange", {
        {"key1", "ctrl+z", "Undo", amber}, {"key2", "ctrl+y", "Redo", amber},
        {"key3", "p", "Paintbrush", magenta}, {"key4", "shift+e", "Eraser", magenta},
        {"key5", "space", "Pan", sky}, {"key6", "m", "Move", sky},
        {"key7", "x", "Swap colours", orange}, {"key8", "d", "Default colours", orange},
        {"key9", "r", "Rect select", lime}, {"key10", "f", "Free select", lime},
        {"key11", "ctrl+shift+a", "Select none", lime}, {"key12", "ctrl+s", "Save", emerald},
        {"key13", "n", "Pencil", magenta}, {"key14", "o", "Colour picker", orange},
        {"key15", "1", "Zoom 100%", teal}, {"key16", "ctrl+shift+j", "Fit window", teal},
        {"dial-cw", "]", "Size +", magenta}, {"dial-ccw", "[", "Size −", magenta},
        {"dial-button", "ctrl+shift+j", "Fit window", teal},
    }));
    // Inkscape 1.x defaults.
    out.push_back(make("Inkscape", {"org.inkscape.Inkscape", "inkscape"}, "teal", {
        {"key1", "ctrl+z", "Undo", amber}, {"key2", "ctrl+shift+z", "Redo", amber},
        {"key3", "s", "Select", sky}, {"key4", "n", "Nodes", sky},
        {"key5", "b", "Pen", magenta}, {"key6", "p", "Pencil", magenta},
        {"key7", "t", "Text", violet}, {"key8", "r", "Rectangle", violet},
        {"key9", "e", "Ellipse", violet}, {"key10", "ctrl+g", "Group", lime},
        {"key11", "ctrl+shift+g", "Ungroup", lime}, {"key12", "ctrl+s", "Save", emerald},
        {"key13", "ctrl+d", "Duplicate", lime}, {"key14", "3", "Zoom selection", teal},
        {"key15", "1", "Zoom 1:1", teal}, {"key16", "4", "Zoom drawing", teal},
        {"dial-cw", "=", "Zoom in", teal}, {"dial-ccw", "-", "Zoom out", teal},
        {"dial-button", "5", "Fit page", teal},
    }));
    // Blender 4.x defaults (3D viewport).
    out.push_back(make("Blender", {"org.blender.Blender", "blender"}, "amber", {
        {"key1", "ctrl+z", "Undo", amber}, {"key2", "ctrl+shift+z", "Redo", amber},
        {"key3", "g", "Grab", magenta}, {"key4", "r", "Rotate", magenta},
        {"key5", "s", "Scale", magenta}, {"key6", "tab", "Edit mode", violet},
        {"key7", "kp1", "Front", sky}, {"key8", "kp3", "Right", sky},
        {"key9", "kp7", "Top", sky}, {"key10", "kp5", "Ortho / persp", sky},
        {"key11", "kp0", "Camera", sky}, {"key12", "ctrl+s", "Save", emerald},
        {"key13", "shift+a", "Add", lime}, {"key14", "shift+d", "Duplicate", lime},
        {"key15", "x", "Delete", rose}, {"key16", "ctrl+space", "Maximize", teal},
        {"dial-cw", "wheel:-1", "Zoom out", teal}, {"dial-ccw", "wheel:1", "Zoom in", teal},
        {"dial-button", "kpperiod", "Frame selected", teal},
    }));
    return out;
}

Keymap defaults() {
    const auto keys = [](const char* chord) {
        Action a;
        a.kind = Action::Kind::Keys;
        a.keys = chord;
        a.codes = parse_chord(chord).value_or(std::vector<int>{});
        return a;
    };
    const auto wheel = [](int n) { Action a; a.kind = Action::Kind::Wheel; a.wheel = n; return a; };

    // System: GNOME's own shortcuts, so it works in every app (Scott, s003:
    // "screenshots and such"). App profiles override key by key; keys an app
    // profile leaves free (Krita: 13-18) keep these.
    Profile sys{"System", {}, {}};
    sys.bindings["key1"]  = keys("print");              // screenshot tool
    sys.bindings["key2"]  = keys("alt+print");          // screenshot the window
    sys.bindings["key3"]  = keys("shift+print");        // screenshot the whole screen
    sys.bindings["key4"]  = keys("super");              // Activities overview
    sys.bindings["key5"]  = keys("super+pageup");       // workspace left
    sys.bindings["key6"]  = keys("super+pagedown");     // workspace right
    sys.bindings["key7"]  = keys("ctrl+c");             // copy (in a terminal: interrupt!)
    sys.bindings["key8"]  = keys("ctrl+v");             // paste
    sys.bindings["key9"]  = keys("ctrl+x");             // cut
    sys.bindings["key10"] = keys("ctrl+z");             // undo
    sys.bindings["key11"] = keys("ctrl+shift+z");       // redo
    sys.bindings["key12"] = keys("playpause");
    sys.bindings["key13"] = keys("previous");
    sys.bindings["key14"] = keys("next");
    sys.bindings["key15"] = keys("mute");
    sys.bindings["key16"] = keys("volumedown");
    sys.bindings["key17"] = keys("volumeup");
    sys.bindings["key18"] = keys("ctrl+alt+shift+r");   // start / stop screen recording
    sys.bindings["dial-cw"]  = wheel(-1);
    sys.bindings["dial-ccw"] = wheel(1);
    sys.bindings["dial-button"] = keys("super+a");     // show the apps grid (Scott, s006: the button must do something)

    // Krita's stock shortcuts. Key numbers are the s001 press order, not yet
    // the physical layout -- the keypad page (M3) is where they get placed.
    Profile krita{"Krita", {"org.kde.krita", "krita"}, {}};
    krita.bindings["key1"] = keys("ctrl+z");        // undo
    krita.bindings["key2"] = keys("ctrl+shift+z");  // redo
    krita.bindings["key3"] = keys("b");             // freehand brush
    krita.bindings["key4"] = keys("e");             // eraser mode
    krita.bindings["key5"] = keys("space");         // hold to pan
    krita.bindings["key6"] = keys("shift+space");   // hold to rotate
    krita.bindings["key7"] = keys("x");             // swap colors
    krita.bindings["key8"] = keys("d");             // reset colors
    krita.bindings["key9"] = keys("m");             // mirror view
    krita.bindings["key10"] = keys("=");            // zoom in
    krita.bindings["key11"] = keys("-");            // zoom out
    krita.bindings["key12"] = keys("ctrl+s");       // save
    krita.bindings["dial-cw"]  = keys("]");         // brush size up
    krita.bindings["dial-ccw"] = keys("[");         // brush size down
    krita.bindings["dial-button"] = keys("5");      // reset canvas rotation

    // Klimt -- Scott's own Photoshop-like app (s003). Photoshop's stock
    // shortcuts until Klimt's own are known. App id confirmed on Scott's
    // machine (s004); "klimt" covers a plain window class.
    Profile klimt{"Klimt", {"io.github.scott8420.Klimt", "klimt"}, {}};
    klimt.bindings["key1"] = keys("ctrl+z");        // undo
    klimt.bindings["key2"] = keys("ctrl+shift+z");  // redo
    klimt.bindings["key3"] = keys("b");             // brush
    klimt.bindings["key4"] = keys("e");             // eraser
    klimt.bindings["key5"] = keys("space");         // hold to pan (hand)
    klimt.bindings["key6"] = keys("r");             // rotate view
    klimt.bindings["key7"] = keys("x");             // swap colors
    klimt.bindings["key8"] = keys("d");             // default colors
    klimt.bindings["key9"] = keys("v");             // move
    klimt.bindings["key10"] = keys("ctrl+=");       // zoom in
    klimt.bindings["key11"] = keys("ctrl+-");       // zoom out
    klimt.bindings["key12"] = keys("ctrl+s");       // save
    klimt.bindings["key13"] = keys("m");            // marquee select
    klimt.bindings["key14"] = keys("l");            // lasso
    klimt.bindings["key15"] = keys("ctrl+d");       // deselect
    klimt.bindings["key16"] = keys("ctrl+0");       // fit on screen
    klimt.bindings["dial-cw"]  = keys("]");         // brush size up
    klimt.bindings["dial-ccw"] = keys("[");         // brush size down
    klimt.bindings["dial-button"] = keys("ctrl+1"); // zoom 100% (Photoshop)

    // s013: names on the keys where the shortcut alone says little.
    const auto name = [](Profile& p, std::initializer_list<std::pair<const char*, const char*>> names) {
        for (const auto& [c, n] : names)
            if (auto it = p.bindings.find(c); it != p.bindings.end()) it->second.label = n;
    };
    name(sys, {{"key1", "Screenshot"}, {"key2", "Shot window"}, {"key3", "Shot screen"}, {"key4", "Overview"},
               {"key5", "Workspace ←"}, {"key6", "Workspace →"}, {"key7", "Copy"}, {"key8", "Paste"},
               {"key9", "Cut"}, {"key10", "Undo"}, {"key11", "Redo"}, {"key18", "Record screen"},
               {"dial-button", "Apps"}});
    name(krita, {{"key1", "Undo"}, {"key2", "Redo"}, {"key3", "Brush"}, {"key4", "Eraser"}, {"key5", "Pan"},
                 {"key6", "Rotate"}, {"key7", "Swap colours"}, {"key8", "Reset colours"}, {"key9", "Mirror"},
                 {"key10", "Zoom in"}, {"key11", "Zoom out"}, {"key12", "Save"}, {"dial-cw", "Size +"},
                 {"dial-ccw", "Size −"}, {"dial-button", "Reset rotation"}});
    name(klimt, {{"key1", "Undo"}, {"key2", "Redo"}, {"key3", "Brush"}, {"key4", "Eraser"}, {"key5", "Pan"},
                 {"key6", "Rotate"}, {"key7", "Swap colours"}, {"key8", "Default colours"}, {"key9", "Move"},
                 {"key10", "Zoom in"}, {"key11", "Zoom out"}, {"key12", "Save"}, {"key13", "Marquee"},
                 {"key14", "Lasso"}, {"key15", "Deselect"}, {"key16", "Fit screen"}, {"dial-cw", "Size +"},
                 {"dial-ccw", "Size −"}, {"dial-button", "100%"}});

    // s006: the starter is colourful (Scott: "make it colorful like rouster").
    // Keys that belong together share a colour; every one can be changed on
    // the keypad page (set_color), or reset to the colour of what it does.
    const auto paint = [](Profile& p, std::initializer_list<const char*> controls, const char* hex) {
        for (const char* c : controls)
            if (auto it = p.bindings.find(c); it != p.bindings.end()) it->second.color = hex;
    };
    const char* kRose = "#f43f5e", *kViolet = "#8b5cf6", *kSky = "#0ea5e9", *kAmber = "#f59e0b",
              *kEmerald = "#10b981", *kMagenta = "#d946ef", *kOrange = "#f97316", *kTeal = "#14b8a6",
              *kLime = "#84cc16", *kIndigo = "#6366f1";
    paint(sys, {"key1", "key2", "key3", "key18"}, kRose);                       // screenshots, recording
    paint(sys, {"key4", "key5", "key6"}, kViolet);                              // overview, workspaces
    paint(sys, {"key7", "key8", "key9"}, kSky);                                 // clipboard
    paint(sys, {"key10", "key11"}, kAmber);                                     // undo, redo
    paint(sys, {"key12", "key13", "key14", "key15", "key16", "key17"}, kEmerald); // media
    for (Profile* p : {&krita, &klimt}) {
        paint(*p, {"key1", "key2"}, kAmber);                                    // undo, redo
        paint(*p, {"key3", "key4", "dial-cw", "dial-ccw"}, kMagenta);           // brush, eraser, size
        paint(*p, {"key5", "key6"}, kSky);                                      // pan, rotate
        paint(*p, {"key7", "key8"}, kOrange);                                   // colours
        paint(*p, {"key10", "key11", "key16"}, kTeal);                          // zoom, fit
        paint(*p, {"key12"}, kEmerald);                                         // save
    }
    paint(krita, {"key9"}, kSky);                                               // mirror view
    paint(klimt, {"key9"}, kIndigo);                                            // move
    paint(klimt, {"key13", "key14", "key15"}, kLime);                           // selections

    return Keymap{{std::move(sys), std::move(krita), std::move(klimt)}};
}

}  // namespace huipad::model::keymap
