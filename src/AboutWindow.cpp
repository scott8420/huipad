#include "AboutWindow.hpp"
#include "KeypadPage.hpp"
#include "Registry.hpp"
#include "model/Kd100.hpp"
#include "widgets/Widgets.hpp"

#include <gdkmm/clipboard.h>
#include <gdkmm/display.h>
#include <giomm/resource.h>
#include <glibmm/fileutils.h>
#include <glibmm/markup.h>
#include <glibmm/miscutils.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/image.h>
#include <gtkmm/label.h>
#include <gtkmm/linkbutton.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stack.h>
#include <gtkmm/stackswitcher.h>
#include <gtkmm/version.h>

#include <sys/utsname.h>

#include <string>

#ifndef HUIPAD_SESSION
#define HUIPAD_SESSION "dev"
#endif
#ifndef HUIPAD_VERSION
#define HUIPAD_VERSION "dev"
#endif

namespace huipad {

namespace {
Gtk::Label* text_label(const std::string& markup, bool dim = false) {
    auto* l = Gtk::make_managed<Gtk::Label>();
    l->set_markup(markup);
    l->set_wrap(true);
    l->set_max_width_chars(52);
    l->set_justify(Gtk::Justification::CENTER);
    if (dim) l->add_css_class("dim-label");
    return l;
}

Gtk::Box* tab_box() {
    auto* b = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 10);
    b->set_margin(24);
    return b;
}

std::string esc(const std::string& s) { return Glib::Markup::escape_text(s).raw(); }

std::string file_text(const std::string& path) {
    try { return Glib::file_get_contents(path); } catch (const Glib::Error&) { return {}; }
}
}  // namespace

AboutWindow::AboutWindow(Gtk::Window& parent) {
    set_name("shell.about");
    registry::add("shell.about", this);

    set_title("About Huipad");
    set_modal(true);
    set_resizable(true);
    set_default_size(520, 560);
    set_transient_for(parent);
    set_hide_on_close(true);   // singleton: X hides, never destructs mid-session

    auto* stack = Gtk::make_managed<Gtk::Stack>();
    stack->set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    hb->set_show_title_buttons(true);
    auto* switcher = Gtk::make_managed<Gtk::StackSwitcher>();
    switcher->set_stack(*stack);
    hb->set_title_widget(*switcher);
    set_titlebar(*hb);

    // ── About ───────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        page->set_valign(Gtk::Align::CENTER);
        auto* logo = Gtk::make_managed<widgets::Image>(widgets::unregistered, "shell.about.logo");
        logo->set_from_icon_name("io.github.scott8420.Huipad");   // the colour icon, from the bundle
        logo->set_pixel_size(128);
        page->append(*logo);
        page->append(*text_label("<span size='xx-large' weight='heavy'>Huipad</span>"));
        page->append(*text_label("Version " HUIPAD_VERSION " · " HUIPAD_SESSION, true));
        page->append(*text_label(
            "Set what each key and the dial of a <b>Huion KD100</b> do, everywhere or per app. "
            "Profiles follow the app in focus, or switch from the pad itself."));
        auto* link = Gtk::make_managed<Gtk::LinkButton>("https://github.com/scott8420/huipad", "github.com/scott8420/huipad");
        page->append(*link);
        stack->add(*page, "about", "About");
    }

    // ── Credits ─────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        page->append(*text_label("<b>Made by</b>\nScott"));
        page->append(*text_label("<b>Written with</b>\nClaude (Anthropic)"));
        page->append(*text_label(
            "<b>Built on</b>\n"
            "GTK 4 and gtkmm 4 (LGPL-2.1+)\n"
            "spdlog (MIT)\n"
            "nlohmann/json (MIT)\n"
            "Linux hidraw, evdev and uinput"));
        page->append(*text_label(
            "<b>Look</b>\nRouster's dark skin and tints\n\n"
            "<b>Started from</b>\nCairn, Scott's gtkmm starter"));
        auto* scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
        scroll->set_child(*page);
        scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
        stack->add(*scroll, "credits", "Credits");
    }

    // ── Licence ─────────────────────────────────────────────────────────────
    {
        std::string licence = "MIT";
        try {
            auto bytes = Gio::Resource::lookup_data_global("/io/github/scott8420/Huipad/LICENSE");
            gsize n = 0;
            const auto* data = static_cast<const char*>(bytes->get_data(n));
            licence.assign(data, n);
        } catch (const Glib::Error&) {}
        // The file is hard-wrapped at 80 columns; join each paragraph back into
        // one line so the label wraps it to the window instead of twice.
        std::string flowed;
        for (std::size_t i = 0; i < licence.size(); ++i) {
            const char c = licence[i];
            const bool single_nl = c == '\n'
                && (i + 1 < licence.size() && licence[i + 1] != '\n')
                && (i > 0 && licence[i - 1] != '\n');
            flowed += single_nl ? ' ' : c;
        }
        auto* page = tab_box();
        auto* l = Gtk::make_managed<Gtk::Label>(flowed);
        l->set_wrap(true);
        l->set_xalign(0.0f);
        l->set_selectable(true);
        page->append(*l);
        auto* scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
        scroll->set_child(*page);
        scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
        stack->add(*scroll, "licence", "Licence");
    }

    // ── System ──────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        m_system = Gtk::make_managed<Gtk::Label>();
        m_system->set_xalign(0.0f);
        m_system->set_selectable(true);
        m_system->set_wrap(true);
        m_system->set_wrap_mode(Pango::WrapMode::WORD_CHAR);
        m_system->add_css_class("monospace");
        page->append(*m_system);
        auto* copy = Gtk::make_managed<Gtk::Button>("Copy");
        copy->set_tooltip_text("Copy all of it, for a bug report");
        copy->set_halign(Gtk::Align::START);
        copy->signal_clicked().connect([this] {
            if (auto display = Gdk::Display::get_default())
                display->get_clipboard()->set_text(m_system->get_text());
        });
        page->append(*copy);
        auto* scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
        scroll->set_child(*page);
        scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
        stack->add(*scroll, "system", "System");
    }

    signal_show().connect([this] { refresh_system(); });
    set_child(*stack);
}

void AboutWindow::refresh_system() {
    namespace kd = model::kd100;
    std::string s;
    const auto line = [&s](const std::string& k, const std::string& v) { s += k + ": " + v + "\n"; };

    line("Huipad", HUIPAD_VERSION " (" HUIPAD_SESSION ")");
    line("GTK", std::to_string(gtk_get_major_version()) + "." + std::to_string(gtk_get_minor_version()) + "." +
                    std::to_string(gtk_get_micro_version()));
    line("gtkmm", std::to_string(GTKMM_MAJOR_VERSION) + "." + std::to_string(GTKMM_MINOR_VERSION) + "." +
                      std::to_string(GTKMM_MICRO_VERSION));
    struct utsname u {};
    if (uname(&u) == 0) line("Kernel", std::string(u.sysname) + " " + u.release + " " + u.machine);

    const auto n = kd::find();
    std::string pad;
    if (n.hidraw.empty()) pad = "not found";
    else {
        pad = n.unnamed ? "wireless dongle" : "wired";
        for (const auto& h : n.hidraw) pad += " " + h;
    }
    line("Keypad", pad);

    const std::string run = Glib::build_filename(Glib::get_user_runtime_dir(), "huipad");
    std::string active = file_text(Glib::build_filename(run, "active"));
    for (auto& c : active) if (c == '\n') c = ' ';
    while (!active.empty() && active.back() == ' ') active.pop_back();
    line("huipadd profile", active.empty() ? "(huipadd not running, or older)" : active);
    std::string focus = file_text(Glib::build_filename(run, "focus"));
    for (auto& c : focus) if (c == '\n') c = ' ';
    while (!focus.empty() && focus.back() == ' ') focus.pop_back();
    line("Focus", focus.empty() ? "(none -- is the extension on?)" : focus);
    line("Keymap", KeypadPage::keymap_path());
    line("Window", Glib::build_filename(g_get_user_state_dir(), "huipad", "window.json"));
    line("Session", Glib::getenv("XDG_SESSION_TYPE").empty() ? "?" : Glib::getenv("XDG_SESSION_TYPE"));
    m_system->set_text(s);
}

AboutWindow::~AboutWindow() {
    registry::remove(this);
}

}  // namespace huipad
