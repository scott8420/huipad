#include "AppPicker.hpp"
#include "model/KeymapStore.hpp"

#include <giomm/appinfo.h>
#include <giomm/file.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>
#include <gtkmm/box.h>
#include <gtkmm/image.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separator.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace huipad {

namespace {
const char* kSelf = "io.github.scott8420.Huipad";

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A desktop id without ".desktop".
std::string bare(std::string id) {
    if (id.size() > 8 && id.ends_with(".desktop")) id.resize(id.size() - 8);
    return id;
}

struct App {
    std::string name, id;                 // display name, desktop id (bare)
    std::vector<std::string> ids;         // what the profile lists
    Glib::RefPtr<Gio::Icon> icon;
};

// Desktop id first; the program's name too (an X11 / XWayland window's class
// is usually that), unless it is a launcher (flatpak, env, sh, ...).
App app_of(const Glib::RefPtr<Gio::AppInfo>& info) {
    App a;
    a.name = info->get_display_name();
    a.id = bare(info->get_id());
    a.icon = info->get_icon();
    a.ids.push_back(a.id);
    const std::string exe = std::filesystem::path(std::string(info->get_executable())).filename().string();
    static const std::vector<std::string> launchers = {"flatpak", "env", "sh", "bash", "snap", "gio", "python3", "java"};
    if (!exe.empty() && exe.find(' ') == std::string::npos &&
        std::find(launchers.begin(), launchers.end(), exe) == launchers.end() && lower(exe) != lower(a.id))
        a.ids.push_back(exe);
    return a;
}
}  // namespace

AppPicker::AppPicker() {
    set_name("shell.app_picker");
    auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
    box->set_margin(8);
    box->set_size_request(320, -1);
    m_search.set_placeholder_text("Find an app");
    m_search.signal_search_changed().connect([this] { fill(); });
    box->append(m_search);

    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_min_content_height(300);
    scroll->set_max_content_height(380);
    m_list.set_selection_mode(Gtk::SelectionMode::NONE);
    m_list.set_activate_on_single_click(true);
    m_list.signal_row_activated().connect([this](Gtk::ListBoxRow* row) {
        if (!row) return;
        const std::string ids = row->get_name();       // "id1\nid2"
        auto* label = dynamic_cast<Gtk::Label*>(row->get_data("picker-name") ? static_cast<Gtk::Widget*>(row->get_data("picker-name")) : nullptr);
        pick(label ? std::string(label->get_text()) : ids, model::keymap::verbs::split_apps(ids));
    });
    scroll->set_child(m_list);
    box->append(*scroll);

    box->append(*Gtk::make_managed<Gtk::Separator>());
    auto typed_label = Gtk::make_managed<Gtk::Label>("Or type an app id (Enter)");
    typed_label->set_xalign(0.0f);
    typed_label->add_css_class("picker-head");
    box->append(*typed_label);
    m_typed.set_placeholder_text("org.inkscape.Inkscape, inkscape");
    m_typed.signal_activate().connect([this] {
        const auto ids = model::keymap::verbs::split_apps(std::string(m_typed.get_text()));
        if (ids.empty()) return;
        std::string name = ids.front();
        if (const auto dot = name.rfind('.'); dot != std::string::npos && dot + 1 < name.size()) name = name.substr(dot + 1);
        pick(name, ids);
    });
    box->append(m_typed);
    set_child(*box);

    signal_show().connect([this] {
        m_search.set_text("");
        m_typed.set_text("");
        fill();
        m_search.grab_focus();
    });
    watch_focus();
}

void AppPicker::pick(const std::string& name, const std::vector<std::string>& apps) {
    popdown();
    if (on_pick && !apps.empty()) on_pick(name, apps);
}

// huipadd's focus file: whenever the user goes to another app and back, that
// app is "recent" -- the quickest way to the app they mean.
void AppPicker::watch_focus() {
    const auto path = Glib::build_filename(Glib::get_user_runtime_dir(), "huipad", "focus");
    auto dir = Gio::File::create_for_path(Glib::path_get_dirname(path));
    try {
        dir->make_directory_with_parents();
    } catch (const Glib::Error&) {}
    try {
        m_monitor = dir->monitor_directory(Gio::FileMonitorFlags::WATCH_MOVES);
        m_monitor->signal_changed().connect(
            [this](const Glib::RefPtr<Gio::File>& f, const Glib::RefPtr<Gio::File>& other, Gio::FileMonitor::Event) {
                const auto is_focus = [](const Glib::RefPtr<Gio::File>& x) { return x && x->get_basename() == "focus"; };
                if (is_focus(f) || is_focus(other)) read_focus();
            });
    } catch (const Glib::Error&) {}
    read_focus();
}

void AppPicker::read_focus() {
    std::string text;
    try {
        text = Glib::file_get_contents(Glib::build_filename(Glib::get_user_runtime_dir(), "huipad", "focus"));
    } catch (const Glib::Error&) { return; }
    const auto ids = model::keymap::verbs::split_apps(text);
    if (ids.empty() || ids.front() == kSelf) return;
    std::erase(m_recent, ids.front());
    m_recent.insert(m_recent.begin(), ids.front());
    if (m_recent.size() > 6) m_recent.resize(6);
}

void AppPicker::fill() {
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    const std::string q = lower(std::string(m_search.get_text()));

    std::vector<App> apps;
    for (const auto& info : Gio::AppInfo::get_all())
        if (info && info->should_show() && bare(info->get_id()) != kSelf) apps.push_back(app_of(info));
    std::sort(apps.begin(), apps.end(), [](const App& a, const App& b) { return lower(a.name) < lower(b.name); });

    const auto matches = [&](const App& a) {
        return q.empty() || lower(a.name).find(q) != std::string::npos || lower(a.id).find(q) != std::string::npos;
    };
    const auto head = [&](const char* text) {
        auto row = Gtk::make_managed<Gtk::ListBoxRow>();
        row->set_activatable(false);
        row->set_selectable(false);
        auto l = Gtk::make_managed<Gtk::Label>(text);
        l->set_xalign(0.0f);
        l->add_css_class("picker-head");
        row->set_child(*l);
        m_list.append(*row);
    };
    const auto add = [&](const App& a) {
        auto row = Gtk::make_managed<Gtk::ListBoxRow>();
        row->add_css_class("picker-row");
        std::string ids;
        for (const auto& i : a.ids) ids += (ids.empty() ? "" : "\n") + i;
        row->set_name(ids);
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        auto img = Gtk::make_managed<Gtk::Image>();
        if (a.icon) img->set(a.icon); else img->set_from_icon_name("application-x-executable");
        img->set_pixel_size(28);
        auto text = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 0);
        auto name = Gtk::make_managed<Gtk::Label>(a.name);
        name->set_xalign(0.0f);
        name->add_css_class("picker-name");
        name->set_ellipsize(Pango::EllipsizeMode::END);
        auto id = Gtk::make_managed<Gtk::Label>(a.id);
        id->set_xalign(0.0f);
        id->add_css_class("picker-id");
        id->set_ellipsize(Pango::EllipsizeMode::END);
        text->append(*name);
        text->append(*id);
        box->append(*img);
        box->append(*text);
        row->set_child(*box);
        row->set_data("picker-name", name);
        m_list.append(*row);
    };

    // Recently focused: matched to an installed app if we can, else the bare id.
    std::vector<App> recent;
    for (const auto& r : m_recent) {
        auto it = std::find_if(apps.begin(), apps.end(), [&](const App& a) {
            return lower(a.id) == lower(r) || std::any_of(a.ids.begin(), a.ids.end(), [&](const std::string& i) { return lower(i) == lower(r); });
        });
        std::string shown = r;   // "org.gnome.Ptyxis" -> "Ptyxis"
        if (const auto dot = shown.rfind('.'); dot != std::string::npos && dot + 1 < shown.size()) shown = shown.substr(dot + 1);
        App a = it != apps.end() ? *it : App{shown, r, {r}, {}};
        if (matches(a)) recent.push_back(a);
    }
    if (!recent.empty()) {
        head("JUST USED");
        for (const auto& a : recent) add(a);
        head("ALL APPS");
    }
    int shown = static_cast<int>(recent.size());
    for (const auto& a : apps) if (matches(a)) { add(a); ++shown; }
    if (shown == 0) head("NO APP CALLED THAT -- TYPE ITS ID BELOW");
}

}  // namespace huipad
