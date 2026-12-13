// Huipad focus -- tells huipadd which app has focus, so the keypad's app
// profiles switch by themselves (s004, M3).
//
// Wayland gives normal programs no way to see the focused window; the shell
// can. On every focus change this writes the window's app ids (lib.js
// focusText: desktop id, Flatpak id, GTK id, window class -- one per line) to
// $XDG_RUNTIME_DIR/huipad/focus, which huipadd watches. Disabled (or logged
// out) -> the file is emptied and huipadd falls back to the System profile.
//
// s007: HINT. A key or the dial button can switch profile by hand; huipadd
// then writes the profile's name to $XDG_RUNTIME_DIR/huipad/hint (name, then
// a counter so the same name twice still shows). This shows it the way GNOME
// shows volume / brightness: an OSD in the middle of the screen.
//
// s006: the old quick-settings "send text" tile (a Cairn demo) is gone. The
// folder keeps its name so an installed copy is replaced, not doubled. A tile
// may come back later as a profile switcher.

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';

import {focusText, hintLabel} from './lib.js';

// ── Focus -> huipadd ─────────────────────────────────────────────────────────
class FocusWatcher {
    constructor() {
        this._dir = Gio.File.new_for_path(
            GLib.build_filenamev([GLib.get_user_runtime_dir(), 'huipad']));
        this._file = this._dir.get_child('focus');
        this._last = null;
        this._ids = [];
    }

    start() {
        const tracker = Shell.WindowTracker.get_default();
        // focus-window: a different window. focus-app: the tracker matched the
        // window to its app a moment after it got focus (new windows).
        this._ids.push([global.display,
            global.display.connect('notify::focus-window', () => this._update())]);
        this._ids.push([tracker, tracker.connect('notify::focus-app', () => this._update())]);
        this._update();
    }

    stop() {
        for (const [obj, id] of this._ids)
            obj.disconnect(id);
        this._ids = [];
        this._write('');   // nobody tracks focus now: huipadd uses System
    }

    _update() {
        const w = global.display.focus_window;
        let text = '';
        if (w) {
            const app = Shell.WindowTracker.get_default().get_window_app(w);
            text = focusText({
                desktop: app ? app.get_id() : null,
                sandboxed: w.get_sandboxed_app_id?.() ?? null,
                gtk: w.get_gtk_application_id?.() ?? null,
                wmClass: w.get_wm_class?.() ?? null,
                wmInstance: w.get_wm_class_instance?.() ?? null,
            });
        }
        this._write(text);
    }

    _write(text) {
        if (text === this._last)
            return;
        this._last = text;
        try {
            this._dir.make_directory_with_parents(null);
        } catch (e) {
            if (!e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.EXISTS)) {
                console.log(`huipad-tile: focus dir: ${e.message}`);
                return;
            }
        }
        // Written beside and renamed over (REPLACE_DESTINATION): huipadd never
        // reads half a file, and sees the rename (inotify IN_MOVED_TO).
        const bytes = new GLib.Bytes(new TextEncoder().encode(text));
        this._file.replace_contents_bytes_async(bytes, null, false,
            Gio.FileCreateFlags.REPLACE_DESTINATION, null, (file, res) => {
                try {
                    file.replace_contents_finish(res);
                } catch (e) {
                    console.log(`huipad-tile: focus write: ${e.message}`);
                }
            });
    }
}

// ── huipadd -> the screen: a profile switched by hand ───────────────────────
class HintWatcher {
    constructor(iconPath) {
        this._file = Gio.File.new_for_path(
            GLib.build_filenamev([GLib.get_user_runtime_dir(), 'huipad', 'hint']));
        this._icon = GLib.file_test(iconPath, GLib.FileTest.EXISTS)
            ? Gio.icon_new_for_string(iconPath)
            : new Gio.ThemedIcon({name: 'input-keyboard-symbolic'});
        this._monitor = null;
        this._id = 0;
    }

    start() {
        // Watch the folder: huipadd writes beside and renames over.
        const dir = this._file.get_parent();
        try {
            dir.make_directory_with_parents(null);
        } catch (e) {
            if (!e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.EXISTS))
                console.log(`huipad: hint dir: ${e.message}`);
        }
        this._monitor = dir.monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, null);
        this._id = this._monitor.connect('changed', (_m, file, other, event) => {
            const named = f => f && f.get_basename() === 'hint';
            if ((event === Gio.FileMonitorEvent.RENAMED || event === Gio.FileMonitorEvent.MOVED_IN) && named(other) ||
                (event === Gio.FileMonitorEvent.CHANGES_DONE_HINT || event === Gio.FileMonitorEvent.CREATED) && named(file))
                this._show();
        });
    }

    stop() {
        if (this._monitor) {
            this._monitor.disconnect(this._id);
            this._monitor.cancel();
        }
        this._monitor = null;
    }

    _show() {
        this._file.load_contents_async(null, (file, res) => {
            let text = '';
            try {
                const [, bytes] = file.load_contents_finish(res);
                text = new TextDecoder().decode(bytes);
            } catch (e) {
                return;
            }
            const label = hintLabel(text);
            if (!label)
                return;
            const osd = Main.osdWindowManager;
            if (osd.showAll)                 // GNOME 46+
                osd.showAll(this._icon, label, null, null);
            else                             // GNOME 45
                osd.show(-1, this._icon, label, null, null);
        });
    }
}

export default class HuipadFocusExtension extends Extension {
    enable() {
        this._focus = new FocusWatcher();
        this._focus.start();
        this._hint = new HintWatcher(`${this.path}/icons/huipad-logo-symbolic.svg`);
        this._hint.start();
    }

    disable() {
        this._focus?.stop();
        this._focus = null;
        this._hint?.stop();
        this._hint = null;
    }
}
