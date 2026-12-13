#include "Shell.hpp"
#include "AboutWindow.hpp"      // complete type for ~unique_ptr<AboutWindow> in ~Shell()
#include "ShortcutsDialog.hpp"  // ditto
#include "Log.hpp"

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass live here; every
// other method body lives in a category file (see the index in Shell.hpp).

namespace huipad {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_menu_button("shell.menu_button"),
      m_body("shell.body", Gtk::Orientation::HORIZONTAL),
      m_sidebar("shell.sidebar", Gtk::Orientation::VERTICAL),
      m_brand("shell.brand"),
      m_profile_list("shell.profiles"),
      m_add_profile("shell.add_profile"),
      m_keypad("shell.keypad") {
    set_name("shell.window");
}

Shell::~Shell() = default;

// Construct, bind, load the keymap, paint.
void Shell::build_ui() {
    build_shell();     // zone
    bind_actions();    // bindings
    m_keypad.load();   // keymap.json (or the starter)
    watch_daemon();    // the live profile (s007)
    rebuild_profiles();
    if (auto lg = log::get(log::Area::Shell)) lg->info("ready");
}

}  // namespace huipad
