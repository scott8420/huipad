#include "model/WindowState.hpp"
#include "json.hpp"

#include <algorithm>

namespace huipad::model::window {

std::optional<State> parse(std::string_view text) {
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return std::nullopt;
    State s;
    if (j.contains("width") && j["width"].is_number_integer()) s.width = j["width"].get<int>();
    if (j.contains("height") && j["height"].is_number_integer()) s.height = j["height"].get<int>();
    if (j.contains("maximized") && j["maximized"].is_boolean()) s.maximized = j["maximized"].get<bool>();
    s.width = std::clamp(s.width, 400, 10000);
    s.height = std::clamp(s.height, 400, 10000);
    return s;
}

std::string serialize(const State& s) {
    nlohmann::json j;
    j["width"] = s.width;
    j["height"] = s.height;
    j["maximized"] = s.maximized;
    return j.dump(2) + "\n";
}

}  // namespace huipad::model::window
