#include "KeypadPage.hpp"
#include <gtkmm/filedialog.h>
#include <giomm/liststore.h>
#include <gtkmm/window.h>

#include "Log.hpp"
#include "model/Look.hpp"

#include <gdk/gdkkeysyms.h>
#include <gdkmm/display.h>
#include <glibmm/main.h>
#include <glibmm/markup.h>
#include <glibmm/miscutils.h>
#include <gtkmm/colordialog.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/label.h>
#include <gtkmm/popover.h>
#include <gtkmm/separator.h>
#include <gtkmm/stylecontext.h>
#include <pangomm/layout.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace huipad {

namespace km = model::keymap;

namespace {
std::shared_ptr<spdlog::logger> L() { return log::get(log::Area::Io); }

// The action's colour on the drawn key -- one class per kind.
const char* kind_class(const km::Action& a) {
    switch (a.kind) {
        case km::Action::Kind::Keys:    return "kp-shortcut";
        case km::Action::Kind::Wheel:   return "kp-scroll";
        case km::Action::Kind::Command: return "kp-command";
        case km::Action::Kind::Profile: return "kp-switch";
    }
    return "kp-unbound";
}

// The same colours as hex (Css.hpp kp-shortcut / kp-scroll / kp-command), for
// the drawn dial and the colour picker's starting point.
std::string kind_hex(const km::Action& a) {
    switch (a.kind) {
        case km::Action::Kind::Keys:    return "#3b82f6";
        case km::Action::Kind::Wheel:   return "#f59e0b";
        case km::Action::Kind::Command: return "#10b981";
        case km::Action::Kind::Profile: return "#8b5cf6";
    }
    return "#808080";
}

// The swatches: the profile palette (Css.hpp button.kp-swatch.sw-<name>).
const std::array<std::pair<const char*, const char*>, 10> kSwatches = {{
    {"indigo", "#6366f1"}, {"violet", "#8b5cf6"}, {"magenta", "#d946ef"}, {"rose", "#f43f5e"},
    {"orange", "#f97316"}, {"amber", "#f59e0b"}, {"lime", "#84cc16"}, {"emerald", "#10b981"},
    {"teal", "#14b8a6"}, {"sky", "#0ea5e9"},
}};

void hex_rgb(const std::string& hex, double& r, double& g, double& b) {
    unsigned v = 0x808080;
    if (km::is_color(hex)) std::sscanf(hex.c_str() + 1, "%x", &v);
    r = ((v >> 16) & 0xff) / 255.0;
    g = ((v >> 8) & 0xff) / 255.0;
    b = (v & 0xff) / 255.0;
}

// A light colour wants dark text on it.
bool is_light(const std::string& hex) {
    double r, g, b;
    hex_rgb(hex, r, g, b);
    return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.62;
}

std::string to_hex(const Gdk::RGBA& c) {
    const auto ch = [](double v) { return static_cast<unsigned>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", ch(c.get_red()), ch(c.get_green()), ch(c.get_blue()));
    return buf;
}

// At most two lines on a key: cut long text (a command) with an ellipsis,
// on a character boundary (UTF-8).
// s013: "Brush (B)" for a named key, else just what it does.
std::string named(const km::Action& a) {
    return a.label.empty() ? km::describe(a) : a.label + " (" + km::describe(a) + ")";
}

std::string short_text(const std::string& s, std::size_t max_chars = 22) {
    std::size_t chars = 0, i = 0;
    for (; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (chars == max_chars) return s.substr(0, i) + "…";
            ++chars;
        }
    }
    return s;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

// ── the drawn dial ───────────────────────────────────────────────────────────
DialWheel::DialWheel() {
    set_name("keypad.dial");
    set_content_width(190);
    set_content_height(190);
    set_halign(Gtk::Align::CENTER);
    set_draw_func(sigc::mem_fun(*this, &DialWheel::draw));
    set_tooltip_text("The dial: click the left or right half of the ring (turning it) "
                     "or the button in the middle");

    auto click = Gtk::GestureClick::create();
    click->signal_released().connect([this](int, double x, double y) {
        const auto z = zone_at(x, y);
        if (!z.empty() && on_pick) on_pick(z);
    });
    add_controller(click);
    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) {
        const auto z = zone_at(x, y);
        if (z != m_hover) { m_hover = z; queue_draw(); }
    });
    motion->signal_leave().connect([this] { if (!m_hover.empty()) { m_hover.clear(); queue_draw(); } });
    add_controller(motion);
}

void DialWheel::radii(int w, int h, double& inner, double& outer) {
    outer = std::min(w, h) / 2.0 - 8.0;
    inner = outer * 0.44;
}

std::string DialWheel::zone_at(double x, double y) const {
    double inner, outer;
    radii(get_width(), get_height(), inner, outer);
    return km::dial_zone(x - get_width() / 2.0, y - get_height() / 2.0, inner, outer);
}

void DialWheel::set_zone(const std::string& control, Zone z) {
    m_zones[control] = std::move(z);
    queue_draw();
}

void DialWheel::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    double inner, outer;
    radii(w, h, inner, outer);
    const double cx = w / 2.0, cy = h / 2.0;
    const double gap = 0.035;   // radians between the halves

    // The bezel behind everything.
    cr->arc(cx, cy, outer + 6, 0, 2 * M_PI);
    cr->set_source_rgba(0, 0, 0, 0.35);
    cr->fill();

    const auto zone = [&](const std::string& c) -> const Zone& {
        static const Zone none;
        auto it = m_zones.find(c);
        return it == m_zones.end() ? none : it->second;
    };
    const auto fill = [&](const std::string& c) {
        const Zone& z = zone(c);
        cr->set_source_rgba(z.r, z.g, z.b, z.a);
        cr->fill_preserve();
        if (c == m_hover) { cr->set_source_rgba(1, 1, 1, 0.14); cr->fill_preserve(); }
        if (c == m_flash) { cr->set_source_rgba(1, 1, 1, 0.55); cr->fill_preserve(); }
        if (z.selected) {
            cr->set_source_rgba(1, 1, 1, 1);
            cr->set_line_width(3);
        } else {
            cr->set_source_rgba(1, 1, 1, 0.16);
            cr->set_line_width(1);
        }
        cr->stroke();
    };
    // A ring half: from a0 to a1 (cairo angles: 0 = right, clockwise).
    const auto half = [&](double a0, double a1) {
        cr->begin_new_path();
        cr->arc(cx, cy, outer, a0, a1);
        cr->arc_negative(cx, cy, inner + 6, a1, a0);
        cr->close_path();
    };
    half(M_PI / 2 + gap, 3 * M_PI / 2 - gap);   // left: turn left
    fill("dial-ccw");
    half(-M_PI / 2 + gap, M_PI / 2 - gap);      // right: turn right
    fill("dial-cw");
    cr->begin_new_path();
    cr->arc(cx, cy, inner, 0, 2 * M_PI);
    fill("dial-button");

    // Text: an arrow and what it does, in each zone.
    const auto text = [&](const std::string& c, const std::string& markup, double x, double y, double width) {
        auto layout = create_pango_layout("");
        layout->set_markup(markup);
        layout->set_alignment(Pango::Alignment::CENTER);
        layout->set_width(static_cast<int>(width * PANGO_SCALE));
        layout->set_wrap(Pango::WrapMode::WORD_CHAR);
        layout->set_ellipsize(Pango::EllipsizeMode::END);
        layout->set_height(-3);   // at most three lines
        int lw, lh;
        layout->get_pixel_size(lw, lh);
        const Zone& z = zone(c);
        if (z.dark_ink) cr->set_source_rgba(0.08, 0.06, 0.12, 0.95);
        else            cr->set_source_rgba(1, 1, 1, z.a < 0.2 ? 0.6 : 0.95);
        cr->move_to(x - width / 2.0, y - lh / 2.0);
        layout->show_in_cairo_context(cr);
    };
    const auto esc = [](const std::string& s) { return Glib::Markup::escape_text(s).raw(); };
    const double mid = (inner + 6 + outer) / 2.0, band = outer - inner - 10;
    text("dial-ccw", "<span size='x-large' weight='heavy'>⟲</span>\n<span size='small' weight='bold'>" +
                     esc(zone("dial-ccw").text) + "</span>", cx - mid, cy, band + 6);
    text("dial-cw", "<span size='x-large' weight='heavy'>⟳</span>\n<span size='small' weight='bold'>" +
                    esc(zone("dial-cw").text) + "</span>", cx + mid, cy, band + 6);
    text("dial-button", "<span size='small' weight='bold'>" + esc(zone("dial-button").text) + "</span>",
         cx, cy, inner * 1.6);
}

std::string KeypadPage::keymap_path() {
    return (std::filesystem::path(Glib::get_user_config_dir()) / "huipad" / "keymap.json").string();
}

KeypadPage::KeypadPage(std::string_view name)
    : widgets::Box(name, Gtk::Orientation::VERTICAL, 18),
      m_hero("keypad.hero", Gtk::Orientation::VERTICAL, 2),
      m_hero_title("keypad.hero.title"),
      m_hero_sub("keypad.hero.sub"),
      m_profile_bar("keypad.profile", Gtk::Orientation::HORIZONTAL, 10),
      m_tints("keypad.profile.tints", Gtk::Orientation::HORIZONTAL, 4),
      m_rename_button("keypad.profile.rename"),
      m_rename_entry("keypad.profile.rename.entry"),
      m_apps_label("keypad.profile.apps.label"),
      m_apps("keypad.profile.apps"),
      m_export("keypad.profile.export"),
      m_delete("keypad.profile.delete"),
      m_body("keypad.body", Gtk::Orientation::HORIZONTAL, 28),
      m_pad_body("keypad.pad_body", Gtk::Orientation::VERTICAL, 10),
      m_dial_says("keypad.dial.says"),
      m_pad("keypad.pad"),
      m_editor("keypad.editor", Gtk::Orientation::VERTICAL, 8),
      m_title("keypad.editor.title"),
      m_now("keypad.editor.now"),
      m_chord("keypad.editor.chord"),
      m_record("keypad.editor.record"),
      m_wheel("keypad.editor.wheel"),
      m_wheel_set("keypad.editor.wheel_set"),
      m_command("keypad.editor.command"),
      m_switch("keypad.editor.switch"),
      m_label("keypad.editor.label"),
      m_label_clear("keypad.editor.label_clear"),
      m_swatches("keypad.editor.swatches", Gtk::Orientation::HORIZONTAL, 6),
      m_color_reset("keypad.editor.color_reset"),
      m_color_hint("keypad.editor.color_hint"),
      m_clear("keypad.editor.clear"),
      m_status("keypad.status") {
    m_store.set_door([this] { return m_journal.open(); });
    m_store.set_on_change([this] { queue_repaint(); });
    m_journal.set_on_change([this] { if (on_journal_change) on_journal_change(); });
    // Undo / redo hand back the binding the step was about: the page shows it.
    m_journal.set_selection_source([this] { return std::vector<std::string>{km::Store::id(m_profile, m_sel)}; });
    build();
}

void KeypadPage::build() {
    set_margin(24);
    set_margin_top(14);
    add_css_class("keypad-page");

    // ── the hero: which profile, and where it applies ──────────────────────
    m_hero_title.add_css_class("hero-title");
    m_hero_title.set_xalign(0.0f);
    m_hero_sub.add_css_class("hero-sub");
    m_hero_sub.set_xalign(0.0f);
    m_hero_sub.set_wrap(true);
    m_hero.append(m_hero_title);
    m_hero.append(m_hero_sub);
    append(m_hero);
    build_profile_bar();

    // ── the drawn KD100: the dial over the keys ────────────────────────────
    m_pad_body.add_css_class("kp-body");
    m_pad_body.set_valign(Gtk::Align::START);
    m_dial.on_pick = [this](const std::string& control) { select(control); };
    m_pad_body.append(m_dial);
    m_dial_says.add_css_class("kp-dial-says");
    m_dial_says.set_wrap(true);
    m_dial_says.set_justify(Gtk::Justification::CENTER);
    m_dial_says.set_max_width_chars(36);
    m_pad_body.append(m_dial_says);

    m_pad.set_row_spacing(8);
    m_pad.set_column_spacing(8);
    m_pad.set_row_homogeneous(true);
    m_pad.set_column_homogeneous(true);
    m_pad.set_margin_top(6);
    for (const auto& c : km::keypad_layout()) {
        auto b = Gtk::make_managed<Gtk::Button>();
        b->set_name("keypad.key." + c.control);
        b->add_css_class("kp-key");
        b->add_css_class("kpc-" + c.control);
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
        auto num = Gtk::make_managed<Gtk::Label>(c.control.substr(3));
        num->add_css_class("kp-num");
        num->set_xalign(0.0f);
        auto says = Gtk::make_managed<Gtk::Label>();
        says->add_css_class("kp-says");
        // Wrap only. wrap + ellipsize + set_lines makes GTK measure the label
        // taller at its minimum than at its natural size (Scott's Fedora
        // logged "natural size must be >= min size", s006); long text is cut
        // in repaint() instead (short_text), the tooltip has all of it.
        says->set_wrap(true);
        says->set_wrap_mode(Pango::WrapMode::WORD_CHAR);
        says->set_max_width_chars(10);
        says->set_xalign(0.0f);
        says->set_vexpand(true);
        says->set_valign(Gtk::Align::END);
        // s010: the number, and "over System" when an app profile sets the
        // key over System's own binding.
        auto top = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 4);
        num->set_hexpand(true);
        auto over = Gtk::make_managed<Gtk::Label>("over System");
        over->add_css_class("kp-over");
        over->set_halign(Gtk::Align::END);
        over->set_visible(false);
        top->append(*num);
        top->append(*over);
        box->append(*top);
        box->append(*says);
        b->set_child(*box);
        b->set_size_request(92, 58);
        b->set_tooltip_text(km::control_label(c.control));
        const std::string control = c.control;
        b->signal_clicked().connect([this, control] { select(control); });
        m_pad.attach(*b, c.col, c.row, c.cols, c.rows);
        m_keys[c.control] = b;
        m_says[c.control] = says;
        m_over[c.control] = over;
    }
    m_pad_body.append(m_pad);

    // The keys' own colours: a provider of this page's, rewritten on repaint.
    m_colors = Gtk::CssProvider::create();
    if (auto display = Gdk::Display::get_default())
        Gtk::StyleContext::add_provider_for_display(display, m_colors,
                                                    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);

    build_editor();
    watch_file();
    m_body.append(m_pad_body);
    m_body.append(m_editor);
    append(m_body);
}

// s007: under the hero -- the profile's colour (automatic or a tint), Rename,
// its app ids, Delete. System: colour and name only.
void KeypadPage::build_profile_bar() {
    m_profile_bar.add_css_class("kp-profile-bar");
    m_profile_bar.set_margin_bottom(2);

    const auto add_tint = [this](const std::string& tint) {
        auto b = Gtk::make_managed<Gtk::Button>();
        b->set_name("keypad.profile.tint." + (tint.empty() ? std::string("auto") : tint));
        b->add_css_class("kp-tint");
        b->add_css_class(tint.empty() ? "kp-tint-auto" : "dot-" + tint);
        b->set_tooltip_text(tint.empty() ? "Automatic colour" : tint);
        b->set_valign(Gtk::Align::CENTER);
        b->signal_clicked().connect([this, tint] { on_tint(tint); });
        m_tints.append(*b);
        m_tint_buttons.emplace_back(tint, b);
    };
    add_tint("");
    for (const auto& t : model::look::tints()) add_tint(t);
    m_profile_bar.append(m_tints);

    // Rename: a small popover with the name in an entry.
    auto pop = Gtk::make_managed<Gtk::Popover>();
    auto pbox = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
    pbox->set_margin(8);
    auto plabel = Gtk::make_managed<Gtk::Label>("New name, then Enter");
    plabel->set_xalign(0.0f);
    pbox->append(*plabel);
    m_rename_entry.set_width_chars(22);
    m_rename_entry.signal_activate().connect([this, pop] { on_rename(); pop->popdown(); });
    pbox->append(m_rename_entry);
    pop->set_child(*pbox);
    pop->signal_show().connect([this] {
        m_rename_entry.set_text(m_profile);
        m_rename_entry.grab_focus();
        m_rename_entry.select_region(0, -1);
    });
    m_rename_button.set_label("Rename…");
    m_rename_button.set_popover(*pop);
    m_rename_button.set_valign(Gtk::Align::CENTER);
    m_profile_bar.append(m_rename_button);

    m_apps_label.set_text("Apps:");
    m_apps_label.set_valign(Gtk::Align::CENTER);
    m_apps_label.set_margin_start(8);
    m_profile_bar.append(m_apps_label);
    m_apps.set_hexpand(true);
    m_apps.set_valign(Gtk::Align::CENTER);
    m_apps.set_placeholder_text("org.kde.krita, krita");
    m_apps.set_tooltip_text("The app ids this profile is for, separated by commas. Enter sets them.");
    m_apps.signal_activate().connect([this] { on_set_apps(); });
    m_profile_bar.append(m_apps);

    m_export.set_label("Export…");
    m_export.set_tooltip_text("Save this profile to a file to share it or keep it; Import profile… reads it back");
    m_export.set_valign(Gtk::Align::CENTER);
    m_export.signal_clicked().connect([this] { export_profile(); });
    m_profile_bar.append(m_export);

    m_delete.set_label("Delete profile");
    m_delete.add_css_class("destructive-action");
    m_delete.set_valign(Gtk::Align::CENTER);
    m_delete.signal_clicked().connect([this] { on_delete_profile(); });
    m_profile_bar.append(m_delete);
    append(m_profile_bar);
}

void KeypadPage::paint_profile_bar(const km::Profile* p) {
    const bool app = p && !p->apps.empty();
    const std::string tint = p ? p->tint : std::string();
    for (auto& [t, b] : m_tint_buttons) {
        if (p && t == tint) b->add_css_class("chosen");
        else b->remove_css_class("chosen");
        b->set_sensitive(p && !m_readonly);
    }
    m_rename_button.set_sensitive(p && !m_readonly);
    m_apps_label.set_visible(app);
    m_apps.set_visible(app);
    m_delete.set_visible(app);
    m_export.set_visible(app);
    m_delete.set_sensitive(app && !m_readonly);
    m_apps.set_sensitive(!m_readonly);
    if (app && !m_apps.has_focus()) {
        std::string ids;
        for (const auto& a : p->apps) ids += (ids.empty() ? "" : ", ") + a;
        m_apps.set_text(ids);
    }
}

void KeypadPage::build_editor() {
    m_editor.add_css_class("kp-editor");
    m_editor.set_hexpand(true);
    m_editor.set_valign(Gtk::Align::START);
    m_editor.set_size_request(340, -1);
    m_title.add_css_class("kp-ed-title");
    m_title.set_xalign(0.0f);
    m_now.set_xalign(0.0f);
    m_now.set_wrap(true);
    m_editor.append(m_title);
    m_editor.append(m_now);
    m_editor.append(*Gtk::make_managed<Gtk::Separator>());

    // s010: pick what the key does; one section below at a time.
    auto kinds = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 0);
    kinds->add_css_class("linked");
    kinds->add_css_class("kp-kinds");
    static const char* kKindNames[4] = {"Shortcut", "Switch profile", "Scroll", "Command"};
    static const char* kKindIds[4]   = {"shortcut", "switch", "scroll", "command"};
    for (int i = 0; i < 4; ++i) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(kKindNames[i]);
        t->set_name(std::string("keypad.editor.kind.") + kKindIds[i]);
        t->set_hexpand(true);
        if (i) t->set_group(*m_kind_buttons[0]);
        t->signal_toggled().connect([this, i, t] {
            if (m_painting || !t->get_active()) return;
            m_kind = i;
            m_record.set_active(false);
            show_kind(i);
        });
        kinds->append(*t);
        m_kind_buttons[i] = t;
        auto sec = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
        m_kind_sections[i] = sec;
    }
    m_editor.append(*kinds);
    for (auto* sec : m_kind_sections) m_editor.append(*sec);
    Gtk::Box* into = &m_editor;

    const auto row_label = [&](const char* text, const char* hint) {
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 0);
        if (*text) {   // the kind sections: the picker is the heading
            auto l = Gtk::make_managed<Gtk::Label>(text);
            l->add_css_class("kp-ed-head");
            l->set_xalign(0.0f);
            box->append(*l);
        }
        auto h = Gtk::make_managed<Gtk::Label>(hint);
        h->add_css_class("kp-ed-hint");
        h->set_xalign(0.0f);
        h->set_wrap(true);
        box->append(*h);
        into->append(*box);
    };

    into = m_kind_sections[0];
    row_label("", "Type it (ctrl+shift+z) and press Enter, or Record and press it.");
    auto keys_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    m_chord.set_hexpand(true);
    m_chord.set_placeholder_text("ctrl+z");
    m_chord.signal_activate().connect([this] { on_apply_keys(); });
    m_record.set_label("Record");
    m_record.set_tooltip_text("Press the shortcut on your keyboard. Esc cancels. "
                              "Keys GNOME keeps for itself (Print, Super) must be typed.");
    m_record.signal_toggled().connect([this] {
        if (m_record.get_active()) { say("Press the shortcut now (Esc cancels)."); m_record.grab_focus(); }
    });
    auto rec = Gtk::EventControllerKey::create();
    rec->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    rec->signal_key_pressed().connect(sigc::mem_fun(*this, &KeypadPage::on_record_key), false);
    add_controller(rec);
    keys_row->append(m_chord);
    keys_row->append(m_record);
    into->append(*keys_row);

    into = m_kind_sections[1];
    row_label("", "Press it to change profile: Next cycles them, the app and the screen follow.");
    m_switch_items = Gtk::StringList::create({});
    m_switch.set_model(m_switch_items);
    m_switch.property_selected().signal_changed().connect([this] { on_switch_pick(); });
    into->append(m_switch);

    into = m_kind_sections[2];
    row_label("", "Detents per press or dial step; up is positive.");
    auto wheel_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    m_wheel.set_range(-10, 10);
    m_wheel.set_increments(1, 1);
    m_wheel.set_digits(0);
    m_wheel.set_value(-1);
    m_wheel_set.set_label("Set scroll");
    m_wheel_set.signal_clicked().connect([this] { on_apply_wheel(); });
    wheel_row->append(m_wheel);
    wheel_row->append(m_wheel_set);
    into->append(*wheel_row);

    into = m_kind_sections[3];
    row_label("", "Runs with sh -c when pressed; Enter sets it.");
    m_command.set_placeholder_text("notify-send hello");
    m_command.signal_activate().connect([this] { on_apply_command(); });
    into->append(m_command);

    into = &m_editor;
    m_editor.append(*Gtk::make_managed<Gtk::Separator>());
    // s013: the key's name on the drawing.
    row_label("Name", "What the key says on the drawing (\"Brush\"). Enter sets it; empty shows what it does.");
    auto name_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    m_label.set_hexpand(true);
    m_label.set_max_length(static_cast<int>(km::kMaxLabel));
    m_label.signal_activate().connect([this] { on_apply_label(); });
    m_label_clear.set_label("Clear");
    m_label_clear.signal_clicked().connect([this] { m_label.set_text(""); on_apply_label(); });
    name_row->append(m_label);
    name_row->append(m_label_clear);
    m_editor.append(*name_row);
    // ── colour: a swatch, the picker, or back to the colour of its kind ────
    row_label("Colour", "How the key looks here. Reset goes back to the colour of what it does.");
    for (const auto& [tint, hex] : kSwatches) {
        auto sw = Gtk::make_managed<Gtk::Button>();
        sw->set_name(std::string("keypad.editor.swatch.") + tint);
        sw->add_css_class("kp-swatch");
        sw->add_css_class(std::string("sw-") + tint);
        sw->set_tooltip_text(tint);
        sw->set_valign(Gtk::Align::CENTER);
        const std::string h = hex;
        sw->signal_clicked().connect([this, h] { on_apply_color(h); });
        m_swatches.append(*sw);
        m_swatch_buttons.emplace_back(hex, sw);
    }
    auto dialog = Gtk::ColorDialog::create();
    dialog->set_with_alpha(false);
    dialog->set_title("Key colour");
    m_picker.set_dialog(dialog);
    m_picker.set_name("keypad.editor.picker");
    m_picker.set_tooltip_text("Any colour");
    m_picker.set_valign(Gtk::Align::CENTER);
    m_picker.property_rgba().signal_changed().connect([this] {
        if (!m_painting) on_apply_color(to_hex(m_picker.get_rgba()));
    });
    m_color_reset.set_label("Reset");
    m_color_reset.set_valign(Gtk::Align::CENTER);
    m_color_reset.signal_clicked().connect([this] { on_apply_color(""); });
    m_editor.append(m_swatches);
    auto pick_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto pick_label = Gtk::make_managed<Gtk::Label>("Any colour:");
    pick_row->append(*pick_label);
    pick_row->append(m_picker);
    pick_row->append(m_color_reset);
    m_editor.append(*pick_row);
    m_color_hint.add_css_class("kp-ed-hint");
    m_color_hint.set_xalign(0.0f);
    m_color_hint.set_wrap(true);
    m_editor.append(m_color_hint);

    m_editor.append(*Gtk::make_managed<Gtk::Separator>());
    auto actions = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    m_clear.signal_clicked().connect([this] { on_clear(); });
    auto undo = Gtk::make_managed<Gtk::Button>("Undo");
    undo->set_action_name("win.undo");
    auto redo = Gtk::make_managed<Gtk::Button>("Redo");
    redo->set_action_name("win.redo");
    actions->append(m_clear);
    auto spacer = Gtk::make_managed<Gtk::Box>();
    spacer->set_hexpand(true);
    actions->append(*spacer);
    actions->append(*undo);
    actions->append(*redo);
    m_editor.append(*actions);

    m_status.set_xalign(0.0f);
    m_status.set_wrap(true);
    m_status.add_css_class("kp-ed-hint");
    m_editor.append(m_status);
}

void KeypadPage::load() {
    const std::string path = keymap_path();
    std::string text, why;
    km::Keymap k = km::defaults();
    m_readonly = false;
    m_saved_text.clear();
    if (std::filesystem::exists(path)) {
        if (!km::read_file(path, text, why)) {
            m_readonly = true;
            say("Couldn't read " + path + ": " + why + ". Showing the starter; nothing will be saved.", true);
        } else if (auto parsed = km::parse(text, why)) {
            k = std::move(*parsed);
            m_saved_text = text;
            say("Changes save to " + path + " and huipadd picks them up at once.");
        } else {
            m_readonly = true;
            say(path + " has a mistake (" + why + "). Fix or delete it; until then this page won't overwrite it.", true);
        }
    } else {
        say("No keymap yet -- showing the starter. Your first change writes " + path + ".");
    }
    {
        km::Store::Loading l(m_store);
        m_store.load(std::move(k));
    }
    m_journal.clear();
    const auto& ps = m_store.keymap().profiles;
    if (!m_store.profile(m_profile)) m_profile = ps.empty() ? std::string() : ps.front().name;
    repaint();
    if (on_profiles_change) on_profiles_change();
}

// s010: keymap.json edited by hand, restored, or written by another copy of
// the app. The directory is watched (write_file renames a .tmp over it); a
// change that isn't the text this page last saved or read reloads the page.
void KeypadPage::watch_file() {
    const std::string path = keymap_path();
    const auto dir = Gio::File::create_for_path(std::filesystem::path(path).parent_path().string());
    try { dir->make_directory_with_parents(); } catch (const Glib::Error&) {}
    try {
        m_watch = dir->monitor_directory(Gio::FileMonitorFlags::WATCH_MOVES);
        m_watch->signal_changed().connect(
            [this](const Glib::RefPtr<Gio::File>& f, const Glib::RefPtr<Gio::File>& other, Gio::FileMonitor::Event) {
                const auto named = [](const Glib::RefPtr<Gio::File>& x) { return x && x->get_basename() == "keymap.json"; };
                if (!named(f) && !named(other)) return;
                m_reload.disconnect();
                m_reload = Glib::signal_timeout().connect([this] { on_file_changed(); return false; }, 300);
            });
    } catch (const Glib::Error& e) {
        if (auto lg = L()) lg->warn("can't watch the keymap folder: {}", e.what());
    }
}

void KeypadPage::on_file_changed() {
    const std::string path = keymap_path();
    std::string text, why;
    const bool there = std::filesystem::exists(path) && km::read_file(path, text, why);
    if (there ? text == m_saved_text : m_saved_text.empty()) return;   // ours, or nothing new
    if (auto lg = L()) lg->info("keymap.json changed outside the app: reloading");
    const std::string keep = m_sel;
    load();
    m_sel = keep;
    repaint();
    if (on_journal_change) on_journal_change();
    if (!m_readonly)
        say(there ? "keymap.json was changed outside Huipad: reloaded. Undo starts again from here."
                  : "keymap.json was removed: showing the starter. Your next change writes it again.");
}

void KeypadPage::set_profile(const std::string& name) {
    if (name == m_profile || !m_store.profile(name)) return;
    m_profile = name;
    m_kind = -1;
    m_record.set_active(false);
    repaint();
}

std::string KeypadPage::tint_of(const std::string& name) const {
    return km::profile_tint(m_store.keymap(), name);
}

void KeypadPage::queue_repaint() {
    if (m_repaint_queued) return;
    m_repaint_queued = true;
    Glib::signal_idle().connect_once([this] {
        m_repaint_queued = false;
        repaint();
    });
}

void KeypadPage::repaint() {
    if (!m_store.profile(m_profile) && !profiles().empty()) m_profile = profiles().front().name;
    m_painting = true;
    const auto& keymap = m_store.keymap();
    const std::string& prof = m_profile;
    const km::Profile* p = m_store.profile(prof);
    const km::Profile* sys = keymap.system();
    const bool is_system = p && p->apps.empty();

    // The hero.
    m_hero_title.set_text(prof.empty() ? "No profile" : prof);
    if (!p) m_hero_sub.set_text("");
    else if (is_system) m_hero_sub.set_text("Everywhere. An app profile can take any key over.");
    else {
        std::string apps;
        for (const auto& a : p->apps) apps += (apps.empty() ? "" : ", ") + a;
        m_hero_sub.set_text("When " + apps + " has focus. Dimmed keys fall back to System.");
    }

    paint_profile_bar(p);

    // What a control does here: its own action, or System's (inherited).
    struct Shown { const km::Action* own = nullptr; const km::Action* inherited = nullptr;
                   const km::Action* any() const { return own ? own : inherited; } };
    const auto shown_of = [&](const std::string& control) {
        Shown s;
        if (p) if (auto it = p->bindings.find(control); it != p->bindings.end()) s.own = &it->second;
        if (!s.own && !is_system && sys)
            if (auto it = sys->bindings.find(control); it != sys->bindings.end()) s.inherited = &it->second;
        return s;
    };

    std::string css;
    for (const auto& [control, button] : m_keys) {
        for (const char* c : {"kp-shortcut", "kp-scroll", "kp-command", "kp-unbound", "kp-inherited",
                              "kp-selected", "kp-ink-dark", "kp-switch"})
            button->remove_css_class(c);
        const Shown sh = shown_of(control);
        const km::Action* a = sh.any();
        const km::Action* hidden = keymap.hidden_system(p, control);
        m_says[control]->set_text(a ? short_text(km::shown(*a)) : "—");
        // Hiding System's profile switch matters most: from this app the key
        // can't switch profile any more. Other overrides get a quiet mark.
        const bool hides_switch = hidden && hidden->kind == km::Action::Kind::Profile;
        m_over[control]->set_visible(hidden != nullptr);
        m_over[control]->set_text(hides_switch ? "hides switch" : "over System");
        if (hides_switch) m_over[control]->add_css_class("kp-over-switch");
        else m_over[control]->remove_css_class("kp-over-switch");
        button->set_tooltip_text(km::control_label(control) + (a ? ": " + named(*a) : "") +
                                 (hidden ? "\nOver System's " + named(*hidden) : ""));
        button->add_css_class(a ? kind_class(*a) : "kp-unbound");
        if (sh.inherited) button->add_css_class("kp-inherited");
        if (control == m_sel) button->add_css_class("kp-selected");
        if (a && km::is_color(a->color)) {
            css += "button.kp-key.kpc-" + control + " { background-color: " + a->color + "; }\n";
            if (is_light(a->color)) button->add_css_class("kp-ink-dark");
        }
    }
    if (css != m_colors_text) {
        m_colors_text = css;
        m_colors->load_from_data(css);
    }

    // The dial.
    std::string dial_line;
    for (const char* control : {"dial-ccw", "dial-button", "dial-cw"}) {
        const Shown sh = shown_of(control);
        const km::Action* a = sh.any();
        DialWheel::Zone z;
        if (a) {
            const std::string hex = km::is_color(a->color) ? a->color : kind_hex(*a);
            hex_rgb(hex, z.r, z.g, z.b);
            z.a = sh.inherited ? 0.40 : 0.85;
            z.dark_ink = !sh.inherited && is_light(hex);
            z.text = km::shown(*a);
        }
        z.selected = control == m_sel;
        m_dial.set_zone(control, z);
        std::string what = a ? km::shown(*a) : "nothing";
        if (const km::Action* h = keymap.hidden_system(p, control); h && h->kind == km::Action::Kind::Profile)
            what += " (hides System's switch)";
        dial_line += std::string(dial_line.empty() ? "" : "   ·   ") +
                     (std::string(control) == "dial-ccw" ? "⟲ " + what
                      : std::string(control) == "dial-cw" ? what + " ⟳" : "● " + what);
    }
    m_dial_says.set_text(dial_line);

    // The editor: the selected control in this profile.
    m_title.set_text(km::control_label(m_sel));
    const auto own = p ? m_store.binding(km::Store::id(prof, m_sel)) : std::nullopt;
    const Shown sel = shown_of(m_sel);
    const km::Action* sys_here = nullptr;
    if (sys && !is_system) if (auto it = sys->bindings.find(m_sel); it != sys->bindings.end()) sys_here = &it->second;
    if (own && sys_here && sys_here->kind == km::Action::Kind::Profile && own->kind != km::Action::Kind::Profile)
        m_now.set_text("In " + prof + ": " + named(*own) + ". System's " + named(*sys_here) +
                       " is overridden here -- Use System's to switch from this app too.");
    else if (own && sys_here)
        m_now.set_text("In " + prof + ": " + named(*own) + ", over System's " + named(*sys_here) +
                       ". Use System's gives the key back.");
    else if (own) m_now.set_text("In " + prof + ": " + named(*own));
    else if (sel.inherited) m_now.set_text("Not set in " + prof + " -- System's: " + named(*sel.inherited));
    else m_now.set_text("Does nothing in " + prof + ".");
    m_chord.set_text(own && own->kind == km::Action::Kind::Keys ? own->keys : "");
    m_command.set_text(own && own->kind == km::Action::Kind::Command ? own->command : "");
    if (own && own->kind == km::Action::Kind::Wheel) m_wheel.set_value(own->wheel);
    m_clear.set_label(is_system ? "Unbind" : "Use System's");
    m_clear.set_sensitive(own.has_value() && !m_readonly);
    for (Gtk::Widget* w : std::initializer_list<Gtk::Widget*>{&m_chord, &m_record, &m_wheel, &m_wheel_set, &m_command, &m_switch})
        w->set_sensitive(!m_readonly && p);

    // The switch list: what the key could switch to, and what it does now.
    {
        std::vector<std::string> targets = {"", "next", "auto"};
        std::vector<Glib::ustring> items = {"Not a profile switch", "Next profile (cycle)", "Follow focus (Auto)"};
        for (const auto& q : keymap.profiles) { targets.push_back(q.name); items.push_back("Go to " + q.name); }
        m_switch_targets = targets;
        m_switch_items->splice(0, m_switch_items->get_n_items(), items);
        guint at = 0;
        if (own && own->kind == km::Action::Kind::Profile)
            for (guint i = 1; i < targets.size(); ++i) if (targets[i] == own->profile) at = i;
        m_switch.set_selected(at);
    }

    // s010: the kind showing -- the one picked for this key, else what it
    // does here (its own, then System's), else Shortcut.
    {
        int kind = m_kind;
        if (kind < 0) {
            const km::Action* a = own ? &*own : sel.inherited;
            kind = !a ? 0 : a->kind == km::Action::Kind::Profile ? 1
                 : a->kind == km::Action::Kind::Wheel ? 2 : a->kind == km::Action::Kind::Command ? 3 : 0;
        }
        for (int i = 0; i < 4; ++i) m_kind_buttons[i]->set_active(i == kind);
        show_kind(kind);
    }

    // The name (s013): only a key this profile binds has one of its own.
    if (!m_label.has_focus() || !own) m_label.set_text(own ? own->label : "");
    m_label.set_placeholder_text(own ? km::describe(*own) : sel.inherited ? "Set the key here first" : "Set what it does first");
    m_label.set_sensitive(own.has_value() && !m_readonly);
    m_label_clear.set_sensitive(own.has_value() && !own->label.empty() && !m_readonly);

    // Colour: only a key this profile binds has one of its own.
    const bool can_color = own.has_value() && !m_readonly;
    const std::string color = own ? lower(own->color) : std::string();
    for (auto& [hex, sw] : m_swatch_buttons) {
        sw->set_sensitive(can_color);
        if (!color.empty() && hex == color) sw->add_css_class("chosen");
        else sw->remove_css_class("chosen");
    }
    m_picker.set_sensitive(can_color);
    m_picker.set_rgba(Gdk::RGBA(own ? (km::is_color(own->color) ? own->color : kind_hex(*own)) : "#808080"));
    m_color_reset.set_sensitive(can_color && !color.empty());
    if (!own && sel.inherited) m_color_hint.set_text("The colour comes from System. Set the key here to give it its own.");
    else if (!own) m_color_hint.set_text("Set what the key does first, then pick its colour.");
    else if (color.empty()) m_color_hint.set_text("Now: the colour of what it does.");
    else m_color_hint.set_text("Now: " + color + ".");
    m_painting = false;
}

void DialWheel::flash(const std::string& control) {
    m_flash = control;
    queue_draw();
    m_flash_off.disconnect();
    m_flash_off = Glib::signal_timeout().connect([this] { m_flash.clear(); queue_draw(); return false; }, 450);
}

void KeypadPage::flash(const std::string& control) {
    if (control.rfind("dial", 0) == 0) m_dial.flash(control);
    else if (auto it = m_keys.find(control); it != m_keys.end()) {
        Gtk::Button* b = it->second;
        b->add_css_class("kp-pressed");
        m_flash_off[control].disconnect();
        m_flash_off[control] = Glib::signal_timeout().connect([b] { b->remove_css_class("kp-pressed"); return false; }, 450);
    } else return;
    // Scott (s011): pressing a key on the pad picks it to edit.
    select(control);
    // What it does in the profile showing (huipadd may be in another one).
    const km::Action* a = m_store.keymap().resolve_in(m_store.profile(m_profile), control);
    say("On the pad: " + km::control_label(control) + (a ? " -- " + named(*a) + " in " + m_profile : "") + ".");
}

void KeypadPage::show_kind(int kind) {
    for (int i = 0; i < 4; ++i) m_kind_sections[i]->set_visible(i == kind);
}

void KeypadPage::select(const std::string& control) {
    if (control != m_sel) m_kind = -1;
    m_sel = control;
    m_record.set_active(false);
    repaint();
}

void KeypadPage::say(const std::string& text, bool error) {
    m_status.set_text(text);
    if (error) { m_status.remove_css_class("dim-label"); m_status.add_css_class("error"); }
    else       { m_status.remove_css_class("error"); m_status.add_css_class("dim-label"); }
}

void KeypadPage::save() {
    if (m_readonly) return;
    const std::string path = keymap_path();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    std::string why;
    const std::string text = km::serialize(m_store.keymap());
    if (km::write_file(path, text, why)) {
        m_saved_text = text;   // our own write: the file watch lets it pass
        if (auto lg = L()) lg->info("keymap saved: {}", path);
    } else {
        say("Couldn't save " + path + ": " + why, true);
    }
}

// ── verbs ────────────────────────────────────────────────────────────────────
void KeypadPage::on_apply_keys() {
    if (m_painting || m_readonly) return;
    std::string err;
    const std::string chord = m_chord.get_text();
    if (km::verbs::set_keys(m_journal, m_store, m_profile, m_sel, chord, &err)) {
        save();
        say("Saved: " + km::control_label(m_sel) + " sends " + km::pretty_chord(km::normalize_chord(chord)) + ".");
    } else if (!err.empty()) {
        say(err, true);
    }
}

void KeypadPage::on_apply_wheel() {
    if (m_painting || m_readonly) return;
    const int n = static_cast<int>(m_wheel.get_value());
    if (n == 0) { say("Scroll by at least one step, up (+) or down (-).", true); return; }
    if (km::verbs::set_wheel(m_journal, m_store, m_profile, m_sel, n)) { save(); say("Saved."); }
}

void KeypadPage::on_apply_command() {
    if (m_painting || m_readonly) return;
    if (km::verbs::set_command(m_journal, m_store, m_profile, m_sel, m_command.get_text())) { save(); say("Saved."); }
    else if (std::string(m_command.get_text()).find_first_not_of(" \n") == std::string::npos)
        say("Type a command first.", true);
}

void KeypadPage::on_apply_color(const std::string& hex) {
    if (m_painting || m_readonly) return;
    if (km::verbs::set_color(m_journal, m_store, m_profile, m_sel, hex)) {
        save();
        say(hex.empty() ? "Colour reset." : "Colour set.");
    }
}

void KeypadPage::on_switch_pick() {
    if (m_painting || m_readonly) return;
    const auto i = m_switch.get_selected();
    if (i == 0 || i >= m_switch_targets.size()) return;
    if (km::verbs::set_switch(m_journal, m_store, m_profile, m_sel, m_switch_targets[i])) {
        save();
        say("Saved: " + km::control_label(m_sel) + " switches profile.");
    }
}

// After a profile verb: the file, the left panel, the page.
void KeypadPage::after_profile_verb(const std::string& show_profile) {
    if (m_store.profile(show_profile)) m_profile = show_profile;
    if (!m_store.profile(m_profile) && !profiles().empty()) m_profile = profiles().front().name;
    m_journal.reselect({km::Store::id(m_profile, m_sel)});
    save();
    repaint();
    if (on_profiles_change) on_profiles_change();
}

void KeypadPage::export_profile() {
    const km::Profile* p = m_store.profile(m_profile);
    if (!p || p->apps.empty()) return;
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Export “" + p->name + "”");
    dialog->set_initial_name(p->name + ".huipad.json");
    auto* win = dynamic_cast<Gtk::Window*>(get_root());
    const std::string text = km::export_profile(*p), name = p->name;
    const auto done = [this, dialog, text, name](const Glib::RefPtr<Gio::AsyncResult>& r) {
        Glib::RefPtr<Gio::File> f;
        try { f = dialog->save_finish(r); } catch (const Glib::Error&) { return; }   // cancelled
        if (!f || f->get_path().empty()) return;
        std::string why;
        if (km::write_file(f->get_path(), text, why)) say("Exported “" + name + "” to " + f->get_path() + ".");
        else say("Couldn't write " + f->get_path() + ": " + why, true);
    };
    if (win) dialog->save(*win, done); else dialog->save(done);
}

void KeypadPage::import_profiles() {
    if (m_readonly) { say("keymap.json has a mistake; fix it before importing.", true); return; }
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Import profiles");
    auto filters = Gio::ListStore<Gtk::FileFilter>::create();
    auto json = Gtk::FileFilter::create();
    json->set_name("Huipad profiles (*.json)");
    json->add_pattern("*.json");
    filters->append(json);
    auto all = Gtk::FileFilter::create();
    all->set_name("All files");
    all->add_pattern("*");
    filters->append(all);
    dialog->set_filters(filters);
    auto* win = dynamic_cast<Gtk::Window*>(get_root());
    const auto done = [this, dialog](const Glib::RefPtr<Gio::AsyncResult>& r) {
        Glib::RefPtr<Gio::File> f;
        try { f = dialog->open_finish(r); } catch (const Glib::Error&) { return; }   // cancelled
        if (!f || f->get_path().empty()) return;
        import_from(f->get_path());
    };
    if (win) dialog->open(*win, done); else dialog->open(done);
}

void KeypadPage::import_starter(const std::string& name) {
    if (m_readonly) { say("keymap.json has a mistake; fix it before importing.", true); return; }
    for (const auto& p : km::starter_library()) {
        if (p.name != name) continue;
        std::vector<std::string> added, notes;
        if (!km::verbs::import_profiles(m_journal, m_store, {p}, &added, &notes)) return;
        after_profile_verb(added.front());
        std::string msg = "Added “" + added.front() + "” with " + name + "'s own shortcuts.";
        for (const auto& n : notes) msg += " " + n;
        say(msg + " Undo takes it back.");
        return;
    }
}

void KeypadPage::import_from(const std::string& path) {
    std::string text, why;
    if (!km::read_file(path, text, why)) { say("Couldn't read " + path + ": " + why, true); return; }
    auto in = km::read_import(text, why);
    if (!in) { say("Nothing imported from " + path + ": " + why + ".", true); return; }
    std::vector<std::string> added, notes = in->notes;
    if (!km::verbs::import_profiles(m_journal, m_store, in->profiles, &added, &notes)) {
        say("Nothing imported from " + path + ".", true);
        return;
    }
    after_profile_verb(added.front());
    std::string msg = added.size() == 1 ? "Imported “" + added.front() + "”." : "Imported " + std::to_string(added.size()) + " profiles.";
    for (const auto& n : notes) msg += " " + n;
    say(msg + " Undo takes it back.");
}

bool KeypadPage::add_profile(const std::string& want_name, const std::vector<std::string>& apps) {
    if (m_readonly) return false;
    std::string err;
    const std::string name = km::verbs::free_name(m_store, want_name);
    if (!km::verbs::add_profile(m_journal, m_store, name, apps, &err)) {
        if (!err.empty()) say(err, true);
        return false;
    }
    after_profile_verb(name);
    say("Added " + name + ". Its keys use System's until you set them here.");
    return true;
}

void KeypadPage::on_rename() {
    if (m_readonly) return;
    std::string to = m_rename_entry.get_text();
    while (!to.empty() && to.back() == ' ') to.pop_back();
    while (!to.empty() && to.front() == ' ') to.erase(to.begin());
    std::string err;
    const std::string from = m_profile;
    if (km::verbs::rename_profile(m_journal, m_store, from, to, &err)) {
        after_profile_verb(to);
        say("Renamed " + from + " to " + to + ".");
    } else if (!err.empty()) {
        say(err, true);
    }
}

void KeypadPage::on_set_apps() {
    if (m_readonly) return;
    std::string err;
    if (km::verbs::set_apps(m_journal, m_store, m_profile, km::verbs::split_apps(std::string(m_apps.get_text())), &err)) {
        after_profile_verb(m_profile);
        say("Saved the apps of " + m_profile + ".");
    } else if (!err.empty()) {
        say(err, true);
    }
}

void KeypadPage::on_delete_profile() {
    if (m_readonly) return;
    const std::string name = m_profile;
    if (km::verbs::delete_profile(m_journal, m_store, name)) {
        after_profile_verb("");
        say("Deleted " + name + ". Ctrl+Z brings it back.");
    }
}

void KeypadPage::on_tint(const std::string& tint) {
    if (m_readonly) return;
    if (km::verbs::set_tint(m_journal, m_store, m_profile, tint)) after_profile_verb(m_profile);
}

void KeypadPage::on_apply_label() {
    if (m_painting || m_readonly) return;
    const std::string text = m_label.get_text();
    if (km::verbs::set_label(m_journal, m_store, m_profile, m_sel, text)) {
        save();
        say(text.empty() ? km::control_label(m_sel) + " shows what it does again."
                         : "Saved: " + km::control_label(m_sel) + " is called “" + std::string(m_label.get_text()) + "”.");
    }
}

void KeypadPage::on_clear() {
    if (m_readonly) return;
    if (km::verbs::clear(m_journal, m_store, m_profile, m_sel)) { save(); say("Cleared."); }
}

void KeypadPage::show(const std::vector<std::string>& selection) {
    if (selection.empty()) return;
    const auto [prof, control] = km::Store::split(selection.front());
    if (m_store.profile(prof)) m_profile = prof;
    if (!m_store.profile(m_profile) && !profiles().empty()) m_profile = profiles().front().name;
    if (!control.empty()) m_sel = control;
    repaint();
    // Undo can add, rename or delete a profile too: the left panel follows.
    if (on_profiles_change) on_profiles_change();
}

std::string KeypadPage::undo() {
    const auto r = m_journal.undo();
    if (!r.done) return {};
    show(r.selection);
    save();
    say("Undid: " + r.label);
    return r.label;
}

std::string KeypadPage::redo() {
    const auto r = m_journal.redo();
    if (!r.done) return {};
    show(r.selection);
    save();
    say("Redid: " + r.label);
    return r.label;
}

// Recording: the next non-modifier key, with its modifiers, becomes the chord.
// The hardware keycode is evdev + 8 (X / Wayland keycodes), so what is recorded
// is the key POSITION -- the same thing huipadd sends back through uinput.
bool KeypadPage::on_record_key(guint keyval, guint keycode, Gdk::ModifierType state) {
    if (!m_record.get_active()) return false;
    const auto has = [state](Gdk::ModifierType m) { return (state & m) == m; };
    const bool ctrl = has(Gdk::ModifierType::CONTROL_MASK), shift = has(Gdk::ModifierType::SHIFT_MASK),
               alt = has(Gdk::ModifierType::ALT_MASK), super = has(Gdk::ModifierType::SUPER_MASK);
    if (keyval == GDK_KEY_Escape && !ctrl && !shift && !alt && !super) {
        m_record.set_active(false);
        say("Recording cancelled.");
        return true;
    }
    const int code = static_cast<int>(keycode) - 8;
    if (km::is_modifier(code)) return true;   // wait for the real key
    const std::string chord = km::chord_from(ctrl, shift, alt, super, code);
    m_record.set_active(false);
    if (chord.empty()) { say("huipad can't send that key -- type its name instead.", true); return true; }
    m_chord.set_text(chord);
    on_apply_keys();
    return true;
}

}  // namespace huipad
