#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// model/Kd100 -- the Huion KD100 keypad, GTK-free and I/O-free.
//
// Everything device-specific lives here and only here (ARCHITECTURE "Device
// facts"): the key-report header, the bit -> control table, how the device is
// recognised in sysfs, and what the evdev Dial node's events mean. The daemon
// (src/daemon/) does the reading; this file only interprets bytes and text, so
// the selftest can drive all of it with no keypad plugged in.
//
// Measured s001 on Scott's machine -- docs/kd100-protocol.md.
namespace huipad::model::kd100 {

// ── Identity ────────────────────────────────────────────────────────────────
// 256c:006d is shared with the GT2401 pen display, so the NAME decides.
inline constexpr std::uint16_t kVendor  = 0x256c;
inline constexpr std::uint16_t kProduct = 0x006d;
inline constexpr std::string_view kNameTag = "KD100";   // in HID_NAME / input name

// ── Controls ────────────────────────────────────────────────────────────────
// Control ids: 0 = the dial's push button, 1..17 = keys in the order Scott
// pressed them in s001, 18 = the key s001 missed (b6:01, found on Scott's
// keypad in s003 -- pressed between key15 and key16).
inline constexpr int kDialButton   = 0;
inline constexpr int kControlCount = 19;   // dial button + 18 keys

struct Bit {
    int byte;              // index into the 12-byte report
    std::uint8_t mask;     // the bit in that byte
    int control;           // control id (see above)
};

// The one bit -> control table.
inline constexpr Bit kTable[] = {
    {6, 0x04, kDialButton},
    {4, 0x01,  1}, {4, 0x02,  2}, {4, 0x04,  3}, {4, 0x08,  4},
    {4, 0x10,  5}, {4, 0x20,  6}, {4, 0x40,  7}, {4, 0x80,  8},
    {5, 0x01,  9}, {5, 0x02, 10}, {5, 0x04, 11}, {5, 0x08, 12},
    {5, 0x10, 13}, {5, 0x20, 14}, {5, 0x40, 15},
    {6, 0x02, 16},
    {5, 0x80, 17},
    {6, 0x01, 18},
};

// "dial button", "key 7".
std::string control_name(int control);

// ── hidraw reports ──────────────────────────────────────────────────────────
// Keys: f7 e0 01 01 | b4 b5 b6 | 00 ... (12 bytes). Press = a bit set,
// release = 0.
// Dial: f9 f1 01 01 0f | d | 00 ... where d is a signed step: 01 = +1,
// ff = -1 (seen on Scott's keypad, s003; +1 matches the evdev REL_WHEEL +1).
inline constexpr std::uint8_t kKeyHeader[]  = {0xf7, 0xe0, 0x01, 0x01};
inline constexpr std::uint8_t kDialHeader[] = {0xf9, 0xf1, 0x01, 0x01};
inline constexpr std::size_t  kReportSize  = 12;

using Held = std::uint32_t;   // bit i set = control i is down

struct Unmapped {
    int byte;
    std::uint8_t bits;        // set bits the table doesn't know
};

struct Decoded {
    bool is_key_report = false;     // false: not a key report
    bool is_dial_report = false;    // neither: not ours -- log it as hex
    int dial = 0;                   // dial report: signed steps
    Held held = 0;
    std::vector<Unmapped> unmapped; // payload bits with no control (the 18th key?)
};

Decoded decode(std::span<const std::uint8_t> report);

struct Change {
    int control;
    bool down;
};

// What changed between two held sets, in control-id order.
std::vector<Change> diff(Held before, Held after);

// "f7 e0 01 01 00 ..." -- lower-case, space-separated.
std::string hex(std::span<const std::uint8_t> bytes);

// ── evdev Dial node ─────────────────────────────────────────────────────────
// The kernel's Dial device: REL_WHEEL +1 / -1 per detent. REL_WHEEL_HI_RES
// (+/-120) duplicates it and SYN frames it; both are dropped.
enum class DialKind { Turn, Ignore, Other };
struct DialEvent {
    DialKind kind = DialKind::Other;
    int step = 0;             // Turn: +1 clockwise / -1 counter (by REL_WHEEL sign)
};
DialEvent dial_event(int type, int code, int value);

// ── Discovery (sysfs text) ──────────────────────────────────────────────────
struct HidId { std::uint16_t vendor = 0, product = 0; };

// A uevent file's KEY=value lines -> the value for one key ("" if absent).
std::string uevent_value(std::string_view uevent, std::string_view key);
// "0003:0000256C:0000006D" -> {0x256c, 0x006d}.
std::optional<HidId> parse_hid_id(std::string_view hid_id);
// A hidraw node is the KD100 when its id is 256c:006d AND its name says KD100
// -- or (s008) it has no name of its own: the wireless dongle reports no
// product string, so the kernel calls it "HID 256c:006d". The GT2401 (same
// id) always names itself, so it is still left alone.
bool is_kd100_hid(std::string_view uevent);
// The dongle's case: id 256c:006d with the kernel's generic name.
bool is_unnamed_kd100_hid(std::string_view uevent);
// An evdev node's name is the KD100's Dial / Pad device.
bool is_kd100_dial_name(std::string_view input_name);
bool is_kd100_pad_name(std::string_view input_name);

struct Nodes {
    std::vector<std::string> hidraw;       // "/dev/hidraw6", ... (all KD100 interfaces)
    std::optional<std::string> dial;       // "/dev/input/event18"
    std::optional<std::string> pad;        // the kernel's Pad (keys 1-9): grabbed in M2 so they don't double-fire
    std::vector<std::string> other_inputs; // other KD100 evdev names, for the log
    // s008: every evdev node that hangs off a KD100 hidraw's HID device, by
    // sysfs parent rather than by name -- found the same way wired or on the
    // dongle (whose nodes have generic names). Grabbed so nothing double-fires.
    std::vector<std::string> grab;
    bool unnamed = false;                  // found by id only (the dongle)
};
// Scan <sysfs>/class/hidraw and <sysfs>/class/input. Device paths are
// <dev>/<node name>. Never by number: numbers move between boots.
Nodes find(const std::string& sysfs = "/sys", const std::string& dev = "/dev");

}  // namespace huipad::model::kd100
