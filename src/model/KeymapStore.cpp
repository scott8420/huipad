#include "model/KeymapStore.hpp"
#include "model/Look.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <cctype>

namespace huipad::model::keymap {

std::pair<std::string, std::string> Store::split(const Id& id) {
    const auto nl = id.find('\n');
    if (nl == std::string::npos) return {id, {}};
    return {id.substr(0, nl), id.substr(nl + 1)};
}

const Profile* Store::profile(const std::string& name) const {
    for (const auto& p : m_km.profiles)
        if (p.name == name) return &p;
    return nullptr;
}

std::optional<Store::Value> Store::get(const Id& id) const {
    const auto [prof, ctl] = split(id);
    if (ctl.empty()) {   // a profile record
        for (std::size_t i = 0; i < m_km.profiles.size(); ++i)
            if (m_km.profiles[i].name == prof) return Placed{m_km.profiles[i], static_cast<int>(i)};
        return std::nullopt;
    }
    if (auto a = binding(id)) return Value{*a};
    return std::nullopt;
}

std::optional<Action> Store::binding(const Id& id) const {
    const auto [prof, ctl] = split(id);
    if (ctl.empty()) return std::nullopt;
    const Profile* p = profile(prof);
    if (!p) return std::nullopt;
    const auto it = p->bindings.find(ctl);
    if (it == p->bindings.end()) return std::nullopt;
    return it->second;
}

void Store::put(const Id& id, const std::optional<Value>& v) {
    if (m_loading == 0 && m_door && !m_door()) ++m_strays;   // the gate
    const auto [prof, ctl] = split(id);
    auto& ps = m_km.profiles;
    if (ctl.empty()) {
        // The whole profile: out of the list, then (if any) back in at its place.
        for (auto it = ps.begin(); it != ps.end(); ++it)
            if (it->name == prof) { ps.erase(it); break; }
        if (v) {
            const Placed& pl = std::get<Placed>(*v);
            const auto at = std::min<std::size_t>(static_cast<std::size_t>(std::max(pl.index, 0)), ps.size());
            ps.insert(ps.begin() + static_cast<std::ptrdiff_t>(at), pl.profile);
        }
    } else {
        for (auto& p : ps) {
            if (p.name != prof) continue;
            if (v) p.bindings[ctl] = std::get<Action>(*v);
            else   p.bindings.erase(ctl);
            break;
        }
    }
    if (m_changed) m_changed();
}

void Store::load(Keymap km) {
    if (m_loading == 0 && m_door && !m_door()) ++m_strays;
    m_km = std::move(km);
    if (m_changed) m_changed();
}

namespace verbs {
namespace {
std::string where(const std::string& profile, const std::string& control) {
    return control_label(control) + " in " + profile;
}
bool write(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
           const std::string& label, std::optional<Action> a) {
    if (!s.profile(profile) || !is_control_key(control)) return false;
    const auto id = Store::id(profile, control);
    // A new action keeps the key's colour (s006) and name (s013): they are the key's.
    if (a)
        if (const auto old = s.binding(id)) {
            if (a->color.empty()) a->color = old->color;
            if (a->label.empty()) a->label = old->label;
        }
    return j.run(label, {id}, [&] { s.put(id, a ? std::optional<Store::Value>(*a) : std::nullopt); });
}

std::string lower(std::string v) {
    for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v;
}

// One profile record changed by `edit`, as one step.
template <class Edit>
bool edit_profile(KeymapJournal& j, Store& s, const std::string& name, const std::string& label, Edit&& edit) {
    const auto id = Store::profile_id(name);
    auto v = s.get(id);
    if (!v) return false;
    Placed pl = std::get<Placed>(*v);
    if (!edit(pl.profile)) return false;
    return j.run(label, {id}, [&] { s.put(id, Store::Value{pl}); });
}
}  // namespace

bool set_keys(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
              const std::string& chord, std::string* error) {
    std::string bad;
    auto codes = parse_chord(chord, &bad);
    if (!codes) {
        if (error) *error = bad.empty() ? "Type a shortcut, like ctrl+z." : "“" + bad + "” isn't a key huipad can send.";
        return false;
    }
    Action a;
    a.kind = Action::Kind::Keys;
    a.keys = normalize_chord(chord);
    a.codes = *codes;
    return write(j, s, profile, control, where(profile, control) + ": " + pretty_chord(a.keys), a);
}

bool set_wheel(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control, int steps) {
    if (steps == 0) return false;
    Action a;
    a.kind = Action::Kind::Wheel;
    a.wheel = steps;
    return write(j, s, profile, control, where(profile, control) + ": " + describe(a), a);
}

bool set_command(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
                 const std::string& command) {
    std::string c = command;
    while (!c.empty() && (c.back() == ' ' || c.back() == '\n')) c.pop_back();
    while (!c.empty() && (c.front() == ' ' || c.front() == '\n')) c.erase(c.begin());
    if (c.empty()) return false;
    Action a;
    a.kind = Action::Kind::Command;
    a.command = c;
    return write(j, s, profile, control, where(profile, control) + ": run", a);
}

bool set_color(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
               const std::string& color) {
    if (!color.empty() && !is_color(color)) return false;
    auto a = s.binding(Store::id(profile, control));
    if (!a) return false;
    a->color = color;
    if (!s.profile(profile) || !is_control_key(control)) return false;
    const auto id = Store::id(profile, control);
    return j.run((color.empty() ? "Reset colour of " : "Colour of ") + where(profile, control), {id},
                 [&] { s.put(id, Store::Value{*a}); });
}

bool set_label(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
               const std::string& label) {
    std::string l = label;
    while (!l.empty() && l.back() == ' ') l.pop_back();
    while (!l.empty() && l.front() == ' ') l.erase(l.begin());
    if (!valid_label(l)) return false;
    if (!s.profile(profile) || !is_control_key(control)) return false;
    const auto id = Store::id(profile, control);
    auto a = s.binding(id);
    if (!a || a->label == l) return false;
    a->label = l;
    return j.run((l.empty() ? "Clear name of " : "Name of ") + where(profile, control), {id},
                 [&] { s.put(id, Store::Value{*a}); });
}

bool clear(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control) {
    return write(j, s, profile, control, "Clear " + where(profile, control), std::nullopt);
}

bool set_switch(KeymapJournal& j, Store& s, const std::string& profile, const std::string& control,
                const std::string& target) {
    if (target != "next" && target != "auto" && !s.profile(target)) return false;
    Action a;
    a.kind = Action::Kind::Profile;
    a.profile = target;
    return write(j, s, profile, control, where(profile, control) + ": " + describe(a), a);
}

std::vector<std::string> split_apps(std::string_view text) {
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&] {
        while (!cur.empty() && cur.back() == ' ') cur.pop_back();
        std::size_t b = 0;
        while (b < cur.size() && cur[b] == ' ') ++b;
        cur = cur.substr(b);
        if (cur.size() > 8 && cur.ends_with(".desktop")) cur.resize(cur.size() - 8);
        if (!cur.empty()) {
            bool dup = false;
            for (const auto& o : out) dup = dup || lower(o) == lower(cur);
            if (!dup) out.push_back(cur);
        }
        cur.clear();
    };
    for (char c : text) {
        if (c == ',' || c == '\n' || c == '\r' || c == ';' || c == '\t') flush();
        else cur += c;
    }
    flush();
    return out;
}

std::string free_name(const Store& s, const std::string& want) {
    std::string base = want;
    while (!base.empty() && (base.back() == ' ' || base.back() == '\n')) base.pop_back();
    if (!valid_profile_name(base)) base = "App";
    if (!s.profile(base)) return base;
    for (int n = 2;; ++n) {
        const std::string c = base + " " + std::to_string(n);
        if (!s.profile(c)) return c;
    }
}

namespace {
bool check_apps(const std::vector<std::string>& apps, std::string* error) {
    if (apps.empty()) { if (error) *error = "An app profile needs at least one app id."; return false; }
    for (const auto& a : apps)
        if (a.find(' ') != std::string::npos) {
            if (error) *error = "“" + a + "” has a space in it; app ids don't. Separate ids with commas.";
            return false;
        }
    return true;
}
}  // namespace

bool add_profile(KeymapJournal& j, Store& s, const std::string& name, const std::vector<std::string>& apps,
                 std::string* error) {
    if (!valid_profile_name(name)) { if (error) *error = "That name won't do: one line, up to 40 characters."; return false; }
    if (s.profile(name)) { if (error) *error = "There is a profile called “" + name + "” already."; return false; }
    if (!check_apps(apps, error)) return false;
    Placed pl{Profile{name, apps, {}, {}}, static_cast<int>(s.keymap().profiles.size())};
    const auto id = Store::profile_id(name);
    return j.run("Add profile “" + name + "”", {id}, [&] { s.put(id, Store::Value{pl}); });
}

bool import_profiles(KeymapJournal& j, Store& s, std::vector<Profile> profiles,
                     std::vector<std::string>* added, std::vector<std::string>* notes) {
    if (profiles.empty()) return false;
    // Names first: free against the keymap and against the earlier imports.
    std::map<std::string, std::string> renamed;   // name in the file -> name here
    std::set<std::string> taken;
    for (auto& p : profiles) {
        if (p.apps.empty() || !check_apps(p.apps, nullptr)) return false;
        const std::string base = valid_profile_name(p.name) ? p.name : std::string("Imported");
        std::string name = base;
        for (int n = 2; s.profile(name) || taken.count(name); ++n) name = base + " " + std::to_string(n);
        taken.insert(name);
        renamed[p.name] = name;
        if (notes && name != p.name) notes->push_back("“" + p.name + "” is here already: imported as “" + name + "”.");
        p.name = name;
    }
    for (auto& p : profiles)
        for (auto it = p.bindings.begin(); it != p.bindings.end();) {
            Action& a = it->second;
            if (a.kind == Action::Kind::Profile && a.profile != "next" && a.profile != "auto") {
                if (auto r = renamed.find(a.profile); r != renamed.end()) a.profile = r->second;
                else if (!s.profile(a.profile)) {
                    if (notes) notes->push_back(control_label(it->first) + " in “" + p.name + "” went to profile “" +
                                                a.profile + "”, which isn't here: left out.");
                    it = p.bindings.erase(it);
                    continue;
                }
            }
            ++it;
        }
    std::vector<Store::Id> ids;
    for (const auto& p : profiles) ids.push_back(Store::profile_id(p.name));
    const int at = static_cast<int>(s.keymap().profiles.size());
    const std::string label = profiles.size() == 1 ? "Import “" + profiles[0].name + "”"
                                                   : "Import " + std::to_string(profiles.size()) + " profiles";
    const bool ok = j.run(label, ids, [&] {
        for (std::size_t i = 0; i < profiles.size(); ++i)
            s.put(ids[i], Store::Value{Placed{profiles[i], at + static_cast<int>(i)}});
    });
    if (ok && added) for (const auto& p : profiles) added->push_back(p.name);
    return ok;
}

bool rename_profile(KeymapJournal& j, Store& s, const std::string& from, const std::string& to,
                    std::string* error) {
    if (from == to) return false;
    const auto v = s.get(Store::profile_id(from));
    if (!v) return false;
    if (!valid_profile_name(to)) { if (error) *error = "That name won't do: one line, up to 40 characters."; return false; }
    if (s.profile(to)) { if (error) *error = "There is a profile called “" + to + "” already."; return false; }
    Placed pl = std::get<Placed>(*v);
    pl.profile.name = to;
    const auto old_id = Store::profile_id(from), new_id = Store::profile_id(to);
    // New in at the old place, then the old one out: it lands where it was.
    return j.run("Rename “" + from + "” to “" + to + "”", {old_id, new_id}, [&] {
        s.put(new_id, Store::Value{pl});
        s.put(old_id, std::nullopt);
    });
}

bool delete_profile(KeymapJournal& j, Store& s, const std::string& name) {
    const Profile* p = s.profile(name);
    if (!p || p->apps.empty()) return false;   // System stays
    const auto id = Store::profile_id(name);
    return j.run("Delete profile “" + name + "”", {id}, [&] { s.put(id, std::nullopt); });
}

bool set_apps(KeymapJournal& j, Store& s, const std::string& name, const std::vector<std::string>& apps,
              std::string* error) {
    const Profile* p = s.profile(name);
    if (!p) return false;
    if (p->apps.empty()) { if (error) *error = "System is for every app; it lists none."; return false; }
    if (!check_apps(apps, error)) return false;
    return edit_profile(j, s, name, "Apps of “" + name + "”", [&](Profile& q) {
        if (q.apps == apps) return false;
        q.apps = apps;
        return true;
    });
}

bool set_tint(KeymapJournal& j, Store& s, const std::string& name, const std::string& tint) {
    if (!tint.empty() && !look::is_tint(tint)) return false;
    return edit_profile(j, s, name, (tint.empty() ? "Automatic colour for “" : "Colour of “") + name + "”",
                        [&](Profile& q) {
                            if (q.tint == tint) return false;
                            q.tint = tint;
                            return true;
                        });
}

const std::vector<Verb>& table() {
    static const std::vector<Verb> t = {
        {"set_keys", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_keys(j, s, p, c, "ctrl+shift+k"); }},
        {"set_wheel", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_wheel(j, s, p, c, 3); }},
        {"set_command", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_command(j, s, p, c, "notify-send hi"); }},
        {"set_color", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_color(j, s, p, c, "#ff40a0"); }},
        {"set_label", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_label(j, s, p, c, "Named"); }},
        {"import_profiles", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             Profile p = *s.profile(Store::split(f).first);
             if (p.apps.empty()) p.apps = {"org.example.Imported"};
             import_profiles(j, s, {p}); }},
        {"clear", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); clear(j, s, p, c); }},
        {"set_switch", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             const auto [p, c] = Store::split(f); set_switch(j, s, p, c, "next"); }},
        {"add_profile", [](KeymapJournal& j, Store& s, const Store::Id&) {
             add_profile(j, s, "Inkscape", {"org.inkscape.Inkscape", "inkscape"}); }},
        {"rename_profile", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             rename_profile(j, s, Store::split(f).first, "Renamed"); }},
        {"delete_profile", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             delete_profile(j, s, Store::split(f).first); }},
        {"set_apps", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             set_apps(j, s, Store::split(f).first, {"org.example.App", "example"}); }},
        {"set_tint", [](KeymapJournal& j, Store& s, const Store::Id& f) {
             set_tint(j, s, Store::split(f).first, "lime"); }},
    };
    return t;
}
}  // namespace verbs

}  // namespace huipad::model::keymap
