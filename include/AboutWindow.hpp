#pragma once
#include <gtkmm/window.h>

// ─────────────────────────────────────────────────────────────────────────────
// AboutWindow -- Huipad's About box (s009, Scott: "a logo and an about with
// all the tabs"). A custom Gtk::Window (Gtk::AboutDialog is deprecated in
// GTK4), opened as a hide-on-close singleton (CANON: "Lifetime shape is
// design"): built once, the X hides it, it never destructs mid-session.
//
// Tabs (a Gtk::Stack with a switcher in the header):
//   About    the colour logo, version, what it is, the project link
//   Credits  who made it and what it is built on
//   Licence  the MIT licence, from the bundled LICENSE
//   System   versions, the keypad (wired / dongle / not found), huipadd's live
//            profile, the files -- with Copy, for bug reports. Refreshed each
//            time the window is shown.
// ─────────────────────────────────────────────────────────────────────────────
namespace Gtk { class Label; }

namespace huipad {

class AboutWindow : public Gtk::Window {
public:
    explicit AboutWindow(Gtk::Window& parent);
    ~AboutWindow() override;

private:
    void refresh_system();          // the System tab's text, now
    Gtk::Label* m_system = nullptr; // managed by the stack
};

}  // namespace huipad
