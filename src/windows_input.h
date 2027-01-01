#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include "app/app.h"
#include "app/panel.h"
#include "core/log.h"
#include "controls.h"

namespace xb03 {
namespace {
std::mutex lock;
Controls controls;
bool focused = false, raw = false;
Action listening = Count;
Key captured = 0;
bool clipped = false; // window thread
constexpr UINT syncCursor = WM_APP + 83;
std::atomic<int> assigned{0};

void resetLocked() {
    controls.clear();
    listening = Count;
    captured = 0;
}

void load(const void* table) {
    std::lock_guard guard(lock);
    controls.config = readSettings(*static_cast<const toml::table*>(table));
}
void save(void* table) {
    std::lock_guard guard(lock);
    writeSettings(*static_cast<toml::table*>(table), controls.config);
}

#include "cursor.h"
void window(void* handle) {
    HWND hwnd = static_cast<HWND>(handle);
    RAWINPUTDEVICE device{1, 2, 0, hwnd}; // foreground mouse only, leave normal clicks available to ImGui
    raw = RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
    LOGR("Enclave: raw mouse %s, keyboard port %d", raw ? "available" : "unavailable", assigned.load() + 1);
    syncWindow(hwnd);
}

void motion(HRAWINPUT handle) {
    RAWINPUT r{};
    UINT size = sizeof(r);
    if (GetRawInputData(handle, RID_INPUT, &r, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
        r.header.dwType != RIM_TYPEMOUSE || (r.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) return;
    std::lock_guard guard(lock);
    if (focused && !app::panel::IsOpen() && assigned.load() >= 0) {
        if (r.data.mouse.lLastX || r.data.mouse.lLastY) LOGR_FIRST(1, "Enclave: raw motion received");
        controls.move(r.data.mouse.lLastX, r.data.mouse.lLastY, GetTickCount64());
        updateLookLocked();
    }
}

unsigned decode(UINT msg, WPARAM wp, bool& down) {
    down = true;
    switch (msg) {
        case WM_SYSKEYUP: case WM_KEYUP: down = false; [[fallthrough]];
        case WM_KEYDOWN: return unsigned(wp);
        case WM_LBUTTONUP: down = false; [[fallthrough]];
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return VK_LBUTTON;
        case WM_RBUTTONUP: down = false; [[fallthrough]];
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return VK_RBUTTON;
        case WM_MBUTTONUP: down = false; [[fallthrough]];
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return VK_MBUTTON;
        case WM_XBUTTONUP: down = false; [[fallthrough]];
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: return HIWORD(wp) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
        default: return 0;
    }
}

bool message(void* handle, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    HWND hwnd = static_cast<HWND>(handle);
    switch (msg) {
        case WM_INPUT:
            if (GET_RAWINPUT_CODE_WPARAM(wp) == RIM_INPUT) motion(reinterpret_cast<HRAWINPUT>(lp));
            checkMouseClip(hwnd);
            return false; // foreground packets also need DefWindowProc
        case WM_ENTERSIZEMOVE: sizing=true; syncWindow(hwnd); break;
        case WM_EXITSIZEMOVE: sizing=false; syncWindow(hwnd); break;
        case WM_ACTIVATEAPP: syncWindow(hwnd,!wp); break;
        case WM_SHOWWINDOW: syncWindow(hwnd,!wp); break;
        case WM_SIZE: syncWindow(hwnd,wp==SIZE_MINIMIZED); break;
        case WM_DESTROY: case WM_CLOSE: closing=true; [[fallthrough]];
        case WM_KILLFOCUS:
            syncWindow(hwnd, true);
            break;
        case WM_ACTIVATE: syncWindow(hwnd, LOWORD(wp) == WA_INACTIVE); break;
        case WM_SETFOCUS: case WM_MOVE: case WM_DISPLAYCHANGE: case WM_DPICHANGED: case syncCursor:
            syncWindow(hwnd);
            break;
    }
    bool down = false;
    unsigned vk = decode(msg, wp, down);
    bool open = app::panel::IsOpen();
    if (vk && !(msg == WM_KEYDOWN && (lp & (1LL << 30)))) {
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        std::lock_guard guard(lock);
        if (open && listening != Count && down && vk != VK_F10) {
            if (vk == VK_ESCAPE) listening = Count;
            else if (allowed(Key(vk)) && !captured) captured = Key(vk | (shift ? Shift : 0));
            *result = 0;
            return true;
        }
        if (focused && !open && assigned.load() >= 0) controls.key(vk, down, shift);
        updateLookLocked();
    }
    bool handled = app::panel::Message(handle, msg, wp, lp, result);
    if (open != app::panel::IsOpen()) {
        { std::lock_guard guard(lock); resetLocked(); }
        syncWindow(hwnd);
    }
    return handled;
}

std::string name(Key k) {
    std::string prefix = (k & Shift) ? "Shift + " : "";
    unsigned v = k & 255;
    switch (v) {
        case VK_LBUTTON: return prefix + "Mouse 1";
        case VK_RBUTTON: return prefix + "Mouse 2";
        case VK_MBUTTON: return prefix + "Mouse 3";
        case VK_XBUTTON1: return prefix + "Mouse 4";
        case VK_XBUTTON2: return prefix + "Mouse 5";
        case VK_ESCAPE: return prefix + "Esc";
        case VK_RETURN: return prefix + "Enter";
        case VK_SPACE: return prefix + "Space";
        case VK_BACK: return prefix + "Backspace";
    }
    if ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) return prefix + char(v);
    UINT sc = MapVirtualKeyW(v, MAPVK_VK_TO_VSC);
    if ((v >= VK_PRIOR && v <= VK_DOWN) || v == VK_INSERT || v == VK_DELETE || v == VK_DIVIDE) sc |= 0x100;
    wchar_t txt[64]{};
    char utf[256]{};
    if (GetKeyNameTextW(LONG(sc << 16), txt, 64) && WideCharToMultiByte(CP_UTF8, 0, txt, -1, utf, 256, nullptr, nullptr))
        return prefix + utf;
    return prefix + "Key " + std::to_string(v);
}

void bindings(Config& c, unsigned first, unsigned end) {
    float line = ImGui::GetFontSize();
    if (ImGui::BeginTable("##bindings", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (unsigned i = first; i < end; i++) {
            ImGui::TableNextColumn();
            ImGui::PushID(int(i));
            const float edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(actions[i].title);
            ImGui::SameLine();
            ImGui::SetCursorPosX(edge - line * 9.3f);
            if (ImGui::Button(name(c.keys[i]).c_str(), ImVec2(-1, 0))) {
                std::lock_guard guard(lock);
                listening = Action(i);
                captured = 0;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void tab() {
    Config c;
    Action edit;
    bool kbLast, second, changed = false;
    {
        std::lock_guard guard(lock);
        c = controls.config;
        kbLast = controls.last == Device::KeyboardMouse;
        second = controls.layout2;
        if (captured && listening != Count) {
            changed = c.bind(listening, captured);
            listening = Count;
            captured = 0;
        }
        edit = listening;
    }
    using namespace ImGui;
    Text("Last input: %s    |    Xbox layout %d", kbLast ? "Keyboard & mouse" : "Controller", second ? 2 : 1);
    if (!raw) TextUnformatted("Windows could not register the mouse. Controller look is available.");
    auto& players = app::Get().players;
    bool enabled = players[0].keyboard;
    if (Checkbox("Keyboard and mouse on Player 1", &enabled)) {
        for (auto& player : players) player.keyboard = false;
        players[0].keyboard = enabled;
        if (!enabled && players[0].pad < 0) {
            for (auto& player : players) if (player.pad == 0) player.pad = -1;
            players[0].pad = 0;
        }
        changed = true;
    }
    changed |= Checkbox("Keep cursor inside game window", &c.confine);
    if (IsItemHovered()) SetTooltip("Windowed and Borderless mouse look locks to the center. Pause or open F10 to release.");
    SameLine();
    TextDisabled("F10 releases it");
    changed |= Checkbox("Cycle equipment directly", &c.cycle);
    if (c.cycle) TextWrapped("%s / %s or %s / %s change weapons and ammo. Going past the last affordable choice sells the equipped item.",
                name(c.keys[Left]).c_str(),name(c.keys[Right]).c_str(),
                name(c.keys[DLeft]).c_str(),name(c.keys[DRight]).c_str());
    int prompts = c.prompts ? int(c.showKeys) : 2;
    SetNextItemWidth(GetContentRegionAvail().x * 0.55f);
    if (Combo("Menu and tutorial prompts", &prompts, "PC style\0Keyboard labels\0Always Xbox\0")) {
        c.prompts = prompts != 2;
        c.showKeys = prompts == 1;
        changed = true;
    }
    changed |= Checkbox("Show keyboard hints in menus", &c.hints);
    SetNextItemWidth(GetContentRegionAvail().x * 0.55f);
    changed |= SliderInt("Horizontal sensitivity", &c.horizontal, 5, 300, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    SetNextItemWidth(GetContentRegionAvail().x * 0.55f);
    changed |= SliderInt("Vertical sensitivity", &c.vertical, 5, 300, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    changed |= Checkbox("Invert vertical", &c.invertY);
    SameLine();
    changed |= Checkbox("Invert horizontal", &c.invertX);
    SameLine();
    if (Button("Restore PC defaults")) { c = Config(); changed = true; }

    Separator();
    TextWrapped("Select a binding, then press a key or mouse button. Duplicate bindings swap. Changes save automatically.");
    PushID(1);
    bindings(c, 0, Up);
    PopID();
    Separator();
    TextWrapped("%s goes back or pauses. %s confirms menu choices. Use %s for Press Start.",
                name(c.keys[Pause]).c_str(), name(c.keys[Accept]).c_str(), name(c.keys[Start]).c_str());
    PushID(2);
    bindings(c, Up, Count);
    PopID();

    if (edit != Count && !IsPopupOpen("Change binding")) OpenPopup("Change binding");
    if (BeginPopupModal("Change binding", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (edit == Count) CloseCurrentPopup();
        else {
            Text("Choose a key for %s", actions[edit].title);
            TextUnformatted("Press a key or mouse button. Shift combinations work.");
            TextUnformatted("Esc cancels. F3, F4, F9, F10 and backtick are reserved.");
        }
        EndPopup();
    }
    if (changed) {
        { std::lock_guard guard(lock); controls.config = c; controls.clear(); }
        app::Save();
        PostMessageW(static_cast<HWND>(app::Window()), syncCursor, 0, 0);
    }
}

void draw(double fps) {
    static bool prior = false;
    app::panel::Draw(fps);
    bool open = app::panel::IsOpen();
    int port = app::KeyboardPort();
    if (port != assigned.exchange(port) || open != prior) {
        prior = open;
        { std::lock_guard guard(lock); resetLocked(); }
        PostMessageW(static_cast<HWND>(app::Window()), syncCursor, 0, 0);
    }
}
void init() {
    assigned = app::KeyboardPort();
    app::panel::AddTab({"KEYBOARD & MOUSE", tab, nullptr});
}
} // namespace

// Called AFTER the ordinary controller and F10 filter, only for XInputGetState.
void report(int port, input::Pad& pad) {
    if (port != assigned.load()) return;
    std::lock_guard guard(lock);
    if (!focused || app::panel::IsOpen()) { controls.clear(); return; }
    controls.sample(pad, GetTickCount64());
    updateLookLocked();
    if (controls.shown)
        LOGR_FIRST(1, "Enclave: keyboard/mouse report reached game on port %d", port + 1);
}
void profile(bool second) {
    std::lock_guard guard(lock);
    if (controls.layout2 != second) controls.clear();
    controls.layout2 = second;
    LOGR_FIRST(4, "Enclave: Xbox layout %d", second ? 2 : 1);
}
void consume(float& x, float& y, uint32_t* command) {
    std::lock_guard guard(lock);
    if (!focused || app::panel::IsOpen() || assigned.load() != 0) return;
    LOGR_FIRST(1, "Enclave: player input callbacks active");
    Ms now = GetTickCount64();
    if (command) {
        auto old = *command;
        *command = controls.command(old, now);
        if (old != *command) LOGR_FIRST(4, "Enclave: previous command %u", *command);
    }
    Aim a = controls.take(now);
    x = a.x;
    y = a.y;
    if (x || y) LOGR_FIRST(1, "Enclave: relative mouse motion reached client input");
}
} // namespace xb03
