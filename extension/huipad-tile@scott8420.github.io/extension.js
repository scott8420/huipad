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
// s015: TOP BAR. A keypad icon and the profile in charge (huipadd's active
// file) in the top bar; its menu switches profile -- Follow focus (Auto),
// Next, or any profile -- by writing $XDG_RUNTIME_DIR/huipad/request, which
// huipadd honours like a switch key (so the OSD and the app follow).
//
// s006: the old quick-settings "send text" tile (a Cairn demo) is gone. The
// folder keeps its name so an installed copy is replaced, not doubled.

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';
import St from 'gi://St';
import Clutter from 'gi://Clutter';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

import {focusText, hintLabel, parseActive, indicatorLabel, requestText} from './lib.js';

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

// ── The top bar: the profile in charge, and a menu to switch (s015) ───────
const RUNTIME = () => GLib.build_filenamev([GLib.get_user_runtime_dir(), 'huipad']);

const HuipadIndicator = GObject.registerClass(
class HuipadIndicator extends PanelMenu.Button {
    _init(iconPath) {
        super._init(0.5, 'Huipad keypad');
        const box = new St.BoxLayout({style_class: 'panel-status-menu-box'});
        const gicon = GLib.file_test(iconPath, GLib.FileTest.EXISTS)
            ? Gio.icon_new_for_string(iconPath)
            : new Gio.ThemedIcon({name: 'input-keyboard-symbolic'});
        box.add_child(new St.Icon({gicon, style_class: 'system-status-icon'}));
        this._label = new St.Label({text: '', y_align: Clutter.ActorAlign.CENTER, style_class: 'huipad-label'});
        box.add_child(this._label);
        this.add_child(box);

        this._dir = Gio.File.new_for_path(RUNTIME());
        this._active = null;
        this._asked = 0;
        this._monitor = null;
        this._monitorId = 0;
        this.connect('destroy', () => this._unwatch());
        this._watch();
        this._read();
        // The menu is built on open, from the list huipadd published.
        this.menu.connect('open-state-changed', (_m, open) => { if (open) this._buildMenu(); });
        this._buildMenu();
    }

    _watch() {
        try {
            this._dir.make_directory_with_parents(null);
        } catch (e) {
            if (!e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.EXISTS))
                console.log(`huipad: runtime dir: ${e.message}`);
        }
        this._monitor = this._dir.monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, null);
        this._monitorId = this._monitor.connect('changed', (_m, file, other) => {
            const named = f => f && f.get_basename() === 'active';
            if (named(file) || named(other))
                this._read();
        });
    }

    _read() {
        this._dir.get_child('active').load_contents_async(null, (file, res) => {
            let text = '';
            try {
                const [, bytes] = file.load_contents_finish(res);
                text = new TextDecoder().decode(bytes);
            } catch (e) {
                text = '';
            }
            this._active = parseActive(text);
            this._label.text = this._active ? indicatorLabel(this._active) : '';
        });
    }

    _buildMenu() {
        this.menu.removeAll();
        const a = this._active;
        const head = new PopupMenu.PopupMenuItem(a ? `Keypad: ${a.name}${a.pinned ? '' : ' (follows focus)'}`
                                                   : 'Keypad: huipadd isn\'t running', {reactive: false});
        this.menu.addMenuItem(head);
        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        const add = (label, target, current) => {
            const item = new PopupMenu.PopupMenuItem(label);
            item.setOrnament(current ? PopupMenu.Ornament.CHECK : PopupMenu.Ornament.NONE);
            item.connect('activate', () => this._ask(target));
            this.menu.addMenuItem(item);
        };
        add('Follow focus (Auto)', 'auto', a && !a.pinned);
        for (const name of a ? a.profiles : [])
            add(name, name, a.pinned && a.name === name);
        add('Next profile', 'next', false);
        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        const open = new PopupMenu.PopupMenuItem('Open Huipad');
        open.connect('activate', () => {
            const app = Shell.AppSystem.get_default().lookup_app('io.github.scott8420.Huipad.desktop');
            if (app)
                app.activate();
            else
                GLib.spawn_command_line_async(GLib.build_filenamev([GLib.get_home_dir(), '.local', 'bin', 'huipad']));
        });
        this.menu.addMenuItem(open);
    }

    _ask(target) {
        const bytes = new GLib.Bytes(new TextEncoder().encode(requestText(target, `${Date.now()}.${++this._asked}`)));
        this._dir.get_child('request').replace_contents_bytes_async(bytes, null, false,
            Gio.FileCreateFlags.REPLACE_DESTINATION, null, (file, res) => {
                try {
                    file.replace_contents_finish(res);
                } catch (e) {
                    console.log(`huipad: request: ${e.message}`);
                }
            });
    }

    _unwatch() {
        if (this._monitor) {
            this._monitor.disconnect(this._monitorId);
            this._monitor.cancel();
            this._monitor = null;
        }
    }
});

export default class HuipadFocusExtension extends Extension {
    enable() {
        this._focus = new FocusWatcher();
        this._focus.start();
        this._hint = new HintWatcher(`${this.path}/icons/huipad-logo-symbolic.svg`);
        this._hint.start();
        // The top bar is extra: if it fails on some shell, focus and the
        // hint above keep working.
        try {
            this._indicator = new HuipadIndicator(`${this.path}/icons/huipad-logo-symbolic.svg`);
            Main.panel.addToStatusArea(this.uuid, this._indicator);
        } catch (e) {
            console.log(`huipad: top bar: ${e.message}`);
            this._indicator = null;
        }
    }

    disable() {
        this._focus?.stop();
        this._focus = null;
        this._hint?.stop();
        this._hint = null;
        this._indicator?.destroy();
        this._indicator = null;
    }
}
