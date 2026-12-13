#include "model/Kd100.hpp"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace huipad::model::kd100 {

std::string control_name(int control) {
    if (control == kDialButton) return "dial button";
    return "key " + std::to_string(control);
}

Decoded decode(std::span<const std::uint8_t> r) {
    Decoded d;
    if (r.size() >= 6 && std::equal(std::begin(kDialHeader), std::end(kDialHeader), r.begin())) {
        const int step = static_cast<std::int8_t>(r[5]);
        if (step != 0) { d.is_dial_report = true; d.dial = step; }
        return d;   // a zero step stays "unknown" so it gets logged
    }
    if (r.size() < 7 || !std::equal(std::begin(kKeyHeader), std::end(kKeyHeader), r.begin()))
        return d;
    d.is_key_report = true;
    // Payload bytes 4..end; anything set that the table doesn't claim is
    // reported, so a new key (or a dial report on the same header) shows up.
    for (std::size_t i = 4; i < r.size(); ++i) {
        std::uint8_t left = r[i];
        for (const Bit& b : kTable) {
            if (static_cast<std::size_t>(b.byte) != i) continue;
            if (r[i] & b.mask) d.held |= Held{1} << b.control;
            left &= static_cast<std::uint8_t>(~b.mask);
        }
        if (left) d.unmapped.push_back({static_cast<int>(i), left});
    }
    return d;
}

std::vector<Change> diff(Held before, Held after) {
    std::vector<Change> out;
    const Held changed = before ^ after;
    for (int c = 0; c < 32; ++c)
        if (changed & (Held{1} << c)) out.push_back({c, (after & (Held{1} << c)) != 0});
    return out;
}

std::string hex(std::span<const std::uint8_t> bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string s;
    s.reserve(bytes.size() * 3);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i) s += ' ';
        s += kDigits[bytes[i] >> 4];
        s += kDigits[bytes[i] & 0x0f];
    }
    return s;
}

DialEvent dial_event(int type, int code, int value) {
    if (type == EV_SYN) return {DialKind::Ignore, 0};
    if (type == EV_REL && code == REL_WHEEL_HI_RES) return {DialKind::Ignore, 0};
    if (type == EV_REL && code == REL_WHEEL && value != 0) return {DialKind::Turn, value > 0 ? 1 : -1};
    return {DialKind::Other, 0};
}

std::string uevent_value(std::string_view uevent, std::string_view key) {
    std::size_t pos = 0;
    while (pos < uevent.size()) {
        std::size_t end = uevent.find('\n', pos);
        if (end == std::string_view::npos) end = uevent.size();
        std::string_view line = uevent.substr(pos, end - pos);
        if (line.size() > key.size() && line.substr(0, key.size()) == key && line[key.size()] == '=')
            return std::string(line.substr(key.size() + 1));
        pos = end + 1;
    }
    return {};
}

std::optional<HidId> parse_hid_id(std::string_view s) {
    // bus:vendor:product, each hex.
    const auto c1 = s.find(':');
    if (c1 == std::string_view::npos) return std::nullopt;
    const auto c2 = s.find(':', c1 + 1);
    if (c2 == std::string_view::npos) return std::nullopt;
    const auto field = [](std::string_view f, std::uint32_t& out) {
        if (f.empty()) return false;
        auto [p, ec] = std::from_chars(f.data(), f.data() + f.size(), out, 16);
        return ec == std::errc{} && p == f.data() + f.size();
    };
    std::uint32_t bus = 0, v = 0, p = 0;
    if (!field(s.substr(0, c1), bus) || !field(s.substr(c1 + 1, c2 - c1 - 1), v) ||
        !field(s.substr(c2 + 1), p) || v > 0xffff || p > 0xffff)
        return std::nullopt;
    return HidId{static_cast<std::uint16_t>(v), static_cast<std::uint16_t>(p)};
}

bool is_unnamed_kd100_hid(std::string_view uevent) {
    const auto id = parse_hid_id(uevent_value(uevent, "HID_ID"));
    if (!id || id->vendor != kVendor || id->product != kProduct) return false;
    const std::string name = uevent_value(uevent, "HID_NAME");
    // The kernel's name for a device without a product string: "HID 256c:006d".
    return name.empty() || name == "HID 256c:006d" || name == "HID 256C:006D";
}

bool is_kd100_hid(std::string_view uevent) {
    const auto id = parse_hid_id(uevent_value(uevent, "HID_ID"));
    if (!id || id->vendor != kVendor || id->product != kProduct) return false;
    return uevent_value(uevent, "HID_NAME").find(kNameTag) != std::string::npos || is_unnamed_kd100_hid(uevent);
}

namespace {
bool kd100_named(std::string_view name, std::string_view suffix) {
    while (!name.empty() && (name.back() == '\n' || name.back() == ' ')) name.remove_suffix(1);
    return name.find(kNameTag) != std::string_view::npos && name.size() > suffix.size() &&
           name.substr(name.size() - suffix.size()) == suffix;
}
}  // namespace

bool is_kd100_dial_name(std::string_view name) { return kd100_named(name, " Dial"); }
bool is_kd100_pad_name(std::string_view name) { return kd100_named(name, " Pad"); }

namespace {
std::string slurp(const std::filesystem::path& p) {
    std::ifstream in(p);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::filesystem::path> sorted_entries(const std::filesystem::path& dir,
                                                  std::string_view prefix) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().filename().string().starts_with(prefix)) out.push_back(e.path());
    }
    // Natural order (event9 before event10) only matters for the log.
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        const auto x = a.filename().string(), y = b.filename().string();
        return x.size() != y.size() ? x.size() < y.size() : x < y;
    });
    return out;
}
}  // namespace

Nodes find(const std::string& sysfs, const std::string& dev) {
    namespace fs = std::filesystem;
    Nodes n;
    for (const auto& p : sorted_entries(fs::path(sysfs) / "class" / "hidraw", "hidraw")) {
        const std::string ev = slurp(p / "device" / "uevent");
        if (!is_kd100_hid(ev)) continue;
        n.hidraw.push_back((fs::path(dev) / p.filename()).string());
        if (is_unnamed_kd100_hid(ev)) n.unnamed = true;
        // The evdev nodes of the same HID device: device/input/inputN/eventM.
        for (const auto& in : sorted_entries(p / "device" / "input", "input"))
            for (const auto& e : sorted_entries(in, "event"))
                n.grab.push_back((fs::path(dev) / "input" / e.filename()).string());
    }
    for (const auto& p : sorted_entries(fs::path(sysfs) / "class" / "input", "event")) {
        std::string name = slurp(p / "device" / "name");
        while (!name.empty() && name.back() == '\n') name.pop_back();
        if (name.find(kNameTag) == std::string::npos) continue;
        const std::string node = (fs::path(dev) / "input" / p.filename()).string();
        if (!n.dial && is_kd100_dial_name(name)) n.dial = node;
        else if (!n.pad && is_kd100_pad_name(name)) n.pad = node;
        else n.other_inputs.push_back(p.filename().string() + " \"" + name + "\"");
    }
    return n;
}

}  // namespace huipad::model::kd100
