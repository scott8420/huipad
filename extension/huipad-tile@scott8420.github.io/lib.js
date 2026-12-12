// Huipad Tile -- the tile's pure helpers (no gi:// imports), so they are tested
// with node outside the shell: node tools/test_extension_lib.mjs
//
// The JS twin of model/TileText (C++). The app cleans and caps again on arrival,
// because the same action is also reached from `huipad --send`. Change one,
// change the other; both tests run the same cases.

export const MAX_CHARS = 20000;   // a capture is a few lines, not a chapter

// Line endings made plain, trailing space off each line, blank runs squeezed,
// ends trimmed. Lines and paragraphs keep their shape.
export function cleaned(text) {
    if (typeof text !== 'string')
        return '';
    return text
        .replace(/\r\n?/g, '\n')
        .replace(/[ \t]+\n/g, '\n')
        .replace(/\n{3,}/g, '\n\n')
        .trim();
}

// {text} to send, or {error} to show, or {} for nothing at all.
// where: 'line' | 'clipboard' | 'selection'
export function sendRequest(raw, where = 'line') {
    const text = cleaned(raw);
    if (!text)
        return where === 'line' ? {}
            : {error: where === 'clipboard' ? 'The clipboard has no text.' : 'Nothing is selected.'};
    const n = [...text].length;   // characters (code points), as the app counts
    if (n > MAX_CHARS)
        return {error: `That's ${n} characters -- the tile takes up to ${MAX_CHARS} at a time.`};
    return {text};
}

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
