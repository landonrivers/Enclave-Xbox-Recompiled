#pragma once
// One translation unit, after windows_input.h. Input and row preparation call Xbox code.
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include <algorithm>
#include <deque>
#include <fstream>
#include <set>
#include <vector>
#include "rumble.h"

namespace xb03d {
namespace nameFx { void draw(); }
namespace menuArt {
void draw();
void alignDelete(const X86Context&,uint8_t*);
void icon(uint8_t*,unsigned);
}
namespace {
std::atomic<uint32_t> activeConsole{};
struct Capture;
void options();
void finishCommand(const std::string&, const Capture&);
std::string plain(std::string_view);
struct Key { uint32_t scan, ascii; };
std::atomic<uint32_t> devWindow{};
void menuKeys(X86Context&, uint8_t*);
void refreshView(X86Context&, uint8_t*);
namespace equipment { void advance(X86Context&,uint8_t*); }
void editName(X86Context&,uint8_t*,const xb03::MenuInput::Press&);
bool textMessage(UINT,WPARAM,LPARAM);
bool campaignWindow(uint8_t*,uint32_t);
bool campaignKey(WPARAM,bool);
void darkCampaign(X86Context&,uint8_t*,const xb03::MenuInput::Press&);
void drawHints();
struct Work {
    std::vector<Key> keys;
    std::string shortcut;
    bool closeAfter = false;
};
struct Screen {
    std::deque<std::string> lines;
    std::string edit;
    size_t cursor = 0;
    int scroll = 0;
    std::string window;
};
std::mutex gate;
Work pending;
Screen screen;
std::set<std::string> seen;
std::atomic<bool> ready{}, requested{}, engaged{}, nativePrompt{true};
bool blocked() { return requested || engaged; }

void append(std::string line) {
    std::lock_guard guard(gate);
    if (screen.lines.size() >= 2048) screen.lines.pop_front();
    screen.lines.push_back(std::move(line));
    screen.scroll = 0;
}
void request(bool show, const char* text = "", bool closeAfter = false) {
    {
        std::lock_guard guard(xb03::lock);
        xb03::resetLocked();
        if (show) { xb03::missionView=false; xb03::updateLookLocked(); }
    }
    std::lock_guard guard(gate);
    pending = {{}, text, closeAfter};
    requested = show;
    screen.scroll = 0;
}
void inputKey(Key key) {
    std::lock_guard guard(gate);
    if (!requested || pending.closeAfter) return;
    if (pending.keys.size() < 256) pending.keys.push_back(key);
    else { // Never submit a truncated burst.
        pending.keys.clear();
        requested = false;
    }
}
uint32_t scan(uintptr_t vk) {
    switch (vk) {
        case VK_TAB: return 0x0f;
        case VK_RETURN: return 0x1c;
        case VK_BACK: return 0x0e;
        case VK_DELETE: return 0x53;
        case VK_UP: return 0x48;
        case VK_DOWN: return 0x50;
        case VK_LEFT: return 0x4b;
        case VK_RIGHT: return 0x4d;
        case VK_HOME: return 0x47;
        case VK_END: return 0x4f;
        default: return 0;
    }
}
bool message(void* handle, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    struct CheckMotors {
        ~CheckMotors() { xb09::stopIfNeeded(); }
    } checkMotors;
    const bool keydown = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
    const bool repeat = (lp & (1LL << 30)) != 0;
    const bool grave = wp == VK_OEM_3 || ((lp >> 16) & 0xff) == 0x29;
    bool panel = app::panel::IsOpen();
    if (blocked() && (msg == WM_KILLFOCUS || msg == WM_CLOSE || msg == WM_DESTROY ||
        (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) ||
        (keydown && wp == VK_F10 && !repeat))) request(false);
    if (!panel && msg == WM_KEYDOWN && (wp == VK_F9 || grave)) {
        *result = 0;
        if (!repeat && (ready || requested)) {
            request(!requested);
            xb03::syncWindow(static_cast<HWND>(handle));
            std::lock_guard guard(xb03::lock);
            if (xb03::assigned.load()>=0) xb03::controls.last=xb03::Device::KeyboardMouse;
        }
        return true;
    }
    if (!panel && blocked()) {
        *result = 0;
        if (msg == WM_INPUT) return false; // DefWindowProc releases foreground packets.
        if ((msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && wp != VK_F10) return false;
        if (msg == WM_CHAR) {
            if (wp >= 32 && wp < 127 && wp != 96 && wp != '~' && ((lp >> 16) & 0xff) != 0x29)
                inputKey({0, uint32_t(wp)});
            return true;
        }
        if (msg == WM_KEYDOWN && wp != VK_F3 && wp != VK_F10) {
            if (wp == VK_ESCAPE && !repeat) request(false);
            if (wp == VK_PRIOR || wp == VK_NEXT) {
                std::lock_guard guard(gate);
                screen.scroll = std::clamp(screen.scroll + (wp == VK_PRIOR ? 6 : -6),
                                           0, std::max(0, int(screen.lines.size())-1));
            }
            if (uint32_t s = scan(wp); s && !(repeat && (wp == VK_RETURN || wp == VK_TAB))) inputKey({s,0});
            return true;
        }
        if (msg == WM_KEYUP || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)) return true;
    }
    if (!panel && !blocked() && textMessage(msg,wp,lp)) { *result=0; return true; }
    return xb03::message(handle, msg, wp, lp, result);
}
void pad(int port, input::Pad& p) {
    app::panel::Pad(port, p);
    if (blocked()) p = {.connected = p.connected};
}

// Guest strings are either raw name pointers or 8-byte CStr objects with a shared
// character buffer. Check every crossed page. Never treat guest text as a format string.
bool readable(uint32_t addr, size_t n) {
    if (!n || addr < 0x10000 || uint64_t(addr)+n > 0x100000000ULL) return false;
    for (uint64_t p = addr & ~4095u; p < uint64_t(addr) + n; p += 4096)
        if (!mem::IsCommitted(uint32_t(p))) return false;
    return true;
}
uint32_t word(uint8_t* base, uint32_t addr) {
    uint32_t value = 0;
    if (readable(addr,4)) std::memcpy(&value,base+addr,4);
    return value;
}
std::string chars(uint8_t* base, uint32_t p, bool wide, size_t maxChars) {
    std::string s;
    for (size_t i=0; i<maxChars; ++i, p += wide ? 2 : 1) {
        if (!readable(p,wide ? 2 : 1)) return {};
        unsigned ch = base[p] + (wide ? (unsigned(base[p+1]) << 8) : 0);
        if (!ch) return s;
        s += ((ch >= 32 && ch < 127) || ch == 0xa7) ? char(ch) : (ch == 9 ? ' ' : '?');
    }
    return {};
}
std::string cstr(uint8_t* base, uint32_t obj) {
    if (!readable(obj,8)) return {};
    uint32_t p = word(base,obj+4);
    return readable(p,3) ? chars(base,p+2,(base[p+1]&128)!=0,2048) : std::string{};
}

struct Capture {
    uint32_t console;
    std::vector<std::string> lines;
};
thread_local Capture* output = nullptr;
struct Scope {
    Capture* prior;
    explicit Scope(Capture* cap) : prior(output) { output = cap; }
    ~Scope() { output = prior; }
};

// One append-only snapshot per explicit list request. Do not journal typed input.
void listResult(const Capture& cap) {
    std::set<std::string> names;
    {
        std::lock_guard guard(gate);
        names = seen;
    }
    auto dir = app::ExeDir() / "logs";
    std::error_code err;
    std::filesystem::create_directories(dir,err);
    std::ofstream out(dir / "console-commands.txt", std::ios::app);
    out << "\n=== Xbox / console output (" << cap.lines.size() << ") ===\n";
    for (auto& line : cap.lines) out << plain(line) << '\n';
    out << "\n=== Registration requests observed so far (" << names.size() << ") ===\n";
    for (auto& name : names) out << name << '\n';
    out.flush();
    if (!nativePrompt) append(std::to_string(cap.lines.size()) + " output lines, " + std::to_string(names.size()) +
           " signatures" + (out ? "  /  logs/console-commands.txt" : "  /  log unavailable"));
    LOGR("Enclave: list output=%zu registrations=%zu written=%d", cap.lines.size(), names.size(), int(bool(out)));
}

void key(X86Context& ctx, uint8_t* base, Key k) {
    // Mirrors the 32-byte event plus mode override at 0002C5D6. Preserve outer CPU state.
    X86Context local = ctx;
    kernel::CallGuest(local,0x252b10,{0x3c1eac,k.scan,0,0,0,0,k.ascii,0,0});
}
void enter(X86Context& ctx, uint8_t* base) {
    const auto line = cstr(base,ctx.ecx+0x30);
    append("> " + line);
    Capture cap{ctx.ecx,{}};
    {
        Scope capture(&cap);
        key(ctx,base,{0x1c,0});
    }
    finishCommand(line,cap);
    LOGR("Enclave: Enter chars=%zu output=%zu",line.size(),cap.lines.size());
    if (line == "commands" || line == "help") listResult(cap);
}

struct Frame {
    uint32_t owner = 0, app = 0;
    uint8_t hidden = 0;
    bool changed = false;
};
thread_local Frame state;
void visibility(uint8_t* base, uint32_t app, bool show) {
    // Same in-memory byte as CON_INVISIBLE. Restore the previous value on close.
    if (state.app != app) { state.app = app; state.changed = false; }
    if (!readable(app,0x652)) return;
    auto& flag = base[app+0x650];
    if (show && !state.changed && flag == 1) {
        state.hidden = flag;
        state.changed = true;
        flag = 0;
    } else if (!show && state.changed) {
        if (flag == 0) flag = state.hidden;
        state.changed = false;
    }
}

void frame(X86Context& ctx, uint8_t* base) {
    const uint32_t con = ctx.ecx;
    if (!readable(con,0x88)) return;
    auto mode = [&]() { return word(base,con+0x54); };
    if (mode() != 1 && mode() != 2) return;
    if (!ready && !ready.exchange(true)) {
        LOGR("Enclave: console input frame ready, mode=%u",mode());
    }
    if (!blocked()) { refreshView(ctx,base); equipment::advance(ctx,base); menuKeys(ctx,base); return; }
    Work work;
    bool want;
    {
        std::lock_guard guard(gate);
        want = requested;
        std::swap(work,pending);
    }
    if (want && !engaged) {
        if (mode() == 2) key(ctx,base,{0x29,0});
        if (mode() != 1) {
            LOGR("Enclave: native toggle did not enter console mode");
            request(false);
            return;
        }
        state.owner = con;
        activeConsole = con;
        engaged = true;
        LOGR("Enclave: console opened, mode=%u",mode());
    }
    if (!engaged) return;
    if (con != state.owner || mode() != 1) {
        visibility(base,ctx.esi,false);
        request(false);
        engaged = false;
        LOGR("Enclave: console object or mode changed, input released");
        return;
    }
    if (want && !work.shortcut.empty()) {
        key(ctx,base,{1,0}); // Native clear-line case, then printable character events.
        for (unsigned char ch : work.shortcut) key(ctx,base,{0,ch});
        const bool exact = cstr(base,con+0x30) == work.shortcut;
        LOGR("Enclave: shortcut %s, editor match=%d",work.shortcut.c_str(),int(exact));
        if (exact) {
            enter(ctx,base);
            if (work.closeAfter) requested = false;
        } else {
            append("Shortcut cancelled. The Xbox editor returned a different line.");
            key(ctx,base,{1,0});
        }
    }
    for (Key k : work.keys) {
        if (!requested || mode() != 1) break;
        if (k.scan == 0x1c) enter(ctx,base);
        else if (k.scan == 0x0f) {
            Capture matches{con,{}};
            Scope capture(&matches);
            key(ctx,base,k);
            for (auto& s : matches.lines) append(std::move(s));
        } else key(ctx,base,k);
    }
    if (!requested || mode() != 1) {
        if (mode() == 1) key(ctx,base,{0x29,0});
        visibility(base,ctx.esi,false);
        engaged = false;
        LOGR("Enclave: console closed, mode=%u",mode());
        return;
    }
    visibility(base,ctx.esi,nativePrompt);
    auto text = cstr(base,con+0x30);
    auto cursor = word(base,con+0x38);
    std::lock_guard guard(gate);
    screen.edit = std::move(text);
    screen.cursor = std::min<size_t>(cursor,screen.edit.size());
}

void shortcut(const char* label, const char* command, bool menu = false) {
    if (ImGui::Button(label)) {
        if (app::panel::IsOpen()) app::panel::Toggle();
        request(true,command,menu);
    }
}
void tab() {
    using namespace ImGui;
    TextUnformatted("XBOX CONSOLE");
    TextWrapped("Press F9 or backtick to type. Tab completes, arrows edit or recall history. Esc closes.");
    options();
    if (!ready) TextDisabled("Waiting for the Xbox input loop. Wait for the main menu.");
    BeginDisabled(!ready);
    shortcut("Open console", ""); SameLine();
    shortcut("List commands", "commands"); SameLine();
    shortcut("Bindings", "bindlist");
    size_t count;
    std::string last;
    {
        std::lock_guard guard(gate);
        count = seen.size();
        last = screen.window;
    }
    TextWrapped("%zu registration patterns seen. List commands saves both lists in logs/console-commands.txt.", count);
    Spacing(); Separator(); Spacing();
    if (!last.empty()) TextDisabled("Last P3 window result  /  %s",last.c_str());
    TextUnformatted("AT THE MAIN MENU");
    shortcut("Developer menu", "cg_menu \"DEVMENU\"",true); SameLine();
    shortcut("Game options", "cg_menu \"GAMEOPTIONS\"",true); SameLine();
    shortcut("Main menu", "cg_menu \"MENU\"",true);
    Spacing(); TextUnformatted("AT THE CAMPAIGN PAUSE MENU");
    shortcut("In-game debug", "cg_menu \"INGAME_DEBUG\"",true); SameLine();
    shortcut("Cheat menu", "cg_menu \"CHEATMENU\"",true); SameLine();
    shortcut("Pause menu", "cg_menu \"GAMEMENU_CAMPAIGN\"",true);
    EndDisabled();
    Spacing();
    TextWrapped("Experimental Xbox screens. Use a disposable profile. Avoid Delete Cache, reboot, reload and progression actions.");
    Spacing();
    if (CollapsingHeader("Observed registration requests")) {
        static ImGuiTextFilter query;
        query.Draw("Filter");
        TextDisabled("Seen since launch. A request may be inactive now.");
        std::lock_guard guard(gate);
        for (const auto& name : seen)
            if (query.PassFilter(name.c_str())) TextUnformatted(name.c_str());
    }
}
void draw(double fps) {
    xb03::draw(fps);
    xb09::stopIfNeeded();
    menuArt::draw();
    if (app::panel::IsOpen()) {
        if (requested) request(false);
        return;
    }
    if (!blocked()) { nameFx::draw(); drawHints(); return; }
    if (nativePrompt) return;
    using namespace ImGui;
    const ImVec2 size = GetIO().DisplaySize;
    if (size.x < 80 || size.y < 60) return;
    const float row = GetTextLineHeightWithSpacing();
    int n = std::clamp(int(size.y * 0.42f / row)-3,1,14);
    SetNextWindowPos(ImVec2(8,8));
    SetNextWindowSize(ImVec2(size.x-16,std::min(size.y-16,(n+3.f)*row+GetStyle().WindowPadding.y*2)));
    SetNextWindowBgAlpha(.92f);
    if (Begin("##XB03D",nullptr,ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav)) {
        std::lock_guard guard(gate);
        TextColored({.87f,.78f,.54f,1.f},"XBOX CONSOLE    F9 / Esc close    Tab complete    PgUp / PgDn scroll    +%d",screen.scroll);
        Separator();
        int end = int(screen.lines.size())-screen.scroll;
        for (int i = std::max(0,end-n); i<end; ++i) TextUnformatted(plain(screen.lines[i]).c_str());
        std::string edit = screen.edit;
        edit.insert(screen.cursor,"|");
        size_t columns = std::max(8,int(GetContentRegionAvail().x / CalcTextSize("M").x) - 4);
        size_t start = screen.cursor < columns ? 0 : screen.cursor-columns+1;
        TextColored({.62f,.96f,.73f,1.f},"> %s",edit.c_str()+start);
    }
    End();
}
void init() {
    xb03::init();
    app::panel::AddTab({"DEVELOPER",tab,nullptr});
}
} // namespace
} // namespace xb03d

extern "C" __declspec(dllexport) void xb03d_frame(X86Context& ctx, uint8_t* base) {
    xb03d::frame(ctx,base);
}
extern "C" __declspec(dllexport) void xb03d_print(X86Context& ctx, uint8_t* base) {
    using namespace xb03d;
    if (!output || ctx.ecx != output->console || output->lines.size() >= 2048) return;
    auto text = cstr(base,word(base,ctx.esp+4));
    if (!text.empty()) output->lines.push_back(std::move(text));
}
extern "C" __declspec(dllexport) void xb03d_register(X86Context& ctx, uint8_t* base) {
    using namespace xb03d;
    auto name = chars(base,word(base,ctx.esp+4),false,256);
    if (name.empty()) return;
    std::lock_guard guard(gate);
    if (seen.size() < 4096) seen.insert(std::move(name));
}
extern "C" __declspec(dllexport) void xb03d_window(X86Context& ctx, uint8_t* base) {
    // 00051F20 tests the result of P3's own factory. No claim about visibility or focus.
    using namespace xb03d;
    std::string name = cstr(base,ctx.esp+0x70);
    if (name.empty() || name.size()>48 || name.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != name.npos) return;
    const auto created = word(base,ctx.esp+0x10);
    devWindow = !_stricmp(name.c_str(),"DEVMENU") ? created : 0;
    bool found = created != 0;
    LOGR("Enclave: P3 window %s, created=%d",name.c_str(),int(found));
    std::lock_guard guard(gate);
    screen.window = name + (found ? " created" : " missing");
}

#include "console_pages.h"

#include "menu_keys.h"

#include "menu_view.h"

#include "equipment.h"

#include "prompts.h"

#include "name_grid.h"

#include "campaign.h"

#include "name_effects.h"

#include "key_pulse.h"

#include "tutorials.h"

#include "menu_art.h"
