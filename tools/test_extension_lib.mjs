// node tools/test_extension_lib.mjs -- the focus extension's pure helpers.
import {focusText, hintLabel, parseActive, indicatorLabel, requestText} from '../extension/huipad-tile@scott8420.github.io/lib.js';

let pass = 0, fail = 0;
function check(name, ok, detail = '') {
    if (ok) { pass++; console.log(`  PASS  ${name}`); }
    else { fail++; console.log(`  FAIL  ${name}  ${detail}`); }
}

// Focus (s004): what the extension writes for huipadd.
check('focus: Krita (Flatpak) -> desktop id first, deduped, .desktop stripped',
      focusText({desktop: 'org.kde.krita.desktop', sandboxed: 'org.kde.krita', gtk: null,
                 wmClass: 'krita', wmInstance: 'krita'}) === 'org.kde.krita\nkrita\n',
      JSON.stringify(focusText({desktop: 'org.kde.krita.desktop', sandboxed: 'org.kde.krita', wmClass: 'krita', wmInstance: 'krita'})));
check('focus: a GTK app on Wayland',
      focusText({desktop: 'io.github.scott8420.Klimt.desktop', gtk: 'io.github.scott8420.Klimt',
                 wmClass: 'io.github.scott8420.Klimt'}) === 'io.github.scott8420.Klimt\n');
check('focus: an unmatched window keeps its class, drops "window:N"',
      focusText({desktop: 'window:42', wmClass: 'klimt'}) === 'klimt\n');
check('focus: case-insensitive dedupe keeps the first spelling',
      focusText({desktop: 'Krita', wmClass: 'krita'}) === 'Krita\n');
check('focus: no window -> empty', focusText(null) === '' && focusText({}) === '');
check('focus: blanks and non-strings are skipped',
      focusText({desktop: '  ', gtk: 7, wmClass: 'a'}) === 'a\n');

// Hint (s007): what the on-screen hint says.
check('hint: name then counter -> the name', hintLabel('Krita\n3\n') === 'Keypad: Krita');
check('hint: Auto shows which profile', hintLabel('Auto (System)\n4\n') === 'Keypad: Auto (System)');
check('hint: empty -> nothing', hintLabel('') === '' && hintLabel(null) === '');

// Top bar (s015).
{
    const a = parseActive('Krita\npinned\nSystem\nKrita\nKlimt\n');
    check('topbar: active parses name, pinned, profiles',
          a && a.name === 'Krita' && a.pinned && a.profiles.join(',') === 'System,Krita,Klimt', JSON.stringify(a));
    const b = parseActive('System\nauto\n');
    check('topbar: an older active file (no list) still parses', b && !b.pinned && b.profiles.length === 0);
    check('topbar: empty -> null', parseActive('') === null && parseActive(null) === null);
    check('topbar: label says auto when following focus',
          indicatorLabel(b) === 'System · auto' && indicatorLabel(a) === 'Krita' && indicatorLabel(null) === '');
    check('topbar: long names are cut', indicatorLabel({name: 'A very long profile name here', pinned: true}).length === 18);
    check('topbar: request text', requestText('next', 7) === 'next\n7\n');
}

console.log('-----------------------------------------------');
console.log(`${pass} pass / ${fail} fail`);
process.exit(fail ? 1 : 0);
