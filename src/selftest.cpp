// huipad_selftest -- the headless core harness.
//
// A seed is only trustworthy if its paradigms are EXERCISED, not just described
// (CANON: "a claim in the doc isn't a fact until a consumer exercises it"). This
// runs the GTK-free core with no display, so a future you can trust the pump and
// the mapping before wiring any widget on top:
//   * Recents  -- move-to-front + trim + the JSON round-trip with stale-prune;
//   * TextMap  -- forward(selection) -> inverse(map_range) round-trips byte-exact
//                 across single-line / multi-line / cross-paragraph / UTF-8, and
//                 chrome lines are never landed on.
//
//   cmake --build build --target huipad_selftest && ./build/huipad_selftest

#include "model/Document.hpp"
#include "model/Drawers.hpp"
#include "model/Kd100.hpp"
#include "model/Keymap.hpp"
#include "model/Recents.hpp"
#include "model/Shortcuts.hpp"
#include "model/Stones.hpp"
#include "model/Undo.hpp"
#include "model/TextMap.hpp"
#include "model/TileText.hpp"

#include <algorithm>
#include <cstdint>
#include <linux/input-event-codes.h>
#include <filesystem>
#include <fstream>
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

// The FORWARD mapping, mirroring what a viewer's selection() would do: a
// (al,ac)-(cl,cc) mark -> V byte endpoints -> codepoint range + quote. Returns
// the byte endpoints too, so the round-trip through map_range can be exact.
struct Fwd { int cp_start, cp_end, bstart, bend; std::string quote, V; };
Fwd forward(const std::vector<model::FlatLine>& flat, int al, int ac, int cl, int cc) {
    std::vector<int> off;
    std::string V = model::visible_text(flat, off);
    int bstart = off[static_cast<std::size_t>(al)] +
                 std::min(ac, static_cast<int>(flat[static_cast<std::size_t>(al)].text.size()));
    int bend   = off[static_cast<std::size_t>(cl)] +
                 std::min(cc, static_cast<int>(flat[static_cast<std::size_t>(cl)].text.size()));
    std::string quote = V.substr(static_cast<std::size_t>(bstart),
                                 static_cast<std::size_t>(bend - bstart));
    int cps = model::utf8_length(V.substr(0, static_cast<std::size_t>(bstart)));
    int cpe = cps + model::utf8_length(quote);
    return {cps, cpe, bstart, bend, quote, V};
}

// Assert map_range inverts forward(): endpoints mapped back through byte_off
// reproduce the forward byte endpoints and reconstruct the same quote.
void roundtrip(const std::vector<model::FlatLine>& flat,
               int al, int ac, int cl, int cc, const std::string& what) {
    Fwd f = forward(flat, al, ac, cl, cc);
    std::vector<int> off;
    (void)model::visible_text(flat, off);
    model::LineCol s, e;
    const bool ok = model::map_range(flat, f.cp_start, f.cp_end, s, e);
    check("textmap: " + what + " maps", ok);
    if (!ok) return;
    const int rb0 = off[static_cast<std::size_t>(s.line)] + s.col;
    const int rb1 = off[static_cast<std::size_t>(e.line)] + e.col;
    check("textmap: " + what + " round-trips byte-exact",
          rb0 == f.bstart && rb1 == f.bend,
          std::to_string(rb0) + "," + std::to_string(rb1) +
          " vs " + std::to_string(f.bstart) + "," + std::to_string(f.bend));
    check("textmap: " + what + " reconstructs quote",
          f.V.substr(static_cast<std::size_t>(rb0),
                     static_cast<std::size_t>(rb1 - rb0)) == f.quote);
}
}  // namespace

int main() {
    std::cout << "huipad_selftest -- recents pump + textmap mapping + kd100 decoder\n";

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

    // ── Drawers: at most one open, the scrim iff one is open ─────────────────
    {
        std::cout << "[drawers]\n";
        using Side = model::Drawers::Side;
        model::Drawers d;
        check("drawers: start closed, no scrim", d.open() == Side::None && !d.scrim());
        check("drawers: close when closed changes nothing", !d.close());
        check("drawers: toggle left opens it", d.toggle(Side::Left) && d.is_open(Side::Left) && d.scrim());
        check("drawers: toggle right closes left, opens right",
              d.toggle(Side::Right) && d.is_open(Side::Right) && !d.is_open(Side::Left));
        check("drawers: show the open one changes nothing", !d.show(Side::Right));
        check("drawers: toggle the open one closes it", d.toggle(Side::Right) && !d.scrim());
        d.show(Side::Left);
        check("drawers: close closes whichever is open", d.close() && d.open() == Side::None);
        check("drawers: None is never 'open'", !d.is_open(Side::None));
        // The keys the drawers advertise are wired: both toggles in the registry.
        int wired = 0;
        for (const auto& r : model::shortcut_registry())
            if (r.action == "win.toggle-left-drawer" || r.action == "win.toggle-right-drawer") ++wired;
        check("drawers: both toggles have a registered key", wired == 2);
    }

    std::cout << "-----------------------------------------------\n";

    // -- Recents: list ops + JSON round-trip with prune -----------------------
    {
        std::vector<std::string> l;
        model::recents_add(l, "/a");
        model::recents_add(l, "/b");
        model::recents_add(l, "/c");
        check("recents: newest first", l.size() == 3 && l.front() == "/c");
        model::recents_add(l, "/a");
        check("recents: re-add moves to front (no dup)",
              l.size() == 3 && l.front() == "/a");
        model::recents_add(l, "/x/");
        check("recents: trailing slash normalised",
              std::find(l.begin(), l.end(), "/x") != l.end() &&
              std::find(l.begin(), l.end(), "/x/") == l.end());
        std::vector<std::string> cap;
        for (int i = 0; i < 20; ++i)
            model::recents_add(cap, "/p" + std::to_string(i), 8);
        check("recents: trim to max (8)", cap.size() == 8 && cap.front() == "/p19");

        const std::string base =
            (std::filesystem::temp_directory_path() / "huipad_selftest_recents").string();
        std::error_code ec;
        std::filesystem::remove_all(base, ec);
        const std::string live = base + "/live";
        std::filesystem::create_directories(live, ec);
        const std::string file = base + "/recent.json";

        std::vector<std::string> to_save = {live, base + "/GONE"};
        check("recents: save ok", model::save_recents(file, to_save));
        auto loaded = model::load_recents(file);
        check("recents: load prunes the missing path",
              loaded.size() == 1 && loaded.front() == live);
        check("recents: missing file -> empty",
              model::load_recents(base + "/nope.json").empty());
    }

    // -- s002: the document-lifecycle stone ------------------------------------
    std::cout << "\n-- document lifecycle (s002) --\n";
    {
        // The shared naming rule (menu, Recent page, welcome page).
        const auto lab = model::recents_labels({"/home/s/notes.txt", "/home/s/work/notes.txt", "/home/s/plan.txt"});
        check("recents labels: unique names stay bare", lab.size() == 3 && lab[2] == "plan.txt", lab.size() == 3 ? lab[2] : "");
        check("recents labels: a clash gets its parent folder",
              lab[0] == "notes.txt  (s)" && lab[1] == "notes.txt  (work)", lab[0] + " | " + lab[1]);
        check("recents labels: trailing slash still names it",
              model::recents_labels({"/x/Proj/"}).front() == "Proj");
        check("recents labels: no entries, no labels", model::recents_labels({}).empty());

        model::DocState d;
        check("title: closed -> just the app", model::window_title("Huipad", d) == "Huipad");
        d.open = true;
        check("title: untitled", model::window_title("Huipad", d) == "Untitled \u2014 Huipad", model::window_title("Huipad", d));
        d.path = "/home/s/notes.txt";
        check("title: the file's stem", model::window_title("Huipad", d) == "notes \u2014 Huipad", model::window_title("Huipad", d));
        d.dirty = true;
        check("title: a dot while unsaved", model::window_title("Huipad", d) == "\u2022 notes \u2014 Huipad", model::window_title("Huipad", d));
        d.path = "/home/s/.bashrc";
        check("title: a dotfile is named, not blank", model::doc_display_name(d) == ".bashrc", model::doc_display_name(d));

        check("utf8: ascii + accents + emoji", model::valid_utf8("plain caf\u00e9 \U0001F600"));
        check("utf8: a lone continuation byte is refused", !model::valid_utf8(std::string("a\x80" "b")));
        check("utf8: an overlong NUL is refused", !model::valid_utf8(std::string("\xC0\x80")));
        check("utf8: a surrogate is refused", !model::valid_utf8(std::string("\xED\xA0\x80")));
        check("utf8: a cut-off sequence is refused", !model::valid_utf8(std::string("ok\xE2\x82")));

        const auto base = std::filesystem::temp_directory_path() / "huipad_selftest_doc";
        std::error_code ec;
        std::filesystem::remove_all(base, ec);
        std::filesystem::create_directories(base, ec);
        const std::string f = (base / "a.txt").string();
        const std::string body = "line one\nl\u00EFne two\n";
        std::string why, back;
        check("doc io: write", model::write_text_file(f, body, why), why);
        check("doc io: no .tmp left behind", !std::filesystem::exists(f + ".tmp"));
        check("doc io: read round-trips byte-exact", model::read_text_file(f, back, why) && back == body, why);
        check("doc io: overwrite replaces", model::write_text_file(f, "x", why) && model::read_text_file(f, back, why) && back == "x");
        check("doc io: a missing file says so", !model::read_text_file((base / "nope.txt").string(), back, why) && !why.empty(), why);
        check("doc io: a folder is refused", !model::read_text_file(base.string(), back, why), why);
        { std::ofstream bin(base / "b.bin", std::ios::binary); bin << std::string("\xFF\xFE\x00\x01", 4); }
        check("doc io: binary is refused, not shown", !model::read_text_file((base / "b.bin").string(), back, why), why);
        check("doc io: an unwritable folder fails cleanly",
              !model::write_text_file((base / "no_such_dir" / "c.txt").string(), "x", why), why);
        std::filesystem::remove_all(base, ec);

        // The commands that need a document: Close is one, and each with a key
        // is a wired registry row, so greying it greys the key too.
        const auto& da = model::doc_actions();
        check("doc actions: close is a document command",
              std::find(da.begin(), da.end(), "close") != da.end());
        int keyed = 0;
        for (const auto& r : model::shortcut_registry())
            for (const auto& a : da)
                if (r.action == "win." + a && !r.accels.empty()) ++keyed;
        check("doc actions: save, save-as, close all have keys", keyed == 3, std::to_string(keyed));
        bool ctrl_w = false;
        for (const auto& r : model::shortcut_registry())
            if (r.action == "win.close") ctrl_w = std::find(r.accels.begin(), r.accels.end(), "<Ctrl>w") != r.accels.end();
        check("doc actions: Close is Ctrl+W", ctrl_w);
    }

    // -- TextMap: forward/inverse round-trip ----------------------------------
    {
        // A scene as a viewer flattens it:
        //   0 "The Cellar"     title  (non-prose)
        //   1 ""               gap    (non-prose)
        //   2 "She opened the" prose, para_start   <- para 1, wrap 1
        //   3 "old iron door." prose               <- para 1, wrap 2
        //   4 "Caf\u00e9 dust." prose, para_start  <- para 2 (UTF-8: é)
        std::vector<model::FlatLine> flat = {
            {"The Cellar",     false, false},
            {"",               false, false},
            {"She opened the", true,  true },
            {"old iron door.", true,  false},
            {"Caf\xC3\xA9 dust.", true, true },
        };
        roundtrip(flat, 2, 0, 2, 14, "single line");
        roundtrip(flat, 2, 4, 3, 8,  "multi-line (soft wrap)");
        roundtrip(flat, 2, 0, 4, 10, "cross-paragraph");
        roundtrip(flat, 4, 0, 4, 6,  "UTF-8 span (accented)");

        // Chrome is never landed on: a range covering all prose starts on line 2.
        std::vector<int> off;
        (void)model::visible_text(flat, off);
        model::LineCol s, e;
        model::map_range(flat, 0, 3, s, e);
        check("textmap: start snaps to prose, never chrome", s.line == 2);

        // Degenerate / empty inputs fail cleanly.
        check("textmap: empty range rejected", !model::map_range(flat, 5, 5, s, e));
        std::vector<model::FlatLine> no_prose = {{"Title", false, false}};
        check("textmap: no prose -> false", !model::map_range(no_prose, 0, 3, s, e));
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


    // ── The quick-settings-tile stone: the app side of what the tile sends ──
    // The SAME cases tools/test_extension_lib.mjs runs against lib.js, so the
    // shell's cleaning and the app's can't drift apart unnoticed.
    {
        namespace tile = model::tile;
        using W = tile::Where;
        check("tile: CRLF -> LF, trailing blanks off, ends trimmed",
              tile::cleaned("  One.  \r\nTwo. \t\r\n") == "One.\nTwo.");
        check("tile: blank runs squeezed to one blank line",
              tile::cleaned("A.\n\n\n\nB.") == "A.\n\nB.");
        check("tile: blanks inside a line are kept",
              tile::cleaned("a  b\tc") == "a  b\tc");
        check("tile: lone CR is a line break",
              tile::cleaned("a\rb") == "a\nb");
        {
            auto r = tile::request("   ", W::Line);
            check("tile: empty line -> nothing, no error", r.text.empty() && r.error.empty());
        }
        check("tile: empty clipboard / selection -> its own error",
              tile::request("", W::Clipboard).error == "The clipboard has no text." &&
              tile::request("\n", W::Selection).error == "Nothing is selected.");
        check("tile: text -> cleaned text",
              tile::request(" The ball was thrown by Sam. ").text == "The ball was thrown by Sam.");
        {
            auto over = tile::request(std::string(tile::kMaxChars + 1, 'x'));
            check("tile: too long -> error, nothing taken", over.text.empty() && !over.error.empty());
            check("tile: exactly the cap is fine",
                  tile::request(std::string(tile::kMaxChars, 'x')).text.size() == tile::kMaxChars);
        }
        check("tile: the cap counts characters, not bytes",
              tile::codepoints("\xc3\xa9t\xc3\xa9") == 3);   // "été"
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

    std::cout << "-----------------------------------------------\n";
    std::cout << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}
