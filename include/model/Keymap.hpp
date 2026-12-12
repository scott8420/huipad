#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// model/Keymap -- what each KD100 control does, and in which app. GTK-free.
//
// CONTEXT-SENSITIVE PROFILES (Scott, s003): one System profile is the base
// layer for the whole desktop; an app profile names the apps it applies to
// and overrides only the controls it binds. Resolution for (control, app):
//
//   1. the first app profile whose `apps` contains the focused app id -> its
//      binding for the control, if it has one;
//   2. otherwise the System profile's binding;
//   3. otherwise nothing.
//
// So "in Krita, key 3 is brush; everywhere else key 3 is volume up" is two
// rows, and an app profile never has to repeat the System bindings.
//
// The file the app writes and the daemon reads (~/.config/huipad/keymap.json):
//
//   { "version": 1,
//     "profiles": [
//       { "name": "System", "bindings": { "dial-cw": {"wheel": -1} } },
//       { "name": "Krita", "apps": ["org.kde.krita", "krita"],
//         "bindings": { "key1": {"keys": "ctrl+z"},
//                       "dial-cw": {"keys": "]"},
//                       "key9": {"command": "notify-send hi"} } } ] }
//
// Controls: "dial-button", "key1".."key17", and the two dial directions
// "dial-cw" / "dial-ccw" (+1 / -1; cw = turning right, confirmed s003).
namespace huipad::model::keymap {

// ── Actions ─────────────────────────────────────────────────────────────────
// keys:    a chord, "ctrl+shift+z". Held while the control is held (so "space"
//          is hold-to-pan); a dial step taps it.
// wheel:   scroll by N detents (+ = up).
// command: run with sh -c, as the user, on press.
struct Action {
    enum class Kind { Keys, Wheel, Command } kind = Kind::Keys;
    std::string keys;          // Keys: as written in the file
    std::vector<int> codes;    // Keys: evdev KEY_* codes, press order
    int wheel = 0;             // Wheel
    std::string command;       // Command
};

// ── Chords ──────────────────────────────────────────────────────────────────
// "ctrl+shift+z" -> {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}. Case-insensitive.
// Unknown names -> nullopt and `bad` names the part that failed.
std::optional<std::vector<int>> parse_chord(std::string_view chord, std::string* bad = nullptr);
int key_code(std::string_view name);   // 0 if unknown
// Every code any chord can produce -- the uinput device advertises these.
std::vector<int> all_key_codes();

// ── Controls ────────────────────────────────────────────────────────────────
inline constexpr std::string_view kDialCw  = "dial-cw";
inline constexpr std::string_view kDialCcw = "dial-ccw";
// kd100 control id -> "dial-button" / "key7".
std::string control_key(int control);
bool is_control_key(std::string_view name);

// ── Profiles ────────────────────────────────────────────────────────────────
struct Profile {
    std::string name;
    std::vector<std::string> apps;           // empty = the System profile
    std::map<std::string, Action> bindings;  // control key -> action
};

struct Keymap {
    std::vector<Profile> profiles;

    // The profile that applies for an app id ("" = no app known): the first
    // app profile listing it (case-insensitive), else System, else null.
    // `app` may be several candidate ids, one per line, best first (s004).
    const Profile* profile_for(std::string_view app) const;
    const Profile* system() const;
    // Layered lookup (see top). Null = do nothing.
    const Action* resolve(std::string_view control, std::string_view app) const;
};

// JSON <-> Keymap. parse() never throws: on any error it returns nullopt and
// `error` says where ("profiles[1].bindings.key3: unknown key 'ctlr'").
std::optional<Keymap> parse(std::string_view json, std::string& error);
std::string serialize(const Keymap& km);

// The starter keymap written on first run: System (dial scrolls), Krita, Klimt.
Keymap defaults();

}  // namespace huipad::model::keymap
