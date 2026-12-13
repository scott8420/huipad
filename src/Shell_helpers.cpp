#include "Shell.hpp"
#include "Log.hpp"
#include "model/Keymap.hpp"
#include "model/WindowState.hpp"

#include <filesystem>

#include <giomm/file.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>

#include <gtkmm/editable.h>
#include <gtkmm/label.h>
#include <gtkmm/textview.h>

// Shell_helpers.cpp -- HELPERS. Reusable sync / orchestration.

namespace huipad {

// The left list from the keymap: one row per profile, a dot in its tint, the
// apps it is for underneath. The row carries the profile's name.
void Shell::rebuild_profiles() {  // helper
    m_painting = true;
    while (auto* c = m_profile_list.get_first_child()) m_profile_list.remove(*c);
    Gtk::ListBoxRow* chosen = nullptr;
    for (const auto& p : m_keypad.profiles()) {
        auto row = Gtk::make_managed<Gtk::ListBoxRow>();
        row->set_name(p.name);
        row->add_css_class("profile-row");
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        auto dot = Gtk::make_managed<Gtk::Box>();
        dot->add_css_class("dot");
        dot->add_css_class("dot-" + m_keypad.tint_of(p.name));
        dot->set_valign(Gtk::Align::CENTER);
        auto text = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 0);
        auto name = Gtk::make_managed<Gtk::Label>(p.name);
        name->set_xalign(0.0f);
        name->add_css_class("profile-name");
        std::string apps;
        for (const auto& a : p.apps) apps += (apps.empty() ? "" : ", ") + a;
        auto sub = Gtk::make_managed<Gtk::Label>(p.apps.empty() ? "Everywhere" : apps);
        sub->set_xalign(0.0f);
        sub->set_ellipsize(Pango::EllipsizeMode::END);
        sub->set_max_width_chars(18);
        sub->add_css_class("profile-apps");
        text->append(*name);
        text->append(*sub);
        text->set_hexpand(true);
        box->append(*dot);
        box->append(*text);
        if (p.name == m_active) {   // huipadd is using this one now
            auto live = Gtk::make_managed<Gtk::Label>(m_active_pinned ? "PINNED" : "LIVE");
            live->add_css_class("profile-live");
            live->set_valign(Gtk::Align::CENTER);
            live->set_tooltip_text(m_active_pinned ? "Switched to by hand on the pad; it stays until you pick Auto"
                                                   : "The keypad is using this profile now");
            box->append(*live);
        }
        row->set_child(*box);
        row->set_tooltip_text(p.apps.empty() ? "System: every app, unless an app profile takes the key"
                                             : "When " + apps + " has focus");
        m_profile_list.append(*row);
        if (p.name == m_keypad.profile()) chosen = row;
    }
    if (chosen) m_profile_list.select_row(*chosen);
    m_painting = false;
    apply_tint(m_keypad.tint());
}

// window.look.tint-<name>: Rouster's gradient for the profile showing.
void Shell::apply_tint(const std::string& tint) {  // helper
    if (tint == m_tint) return;
    if (!m_tint.empty()) remove_css_class("tint-" + m_tint);
    m_tint = tint;
    if (!m_tint.empty()) add_css_class("tint-" + m_tint);
}

void Shell::update_undo_ui() {  // helper
    auto& j = m_keypad.journal();
    if (m_act_undo) m_act_undo->set_enabled(j.can_undo());
    if (m_act_redo) m_act_redo->set_enabled(j.can_redo());
    const std::string u = j.undo_label(), r = j.redo_label();
    if (m_edit_menu) {
        m_edit_menu->remove_all();
        m_edit_menu->append(u.empty() ? "Undo" : "Undo " + u, "win.undo");
        m_edit_menu->append(r.empty() ? "Redo" : "Redo " + r, "win.redo");
    }
}

// Is the keyboard in something that types? Then Ctrl+Z is that box's own.
bool Shell::focus_is_text() const {  // helper
    for (const Gtk::Widget* w = get_focus(); w; w = w->get_parent())
        if (dynamic_cast<const Gtk::TextView*>(w) || dynamic_cast<const Gtk::Editable*>(w)) return true;
    return false;
}

}  // namespace huipad

namespace huipad {

// huipadd's runtime files (s007): "active" = the profile in charge now (+
// pinned / auto), "hint" = a switch made by hand on the pad. The row of the
// live profile carries a badge; a hand switch also moves the page there.
void Shell::watch_daemon() {  // glue
    const auto dir = Gio::File::create_for_path(Glib::build_filename(Glib::get_user_runtime_dir(), "huipad"));
    try { dir->make_directory_with_parents(); } catch (const Glib::Error&) {}
    try {
        m_daemon_watch = dir->monitor_directory(Gio::FileMonitorFlags::WATCH_MOVES);
        m_daemon_watch->signal_changed().connect(
            [this](const Glib::RefPtr<Gio::File>& f, const Glib::RefPtr<Gio::File>& other, Gio::FileMonitor::Event) {
                const auto named = [](const Glib::RefPtr<Gio::File>& x, const char* n) { return x && x->get_basename() == n; };
                if (named(f, "press") || named(other, "press")) read_press();
                else if (named(f, "hint") || named(other, "hint")) read_active(true);
                else if (named(f, "active") || named(other, "active")) read_active(false);
            });
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::App)) lg->warn("can't watch huipadd's runtime files: {}", e.what());
    }
    read_active(false);
}

// s011: a key pressed on the pad lights up on the drawing.
void Shell::read_press() {  // helper
    std::string text;
    try {
        text = Glib::file_get_contents(Glib::build_filename(Glib::get_user_runtime_dir(), "huipad", "press"));
    } catch (const Glib::Error&) { return; }
    const std::string control = model::keymap::press_control(text);
    if (!control.empty()) m_keypad.flash(control);
}

void Shell::read_active(bool follow) {  // helper
    std::string text;
    try {
        text = Glib::file_get_contents(Glib::build_filename(Glib::get_user_runtime_dir(), "huipad", "active"));
    } catch (const Glib::Error&) { return; }
    const auto nl = text.find('\n');
    const std::string name = text.substr(0, nl);
    const bool pinned = nl != std::string::npos && text.compare(nl + 1, 6, "pinned") == 0;
    const bool changed = name != m_active || pinned != m_active_pinned;
    m_active = name;
    m_active_pinned = pinned;
    bool moved = false;
    if (follow && !name.empty() && name != m_keypad.profile()) {
        for (const auto& p : m_keypad.profiles())
            if (p.name == name) { m_keypad.set_profile(name); moved = true; }
    }
    if (changed || moved) rebuild_profiles();
}

}  // namespace huipad

namespace huipad {

namespace {
std::string window_file() {
    return Glib::build_filename(g_get_user_state_dir(), "huipad", "window.json");   // glib C API: glibmm 2.68 has no wrapper
}
}  // namespace

// The size the window had when it last closed (position: Wayland doesn't let
// an app place its window -- GNOME does).
void Shell::restore_size() {  // glue
    model::window::State st;
    std::string text, why;
    if (model::keymap::read_file(window_file(), text, why))
        if (auto s = model::window::parse(text)) st = *s;
    set_default_size(st.width, st.height);
    if (st.maximized) maximize();
}

bool Shell::on_close() {  // handler
    model::window::State st;
    st.maximized = is_maximized();
    // GTK keeps default-width/height at the un-maximized size as the user
    // resizes, so a maximized window still remembers its normal size.
    int w = 0, h = 0;
    get_default_size(w, h);
    if (w <= 0 || h <= 0) { w = get_width(); h = get_height(); }
    st.width = w;
    st.height = h;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(window_file()).parent_path(), ec);
    std::string why;
    if (!model::keymap::write_file(window_file(), model::window::serialize(st), why))
        if (auto lg = log::get(log::Area::App)) lg->warn("couldn't save the window size: {}", why);
    return false;   // close as usual
}

}  // namespace huipad
