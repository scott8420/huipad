#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "ShortcutsDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"

// Shell_handlers.cpp -- HANDLERS. Slot bodies: what a user action actually does.

namespace huipad {

void Shell::on_undo() {  // handler: the keypad page's journal
    const auto label = m_keypad.undo();
    if (!label.empty()) if (auto lg = log::get(log::Area::Shell)) lg->info("undo: {}", label);
}

void Shell::on_redo() {  // handler
    const auto label = m_keypad.redo();
    if (!label.empty()) if (auto lg = log::get(log::Area::Shell)) lg->info("redo: {}", label);
}

// A profile picked on the left: the page shows it, the window takes its tint.
// Undo can also move the page to another profile -- the page tells us then
// (on_profiles_change -> rebuild_profiles re-selects the row).
void Shell::on_profile_row(Gtk::ListBoxRow* row) {  // handler
    if (m_painting || !row) return;
    const std::string name = row->get_name();
    m_keypad.set_profile(name);
    apply_tint(m_keypad.tint());
}

void Shell::on_dump_registry() {  // handler: print the live widget tree
    registry::dump();
}

void Shell::on_shortcuts() {  // handler: the keyboard reference
    if (!m_shortcuts) m_shortcuts = std::make_unique<ShortcutsDialog>();
    m_shortcuts->show(*this);
}

void Shell::on_about() {  // handler: the About window (hide-on-close singleton)
    if (!m_about) m_about = std::make_unique<AboutWindow>(*this);
    m_about->present();
}

}  // namespace huipad
