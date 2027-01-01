#pragma once
// Xbox. Common state machine for the host and standalone tests. No window or guest calls.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <toml++/toml.hpp>
#include "core/input.h"

namespace xb03 {

enum Action : unsigned {
    Forward, Backward, Left, Right, Camera, Weapon, PrevWeapon, Primary, Item, PrevItem, Secondary,
    Crouch, Jump, Potion, Pause, Up, Down, DLeft, DRight, Accept, Cancel, Start, Select, Blue, Yellow,
    Black, White, Count
};
using Key = uint16_t;
using Mask = uint32_t;
constexpr Key Shift = 256;
constexpr Mask bit(Action a) { return 1u << a; }
static_assert(Count < 32);

struct ActionInfo { const char* id; const char* title; Key key; };
// The first 15 IDs and chords match the PC defaults. The others expose the Xbox menu buttons.
inline constexpr ActionInfo actions[] = {
    {"KB_MOVE_FWD", "Forward", 'W'}, {"KB_MOVE_BWD", "Backward", 'S'},
    {"KB_MOVE_LEFT", "Strafe left", 'A'}, {"KB_MOVE_RIGHT", "Strafe right", 'D'},
    {"KB_CYCLECAMERA", "Change camera", 'G'}, {"KB_WEAPON_NEXT", "Next weapon", 'Q'},
    {"KB_WEAPON_PREV", "Previous weapon", Shift | 'Q'}, {"KB_WEAPON_USE", "Attack", VK_LBUTTON},
    {"KB_ITEM_NEXT", "Next item", 'E'}, {"KB_ITEM_PREV", "Previous item", Shift | 'E'},
    {"KB_ITEM_USE", "Block / use", VK_RBUTTON}, {"KB_CROUCH", "Crouch", 'C'},
    {"KB_JUMP", "Jump", VK_SPACE}, {"KB_DRINK_POTION", "Drink potion", 'F'},
    {"KB_INGAME_MENU", "Back / pause", VK_ESCAPE},
    {"DPAD_UP", "D-pad up", VK_UP}, {"DPAD_DOWN", "D-pad down", VK_DOWN},
    {"DPAD_LEFT", "D-pad left", VK_LEFT}, {"DPAD_RIGHT", "D-pad right", VK_RIGHT},
    {"PAD_A", "Menu confirm", VK_RETURN}, {"PAD_B", "Menu cancel", VK_BACK},
    {"PAD_START", "Xbox Start", VK_F5}, {"PAD_BACK", "Back button", VK_TAB},
    {"PAD_X", "X button", VK_F1}, {"PAD_Y", "Y button", VK_F2},
    {"PAD_BLACK", "Black button", VK_F6}, {"PAD_WHITE", "White button", VK_F7}
};
static_assert(std::size(actions) == Count);

inline bool allowed(Key k) {
    unsigned v = k & 255;
    if (k >= 512 || v == VK_F3 || v == VK_F4 || v == VK_F10 || v == VK_F9 || v == VK_OEM_3) return false;
    return (v >= '0' && v <= '9') || (v >= 'A' && v <= 'Z') ||
           (v >= VK_NUMPAD0 && v <= VK_F12) || (v >= VK_PRIOR && v <= VK_DOWN) ||
           (v >= VK_OEM_1 && v <= VK_OEM_3) || (v >= VK_OEM_4 && v <= VK_OEM_8) ||
           v == VK_LBUTTON || v == VK_RBUTTON || v == VK_MBUTTON || v == VK_XBUTTON1 || v == VK_XBUTTON2 ||
           v == VK_BACK || v == VK_TAB || v == VK_RETURN || v == VK_SPACE || v == VK_CONTROL ||
           v == VK_INSERT || v == VK_DELETE || v == VK_ESCAPE || v == VK_OEM_102;
}

struct Config {
    bool hints = false, cycle = true, prompts = true, showKeys = false;
    int horizontal = 100, vertical = 100;
    bool invertY = false, invertX = false, confine = true;
    std::array<Key, Count> keys{};
    Config() {
        for (unsigned a = 0; a < Count; a++) keys[a] = actions[a].key;
    }
    Action find(Key key) const {
        return Action(std::find(keys.begin(), keys.end(), key) - keys.begin());
    }
    bool bind(Action a, Key key) {
        if (!allowed(key) || a >= Count) return false;
        Action other = find(key);
        if (other != Count) std::swap(keys[a], keys[other]);
        else keys[a] = key;
        return true;
    }
    bool valid() const {
        for (unsigned i = 0; i < Count; i++)
            if (!allowed(keys[i]) || find(keys[i]) != i) return false;
        return true;
    }
};

inline void writeSettings(toml::table& table, const Config& c) {
    toml::table section{{"horizontal", c.horizontal}, {"vertical", c.vertical}, {"invert_y", c.invertY},
                        {"invert_x", c.invertX}, {"confine", c.confine}};
    for (unsigned i = 0; i < Count; i++) section.insert(actions[i].id, int(c.keys[i]));
    section.insert("menu_key_hints", c.hints);
    section.insert("equipment_cycle", c.cycle);
    section.insert("dynamic_menu_prompts", c.prompts);
    section.insert("menu_key_labels", c.showKeys);
    table.insert_or_assign("keyboard_mouse", std::move(section));
}
inline Config readSettings(const toml::table& table) {
    Config c;
    auto s = table["keyboard_mouse"];
    c.hints = s["menu_key_hints"].value_or(c.hints);
    c.cycle = s["equipment_cycle"].value_or(c.cycle);
    c.prompts = s["dynamic_menu_prompts"].value_or(c.prompts);
    c.showKeys = s["menu_key_labels"].value_or(c.showKeys);
    c.horizontal = std::clamp(s["horizontal"].value_or(100), 5, 300);
    c.vertical = std::clamp(s["vertical"].value_or(100), 5, 300);
    c.invertY = s["invert_y"].value_or(false);
    c.invertX = s["invert_x"].value_or(false);
    c.confine = s["confine"].value_or(true);
    for (unsigned i = 0; i < Count; i++)
        c.keys[i] = s[actions[i].id].value_or(c.keys[i]);
    if (!c.valid()) c.keys = Config().keys;
    return c;
}

enum class Device { KeyboardMouse, Controller };
using Ms = uint64_t;
struct Motion {
    int64_t dx = 0, dy = 0;
    Ms at = 0;
    void add(int64_t x, int64_t y, Ms now) {
        if (now - at > 150) dx = dy = 0;
        dx += x;
        dy += y;
        at = now;
    }
};
struct Sample {
    Mask held = 0, changed = 0;
    Motion mouse{};
};
struct Aim { float x = 0, y = 0; };

#include "menu_input.h"
struct Controls : MenuInput {
    Config config;
    Device last = Device::KeyboardMouse; // future prompt selection, independent of port assignment
    bool layout2 = false;
    input::Pad physical{};
    std::array<Mask, 256> down{};
    Mask live = 0, shown = 0, reverse = 0;
    std::deque<Sample> queue;
    Motion ready{};
    Ms reverseAt = 0;

    void clear() {
        down.fill(0);
        live = shown = reverse = 0;
        queue.clear();
        menu.clear();
        back={};
        leftChoice=false;
        darkLetters=0; lights={};
        cancelCycle();
        ready = {};
    }

    // Latch the chosen action until this key comes up, even if Shift comes up first.
    void key(unsigned vk, bool pressed, bool shift) {
        if (vk >= down.size() || bool(down[vk]) == pressed) return;
        Mask change = down[vk];
        if (pressed) {
            Action a = config.find(Key(vk | (shift ? Shift : 0)));
            if (a == Count && shift) a = config.find(Key(vk));
            if (a == Count) return;
            down[vk] = change = bit(a);
            last = Device::KeyboardMouse;
            if (view.page==MenuPage::Grid && config.prompts && !config.showKeys) {
                if (a==Up || a==Down || a==DLeft || a==DRight) { down[vk]=bit(Count); return; }
                if (a==Accept) typing=true;
            }
            if (onMenuKey(a,config.cycle)) { down[vk]=bit(Count); return; }
            live |= change;
        } else {
            down[vk] = 0;
            if (change==bit(Count)) return;
            live &= ~change;
        }
        // One transition per button per read. A press and release between polls must both be visible.
        if (queue.size() >= 64) { clear(); return; }
        Mask shared = change;
        // Next and previous route through the same physical button. A quick change of direction
        // needs the intervening up report even when both keys were pressed between two polls.
        if (change & (bit(Weapon) | bit(PrevWeapon))) shared |= bit(Weapon) | bit(PrevWeapon);
        if (change & (bit(Item) | bit(PrevItem))) shared |= bit(Item) | bit(PrevItem);
        if (queue.empty() || (queue.back().changed & shared)) queue.push_back({live});
        queue.back().held = live;
        queue.back().changed |= change;
    }

    void move(int dx, int dy, Ms now) {
        if (!(dx || dy)) return;
        // Keep aim before attack/release separate from any motion that follows the edge.
        if (queue.empty() || (queue.back().changed & (bit(Primary) | bit(Secondary)))) queue.push_back({live});
        queue.back().mouse.add(dx, dy, now);
        if (std::abs(int64_t(dx)) + std::abs(int64_t(dy)) >= 2 ||
            std::abs(queue.back().mouse.dx) + std::abs(queue.back().mouse.dy) >= 3)
            last = Device::KeyboardMouse;
    }

    void observe(const input::Pad& p) {
        bool changed = (p.buttons & ~physical.buttons) != 0;
        for (int a = 0; a < 8; a++) changed |= p.analog[a] > 36 && physical.analog[a] <= 36;
        auto pushed = [](int v, int old) {
            return std::abs(v) > 8500 && (std::abs(old) <= 8500 || std::abs(v - old) > 2400);
        };
        if (changed || pushed(p.lx, physical.lx) || pushed(p.ly, physical.ly) ||
            pushed(p.rx, physical.rx) || pushed(p.ry, physical.ry)) last = Device::Controller;
        if (last==Device::Controller) {
            darkLetters=0; lights={}; cancelCycle();
            leftChoice=false;
            if (view.paired() || back.pane) menu.clear();
            back={};
        }
        physical = p;
    }

    // Only called by a real XInputGetState. Presence, capabilities and rumble queries never dequeue.
    void sample(input::Pad& p, Ms now) {
        observe(p);
        Mask before = shown;
        if (!queue.empty()) {
            auto& s = queue.front();
            shown = s.held;
            auto& m = s.mouse;
            if ((m.dx || m.dy) && now - m.at <= 150) ready.add(m.dx, m.dy, m.at);
            queue.pop_front();
        }
        auto on = [&](Action a) { return (shown & bit(a)) != 0; };
        if (shown & (bit(Forward) | bit(Backward) | bit(Left) | bit(Right))) {
            int x = int(on(Right)) - on(Left), y = int(on(Forward)) - on(Backward);
            int scale = (x && y) ? 23170 : 32767;
            p.lx = int16_t(x * scale);
            p.ly = int16_t(y * scale);
        }
        if (on(Up)) p.buttons |= 1;
        if (on(Down)) p.buttons |= 2;
        if (on(DLeft)) p.buttons |= 4;
        if (on(DRight)) p.buttons |= 8;
        if (on(Start)) p.buttons |= 16;
        if (on(Select)) p.buttons |= 32;
        if (on(Crouch)) p.buttons |= 64;
        if (on(Jump)) {
            if (layout2) p.analog[0] = 255;
            else p.buttons |= 128;
        }
        if (on(Weapon) || on(PrevWeapon)) p.analog[layout2 ? 2 : 0] = 255;
        if (on(Item) || on(PrevItem)) p.analog[layout2 ? 1 : 2] = 255;
        if (on(Blue)) p.analog[2] = 255;
        if (on(Potion) || on(Yellow)) p.analog[3] = 255;
        if (on(Camera) || on(Black)) p.analog[4] = 255;
        if (on(White)) p.analog[5] = 255;
        if (on(Secondary)) p.analog[6] = 255;
        if (on(Primary)) p.analog[7] = 255;
        Mask prev = shown & ~before & (bit(PrevWeapon) | bit(PrevItem));
        if (prev) reverseAt = now;
        reverse = (reverse & shown) | prev;
    }

    // Game command constants from this revision's registration table. Consume a chord exactly once.
    uint32_t command(uint32_t original, Ms now) {
        if (now - reverseAt > 200) reverse = 0;
        if (original == 0x32 && (reverse & bit(PrevWeapon))) {
            reverse &= ~bit(PrevWeapon);
            return 0x33;
        }
        if (original == 0x35 && (reverse & bit(PrevItem))) {
            reverse &= ~bit(PrevItem);
            return 0x36;
        }
        return original;
    }

    // Sum relative counts once per input sample. No display or CPU timing in the scale.
    // Positive Xbox stick Y points up. Raw mouse Y points down.
    Aim take(Ms now) {
        Motion m = ready;
        ready = {};
        if (now - m.at > 150) return {};
        return {float(m.dx) * config.horizontal * (config.invertX ? -0.01f : 0.01f),
                float(m.dy) * config.vertical * (config.invertY ? 0.01f : -0.01f)};
    }
};
} // namespace xb03
