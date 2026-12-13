#pragma once
// AppPicker -- s007: "Add app profile". A popover listing the apps that were
// just in focus (read from huipadd's focus file while Huipad runs) and every
// installed app (Gio::AppInfo), with a search line; or type an id by hand.
// Picking one hands back a display name and its app ids; the Shell makes the
// profile (KeypadPage::add_profile, an undoable verb).
#include <giomm/filemonitor.h>
#include <gtkmm/entry.h>
#include <gtkmm/listbox.h>
#include <gtkmm/popover.h>
#include <gtkmm/searchentry.h>

#include <functional>
#include <string>
#include <vector>

namespace huipad {

class AppPicker : public Gtk::Popover {
public:
    AppPicker();
    // name: what to call the profile; apps: its ids, best first.
    std::function<void(const std::string& name, const std::vector<std::string>& apps)> on_pick;

    // The apps seen in focus while Huipad ran, newest first (not Huipad).
    const std::vector<std::string>& recent() const { return m_recent; }

private:
    void fill();                       // the list, from recent + installed
    void watch_focus();
    void read_focus();
    void pick(const std::string& name, const std::vector<std::string>& apps);

    Gtk::SearchEntry m_search;
    Gtk::ListBox     m_list;
    Gtk::Entry       m_typed;
    std::vector<std::string> m_recent;
    Glib::RefPtr<Gio::FileMonitor> m_monitor;
};

}  // namespace huipad
