#include "model/Keymap.hpp"

#include <linux/input-event-codes.h>
#include "json.hpp"

#include <algorithm>
#include <cctype>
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
    const std::string c(control);
    if (const Profile* p = profile_for(app); p && !p->apps.empty()) {
        if (auto it = p->bindings.find(c); it != p->bindings.end()) return &it->second;
    }
    if (const Profile* s = system()) {
        if (auto it = s->bindings.find(c); it != s->bindings.end()) return &it->second;
    }
    return nullptr;
}

// ── JSON ─────────────────────────────────────────────────────────────────────
using nlohmann::json;

namespace {
bool action_from(const json& j, Action& a, std::string& err) {
    if (!j.is_object()) { err = "an action is an object like {\"keys\": \"ctrl+z\"}"; return false; }
    const int kinds = static_cast<int>(j.contains("keys")) + static_cast<int>(j.contains("wheel")) +
                      static_cast<int>(j.contains("command"));
    if (kinds != 1) { err = "an action has exactly one of keys / wheel / command"; return false; }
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
    } else {
        if (!j["command"].is_string() || trim(j["command"].get<std::string>()).empty()) { err = "command must be a non-empty string"; return false; }
        a.kind = Action::Kind::Command;
        a.command = j["command"].get<std::string>();
    }
    return true;
}

json action_to(const Action& a) {
    switch (a.kind) {
        case Action::Kind::Keys:    return {{"keys", a.keys}};
        case Action::Kind::Wheel:   return {{"wheel", a.wheel}};
        case Action::Kind::Command: return {{"command", a.command}};
    }
    return json::object();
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
        pj["bindings"] = json::object();
        for (const auto& [ctl, a] : p.bindings) pj["bindings"][ctl] = action_to(a);
        j["profiles"].push_back(pj);
    }
    return j.dump(2) + "\n";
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

    return Keymap{{std::move(sys), std::move(krita), std::move(klimt)}};
}

}  // namespace huipad::model::keymap
