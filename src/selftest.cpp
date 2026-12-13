// huipad_selftest -- the headless core harness.
//
// A seed is only trustworthy if its paradigms are EXERCISED, not just described
// (CANON: "a claim in the doc isn't a fact until a consumer exercises it"). This
// runs the GTK-free core with no display:
//   * Undo     -- the journal (on the Stones fixture): one door, two pictures,
//                 gestures, merging;
//   * Shortcuts, the look (tints in look.css);
//   * KD100    -- the report decoder, the table, discovery;
//   * Keymap   -- profiles, chords, JSON; the keypad page's store + verb gate.
//
//   cmake --build build --target huipad_selftest && ./build/huipad_selftest

#include "model/Kd100.hpp"
#include "model/Keymap.hpp"
#include "model/KeymapStore.hpp"
#include "model/Look.hpp"
#include "model/WindowState.hpp"
#include "model/Shortcuts.hpp"
#include "model/Stones.hpp"
#include "model/Undo.hpp"

#include <algorithm>
#include <cstdint>
#include <linux/input-event-codes.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <vector>

namespace model = huipad::model;

namespace {
int g_pass = 0, g_fail = 0;
void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) { ++g_pass; std::cout << "  PASS  " << name; }
    else    { ++g_fail; std::cout << "  FAIL  " << name; }
    if (!detail.empty()) std::cout << "  (" << detail << ")";
    std::cout << "\n";
}

}  // namespace

int main() {
    std::cout << "huipad_selftest -- undo journal, shortcuts, kd100 decoder, keymap, keypad page\n";

    // ── Undo -- the one door, two pictures, gestures, merging (s046) ──────────
    {
        std::cout << "\n-- undo --\n";
        using model::Stones;
        using model::Stone;
        using Clock = model::StoneJournal::Clock;
        using SnapMap = std::vector<std::pair<std::string, Stone>>;
        const auto snap = [](const Stones& s) {
            SnapMap out;
            for (const auto& id : s.ids()) out.emplace_back(id, *s.get(id));
            return out;
        };
        const auto names = [](const Stones& s) {
            std::string out;
            for (const auto& id : s.ids()) out += s.get(id)->name + ",";
            return out;
        };
        // A fixture: three stones, LOADED (not a user choice -- not undoable).
        struct Fix {
            Stones s;
            model::StoneJournal j{s};
            std::vector<std::string> sel;
            Fix() {
                s.set_door([this] { return j.open(); });
                j.set_selection_source([this] { return sel; });
                Stones::Loading load(s);
                for (const char* n : {"Ruby", "Jade", "Onyx"}) {
                    const auto id = s.fresh_id();
                    s.put(id, Stone{n, 3, s.pos_after({})});
                }
            }
        };

        // THE GATE. Every verb the page offers, from a fresh fixture: nothing
        // written with the door shut; at least one step; undoing them all puts
        // the model back exactly; redoing them all reproduces the result.
        for (const auto& v : model::stones::verbs()) {
            Fix f;
            const auto first = f.s.ids().front();
            const auto before = snap(f.s);
            v.run(f.j, f.s, first);
            const auto after = snap(f.s);
            const auto steps = f.j.size();
            check("gate/" + v.name + ": through the one door", f.s.strays() == 0,
                  std::to_string(f.s.strays()) + " stray write(s)");
            check("gate/" + v.name + ": is a step", steps > 0 && !(after == before));
            for (std::size_t i = 0; i < steps; ++i) f.j.undo();
            check("gate/" + v.name + ": undo puts it back exactly", snap(f.s) == before);
            for (std::size_t i = 0; i < steps; ++i) f.j.redo();
            check("gate/" + v.name + ": redo reproduces it", snap(f.s) == after);
        }
        {   // ...and the gate bites: a write around the door is counted.
            Fix f;
            const auto id = f.s.ids().front();
            f.s.put(id, Stone{"sneaky", 3, 0.5});
            check("gate: a write around the door is a stray", f.s.strays() == 1);
        }

        {   // Delete comes back whole, in its place, under its id, selected.
            Fix f;
            const auto ids = f.s.ids();
            f.sel = {ids[1]};
            model::stones::remove(f.j, f.s, ids[1]);
            f.sel = {ids[2]};      // the UI selects the neighbour...
            f.j.reselect(f.sel);   // ...and tells the step
            check("delete: gone", names(f.s) == "Ruby,Onyx,", names(f.s));
            check("delete: the label names it", f.j.undo_label() == "Delete “Jade”", f.j.undo_label());
            const auto r = f.j.undo();
            check("delete: undo -- back in its place", names(f.s) == "Ruby,Jade,Onyx,", names(f.s));
            check("delete: undo -- the same id", f.s.ids()[1] == ids[1]);
            check("delete: undo hands back its selection", r.selection == std::vector<std::string>{ids[1]});
            const auto r2 = f.j.redo();
            check("delete: redo -- gone again, the neighbour selected",
                  names(f.s) == "Ruby,Onyx," && r2.selection == std::vector<std::string>{ids[2]});
        }

        {   // Created records: undo removes, redo brings back the same id.
            Fix f;
            const auto first = f.s.ids()[0];
            const auto made = model::stones::add(f.j, f.s, "Opal", first);
            check("add: just after the one given", names(f.s) == "Ruby,Opal,Jade,Onyx,", names(f.s));
            f.j.undo();
            check("add: undone", !f.s.get(made));
            f.j.redo();
            check("add: redone, same id, same place", f.s.get(made) && names(f.s) == "Ruby,Opal,Jade,Onyx,");
        }

        {   // A no-op is not a step.
            Fix f;
            const auto id = f.s.ids()[0];
            model::stones::rename(f.j, f.s, id, "Ruby");
            model::stones::remove(f.j, f.s, "nope");
            model::stones::move_up(f.j, f.s, id);   // already first
            check("no-op: nothing kept", f.j.size() == 0 && !f.j.can_undo());
        }

        {   // Merging: arrows on the slider fold into one step inside the window.
            Fix f;
            const auto id = f.s.ids()[0];
            const auto t0 = Clock::now();
            model::stones::resize(f.j, f.s, id, 4);
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 5; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(400));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 6; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(800));
            check("merge: three presses, one step", f.j.size() == 1, std::to_string(f.j.size()));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 7; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::seconds(10));
            check("merge: after the window, a new step", f.j.size() == 2);
            f.j.undo();
            f.j.undo();
            check("merge: two undos, back to the start", f.s.get(id)->size == 3);
            // Another stone's key never merges into this one's step.
            Fix g;
            const auto a = g.s.ids()[0], b = g.s.ids()[1];
            model::stones::resize(g.j, g.s, a, 5);
            model::stones::resize(g.j, g.s, b, 5);
            check("merge: a different key is a different step", g.j.size() == 2);
            // Nor into a step that was undone.
            model::stones::resize(g.j, g.s, b, 6);
            g.j.undo();
            model::stones::resize(g.j, g.s, b, 7);
            check("merge: never into an undone step", g.j.size() == 2 && g.j.can_undo() && !g.j.can_redo());
            // Back to where it started inside the window: the step goes away.
            Fix h;
            const auto c = h.s.ids()[0];
            model::stones::resize(h.j, h.s, c, 4);
            model::stones::resize(h.j, h.s, c, 3);
            check("merge: there and back again is no step", h.j.size() == 0);
        }

        {   // A gesture is one step, however many writes the drag made.
            Fix f;
            const auto id = f.s.ids()[0];
            model::stones::drag_begin(f.j, f.s, id);
            for (int n = 4; n <= 9; ++n) model::stones::drag_to(f.j, f.s, id, n);
            check("gesture: open while dragging", f.j.in_gesture() && f.j.size() == 0);
            model::stones::drag_end(f.j);
            check("gesture: a six-write drag is one step", f.j.size() == 1 && f.s.get(id)->size == 9);
            f.j.undo();
            check("gesture: one undo, back to the start", f.s.get(id)->size == 3);
            // Escape mid-drag: back, and nothing kept.
            model::stones::drag_begin(f.j, f.s, id);
            model::stones::drag_to(f.j, f.s, id, 7);
            f.j.cancel();
            check("gesture: cancel puts it back and keeps nothing",
                  f.s.get(id)->size == 3 && !f.j.in_gesture() && f.j.can_redo());
            // Ctrl+Z mid-drag: the drag becomes a step, then is undone.
            model::stones::drag_begin(f.j, f.s, id);
            model::stones::drag_to(f.j, f.s, id, 2);
            f.j.undo();
            check("gesture: undo mid-drag closes the drag, then undoes it",
                  !f.j.in_gesture() && f.s.get(id)->size == 3 && f.j.can_redo());
            check("gesture: no stray writes", f.s.strays() == 0);
        }

        {   // A new step forgets the redo branch; Move keeps both stones in one step.
            Fix f;
            const auto ids = f.s.ids();
            model::stones::move_down(f.j, f.s, ids[0]);
            check("move: one step for both stones", f.j.size() == 1 && names(f.s) == "Jade,Ruby,Onyx,", names(f.s));
            f.j.undo();
            check("move: undone", names(f.s) == "Ruby,Jade,Onyx,");
            model::stones::rename(f.j, f.s, ids[2], "Coal");
            check("redo branch: a new step forgets it", !f.j.can_redo() && f.j.size() == 1);
        }

        {   // The cap: the oldest step falls off; the newest still undoes.
            Fix f;
            const auto id = f.s.ids()[0];
            for (std::size_t i = 0; i < model::StoneJournal::kMax + 20; ++i)
                model::stones::rename(f.j, f.s, id, "n" + std::to_string(i));
            check("cap: kMax steps kept", f.j.size() == model::StoneJournal::kMax);
            f.j.undo();
            check("cap: the newest still undoes", f.s.get(id)->name == "n" + std::to_string(model::StoneJournal::kMax + 18));
        }

        {   // on_change: the UI hears every journal change (labels, greying).
            Fix f;
            int heard = 0;
            f.j.set_on_change([&] { ++heard; });
            model::stones::rename(f.j, f.s, f.s.ids()[0], "X");
            f.j.undo();
            f.j.redo();
            f.j.clear();
            check("on_change: step, undo, redo, clear -- four", heard == 4, std::to_string(heard));
        }
    }

    // -- Shortcuts: the registry paradigm, exercised ---------------------------
    // A seed's claim isn't a fact until a consumer exercises it. The registry's
    // whole promise is that a key and its advertised row can't drift, because
    // both read one list -- so the guard that matters is pure and lives here:
    // no two chords may collide. (App wires from this same list; ShortcutsDialog
    // renders from it.)
    {
        namespace sc = huipad::model;

        check("shortcuts: format_accel renders modifiers + key",
              sc::format_accel("<Ctrl><Shift>n") == "Ctrl+Shift+N",
              sc::format_accel("<Ctrl><Shift>n"));
        check("shortcuts: format_accel maps a named key to its glyph",
              sc::format_accel("<Ctrl>question") == "Ctrl+?",
              sc::format_accel("<Ctrl>question"));

        {
            sc::ShortcutSpec derived; derived.accels = {"<Ctrl>question", "<Ctrl>slash"};
            check("shortcuts: display_keys derives + joins accels",
                  derived.display_keys() == "Ctrl+?  /  Ctrl+/",
                  derived.display_keys());
            sc::ShortcutSpec doc; doc.keys = "Click a recent";
            check("shortcuts: display_keys prefers an explicit key string",
                  doc.display_keys() == "Click a recent");
        }

        check("shortcuts: registry is populated",
              !sc::shortcut_registry().empty(),
              std::to_string(sc::shortcut_registry().size()) + " specs");
        check("shortcuts: registry is accel-collision-free",
              sc::find_accel_collisions().empty(),
              sc::find_accel_collisions().empty()
                  ? "clean" : sc::find_accel_collisions().front());

        // Sections authored A-Z + contiguous: the dialog walks linearly and
        // starts a heading on change, so a stray out-of-order row would split a
        // section into two headings.
        {
            std::vector<std::string> secs;
            for (const auto& r : sc::shortcut_registry())
                if (secs.empty() || secs.back() != r.section) secs.push_back(r.section);
            std::vector<std::string> sorted = secs;
            std::sort(sorted.begin(), sorted.end());
            check("shortcuts: sections are contiguous and A-Z ordered", secs == sorted);
        }

        // The doc-only half of the paradigm: a gesture row documents without
        // binding (no accels), but must still show keys.
        {
            bool ok = true, saw_doc_only = false;
            for (const auto& r : sc::shortcut_registry())
                if (r.action.empty()) {
                    saw_doc_only = true;
                    if (!r.accels.empty() || r.keys.empty()) ok = false;
                }
            check("shortcuts: a doc-only row binds nothing but still displays keys",
                  ok && saw_doc_only);
        }
    }


    // ── The look: look.css and the tint list agree (s006) ──────────────────
    {
        std::cout << "\n-- look --\n";
        std::ifstream in(std::string(HUIPAD_SOURCE_DIR) + "/resources/look.css");
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string css = ss.str();
        auto have = model::look::css_tints(css);
        auto want = model::look::tints();
        std::sort(have.begin(), have.end());
        std::sort(want.begin(), want.end());
        check("look: look.css read", !css.empty());
        check("look: every tint has its window gradient, none extra", have == want,
              std::to_string(have.size()) + " vs " + std::to_string(want.size()));
        check("look: no double hyphen inside a CSS comment", !model::look::css_comment_has_double_hyphen(css));
    }

    // ── KD100 -- decoder, table, discovery, dial (s002) ─────────────────────
    {
        std::cout << "\n-- kd100 --\n";
        namespace kd = model::kd100;
        using Bytes = std::vector<std::uint8_t>;
        const auto report = [](int byte, std::uint8_t bits) {
            Bytes r{0xf7, 0xe0, 0x01, 0x01, 0, 0, 0, 0, 0, 0, 0, 0};
            if (byte >= 0) r[static_cast<std::size_t>(byte)] |= bits;
            return r;
        };

        // The table: every control exactly once, no bit claimed twice.
        {
            std::vector<int> seen(kd::kControlCount, 0);
            bool dup_bit = false, in_range = true;
            for (const auto& a : kd::kTable) {
                if (a.control < 0 || a.control >= kd::kControlCount) { in_range = false; continue; }
                ++seen[static_cast<std::size_t>(a.control)];
                for (const auto& b : kd::kTable)
                    if (&a != &b && a.byte == b.byte && (a.mask & b.mask)) dup_bit = true;
            }
            check("kd100: table ids in range", in_range);
            check("kd100: every control has exactly one bit",
                  std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));
            check("kd100: no bit claimed twice", !dup_bit);
            check("kd100: table rows are single bits",
                  std::all_of(std::begin(kd::kTable), std::end(kd::kTable),
                              [](const kd::Bit& b) { return b.mask && !(b.mask & (b.mask - 1)); }));
        }

        // Every row of the measured table decodes to its control, alone.
        {
            int ok = 0;
            for (const auto& b : kd::kTable) {
                const auto d = kd::decode(report(b.byte, b.mask));
                if (d.is_key_report && d.held == (kd::Held{1} << b.control) && d.unmapped.empty()) ++ok;
            }
            check("kd100: each measured bit decodes to its control alone",
                  ok == static_cast<int>(std::size(kd::kTable)), std::to_string(ok));
        }
        check("kd100: s001 sample -- b6:04 is the dial button",
              kd::decode(report(6, 0x04)).held == (kd::Held{1} << kd::kDialButton));
        check("kd100: s001 sample -- b5:80 is key 17",
              kd::decode(report(5, 0x80)).held == (kd::Held{1} << 17));
        check("kd100: s001 sample -- b6:02 is key 16",
              kd::decode(report(6, 0x02)).held == (kd::Held{1} << 16));
        {
            const auto d = kd::decode(report(-1, 0));
            check("kd100: all-zero payload is a key report with nothing held",
                  d.is_key_report && d.held == 0 && d.unmapped.empty());
        }
        {
            Bytes r = report(4, 0x01); r[5] = 0x02; r[6] = 0x04;
            check("kd100: a chord holds all its keys",
                  kd::decode(r).held == ((kd::Held{1} << 1) | (kd::Held{1} << 10) | (kd::Held{1} << kd::kDialButton)));
        }
        {
            const auto d = kd::decode(report(6, 0x08 | 0x04));
            check("kd100: an unknown bit is reported, known bits still decode",
                  d.held == (kd::Held{1} << kd::kDialButton) && d.unmapped.size() == 1 &&
                  d.unmapped[0].byte == 6 && d.unmapped[0].bits == 0x08);
            check("kd100: s003 sample -- b6:01 is key 18",
                  kd::decode(report(6, 0x01)).held == (kd::Held{1} << 18) && kd::decode(report(6, 0x01)).unmapped.empty());
            const auto t = kd::decode(report(9, 0x10));
            check("kd100: a set bit past the key bytes is reported",
                  t.held == 0 && t.unmapped.size() == 1 && t.unmapped[0].byte == 9);
        }
        {
            Bytes other = report(4, 0x01); other[3] = 0x02;
            check("kd100: another header is not a key report", !kd::decode(other).is_key_report);
            check("kd100: a short report is not a key report",
                  !kd::decode(Bytes{0xf7, 0xe0, 0x01, 0x01, 0x01}).is_key_report);
            check("kd100: an empty read is not a key report", !kd::decode(Bytes{}).is_key_report);
            const Bytes cw{0xf9, 0xf1, 0x01, 0x01, 0x0f, 0x01, 0, 0, 0, 0, 0, 0};
            const Bytes ccw{0xf9, 0xf1, 0x01, 0x01, 0x0f, 0xff, 0, 0, 0, 0, 0, 0};
            check("kd100: s003 dial report 01 is +1",
                  kd::decode(cw).is_dial_report && !kd::decode(cw).is_key_report && kd::decode(cw).dial == 1);
            check("kd100: s003 dial report ff is -1", kd::decode(ccw).is_dial_report && kd::decode(ccw).dial == -1);
            Bytes fast = cw; fast[5] = 0xfd;
            check("kd100: dial step is signed (fd = -3)", kd::decode(fast).dial == -3);
            Bytes zero = cw; zero[5] = 0;
            check("kd100: a zero dial step is not a dial report", !kd::decode(zero).is_dial_report);
        }

        // diff: press, chord change, release.
        {
            const kd::Held k1 = kd::Held{1} << 1, k9 = kd::Held{1} << 9;
            auto c = kd::diff(0, k1);
            check("kd100: diff press", c.size() == 1 && c[0].control == 1 && c[0].down);
            c = kd::diff(k1, k1 | k9);
            check("kd100: diff adds only the new key", c.size() == 1 && c[0].control == 9 && c[0].down);
            c = kd::diff(k1 | k9, 0);
            check("kd100: diff release-all lists both, in id order",
                  c.size() == 2 && c[0].control == 1 && !c[0].down && c[1].control == 9 && !c[1].down);
            check("kd100: diff of equal sets is empty", kd::diff(k1, k1).empty());
        }
        check("kd100: names", kd::control_name(0) == "dial button" && kd::control_name(7) == "key 7");
        check("kd100: hex", kd::hex(Bytes{0xf7, 0x00, 0x0a}) == "f7 00 0a", kd::hex(Bytes{0xf7, 0x00, 0x0a}));

        // Dial (evdev).
        check("kd100: dial REL_WHEEL +1 turns +1",
              kd::dial_event(EV_REL, REL_WHEEL, 1).kind == kd::DialKind::Turn && kd::dial_event(EV_REL, REL_WHEEL, 1).step == 1);
        check("kd100: dial REL_WHEEL -1 turns -1", kd::dial_event(EV_REL, REL_WHEEL, -1).step == -1);
        check("kd100: dial HI_RES and SYN are dropped",
              kd::dial_event(EV_REL, REL_WHEEL_HI_RES, 120).kind == kd::DialKind::Ignore &&
              kd::dial_event(EV_SYN, SYN_REPORT, 0).kind == kd::DialKind::Ignore);
        check("kd100: dial BTN_0 is 'other' (logged)", kd::dial_event(EV_KEY, BTN_0, 1).kind == kd::DialKind::Other);

        // Discovery: uevent parsing and a fake sysfs.
        const std::string kd_uevent =
            "DRIVER=uclogic\nHID_ID=0003:0000256C:0000006D\nHID_NAME=HUION Huion Tablet_KD100\nHID_PHYS=usb-x/input0\n";
        const std::string gt_uevent =
            "DRIVER=uclogic\nHID_ID=0003:0000256C:0000006D\nHID_NAME=HUION Huion Tablet_GT2401\n";
        check("kd100: uevent value", kd::uevent_value(kd_uevent, "HID_NAME") == "HUION Huion Tablet_KD100");
        check("kd100: uevent missing key is empty", kd::uevent_value(kd_uevent, "HID_UNIQ").empty());
        {
            const auto id = kd::parse_hid_id("0003:0000256C:0000006D");
            check("kd100: HID_ID parses", id && id->vendor == 0x256c && id->product == 0x006d);
            check("kd100: bad HID_ID refused", !kd::parse_hid_id("0003:zz:6D") && !kd::parse_hid_id("256c"));
        }
        check("kd100: the KD100 is recognised", kd::is_kd100_hid(kd_uevent));
        check("kd100: the GT2401 (same USB id) is not", !kd::is_kd100_hid(gt_uevent));
        check("kd100: another vendor named KD100 is not",
              !kd::is_kd100_hid("HID_ID=0003:0000046D:0000006D\nHID_NAME=KD100\n"));
        check("kd100: Dial name", kd::is_kd100_dial_name("HUION Huion Tablet_KD100 Dial\n"));
        check("kd100: Pad is not the Dial", !kd::is_kd100_dial_name("HUION Huion Tablet_KD100 Pad"));
        {
            namespace fs = std::filesystem;
            const fs::path root = fs::temp_directory_path() / "huipad_selftest_sysfs";
            fs::remove_all(root);
            const auto put = [](const fs::path& f, const std::string& text) {
                fs::create_directories(f.parent_path());
                std::ofstream(f) << text;
            };
            put(root / "class/hidraw/hidraw2/device/uevent", gt_uevent);
            put(root / "class/hidraw/hidraw7/device/uevent", kd_uevent);
            put(root / "class/hidraw/hidraw6/device/uevent", kd_uevent);
            put(root / "class/input/event15/device/name", "HUION Huion Tablet_KD100 Pen\n");
            put(root / "class/input/event18/device/name", "HUION Huion Tablet_KD100 Dial\n");
            put(root / "class/input/event3/device/name", "Apple Internal Keyboard\n");
            put(root / "class/input/event16/device/name", "HUION Huion Tablet_KD100 Pad\n");
            put(root / "class/input/event20/device/name", "HUION Huion Tablet_GT2401 Dial\n");
            const auto n = kd::find(root.string(), "/dev");
            check("kd100: discovery finds both KD100 hidraw nodes, in order, not the GT2401",
                  n.hidraw == std::vector<std::string>{"/dev/hidraw6", "/dev/hidraw7"},
                  std::to_string(n.hidraw.size()));
            check("kd100: discovery finds the Dial by name, not the GT2401's",
                  n.dial && *n.dial == "/dev/input/event18", n.dial.value_or("(none)"));
            check("kd100: discovery finds the Pad (to grab)", n.pad && *n.pad == "/dev/input/event16", n.pad.value_or("(none)"));
            check("kd100: other KD100 evdev nodes are listed for the log", n.other_inputs.size() == 1);
            check("kd100: wired nodes are not 'unnamed'", !n.unnamed);
            fs::remove_all(root);
            // s008: on the wireless dongle the kernel only knows the id.
            const std::string dongle = "DRIVER=hid-generic\nHID_ID=0003:0000256C:0000006D\nHID_NAME=HID 256c:006d\n";
            check("kd100: the dongle (no name, KD100's id) is recognised",
                  kd::is_kd100_hid(dongle) && kd::is_unnamed_kd100_hid(dongle));
            check("kd100: an unnamed device with another id is not",
                  !kd::is_kd100_hid("HID_ID=0003:0000046D:0000C52B\nHID_NAME=HID 046d:c52b\n"));
            check("kd100: the GT2401 is still not", !kd::is_unnamed_kd100_hid(gt_uevent) && !kd::is_kd100_hid(gt_uevent));
            put(root / "class/hidraw/hidraw0/device/uevent", "HID_ID=001C:000005AC:00000342\nHID_NAME=Apple SPI Trackpad\n");
            put(root / "class/hidraw/hidraw2/device/uevent", dongle);
            put(root / "class/hidraw/hidraw2/device/input/input12/event12/dev", "13:76\n");
            put(root / "class/hidraw/hidraw3/device/uevent", dongle);
            put(root / "class/hidraw/hidraw3/device/input/input13/event13/dev", "13:77\n");
            put(root / "class/hidraw/hidraw3/device/input/input14/event14/dev", "13:78\n");
            put(root / "class/input/event12/device/name", "HID 256c:006d\n");
            const auto w = kd::find(root.string(), "/dev");
            check("kd100: the dongle's two hidraw nodes are found", w.hidraw == std::vector<std::string>{"/dev/hidraw2", "/dev/hidraw3"});
            check("kd100: ... marked unnamed", w.unnamed);
            check("kd100: ... and its evdev nodes found by parent, to grab",
                  w.grab == std::vector<std::string>{"/dev/input/event12", "/dev/input/event13", "/dev/input/event14"},
                  std::to_string(w.grab.size()));
            const auto none = kd::find((root / "nope").string(), "/dev");
            check("kd100: no sysfs -> nothing, no throw", none.hidraw.empty() && !none.dial);
            fs::remove_all(root);
        }
    }

    // ── Keymap -- System + per-app layering, chords, JSON (s003) ──────────────
    {
        std::cout << "\n-- keymap --\n";
        namespace km = model::keymap;
        {
            auto c = km::parse_chord("ctrl+shift+z");
            check("keymap: chord parses in order",
                  c && *c == std::vector<int>{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z});
            check("keymap: chord is case- and space-insensitive",
                  km::parse_chord(" Ctrl + Z ") == km::parse_chord("ctrl+z"));
            check("keymap: brackets, F-keys, media keys",
                  km::key_code("]") == KEY_RIGHTBRACE && km::key_code("bracketleft") == KEY_LEFTBRACE &&
                  km::key_code("F12") == KEY_F12 && km::key_code("volumeup") == KEY_VOLUMEUP);
            std::string bad;
            check("keymap: an unknown key is named", !km::parse_chord("ctlr+z", &bad) && bad == "ctlr", bad);
            check("keymap: an empty part is refused", !km::parse_chord("ctrl+") && !km::parse_chord(""));
            check("keymap: f25 / f0 are not keys", km::key_code("f25") == 0 && km::key_code("f0") == 0);
            check("keymap: a repeated key is pressed once", km::parse_chord("z+z")->size() == 1);
            const auto all = km::all_key_codes();
            check("keymap: uinput advertises every default chord's keys", [&] {
                for (const auto& p : km::defaults().profiles)
                    for (const auto& [k, a] : p.bindings)
                        for (int code : a.codes)
                            if (std::find(all.begin(), all.end(), code) == all.end()) return false;
                return true;
            }());
        }
        check("keymap: control keys",
              km::control_key(0) == "dial-button" && km::control_key(17) == "key17" &&
              km::is_control_key("key17") && km::is_control_key("dial-cw") && km::is_control_key("key18") &&
              !km::is_control_key("key0") && !km::is_control_key("key") && !km::is_control_key("key07") &&
              !km::is_control_key("knob"));

        const std::string text = R"({
          "version": 1,
          "profiles": [
            { "name": "System",
              "bindings": { "key3": {"keys": "volumeup"}, "dial-cw": {"wheel": -1}, "key9": {"command": "true"} } },
            { "name": "Krita", "apps": ["org.kde.krita", "krita"],
              "bindings": { "key3": {"keys": "b"}, "dial-cw": {"keys": "]"} } },
            { "name": "Klimt", "apps": ["Klimt"], "bindings": {} }
          ] })";
        std::string err;
        const auto m = km::parse(text, err);
        check("keymap: parses", m.has_value(), err);
        if (m) {
            const auto name = [](const km::Action* a) { return a ? a->keys + "/" + std::to_string(a->wheel) + "/" + a->command : std::string("none"); };
            check("keymap: app profile overrides the System binding",
                  m->resolve("key3", "org.kde.krita") && m->resolve("key3", "org.kde.krita")->keys == "b",
                  name(m->resolve("key3", "org.kde.krita")));
            check("keymap: app ids match case-insensitively", m->resolve("key3", "KRITA")->keys == "b");
            check("keymap: an app profile falls through to System for what it doesn't bind",
                  m->resolve("key9", "krita") && m->resolve("key9", "krita")->command == "true");
            check("keymap: another app gets System",
                  m->resolve("key3", "org.gnome.Nautilus")->keys == "volumeup" &&
                  m->resolve("dial-cw", "org.gnome.Nautilus")->wheel == -1);
            check("keymap: no app known -> System", m->resolve("key3", "")->keys == "volumeup");
            check("keymap: an empty app profile is all System", m->resolve("key3", "klimt")->keys == "volumeup");
            check("keymap: an unbound control does nothing", m->resolve("key12", "krita") == nullptr);
            check("keymap: several candidate ids -- the first that a profile lists wins",
                  m->profile_for("org.gnome.Ptyxis\nkrita")->name == "Krita" &&
                  m->profile_for("klimt\nkrita")->name == "Klimt" &&
                  m->profile_for("\n  \nfoo\n")->name == "System" &&
                  m->resolve("key3", "Krita-bin\norg.kde.krita\n")->keys == "b");
            check("keymap: profile_for picks the app's profile",
                  m->profile_for("krita")->name == "Krita" && m->profile_for("gedit")->name == "System");
            std::string err2;
            const auto again = km::parse(km::serialize(*m), err2);
            check("keymap: serialize -> parse round-trips",
                  again && km::serialize(*again) == km::serialize(*m), err2);
        }
        {
            std::string e;
            check("keymap: no System profile -> resolve still safe",
                  km::parse(R"({"profiles":[{"name":"K","apps":["k"]}]})", e)->resolve("key1", "x") == nullptr);
        }
        const auto refused = [&](const char* json, const char* want) {
            std::string e;
            const bool r = !km::parse(json, e) && e.find(want) != std::string::npos;
            check(std::string("keymap: refused -- ") + want, r, e);
        };
        refused("{nope", "not valid JSON");
        refused(R"({"profiles":{}})", "expected");
        refused(R"({"version":2,"profiles":[]})", "unsupported version");
        refused(R"({"profiles":[{"apps":[]}]})", "needs a \"name\"");
        refused(R"({"profiles":[{"name":"A"},{"name":"B"}]})", "only one profile may have no apps");
        refused(R"({"profiles":[{"name":"S","bindings":{"knob":{"keys":"a"}}}]})", "unknown control");
        refused(R"({"profiles":[{"name":"S","bindings":{"key1":{"keys":"ctlr+z"}}}]})", "unknown key 'ctlr'");
        refused(R"({"profiles":[{"name":"S","bindings":{"key1":{"keys":"a","wheel":1}}}]})", "exactly one of");
        refused(R"({"profiles":[{"name":"S","bindings":{"key1":{"wheel":0}}}]})", "non-zero");
        refused(R"({"profiles":[{"name":"S","bindings":{"key1":{"command":"  "}}}]})", "non-empty");
        {
            std::string e;
            check("keymap: // comments are allowed in the file",
                  km::parse("{ // hand-edited\n \"profiles\": [] }", e).has_value(), e);
            const auto d = km::defaults();
            const auto dd = km::parse(km::serialize(d), e);
            check("keymap: defaults round-trip", dd && km::serialize(*dd) == km::serialize(d), e);
            check("keymap: defaults -- Krita dial is brush size, elsewhere it scrolls",
                  d.resolve("dial-cw", "krita")->keys == "]" && d.resolve("dial-ccw", "krita")->keys == "[" &&
                  d.resolve("dial-cw", "firefox")->kind == km::Action::Kind::Wheel);
            check("keymap: defaults -- System screenshots everywhere, apps keep their own keys",
                  d.resolve("key1", "org.gnome.Nautilus")->keys == "print" &&
                  d.resolve("key1", "krita")->keys == "ctrl+z" &&
                  d.resolve("key17", "krita")->keys == "volumeup");
            check("keymap: defaults -- every System key is bound", [&] {
                for (int k = 1; k <= 18; ++k) if (!d.resolve(km::control_key(k), "")) return false;
                return true;
            }());
            check("keymap: defaults -- Klimt has Photoshop keys and brush-size dial",
                  d.profile_for("io.github.scott8420.Klimt")->name == "Klimt" &&
                  d.resolve("key11", "klimt")->keys == "ctrl+-" && d.resolve("dial-cw", "klimt")->keys == "]");
        }
    }

    // ── The keypad page's model -- keymap store, verbs, gate (s005) ──────────
    {
        std::cout << "\n-- keypad page --\n";
        namespace km = model::keymap;
        struct Fix {
            km::Store s;
            km::KeymapJournal j{s};
            Fix() {
                s.set_door([this] { return j.open(); });
                km::Store::Loading load(s);
                s.load(km::defaults());
            }
        };
        const auto snap = [](const km::Store& s) { return km::serialize(s.keymap()); };
        // THE GATE: every verb the page offers.
        for (const auto& v : km::verbs::table()) {
            Fix f;
            const auto first = km::Store::id("Krita", "key1");
            const auto before = snap(f.s);
            v.run(f.j, f.s, first);
            const auto after = snap(f.s);
            const auto steps = f.j.size();
            check("keypad gate/" + v.name + ": through the one door", f.s.strays() == 0);
            check("keypad gate/" + v.name + ": is a step", steps > 0 && after != before);
            for (std::size_t i = 0; i < steps; ++i) f.j.undo();
            check("keypad gate/" + v.name + ": undo puts it back exactly", snap(f.s) == before);
            for (std::size_t i = 0; i < steps; ++i) f.j.redo();
            check("keypad gate/" + v.name + ": redo reproduces it", snap(f.s) == after);
        }
        {
            Fix f;
            f.s.put(km::Store::id("Krita", "key1"), std::nullopt);
            check("keypad gate: a write around the door is a stray", f.s.strays() == 1);
        }
        {
            Fix f;
            std::string err;
            check("keypad: set keys in Krita", km::verbs::set_keys(f.j, f.s, "Krita", "key13", " Ctrl + Shift + K ", &err), err);
            check("keypad: the chord is stored normalised",
                  f.s.binding(km::Store::id("Krita", "key13"))->keys == "ctrl+shift+k");
            check("keypad: the step is named", f.j.undo_label() == "Key 13 in Krita: Ctrl+Shift+K", f.j.undo_label());
            check("keypad: a bad chord is refused, nothing recorded",
                  !km::verbs::set_keys(f.j, f.s, "Krita", "key13", "ctlr+k", &err) && f.j.size() == 1 &&
                  err.find("ctlr") != std::string::npos, err);
            check("keypad: setting the same thing again is no step",
                  !km::verbs::set_keys(f.j, f.s, "Krita", "key13", "ctrl+shift+k") && f.j.size() == 1);
            check("keypad: unknown profile / control refused",
                  !km::verbs::set_wheel(f.j, f.s, "Nope", "key1", 1) && !km::verbs::set_wheel(f.j, f.s, "Krita", "knob", 1));
            check("keypad: clear in an app falls back to System",
                  km::verbs::clear(f.j, f.s, "Krita", "key12") &&
                  f.s.keymap().resolve("key12", "krita")->keys == "playpause");
            f.j.undo();
            check("keypad: undo the clear -- Krita's own binding is back",
                  f.s.keymap().resolve("key12", "krita")->keys == "ctrl+s");
            check("keypad: clearing what isn't bound is no step",
                  !km::verbs::clear(f.j, f.s, "Krita", "key17"));
            check("keypad: a blank command is refused", !km::verbs::set_command(f.j, f.s, "System", "key1", "  "));
            check("keypad: wheel 0 is refused", !km::verbs::set_wheel(f.j, f.s, "System", "dial-cw", 0));
            check("keypad: the store saves as a valid keymap", [&] {
                std::string e; return km::parse(km::serialize(f.s.keymap()), e).has_value(); }());
        }
        // Words for people.
        check("keypad: pretty chords",
              km::pretty_chord("ctrl+shift+z") == "Ctrl+Shift+Z" && km::pretty_chord("]") == "]" &&
              km::pretty_chord("volumeup") == "Volume Up" && km::pretty_chord("f5") == "F5" &&
              km::pretty_chord("super+pageup") == "Super+Page Up", km::pretty_chord("super+pageup"));
        {
            km::Action w; w.kind = km::Action::Kind::Wheel; w.wheel = -1;
            km::Action w3; w3.kind = km::Action::Kind::Wheel; w3.wheel = 3;
            km::Action c; c.kind = km::Action::Kind::Command; c.command = "gimp";
            check("keypad: describe", km::describe(w) == "Scroll down" && km::describe(w3) == "Scroll up 3" &&
                                      km::describe(c) == "Run: gimp");
        }
        check("keypad: control labels",
              km::control_label("key7") == "Key 7" && km::control_label("dial-button") == "Dial button" &&
              km::control_label("dial-cw") == "Dial right" && km::control_label("dial-ccw") == "Dial left");
        // Recording: evdev code + modifiers -> a chord the daemon can send back.
        check("keypad: record ctrl+shift+z", km::chord_from(true, true, false, false, KEY_Z) == "ctrl+shift+z");
        check("keypad: record ] and F5 and Print",
              km::chord_from(false, false, false, false, KEY_RIGHTBRACE) == "bracketright" &&
              km::chord_from(false, false, false, false, KEY_F5) == "f5" &&
              km::parse_chord(km::chord_from(false, false, true, false, KEY_SYSRQ)).has_value());
        check("keypad: a lone modifier is not a chord yet", km::chord_from(true, false, false, false, KEY_LEFTCTRL).empty());
        check("keypad: an unsendable key gives nothing", km::chord_from(false, false, false, false, KEY_CALC).empty());
        check("keypad: every sendable code records and parses back to itself", [] {
            for (int code : km::all_key_codes()) {
                if (km::is_modifier(code)) continue;
                const auto c = km::parse_chord(km::chord_from(false, false, false, false, code));
                if (!c || c->size() != 1 || (*c)[0] != code) return false;
            }
            return true;
        }());
        // The drawn dial (s006): button inside, ring halves left / right.
        check("keypad: dial zones",
              km::dial_zone(0, 0, 30, 80) == "dial-button" && km::dial_zone(10, -20, 30, 80) == "dial-button" &&
              km::dial_zone(-50, 5, 30, 80) == "dial-ccw" && km::dial_zone(50, -40, 30, 80) == "dial-cw" &&
              km::dial_zone(90, 0, 30, 80).empty() && km::dial_zone(0, 79, 30, 80) == "dial-cw");
        // Colours (s006).
        check("keypad: colours", km::is_color("#3B82f6") && !km::is_color("3b82f6") && !km::is_color("#3b82f") &&
                                 !km::is_color("#3b82fg"));
        {
            Fix f;
            check("keypad: colour a bound key", km::verbs::set_color(f.j, f.s, "Krita", "key1", "#ff0000") &&
                  f.s.binding(km::Store::id("Krita", "key1"))->color == "#ff0000" &&
                  f.j.undo_label() == "Colour of Key 1 in Krita", f.j.undo_label());
            check("keypad: a new action keeps the key's colour",
                  km::verbs::set_keys(f.j, f.s, "Krita", "key1", "ctrl+y") &&
                  f.s.binding(km::Store::id("Krita", "key1"))->color == "#ff0000");
            check("keypad: an unbound key can't be coloured; a bad colour is refused",
                  !km::verbs::set_color(f.j, f.s, "Krita", "key18", "#00ff00") &&
                  !km::verbs::set_color(f.j, f.s, "Krita", "key1", "red"));
            std::string e;
            const auto back = km::parse(km::serialize(f.s.keymap()), e);
            check("keypad: the colour survives the file", back && back->resolve("key1", "krita")->color == "#ff0000", e);
            check("keypad: a bad colour in the file is named",
                  !km::parse(R"({"profiles":[{"name":"S","bindings":{"key1":{"keys":"a","color":"blue"}}}]})", e) &&
                  e.find("color") != std::string::npos, e);
            check("keypad: reset colour", km::verbs::set_color(f.j, f.s, "Krita", "key1", "") &&
                  f.s.binding(km::Store::id("Krita", "key1"))->color.empty());
        }
        // Sharing profiles (s014).
        {
            Fix f;
            const std::string file = km::export_profile(*f.s.profile("Krita"));
            std::string e;
            const auto in = km::read_import(file, e);
            check("share: an export reads back as the same profile",
                  in && in->profiles.size() == 1 && in->profiles[0] == *f.s.profile("Krita") && in->notes.empty(), e);
            check("share: an export is also a keymap file", km::parse(file, e).has_value(), e);
            std::vector<std::string> added, notes;
            check("share: import a profile already here -> numbered, one step",
                  km::verbs::import_profiles(f.j, f.s, in->profiles, &added, &notes) && added == std::vector<std::string>{"Krita 2"} &&
                  f.s.profile("Krita 2") && f.s.profile("Krita 2")->bindings == f.s.profile("Krita")->bindings &&
                  f.j.undo_label() == "Import “Krita 2”" && notes.size() == 1, f.j.undo_label());
            check("share: undo takes it out again", f.j.undo().done && !f.s.profile("Krita 2"));
            const auto whole = km::read_import(km::serialize(km::defaults()), e);
            check("share: a whole keymap imports its app profiles, System left out with a note",
                  whole && whole->profiles.size() == 2 && whole->notes.size() == 1, e);
            check("share: only a System profile -> nothing to import",
                  !km::read_import(R"({"profiles":[{"name":"S","bindings":{}}]})", e) && e.find("System") != std::string::npos, e);
            check("share: not a keymap -> says why", !km::read_import("hello", e) && !e.empty(), e);
            // Switch keys: to a profile in the import (renamed with it), to one that isn't here (left out).
            km::Profile a{"Ink", {"org.inkscape.Inkscape"}, {}, {}}, b{"Krita", {"krita"}, {}, {}};
            km::Action to_b; to_b.kind = km::Action::Kind::Profile; to_b.profile = "Krita";
            km::Action to_x = to_b; to_x.profile = "Nowhere";
            km::Action nxt = to_b; nxt.profile = "next";
            a.bindings["key1"] = to_b; a.bindings["key2"] = to_x; a.bindings["key3"] = nxt;
            added.clear(); notes.clear();
            check("share: switch keys follow a rename; a missing target is left out",
                  km::verbs::import_profiles(f.j, f.s, {a, b}, &added, &notes) &&
                  added == std::vector<std::string>{"Ink", "Krita 2"} &&
                  f.s.profile("Ink")->bindings.at("key1").profile == "Krita 2" &&
                  !f.s.profile("Ink")->bindings.count("key2") && f.s.profile("Ink")->bindings.at("key3").profile == "next" &&
                  f.j.undo_label() == "Import 2 profiles", f.j.undo_label());
        }
        // More starter profiles (s016).
        {
            const auto lib = km::starter_library();
            std::vector<std::string> names;
            for (const auto& p : lib) names.push_back(p.name);
            check("library: GIMP, Inkscape, Blender", names == std::vector<std::string>{"GIMP", "Inkscape", "Blender"});
            bool keys_ok = true, labels_ok = true, apps_ok = true, tint_ok = true;
            std::string bad;
            for (const auto& p : lib) {
                apps_ok &= !p.apps.empty();
                tint_ok &= model::look::is_tint(p.tint);
                for (const auto& [c, a] : p.bindings) {
                    if (a.kind == km::Action::Kind::Keys && a.codes.empty()) { keys_ok = false; bad += p.name + "." + c + " "; }
                    labels_ok &= !a.label.empty() && km::valid_label(a.label) && km::is_color(a.color);
                }
            }
            check("library: every shortcut is one huipad can send", keys_ok, bad);
            check("library: every key named and coloured; apps and tint set", labels_ok && apps_ok && tint_ok);
            check("library: keys 1-16 and the dial in each",
                  lib[0].bindings.size() == 19 && lib[1].bindings.size() == 19 && lib[2].bindings.size() == 19);
            std::string e;
            bool round = true;
            for (const auto& p : lib) {
                const auto in = km::read_import(km::export_profile(p), e);
                round &= in && in->profiles.size() == 1 && in->profiles[0] == p;
            }
            check("library: each survives export / import unchanged", round, e);
            Fix f;
            std::vector<std::string> added;
            check("library: importing all three is one step",
                  km::verbs::import_profiles(f.j, f.s, lib, &added) && added.size() == 3 &&
                  f.s.keymap().resolve("key7", "org.blender.Blender")->keys == "kp1" &&
                  f.s.keymap().resolve("key3", "gimp")->label == "Paintbrush");
            check("keys: the number pad", km::parse_chord("kp1").has_value() && km::parse_chord("kpperiod").has_value() &&
                  km::pretty_chord("kpplus") == "Num +" && km::key_name(*km::parse_chord("kp7")->begin()) == "kp7");
        }
        // Key names (s013).
        {
            Fix f;
            check("label: name a bound key", km::verbs::set_label(f.j, f.s, "Krita", "key11", "  Zoom out ±  ") &&
                  f.s.binding(km::Store::id("Krita", "key11"))->label == "Zoom out ±" &&
                  f.j.undo_label() == "Name of Key 11 in Krita", f.j.undo_label());
            check("label: the key face shows the name, else what it does",
                  km::shown(*f.s.binding(km::Store::id("Krita", "key11"))) == "Zoom out ±" &&
                  km::shown(*f.s.binding(km::Store::id("Krita", "key12"))) == "Save");
            check("label: a new action keeps the name", km::verbs::set_keys(f.j, f.s, "Krita", "key11", "ctrl+minus") &&
                  f.s.binding(km::Store::id("Krita", "key11"))->label == "Zoom out ±");
            check("label: refused -- unbound key, two lines, too long, unchanged",
                  !km::verbs::set_label(f.j, f.s, "Krita", "key18", "x") &&
                  !km::verbs::set_label(f.j, f.s, "Krita", "key11", "a\nb") &&
                  !km::verbs::set_label(f.j, f.s, "Krita", "key11", std::string(25, 'x')) &&
                  km::verbs::set_label(f.j, f.s, "Krita", "key1", std::string(24, 'x')) &&
                  !km::verbs::set_label(f.j, f.s, "Krita", "key11", "Zoom out ±"));
            check("label: 24 characters, not bytes", km::valid_label("ÄÖÜäöüßéèêëàâîïôûùçñ←→↑↓"));
            std::string e;
            const auto back = km::parse(km::serialize(f.s.keymap()), e);
            check("label: the name survives the file", back && back->resolve("key11", "krita")->label == "Zoom out ±", e);
            check("label: a bad name in the file is named",
                  !km::parse(R"({"profiles":[{"name":"S","bindings":{"key1":{"keys":"a","label":7}}}]})", e) &&
                  e.find("label") != std::string::npos, e);
            check("label: clear the name", km::verbs::set_label(f.j, f.s, "Krita", "key11", "") &&
                  f.s.binding(km::Store::id("Krita", "key11"))->label.empty() && f.j.undo().done &&
                  f.s.binding(km::Store::id("Krita", "key11"))->label == "Zoom out ±");
            check("label: the starter names keys", km::defaults().resolve("key11", "")->label == "Redo" &&
                  km::defaults().resolve("key13", "")->label.empty());
        }
        {
            const auto d = km::defaults();
            bool ok = true;
            for (const auto& p : d.profiles) ok = ok && model::look::is_tint(km::profile_tint(d, p.name));
            check("keypad: every profile gets a look tint; System is indigo",
                  ok && km::profile_tint(d, "System") == "indigo" && km::profile_tint(d, "Krita") != km::profile_tint(d, "Klimt"));
            int coloured = 0;
            bool valid = true;
            for (const auto& p : d.profiles)
                for (const auto& [c, a] : p.bindings)
                    if (!a.color.empty()) { ++coloured; valid = valid && km::is_color(a.color); }
            bool button = true;
            for (const auto& p : d.profiles) button = button && p.bindings.count("dial-button");
            check("keypad: every starter profile gives the dial button a job", button);
            check("keypad: the starter is colourful, every colour valid", coloured >= 30 && valid,
                  std::to_string(coloured));
            std::string e2;
            const auto back = km::parse(km::serialize(d), e2);
            check("keypad: starter colours survive save + load",
                  back && back->profiles.size() == d.profiles.size() &&
                  back->profiles[0].bindings.at("key1").color == d.profiles[0].bindings.at("key1").color, e2);
        }
        // s007: profiles.
        {
            Fix f;
            std::string err;
            check("profiles: add an app profile", km::verbs::add_profile(f.j, f.s, "Inkscape", {"org.inkscape.Inkscape"}, &err) &&
                  f.s.keymap().profiles.back().name == "Inkscape", err);
            check("profiles: a taken name is refused, said why",
                  !km::verbs::add_profile(f.j, f.s, "Krita", {"x"}, &err) && err.find("Krita") != std::string::npos, err);
            check("profiles: no app ids is refused", !km::verbs::add_profile(f.j, f.s, "Gimp", {}, &err));
            check("profiles: a name with a newline is refused", !km::verbs::add_profile(f.j, f.s, "a\nb", {"x"}, &err));
            check("profiles: \"next\" can't be a name", !km::verbs::add_profile(f.j, f.s, "next", {"x"}, &err));
            f.j.undo();
            check("profiles: add undone", !f.s.profile("Inkscape"));
            const auto order = [&] { std::string o; for (const auto& p : f.s.keymap().profiles) o += p.name + ","; return o; };
            check("profiles: rename keeps its place and its keys",
                  km::verbs::rename_profile(f.j, f.s, "Krita", "Krita 5", &err) && order() == "System,Krita 5,Klimt," &&
                  f.s.binding(km::Store::id("Krita 5", "key3"))->keys == "b", order());
            f.j.undo();
            check("profiles: rename undone, same place", order() == "System,Krita,Klimt,", order());
            check("profiles: System can't be deleted", !km::verbs::delete_profile(f.j, f.s, "System"));
            check("profiles: delete Krita", km::verbs::delete_profile(f.j, f.s, "Krita") && order() == "System,Klimt,");
            f.j.undo();
            check("profiles: delete undone, back in its place with its keys",
                  order() == "System,Krita,Klimt," && f.s.binding(km::Store::id("Krita", "key3")).has_value());
            check("profiles: set apps", km::verbs::set_apps(f.j, f.s, "Klimt", km::verbs::split_apps("io.github.scott8420.Klimt.desktop, klimt, klimt-dev"), &err) &&
                  f.s.profile("Klimt")->apps == std::vector<std::string>{"io.github.scott8420.Klimt", "klimt", "klimt-dev"}, err);
            check("profiles: System lists no apps", !km::verbs::set_apps(f.j, f.s, "System", {"x"}, &err));
            check("profiles: an id with a space is refused", !km::verbs::set_apps(f.j, f.s, "Klimt", {"my app"}, &err));
            check("profiles: pick a tint", km::verbs::set_tint(f.j, f.s, "Krita", "lime") && km::profile_tint(f.s.keymap(), "Krita") == "lime");
            check("profiles: not a tint is refused", !km::verbs::set_tint(f.j, f.s, "Krita", "plaid"));
            std::string e2;
            const auto back = km::parse(km::serialize(f.s.keymap()), e2);
            check("profiles: the tint survives the file", back && back->profiles[1].tint == "lime", e2);
            check("profiles: back to automatic", km::verbs::set_tint(f.j, f.s, "Krita", "") && km::profile_tint(f.s.keymap(), "Krita") != "lime");
            check("profiles: two profiles with one name don't parse",
                  !km::parse(R"({"profiles":[{"name":"A"},{"name":"A","apps":["x"]}]})", e2) && e2.find("two profiles") != std::string::npos, e2);
            check("profiles: a bad tint doesn't parse", !km::parse(R"({"profiles":[{"name":"A","tint":"plaid"}]})", e2));
            check("profiles: split_apps trims, drops .desktop and repeats",
                  km::verbs::split_apps(" a.b.desktop,\nkrita ; Krita,, ") == std::vector<std::string>{"a.b", "krita"});
            check("profiles: free_name", km::verbs::free_name(f.s, "Krita") == "Krita 2" && km::verbs::free_name(f.s, "Gimp") == "Gimp");
        }
        {
            Fix f;
            check("switch: a key switches profile", km::verbs::set_switch(f.j, f.s, "System", "dial-button", "next") &&
                  km::describe(*f.s.binding(km::Store::id("System", "dial-button"))) == "Next profile");
            check("switch: to a profile that isn't there is refused", !km::verbs::set_switch(f.j, f.s, "System", "key1", "Nope"));
            const auto& k = f.s.keymap();
            check("switch: next cycles Auto -> each profile -> Auto",
                  km::next_pin(k, "", "next") == "System" && km::next_pin(k, "System", "next") == "Krita" &&
                  km::next_pin(k, "Krita", "next") == "Klimt" && km::next_pin(k, "Klimt", "next").empty());
            const km::Profile* kr = f.s.profile("Krita");
            check("switch: a pinned profile resolves like a focused one",
                  k.resolve_in(kr, "key3") == k.resolve("key3", "krita") &&
                  k.resolve_in(kr, "key13") == k.resolve("key13", "") && k.resolve_in(nullptr, "key1") == k.resolve("key1", ""));
            check("press: the file names the control, round trip",
                  km::press_text("key7", 3) == "key7\n3\n" && km::press_control(km::press_text("key7", 3)) == "key7" &&
                  km::press_control(km::press_text("dial-cw", 9)) == "dial-cw" &&
                  km::press_control("dial-button") == "dial-button");
            check("press: Huipad focused is seen, others aren't",
                  km::is_huipad_focus("io.github.scott8420.Huipad\nhuipad\n") && km::is_huipad_focus("io.github.scott8420.huipad") &&
                  !km::is_huipad_focus("org.kde.krita\nio.github.scott8420.Huipad\n") && !km::is_huipad_focus("") &&
                  !km::is_huipad_focus("io.github.scott8420.Huipad.Extra"));
            check("topbar: active lists the profiles after the two lines the app reads",
                  km::active_text(km::defaults(), "Krita", true) == "Krita\npinned\nSystem\nKrita\nKlimt\n" &&
                  km::active_text(km::defaults(), "System", false).rfind("System\nauto\n", 0) == 0);
            check("topbar: a request names next / auto / a profile",
                  km::request_target("next\n4\n") == "next" && km::request_target(" Krita \n5\n") == "Krita" &&
                  km::request_target("auto") == "auto");
            check("topbar: junk requests name nothing",
                  km::request_target("").empty() && km::request_target("\n3\n").empty() &&
                  km::request_target(std::string(60, 'x')).empty());
            check("press: junk names nothing",
                  km::press_control("").empty() && km::press_control("key0\n1\n").empty() &&
                  km::press_control("rm -rf\n1\n").empty() && km::press_control("\nkey3\n").empty());
            check("hidden: an app key over System's names System's",
                  k.hidden_system(kr, "key3") == &k.system()->bindings.at("key3"));
            check("hidden: a key the app leaves to System hides nothing", !k.hidden_system(kr, "key13"));
            check("hidden: System itself and no profile hide nothing",
                  !k.hidden_system(k.system(), "key3") && !k.hidden_system(nullptr, "key3"));
            check("switch: auto and a name", km::next_pin(k, "Krita", "auto").empty() && km::next_pin(k, "", "Klimt") == "Klimt" &&
                  km::next_pin(k, "Krita", "Gone") == "Krita");
            std::string e2;
            const auto back = km::parse(km::serialize(k), e2);
            check("switch: the profile action survives the file",
                  back && back->profiles[0].bindings.at("dial-button").kind == km::Action::Kind::Profile &&
                  back->profiles[0].bindings.at("dial-button").profile == "next", e2);
        }
        // s007: the window remembers its size.
        {
            namespace win = model::window;
            const win::State st{1280, 840, true};
            const auto back = win::parse(win::serialize(st));
            check("window: size + maximized survive the file", back && *back == st);
            check("window: silly sizes are clamped", win::parse(R"({"width": 5, "height": 99999})")->width == 400 &&
                  win::parse(R"({"width": 5, "height": 99999})")->height == 10000);
            check("window: not JSON -> nothing (the defaults are used)", !win::parse("nope"));
        }
        // The drawn keypad.
        {
            const auto& L = km::keypad_layout();
            std::vector<std::string> seen;
            bool overlap = false, inside = true;
            std::vector<std::vector<int>> grid(5, std::vector<int>(4, 0));
            for (const auto& c : L) {
                seen.push_back(c.control);
                for (int r = c.row; r < c.row + c.rows; ++r)
                    for (int col = c.col; col < c.col + c.cols; ++col) {
                        if (r < 0 || r >= 5 || col < 0 || col >= 4) { inside = false; continue; }
                        if (grid[static_cast<std::size_t>(r)][static_cast<std::size_t>(col)]++) overlap = true;
                    }
            }
            std::sort(seen.begin(), seen.end());
            const bool unique = std::adjacent_find(seen.begin(), seen.end()) == seen.end();
            bool all = seen.size() == 18;
            for (int k = 1; k <= 18; ++k)
                all = all && std::find(seen.begin(), seen.end(), "key" + std::to_string(k)) != seen.end();
            check("keypad: layout has the 18 keys, each once", all && unique, std::to_string(seen.size()));
            check("keypad: layout cells don't overlap and fit 4x5", !overlap && inside);
            int keyrows_full = 0;
            for (int r = 0; r < 5; ++r) keyrows_full += std::all_of(grid[static_cast<std::size_t>(r)].begin(), grid[static_cast<std::size_t>(r)].end(), [](int n) { return n == 1; });
            check("keypad: the five key rows are full (no gaps)", keyrows_full == 5);
        }
    }

    std::cout << "-----------------------------------------------\n";
    std::cout << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}
