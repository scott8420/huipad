#pragma once
// KeypadPage -- the KD100 drawn as Scott's keypad, and what each key does in
// one profile (s005, reworked s006).
//
//   * The Shell's left panel picks the profile (set_profile); the page shows
//     it under a hero header (its name, and where it applies). Each key shows
//     what it does there; a key an app profile leaves free shows System's,
//     dimmed.
//   * The dial is drawn as the real one (s006): a ring with a button inside.
//     Click the ring's left half (turn left), its right half (turn right) or
//     the button in the middle to edit that.
//   * Click a key. The editor beside it sets a shortcut (typed, or Record and
//     press it), a scroll, or a command -- or clears it (an app profile then
//     falls back to System). It also colours the key: a swatch, any colour
//     from the picker, or Reset back to the colour of what it does.
//   * s010: the editor asks first what the key does (Shortcut / Switch
//     profile / Scroll / Command) and shows only that. A key an app profile
//     sets over System's own binding carries an "over System" mark. The page
//     reloads when keymap.json is changed by something else.
//   * s013: a key can have a name ("Brush") shown instead of its shortcut.
//   * s011: a key pressed on the pad lights up here (huipadd's press file).
//   * Every change is a verb through the undo journal (model/KeymapStore,
//     the one door) and is saved to keymap.json at once; huipadd reloads it.
#include "widgets/Widgets.hpp"
#include "model/KeymapStore.hpp"

#include <glibmm/refptr.h>
#include <gtkmm/colordialogbutton.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/togglebutton.h>
#include <giomm/filemonitor.h>
#include <sigc++/connection.h>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace huipad {

// The drawn dial: a ring split in two (left = turn left / ccw, right = turn
// right / cw) and a round button in the middle. Hit-testing is
// model::keymap::dial_zone, so the selftest checks the same geometry.
class DialWheel : public Gtk::DrawingArea {
public:
    struct Zone {
        double r = 1, g = 1, b = 1, a = 0.06;   // fill
        bool   dark_ink = false;                // light fill: dark text
        std::string text;                       // what it does, short
        bool   selected = false;
    };
    DialWheel();
    void set_zone(const std::string& control, Zone z);   // dial-ccw / dial-cw / dial-button
    std::function<void(const std::string&)> on_pick;      // a zone was clicked
    void flash(const std::string& control);               // s011: pressed on the pad

    // Radii for a widget of this size (outer edge of the ring, the button).
    static void radii(int w, int h, double& inner, double& outer);

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    std::string zone_at(double x, double y) const;
    std::map<std::string, Zone> m_zones;
    std::string m_hover;
    std::string m_flash;
    sigc::connection m_flash_off;
};

class KeypadPage : public widgets::Box {
public:
    explicit KeypadPage(std::string_view name);

    // Read keymap.json (or the starter, if there is none). Not a user choice.
    void load();

    model::keymap::KeymapJournal& journal() { return m_journal; }
    // The window's undo keys. Returns the step's label ("" = nothing to undo).
    std::string undo();
    std::string redo();

    // The profiles, for the Shell's left panel, and the one showing.
    const std::vector<model::keymap::Profile>& profiles() const { return m_store.keymap().profiles; }
    const std::string& profile() const { return m_profile; }
    void set_profile(const std::string& name);
    // A profile's tint (model::look::tints()): the window gradient and its dot.
    std::string tint() const { return tint_of(m_profile); }
    std::string tint_of(const std::string& name) const;
    // s007: a new app profile (from the Shell's app picker). Shows it.
    bool add_profile(const std::string& want_name, const std::vector<std::string>& apps);
    // s014: share a profile -- export the one showing to a file, or import
    // the app profiles in a file (an export, or someone's keymap.json).
    void export_profile();
    void import_profiles();
    void import_from(const std::string& path);   // also the Xvfb check
    void import_starter(const std::string& name);   // s016: GIMP / Inkscape / Blender

    std::function<void()> on_journal_change;    // the Shell re-labels Undo / Redo
    std::function<void()> on_profiles_change;   // the list or the profile showing changed

    // s011: a control pressed on the pad (huipadd's press file) lights up
    // on the drawing for a moment, and the status line names it.
    void flash(const std::string& control);

    // Where the file lives (the XDG resolution is the UI's side of the seam).
    static std::string keymap_path();

private:
    void build();                       // the widgets, once
    void build_editor();
    void build_profile_bar();
    void paint_profile_bar(const model::keymap::Profile* p);
    void after_profile_verb(const std::string& show_profile);   // save, re-list, show
    void repaint();                     // keys + dial + editor from the model
    void paint_colors();                // the per-key colour CSS
    void queue_repaint();               // one repaint per idle, after the writes
    void select(const std::string& control);
    void show_kind(int kind);           // s010: one editor section at a time
    void watch_file();                  // s010: keymap.json changed outside the app
    void on_file_changed();
    void show(const std::vector<std::string>& selection);   // profile + control of a step
    void save();                        // keymap.json, after every change
    void say(const std::string& text, bool error = false);

    // Editor verbs (each is one call into model::keymap::verbs).
    void on_apply_keys();
    void on_apply_wheel();
    void on_apply_command();
    void on_apply_color(const std::string& hex);
    void on_apply_label();
    void on_clear();
    void on_switch_pick();
    void on_rename();
    void on_set_apps();
    void on_delete_profile();
    void on_tint(const std::string& tint);
    bool on_record_key(guint keyval, guint keycode, Gdk::ModifierType state);

    model::keymap::Store         m_store;
    model::keymap::KeymapJournal m_journal{m_store};
    bool        m_painting = false;
    bool        m_repaint_queued = false;
    bool        m_readonly = false;   // keymap.json didn't parse: show, don't overwrite
    std::string m_profile;            // the profile showing
    std::string m_sel = "key1";       // the control being edited

    widgets::Box      m_hero;
    widgets::Label    m_hero_title;
    widgets::Label    m_hero_sub;

    // s007: the profile itself -- its colour, name, apps; delete.
    widgets::Box      m_profile_bar;
    widgets::Box      m_tints;
    std::vector<std::pair<std::string, Gtk::Button*>> m_tint_buttons;   // "" = automatic
    widgets::MenuButton m_rename_button;
    widgets::Entry    m_rename_entry;
    widgets::Label    m_apps_label;
    widgets::Entry    m_apps;
    widgets::Button   m_export;          // s014
    widgets::Button   m_delete;

    widgets::Box      m_body;
    widgets::Box      m_pad_body;      // the KD100's body: dial over the keys
    DialWheel         m_dial;
    widgets::Label    m_dial_says;
    widgets::Grid     m_pad;
    std::map<std::string, Gtk::Button*> m_keys;    // control -> its button (managed by m_pad)
    std::map<std::string, Gtk::Label*>  m_says;    // control -> the action line on it
    Glib::RefPtr<Gtk::CssProvider> m_colors;      // button.kp-key.kpc-<control> { ... }
    std::string m_colors_text;

    // s010: what the key does, picked first; only that kind's section shows.
    // 0 Shortcut, 1 Switch profile, 2 Scroll, 3 Command. m_kind = the pick
    // made for this key (-1: show the kind it has now).
    std::array<Gtk::ToggleButton*, 4> m_kind_buttons{};
    std::array<Gtk::Box*, 4>          m_kind_sections{};
    int                               m_kind = -1;
    std::map<std::string, Gtk::Label*> m_over;
    std::map<std::string, sigc::connection> m_flash_off;   // control -> light off     // control -> "over System" mark

    Glib::RefPtr<Gio::FileMonitor> m_watch;
    sigc::connection               m_reload;       // debounce
    std::string                    m_saved_text;   // what this page last wrote / read

    widgets::Box          m_editor;
    widgets::Label        m_title;
    widgets::Label        m_now;
    widgets::Entry        m_chord;
    widgets::ToggleButton m_record;
    widgets::SpinButton   m_wheel;
    widgets::Button       m_wheel_set;
    widgets::Entry        m_command;
    widgets::DropDown     m_switch;          // s007: the key switches profile
    Glib::RefPtr<Gtk::StringList> m_switch_items;
    std::vector<std::string> m_switch_targets;   // parallel to m_switch_items; [0] = ""
    widgets::Entry        m_label;           // s013: the key's name
    widgets::Button       m_label_clear;
    widgets::Box          m_swatches;
    std::vector<std::pair<std::string, Gtk::Button*>> m_swatch_buttons;   // hex -> swatch
    Gtk::ColorDialogButton m_picker;
    widgets::Button       m_color_reset;
    widgets::Label        m_color_hint;
    widgets::Button       m_clear;
    widgets::Label        m_status;
};

}  // namespace huipad
