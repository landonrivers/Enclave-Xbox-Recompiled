#pragma once
// The two P3 help renderers concatenate a style CStr with each focused
// button's original help CStr. Only substitute the style input for this draw.
namespace xb03d {
namespace prompts {
using namespace xb03;
constexpr uint32_t TitleText=0x431168;
constexpr unsigned Front=0, Inventory=1, StartText=2, Prefix=4, Icon=8;
constexpr unsigned A=0, X=1, B=2, Y=3; // native draw order
constexpr unsigned offsets[]={0xa4,0xb4,0xac,0xbc};
constexpr char Style[]="\xa7Z20";
constexpr char TitleStyle[]="\xa7Z28";
struct Batch {
    uint32_t stack=0, panel=0, frame=0;
    unsigned path=0, pcIcons=0;
    uint32_t loadAction=0;
    bool deleteLeft=false;
    View pair;
    bool leftChoice=false;
    Config config;
    MenuPage page=MenuPage::None;
    unsigned count[4]{};
    bool failed[4]{};
};
struct Storage {
    uint32_t start=0;
    std::array<bool,4> constructed{};
    std::array<std::string,4> stored{};
    bool busy=false;
    int lastMode=-1;
    unsigned logged=0;
};
thread_local Batch batch;
thread_local Storage bank;

bool keyboard(Batch& state) {
    std::lock_guard guard(xb03::lock);
    const auto& c=controls;
    if (!focused || assigned.load()!=0 || c.last!=Device::KeyboardMouse ||
        !c.config.prompts || blocked() || app::panel::IsOpen()) return false;
    state.config=c.config;
    state.page=c.view.page;
    state.pair=c.view;
    state.leftChoice=c.leftChoice;
    return true;
}

// Menu controls always use the explicit pad bindings. Layout 2 changes the
// gameplay aliases, not the Blue/Yellow menu actions. Grid typing reserves its
// own printable keys. Do not advertise a rebound shortcut the grid will eat.
std::string keyText(const Batch& state,Action action) {
    auto key=state.config.keys[action];
    if (!allowed(key)) return {};
    auto v=key&255;
    if (state.page==MenuPage::Grid && ((v>='A' && v<='Z') || (v>='0' && v<='9') ||
        (v>=VK_NUMPAD0 && v<=VK_NUMPAD9) || v==VK_SPACE || v==VK_DELETE)) return {};
    std::string label;
    if (v>=VK_F1 && v<=VK_F12) label="F"+std::to_string(v-VK_F1+1);
    else if (v==VK_CONTROL) label="Ctrl";
    else if (v==VK_DELETE) label="Del";
    else if (v==VK_TAB) label="Tab";
    else if (v>=VK_NUMPAD0 && v<=VK_NUMPAD9) label="Num "+std::to_string(v-VK_NUMPAD0);
    else label=xb03::name(xb03::Key(v));
    // Keep the original icon for unrepresentable names. Title text goes to
    // a guest formatting function, so never accept format escapes.
    if (label.empty() || label.size()>12 || label.starts_with("Key ")) return {};
    for (unsigned char ch:label) if (ch<32 || ch>=127 || ch=='%') return {};
    return (key&Shift ? "Shift+" : "")+label;
}

bool storage(uint8_t* base) {
    if (!bank.start) bank.start=mem::AllocSystem(mem::kPage,mem::kPage);
    return bank.start && readable(bank.start,mem::kPage);
}
uint32_t title(uint8_t* base) {
    Batch state;
    if (!keyboard(state)) return TitleText;
    auto key=state.config.showKeys ? keyText(state,Start) : std::string("Start");
    if (key.empty() || !storage(base)) return TitleText;
    std::string text=std::string(TitleStyle)+(state.config.showKeys ? "Press " : "")+key;
    const auto addr=bank.start+256;
    std::memcpy(base+addr,text.c_str(),text.size()+1);
    if (!(bank.logged&16)) {
        LOGR("Enclave: dynamic title prompt ready");
        bank.logged|=16;
    }
    return addr;
}

uint32_t styleObject(X86Context& ctx,uint8_t* base,unsigned index,const std::string& label,bool plain=false) {
    if (label.empty() || !storage(base) || ctx.esp<0x12000 || !readable(ctx.esp-0x2000,0x2000)) return 0;
    const uint32_t obj=bank.start+index*8;
    if (!bank.constructed[index]) {
        X86Context local=ctx;
        local.ecx=obj;
        kernel::CallGuest(local,0x24680,{});
        if (word(base,obj)!=0x3c24bc || word(base,obj+4)) return 0;
        bank.constructed[index]=true;
    }
    if (bank.stored[index]!=label) {
        const auto temp=bank.start+128;
        std::string text=plain ? label : std::string(Style)+"("+label+")  ";
        std::memcpy(base+temp,text.c_str(),text.size()+1);
        X86Context local=ctx;
        local.ecx=obj;
        bank.stored[index].clear();
        kernel::CallGuest(local,0x20740,{temp});
        if (cstr(base,obj)!=text) return 0;
        bank.stored[index]=label;
    }
    return obj;
}

#include "menu_captions.h"

uint32_t render(X86Context& ctx,uint8_t* base,unsigned phase) {
    if (phase==18) {
        Batch state;
        if (!keyboard(state)) return 0x432d44; // Done
        LOGR_FIRST(2,"Enclave: briefing Enter Game");
        return 0x432d64;
    }
    if (bank.busy) return phase==StartText ? TitleText : 0;
    struct Guard {
        Guard() { bank.busy=true; }
        ~Guard() { bank.busy=false; }
    } guard;
    if (phase==StartText) return title(base);
    if (phase==Front || phase==Inventory) {
        batch={};
        if (!ctx.edi || !readable(ctx.esi,0xc8) || !readable(ctx.esp,0x80)) return 0;
        bool useKeys=keyboard(batch);
        const int mode=useKeys ? (batch.config.showKeys ? 1 : 2) : 0;
        if (bank.lastMode!=mode) {
            LOGR("Enclave: menu prompts %s",mode==2 ? "PC" : mode==1 ? "keyboard" : "original");
            bank.lastMode=mode;
        }
        if (!useKeys) return 0;
        batch.stack=ctx.esp;
        batch.panel=ctx.esi;
        batch.frame=ctx.ebp;
        batch.path=phase;
        if (!batch.config.showKeys) {
            const auto visible=decisions::identify(base,ctx.esi);
            if (visible!=batch.pair) batch.leftChoice=false;
            batch.pair=visible;
        }
        return 0;
    }
    if (!batch.stack || ctx.ebp!=batch.frame) return 0;
    if (!batch.config.showKeys) return pcPrompt(ctx,base,phase);
    if (phase<Prefix || phase>=Icon+4) return 0;
    const unsigned i=phase%4;
    const unsigned needed=i<=X ? 2 : 1;
    if (phase>=Icon) {
        // The right side measures before drawing. Suppress only its matching
        // original quad and only after both calls received the same key prefix.
        return ctx.esp==batch.stack && ctx.esi==batch.panel && !batch.failed[i] &&
               batch.count[i]==needed;
    }
    const uint32_t expected=batch.stack+(i<=X ? 0x58 : batch.path==Front ? 0x70 : 0x68);
    const uint32_t help=batch.panel+offsets[i];
    const auto arg=word(base,ctx.esp);
    if (batch.failed[i] || batch.count[i]>=needed || ctx.edx!=expected ||
        arg!=help || word(base,ctx.edx)!=0x3c24bc || cstr(base,ctx.edx)!=Style) {
        batch.failed[i]=true;
        LOGR_FIRST(2,"Enclave: menu prompt fallback path=%u slot=%u",batch.path,i);
        return 0;
    }
    const auto action=i==A ? Accept : i==X ? Blue : i==Y ? Yellow : Pause;
    auto addr=styleObject(ctx,base,i,keyText(batch,action));
    if (!addr) { batch.failed[i]=true; return 0; }
    ++batch.count[i];
    if (!(bank.logged&(1u<<i))) {
        LOGR("Enclave: menu prompt prefix path=%u slot=%u",batch.path,i);
        bank.logged|=1u<<i;
    }
    return addr;
}
} // namespace prompts
} // namespace xb03d

extern "C" __declspec(dllexport) uint32_t xb07_prompt(X86Context& ctx,uint8_t* base,uint32_t phase) {
    return xb03d::prompts::render(ctx,base,phase);
}
