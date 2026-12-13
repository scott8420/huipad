#pragma once

namespace huipad {

// The app stylesheet, installed once in App::on_activate at APPLICATION
// priority. resources/look.css (Rouster's dark skin) sits on top of it when
// the look is on; this file is what the keypad page needs either way.
//
// s006: the keypad is colourful (Scott: "make it colorful like rouster").
// Keys take the colour of what they do -- shortcut blue, scroll amber, command
// green -- unless the user gave the key its own colour, which KeypadPage
// writes into a CSS provider of its own (button.kp-key.kpc-<control>).
// The swatches in the editor are the same palette the profiles use.
inline const char* HUIPAD_CSS = R"CSS(
    /* The drawn KD100: a dark rounded body. */
    .kp-body {
        background-color: rgba(10, 8, 20, 0.45);
        border: 1px solid rgba(255, 255, 255, 0.10);
        border-radius: 26px;
        padding: 18px;
        box-shadow: 0 12px 40px rgba(0, 0, 0, 0.35);
    }
    button.kp-key {
        border-radius: 12px;
        padding: 6px 8px;
        background-image: none;
        color: #ffffff;
        border: 1px solid rgba(255, 255, 255, 0.16);
        box-shadow: 0 3px 0 rgba(0, 0, 0, 0.35);
        transition: background-color 120ms ease, box-shadow 120ms ease;
    }
    button.kp-key:hover { box-shadow: 0 3px 0 rgba(0, 0, 0, 0.35), 0 0 0 2px rgba(255, 255, 255, 0.22); }
    button.kp-key .kp-num { font-size: 0.78em; font-weight: 800; opacity: 0.75; }
    button.kp-key .kp-says { font-size: 0.86em; font-weight: 700; }
    button.kp-key.kp-shortcut { background-color: rgba(59, 130, 246, 0.78); }
    button.kp-key.kp-scroll   { background-color: rgba(245, 158, 11, 0.80); }
    button.kp-key.kp-command  { background-color: rgba(16, 185, 129, 0.78); }
    button.kp-key.kp-switch   { background-color: rgba(139, 92, 246, 0.85); }
    button.kp-key.kp-unbound  { background-color: rgba(255, 255, 255, 0.05); color: rgba(255, 255, 255, 0.55); }
    button.kp-key.kp-inherited { opacity: 0.45; }
    button.kp-key.kp-pressed { opacity: 1; box-shadow: 0 0 0 3px white, 0 0 18px 4px rgba(255,255,255,0.7); }
    button.kp-key .kp-over { font-size: 0.64em; font-weight: 700; opacity: 0.6; }
    button.kp-key .kp-over.kp-over-switch { opacity: 1; font-weight: 800; padding: 0 5px; border-radius: 6px;
                                            background-color: #fbbf24; color: #1b1530; }
    .kp-kinds button { padding: 4px 6px; }
    button.kp-key.kp-ink-dark { color: #14101f; }
    button.kp-key.kp-selected {
        border: 2px solid #ffffff;
        box-shadow: 0 0 0 4px rgba(255, 255, 255, 0.28), 0 3px 0 rgba(0, 0, 0, 0.35);
        opacity: 1;
    }

    /* The dial's caption under the wheel. */
    .kp-dial-says { font-size: 0.86em; color: rgba(255, 255, 255, 0.75); }

    /* The editor: a frosted card. */
    .kp-editor {
        background-color: rgba(0, 0, 0, 0.22);
        border: 1px solid rgba(255, 255, 255, 0.08);
        border-radius: 18px;
        padding: 16px 18px;
    }
    .kp-editor .kp-ed-title { font-size: 1.35em; font-weight: 800; }
    .kp-editor .kp-ed-head  { font-weight: 800; margin-top: 4px; }
    .kp-editor .kp-ed-hint  { font-size: 0.86em; opacity: 0.65; }

    /* Colour swatches: round, the profile palette. */
    button.kp-swatch {
        min-width: 24px; min-height: 24px; padding: 0;
        border-radius: 9999px; background-image: none;
        border: 2px solid rgba(255, 255, 255, 0.25);
    }
    button.kp-swatch:hover   { border-color: #ffffff; }
    button.kp-swatch.chosen  { border: 3px solid #ffffff; box-shadow: 0 0 0 2px rgba(0, 0, 0, 0.5); }
    button.kp-swatch.sw-indigo  { background-color: #6366f1; }
    button.kp-swatch.sw-violet  { background-color: #8b5cf6; }
    button.kp-swatch.sw-magenta { background-color: #d946ef; }
    button.kp-swatch.sw-rose    { background-color: #f43f5e; }
    button.kp-swatch.sw-orange  { background-color: #f97316; }
    button.kp-swatch.sw-amber   { background-color: #f59e0b; }
    button.kp-swatch.sw-lime    { background-color: #84cc16; }
    button.kp-swatch.sw-emerald { background-color: #10b981; }
    button.kp-swatch.sw-teal    { background-color: #14b8a6; }
    button.kp-swatch.sw-sky     { background-color: #0ea5e9; }

    /* s007: the profile bar -- tint dots (the look's dot-<tint> colours). */
    button.kp-tint {
        min-width: 18px; min-height: 18px; padding: 0;
        border-radius: 9999px; background-image: none;
        border: 2px solid rgba(255, 255, 255, 0.22);
    }
    button.kp-tint:hover  { border-color: #ffffff; }
    button.kp-tint.chosen { border: 3px solid #ffffff; box-shadow: 0 0 0 2px rgba(0, 0, 0, 0.5); }
    button.kp-tint.kp-tint-auto {
        background-image: linear-gradient(135deg, #818cf8 0%, #e84ca6 50%, #2dd4bf 100%);
    }

    /* s007: the app picker. */
    .picker-row { padding: 4px 6px; }
    .picker-name { font-weight: 700; }
    .picker-id { font-size: 0.82em; opacity: 0.62; }
    .picker-head { font-size: 0.78em; font-weight: 800; opacity: 0.6; margin: 6px 6px 2px 6px; }
    .add-profile { margin: 8px 12px; }

    /* The profile list on the left. */
    .profile-name { font-weight: 700; }
    .profile-apps { font-size: 0.82em; opacity: 0.62; }
    .profile-live {
        font-size: 0.68em; font-weight: 800; letter-spacing: 1px;
        padding: 1px 6px; border-radius: 9999px;
        background-color: rgba(74, 222, 128, 0.85); color: #0b2a1f;
    }
)CSS";

}  // namespace huipad
