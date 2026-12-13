#pragma once
// model/WindowState -- the window's size and maximized state between runs
// (s007, Scott: "the app should remember its size and position").
// GTK-free; the Shell reads it before the window shows and writes it when the
// window closes. Kept in $XDG_STATE_HOME/huipad/window.json.
//
// Position is not kept: on Wayland an app can't read or set where its window
// is -- the compositor (GNOME) places it.
#include <optional>
#include <string>
#include <string_view>

namespace huipad::model::window {

struct State {
    int  width = 1100;
    int  height = 760;
    bool maximized = false;
    bool operator==(const State&) const = default;
};

// Sizes are clamped to something usable (400..10000); bad text -> nullopt.
std::optional<State> parse(std::string_view text);
std::string serialize(const State& s);

}  // namespace huipad::model::window
