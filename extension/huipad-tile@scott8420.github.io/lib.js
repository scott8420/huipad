// Huipad focus -- the extension's pure helpers (no gi:// imports), so they are
// tested with node outside the shell: node tools/test_extension_lib.mjs

// ── Focus (s004, M3) ────────────────────────────────────────────────────────
// What the extension tells huipadd about the focused window: every id that
// might name its app, one per line, best first, so a keymap profile can list
// whichever one the user knows. huipadd reads $XDG_RUNTIME_DIR/huipad/focus.
//
// ids: {desktop, sandboxed, gtk, wmClass, wmInstance} -- any may be null.
//   desktop    Shell.WindowTracker app id, e.g. "org.kde.krita.desktop"
//   sandboxed  Flatpak / Snap app id
//   gtk        GTK application id (Wayland GTK apps)
//   wmClass / wmInstance   X11 / XWayland class, or the Wayland app_id
// Returns "" for no window (desktop, overview): huipadd falls back to System.
export function focusText(ids) {
    if (!ids)
        return '';
    const out = [];
    const add = v => {
        if (typeof v !== 'string')
            return;
        let id = v.trim();
        if (id.endsWith('.desktop'))
            id = id.slice(0, -'.desktop'.length);
        // The shell names windows it can't match to an app "window:1234";
        // that id changes every time and no profile can list it.
        if (!id || id.startsWith('window:') || id.includes('\n'))
            return;
        if (!out.some(x => x.toLowerCase() === id.toLowerCase()))
            out.push(id);
    };
    add(ids.desktop);
    add(ids.sandboxed);
    add(ids.gtk);
    add(ids.wmClass);
    add(ids.wmInstance);
    return out.length ? `${out.join('\n')}\n` : '';
}

// ── Hint (s007) ─────────────────────────────────────────────────────────────
// huipadd's hint file: the profile's name on the first line, a counter on
// the next (so the same name twice is still a change). -> what the OSD says.
export function hintLabel(text) {
    if (typeof text !== 'string')
        return '';
    const first = text.split('\n')[0].trim();
    return first ? `Keypad: ${first}` : '';
}
