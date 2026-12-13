#pragma once
#include "widgets/Widgets.hpp"
#include "AppPicker.hpp"
#include <giomm/filemonitor.h>
#include "KeypadPage.hpp"   // s005: the keypad page (M4)

#include <gtkmm/applicationwindow.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include <memory>
#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the app window, AND the split-class exemplar.
//
// s006: Cairn's demo pages are gone. The window is huipad's own: the profiles
// down the left (System, then each app profile -- Rouster's frosted sidebar),
// the Keypad page on the right, showing the profile picked there.
//
// This class is split across TUs by CATEGORY OF CODE, not by feature (CANON:
// "vocabulary first, file layout second" + "the header is the index"). Every
// method carries a trailing `// category: ...` tag naming the file its body
// lives in.
//
//   Zones    -- construction: window, header, sidebar, menu.  Shell_zones.cpp
//   Bindings -- actions, the window's undo keys.             Shell_bindings.cpp
//   Handlers -- what a user action does (on_*).              Shell_handlers.cpp
//   Helpers  -- sync / orchestration.                        Shell_helpers.cpp
//   Glue     -- the ctor + build_ui().                       Shell.cpp
//
//   "Where does Ctrl+Z go?"        -> Shell_bindings.cpp + Shell_handlers.cpp (on_undo)
//   "Where is the profile list?"   -> Shell_zones.cpp (build_sidebar) + Shell_helpers.cpp (rebuild_profiles)
//   "Where does the colour come from?" -> Shell_helpers.cpp (apply_tint) + resources/look.css
// ─────────────────────────────────────────────────────────────────────────────
namespace huipad {

class AboutWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                             // category: glue

private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                          // category: zone: window + sidebar + page
    void build_sidebar();                        // category: zone: brand + PROFILES list
    Glib::RefPtr<Gio::Menu> build_menu();        // category: zone: hamburger model

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                         // category: bindings: actions + the window's undo keys

    // ── handlers ───────────────────────────────────────────────────────────
    void on_undo();                              // category: handler: Ctrl+Z / menu / button
    void on_redo();                              // category: handler: Ctrl+Shift+Z, Ctrl+Y / menu / button
    void on_profile_row(Gtk::ListBoxRow* row);   // category: handler: a profile picked on the left
    void on_dump_registry();                     // category: handler: print the live widget tree
    void on_about();                             // category: handler: the About window
    void on_shortcuts();                         // category: handler: the keyboard reference

    // ── helpers ────────────────────────────────────────────────────────────
    void rebuild_profiles();                     // category: helper: the left list from the keymap
    void apply_tint(const std::string& tint);    // category: helper: window.look.tint-<name>
    void update_undo_ui();                       // category: helper: Undo / Redo say what they'd do
    bool focus_is_text() const;                  // category: helper: the keyboard is in a text box
    void restore_size();                         // category: glue: window.json -> default size / maximized
    bool on_close();                             // category: handler: save the size, then close
    void watch_daemon();                         // category: glue: huipadd's active / hint files (s007)
    void read_active(bool follow);
    void read_press();   // s011: the live pad               // category: helper: mark the live profile; follow a hand switch

    widgets::Button     m_logo_button;   // frameless brand mark; opens About
    widgets::MenuButton m_menu_button;

    widgets::Box     m_body;       // horizontal: sidebar | page
    widgets::Box     m_sidebar;    // vertical: brand, section, list
    widgets::Label   m_brand;
    widgets::ListBox m_profile_list;
    bool             m_painting = false;   // rebuilding the list: not a user choice
    std::string      m_tint;               // the window's tint class now

    widgets::MenuButton m_add_profile;   // s007: "+ Add app profile" -> AppPicker
    AppPicker*       m_picker = nullptr;  // managed by m_add_profile
    std::string      m_active;            // the profile huipadd uses now ("" = unknown)
    bool             m_active_pinned = false;
    Glib::RefPtr<Gio::FileMonitor> m_daemon_watch;

    KeypadPage       m_keypad;

    Glib::RefPtr<Gio::Menu>         m_edit_menu;   // Undo / Redo items, re-labelled live
    Glib::RefPtr<Gio::SimpleAction> m_act_undo, m_act_redo;

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace huipad
