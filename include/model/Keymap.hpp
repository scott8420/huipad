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
// profile: switch profile by hand (s007): "next" cycles Auto -> each profile
//          in turn -> Auto; "auto" goes back to following focus; any other
//          text pins that profile. huipadd shows the switch on screen.
struct Action {
    enum class Kind { Keys, Wheel, Command, Profile } kind = Kind::Keys;
    std::string keys;          // Keys: as written in the file
    std::vector<int> codes;    // Keys: evdev KEY_* codes, press order
    int wheel = 0;             // Wheel
    std::string command;       // Command
    std::string profile;       // Profile: "next", "auto" or a profile's name (s007)
    std::string color;         // the key's colour on the page, "#rrggbb"; "" = by kind (s006)
    bool operator==(const Action&) const = default;
};

// ── Chords ──────────────────────────────────────────────────────────────────
// "ctrl+shift+z" -> {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}. Case-insensitive.
// Unknown names -> nullopt and `bad` names the part that failed.
std::optional<std::vector<int>> parse_chord(std::string_view chord, std::string* bad = nullptr);
int key_code(std::string_view name);   // 0 if unknown
// " Ctrl + Z " -> "ctrl+z": lower-case, no blanks (what the file stores).
std::string normalize_chord(std::string_view chord);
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
    std::string tint;                        // the page's colour (model::look::tints()); "" = automatic (s007)
    bool operator==(const Profile&) const = default;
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
    // The same, in a given profile (a pinned one, s007); null = System only.
    const Action* resolve_in(const Profile* p, std::string_view control) const;
};

// JSON <-> Keymap. parse() never throws: on any error it returns nullopt and
// `error` says where ("profiles[1].bindings.key3: unknown key 'ctlr'").
std::optional<Keymap> parse(std::string_view json, std::string& error);
std::string serialize(const Keymap& km);

// ── For people (the keypad page, s005) ──────────────────────────────────────
// "ctrl+shift+z" -> "Ctrl+Shift+Z"; "]" stays "]"; "volumeup" -> "Volume Up".
std::string pretty_chord(std::string_view chord);
// "Ctrl+Z", "Scroll down", "Scroll up 3", "Run: notify-send hi".
std::string describe(const Action& a);
// "Key 7", "Dial button", "Dial right", "Dial left".
std::string control_label(std::string_view control);
// Recording a shortcut: an evdev code -> the chord name huipadd understands
// ("" if it can't send that key), and modifiers + a key -> "ctrl+shift+z".
std::string key_name(int code);
bool is_modifier(int code);
std::string chord_from(bool ctrl, bool shift, bool alt, bool super, int code);

// ── The drawn KD100 (Scott's keypad, s004) ──────────────────────────────────
// The key grid, 4 x 5 (the dial is drawn on its own, above). Keys 1-15 in
// reading order (assumed), 17 the tall key, 18 the wide key, 16 the small
// bottom key (pressed s004).
struct Cell { std::string control; int col, row, cols, rows; };
const std::vector<Cell>& keypad_layout();
// The drawn dial (s006): a ring with a button inside. (dx, dy) from the
// centre; inside `inner` = the button, the ring's left half = dial-ccw, its
// right half = dial-cw, outside `outer` = "" (nothing).
std::string dial_zone(double dx, double dy, double inner, double outer);
// "#3b82f6" -> true. Lower or upper case hex, exactly six digits.
bool is_color(std::string_view c);
// A profile's tint on the page (one of model::look::tints()): System is
// indigo, app profiles take the rest in turn by their place in the list.
// A profile's own tint (s007) wins when it names one.
std::string profile_tint(const Keymap& km, const std::string& profile);

// Manual switching (s007). The profile a "profile" action leads to, from the
// pinned one now ("" = Auto, following focus). "next": Auto -> first profile
// -> ... -> last -> Auto. "auto": "". A name: that profile, if it exists
// (else unchanged).
std::string next_pin(const Keymap& km, const std::string& pinned, const std::string& target);
// A name the user can give a profile: not empty, one line, at most 40
// characters, not "next" / "auto" (they mean something in a profile action).
bool valid_profile_name(std::string_view name);

// Whole-file read, and an atomic write (beside, then rename) -- the keymap
// is read by huipadd the moment it changes, so it must never be half there.
bool read_file(const std::string& path, std::string& out, std::string& why);
bool write_file(const std::string& path, const std::string& text, std::string& why);

// The starter keymap written on first run: System (dial scrolls), Krita, Klimt.
Keymap defaults();

}  // namespace huipad::model::keymap
