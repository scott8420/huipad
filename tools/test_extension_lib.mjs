// node tools/test_extension_lib.mjs -- the focus extension's pure helpers.
import {focusText, hintLabel} from '../extension/huipad-tile@scott8420.github.io/lib.js';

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

console.log('-----------------------------------------------');
console.log(`${pass} pass / ${fail} fail`);
process.exit(fail ? 1 : 0);
