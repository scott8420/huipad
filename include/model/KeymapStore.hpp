#pragma once
// model/KeymapStore -- the keypad page's model: the keymap as an undo store.
// GTK-free. The shape is the undo stone's (model/Stones.hpp, docs/undo.md):
//
//   * a record is ONE binding: (profile, control) -> Action, absent = unbound
//     (an app profile then falls through to System);
//   * get / put by id and by value, so the journal records two pictures;
//   * every user choice on the page is a verb here, through Journal::run (the
//     ONE DOOR), and is listed in verbs(), which the selftest walks;
//   * put() counts a write made with the door shut (strays()); loading the
//     file is the one honest exception (Loading scope).
//
// The page saves the whole keymap to keymap.json after each change; huipadd
// reloads it on save.
#include "model/Keymap.hpp"
#include "model/Undo.hpp"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace huipad::model::keymap {

// s007: a record is one of two things.
//   "<profile>\n<control>" -> the binding (an Action)
//   "<profile>"            -> the whole profile and its place in the list
//                             (add / rename / delete / apps / tint)
// A profile name never holds a newline (valid_profile_name), so the two
// kinds of id can't be confused.
struct Placed {
    Profile profile;
    int     index = 0;   // its place in the list
    bool operator==(const Placed&) const = default;
};

class Store {
public:
    using Id    = std::string;
    using Value = std::variant<Action, Placed>;

    static Id id(const std::string& profile, const std::string& control) { return profile + "\n" + control; }
    static Id profile_id(const std::string& profile) { return profile; }
    static std::pair<std::string, std::string> split(const Id& id);

    // ── the journal's contract ──────────────────────────────────────────────
    std::optional<Value> get(const Id& id) const;
    void put(const Id& id, const std::optional<Value>& v);
    // The binding at a binding id (nullopt = unbound, or not a binding id).
    std::optional<Action> binding(const Id& id) const;

    // ── reading ─────────────────────────────────────────────────────────────
    const Keymap& keymap() const { return m_km; }
    const Profile* profile(const std::string& name) const;

    // ── loading (not a user choice) ─────────────────────────────────────────
    struct Loading {
        explicit Loading(Store& s) : m_s(s) { ++m_s.m_loading; }
        ~Loading() { --m_s.m_loading; }
        Store& m_s;
    };
    void load(Keymap km);   // replaces everything; needs a Loading scope

    // ── the one-door guard + repaint hook ───────────────────────────────────
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    void set_on_change(std::function<void()> f) { m_changed = std::move(f); }

private:
    Keymap                m_km;
    int                   m_strays = 0;
    int                   m_loading = 0;
    std::function<bool()> m_door;
    std::function<void()> m_changed;
};

using KeymapJournal = Journal<Store>;

// ── the verbs: every user choice the keypad page offers ─────────────────────
namespace verbs {
// A chord ("ctrl+z"). false + `error` when it can't be sent (unknown key).
bool set_keys(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
              const std::string& chord, std::string* error = nullptr);
bool set_wheel(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control, int steps);
bool set_command(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
                 const std::string& command);
// The key's colour on the page ("#rrggbb", "" = back to the colour of its
// kind). Only a bound key has one; refused on an unbound key.
// s013: the key's name on the page ("" = back to what it does). Only a key
// this profile binds; one line, at most 24 characters.
bool set_label(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
               const std::string& label);
bool set_color(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
               const std::string& color);
// Unbind: an app profile falls back to System for this control.
bool clear(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control);
// Make the control switch profile by hand (s007): target "next", "auto" or
// a profile's name.
bool set_switch(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
                const std::string& target);

// ── profiles (s007) ─────────────────────────────────────────────────────────
// An app profile, at the end of the list, binding nothing yet (every key
// falls back to System). Refused: a bad or taken name, no app ids.
bool add_profile(KeymapJournal& j, Store& s, const std::string& name, const std::vector<std::string>& apps,
                 std::string* error = nullptr);
bool rename_profile(KeymapJournal& j, Store& s, const std::string& from, const std::string& to,
                    std::string* error = nullptr);
// System can't be deleted.
bool delete_profile(KeymapJournal& j, Store& s, const std::string& name);
// An app profile's ids (at least one); System has none.
bool set_apps(KeymapJournal& j, Store& s, const std::string& name, const std::vector<std::string>& apps,
              std::string* error = nullptr);
// "" = automatic, else one of model::look::tints().
bool set_tint(KeymapJournal& j, Store& s, const std::string& name, const std::string& tint);
// "org.kde.krita, krita" / one per line -> {"org.kde.krita", "krita"}:
// trimmed, ".desktop" dropped, duplicates (any case) dropped.
// s014: add imported app profiles, as one step. A name already taken gets a
// number ("Krita 2"); a key that switches to a profile that isn't here (nor
// in the import) is left out, with a note. `added` gets the names used.
bool import_profiles(KeymapJournal& j, Store& s, std::vector<Profile> profiles,
                     std::vector<std::string>* added = nullptr, std::vector<std::string>* notes = nullptr);
std::vector<std::string> split_apps(std::string_view text);
// A name for a new profile from an app's display name: itself, or
// "Name 2", "Name 3", ... if taken.
std::string free_name(const Store& s, const std::string& want);

// The verb table the selftest walks. `first` is a binding id that exists,
// in an app profile.
struct Verb {
    std::string name;
    std::function<void(KeymapJournal&, Store&, const Store::Id& first)> run;
};
const std::vector<Verb>& table();
}  // namespace verbs

}  // namespace huipad::model::keymap
