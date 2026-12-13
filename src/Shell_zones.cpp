#include "Shell.hpp"
#include <gtkmm/menubutton.h>
#include <gtkmm/separator.h>
#include <gtkmm/popover.h>
#include "model/Keymap.hpp"
#include "Look.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>

// Shell_zones.cpp -- ZONES. Construction of the named regions: the window frame
// and header, the profiles sidebar, the page, and the menu model.

namespace huipad {

void Shell::build_shell() {  // zone: window + sidebar + page
    set_title("Huipad");
    restore_size();   // last run's size (s007)
    signal_close_request().connect(sigc::mem_fun(*this, &Shell::on_close), false);
    if (look::enabled()) add_css_class("look");

    auto header = Gtk::make_managed<Gtk::HeaderBar>();
    m_logo_button.set_icon_name("huipad-logo-symbolic");
    m_logo_button.set_has_frame(false);
    m_logo_button.set_tooltip_text("About Huipad");
    m_logo_button.set_action_name("win.about");
    header->pack_start(m_logo_button);
    m_menu_button.set_icon_name("open-menu-symbolic");
    m_menu_button.set_menu_model(build_menu());
    header->pack_end(m_menu_button);
    set_titlebar(*header);

    build_sidebar();

    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_child(m_keypad);
    scroll->set_hexpand(true);
    scroll->set_vexpand(true);
    scroll->set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);

    m_keypad.on_journal_change = [this] { update_undo_ui(); };
    m_keypad.on_profiles_change = [this] { rebuild_profiles(); };

    m_body.append(m_sidebar);
    m_body.append(*scroll);
    set_child(m_body);
}

// Rouster's sidebar: the brand, a section header, the rows. The rows are the
// keymap's profiles (rebuild_profiles) -- System first, then each app profile.
void Shell::build_sidebar() {  // zone: brand + PROFILES list
    m_sidebar.add_css_class("sidebar-pane");
    m_sidebar.set_size_request(210, -1);
    m_brand.set_text("Huipad");
    m_brand.add_css_class("sidebar-brand");
    m_brand.set_xalign(0.0f);
    auto section = Gtk::make_managed<Gtk::Label>("PROFILES");
    section->add_css_class("sidebar-section");
    section->set_xalign(0.0f);
    m_profile_list.set_selection_mode(Gtk::SelectionMode::SINGLE);
    m_profile_list.signal_row_selected().connect(sigc::mem_fun(*this, &Shell::on_profile_row));
    m_profile_list.set_vexpand(true);
    m_sidebar.append(m_brand);
    m_sidebar.append(*section);
    m_sidebar.append(m_profile_list);

    // s007: a new app profile -- pick the app (just used, or installed).
    m_picker = Gtk::make_managed<AppPicker>();
    m_picker->on_pick = [this](const std::string& name, const std::vector<std::string>& apps) {
        m_keypad.add_profile(name, apps);
    };
    m_add_profile.set_label("+  Add app profile");
    m_add_profile.add_css_class("add-profile");
    m_add_profile.set_tooltip_text("A profile for one app: its keys take over from System while it has focus");
    m_add_profile.set_popover(*m_picker);
    m_add_profile.set_direction(Gtk::ArrowType::UP);
    m_sidebar.append(m_add_profile);
    // s014: profiles from a file (an export, or a whole keymap.json).
    // s016: or a ready-made one for GIMP / Inkscape / Blender.
    auto import = Gtk::make_managed<Gtk::MenuButton>();
    import->set_name("shell.import_profile");
    import->set_label("Import profile…");
    import->add_css_class("add-profile");
    import->set_direction(Gtk::ArrowType::UP);
    import->set_tooltip_text("A ready-made profile for GIMP, Inkscape or Blender, or one from a file someone exported");
    auto pop = Gtk::make_managed<Gtk::Popover>();
    auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
    box->set_margin(6);
    auto head = Gtk::make_managed<Gtk::Label>("Ready-made, with the app's own shortcuts");
    head->add_css_class("dim-label");
    head->set_xalign(0.0f);
    head->set_margin_bottom(4);
    box->append(*head);
    for (const auto& p : model::keymap::starter_library()) {
        auto b = Gtk::make_managed<Gtk::Button>(p.name);
        b->set_name("shell.import_profile." + p.name);
        b->add_css_class("flat");
        b->set_halign(Gtk::Align::FILL);
        if (auto* l = dynamic_cast<Gtk::Label*>(b->get_child())) l->set_xalign(0.0f);
        const std::string name = p.name;
        b->signal_clicked().connect([this, pop, name] { pop->popdown(); m_keypad.import_starter(name); });
        box->append(*b);
    }
    box->append(*Gtk::make_managed<Gtk::Separator>());
    auto file = Gtk::make_managed<Gtk::Button>("From a file…");
    file->set_name("shell.import_profile.file");
    file->add_css_class("flat");
    if (auto* l = dynamic_cast<Gtk::Label*>(file->get_child())) l->set_xalign(0.0f);
    file->signal_clicked().connect([this, pop] { pop->popdown(); m_keypad.import_profiles(); });
    box->append(*file);
    pop->set_child(*box);
    import->set_popover(*pop);
    m_sidebar.append(*import);
}

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone: hamburger model
    auto menu = Gio::Menu::create();
    // Undo / Redo, re-labelled live ("Undo Key 3 in Krita: B") and greyed
    // when there is nothing to do -- update_undo_ui() owns this section.
    m_edit_menu = Gio::Menu::create();
    m_edit_menu->append("Undo", "win.undo");
    m_edit_menu->append("Redo", "win.redo");
    menu->append_section(m_edit_menu);

    auto help = Gio::Menu::create();
    help->append("Keyboard shortcuts", "win.shortcuts");
    help->append("Dump registry", "win.dump-registry");
    menu->append_section(help);

    auto app = Gio::Menu::create();
    app->append("About Huipad", "win.about");
    app->append("Quit", "win.quit");
    menu->append_section(app);
    return menu;
}

}  // namespace huipad
