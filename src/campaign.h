#pragma once
// Included after Xbox. The window thread holds xb03::lock here. No
// keystroke history or guest pointers are read from the window thread.
namespace xb03d {
namespace {
bool campaignKey(WPARAM vk,bool repeat) {
    using namespace xb03;
    auto& c=controls;
    if (c.view.page!=MenuPage::Campaign) return false;
    if (repeat) return false;
    if (vk==VK_SHIFT || vk==VK_LSHIFT || vk==VK_RSHIFT) return false;
    if (vk<'A' || vk>'Z' || (GetKeyState(VK_CONTROL)&0x8000)) {
        c.darkLetters=0;
        return false;
    }
    // VK letters are uppercase with either Shift state. The word has one
    // proper nonempty prefix which can be a suffix of a partial match (I).
    constexpr char code[]="IMEVIL";
    unsigned matched=c.darkLetters;
    if (vk==code[matched]) ++matched;
    else if (matched==5 && vk=='M') matched=2; // IMEVIM... also starts IM...
    else matched=vk=='I' ? 1 : 0;
    c.darkLetters=uint8_t(matched);
    if (!matched) return false;
    c.last=Device::KeyboardMouse;
    if (matched==sizeof(code)-1) {
        c.darkLetters=0;
        c.enqueue(Count,MenuInput::DarkAction);
    }
    return true;
}

bool campaignWindow(uint8_t* base,uint32_t w) {
    if (!readable(w,0x1a8) || word(base,w)!=NewGameType || word(base,w+0x150)!=6) return false;
    const auto dialog=word(base,w+0x1a0);
    return !dialog || (readable(dialog,0x11a) && !base[dialog+0x119]);
}

// Replay the remaining X/Y menu messages in the native New Game handler.
// The handler owns the counter, unlock flag and transition. No save command,
// selection confirmation, global input injection or manual flag write.
void darkCampaign(X86Context& ctx,uint8_t* base,const MenuPress& press) {
    using namespace xb03;
    const uint32_t w=press.target.owner;
    if (press.target.page!=MenuPage::Campaign || !campaignWindow(base,w) ||
        activeView(ctx,base)!=press.target || word(base,NewGameType+0xfc)!=0x5f030 ||
        base[w+0x140] || base[w+0x1a4] || ctx.esp<0x12000 || !readable(ctx.esp-0x2000,0x2000)) return;
    constexpr uint32_t X=0xe6,Y=0xe7;
    constexpr uint32_t route[]={X,Y,Y,X,X,Y,X,Y};
    const auto start=word(base,w+0x128);
    if (start>=std::size(route)) return;
    for (unsigned i=start;i<std::size(route);++i) {
        {
            std::lock_guard guard(xb03::lock);
            if (!focused || assigned.load()!=0 || controls.last!=Device::KeyboardMouse ||
                app::panel::IsOpen() || blocked() || controls.view!=press.target) return;
        }
        if (!campaignWindow(base,w) || activeView(ctx,base)!=press.target ||
            word(base,w+0x128)!=i || word(base,w+0x154)==2) {
            LOGR_FIRST(2,"Enclave: campaign gesture stopped before transition");
            return;
        }
        uint32_t message[16]{3,0x458dc0,route[i]}, prior[16];
        X86Context local=ctx;
        local.ecx=w;
        local.esp-=sizeof(message);
        auto* scratch=base+local.esp;
        std::memcpy(prior,scratch,sizeof(prior));
        std::memcpy(scratch,message,sizeof(message));
        kernel::CallGuest(local,0x5f030,{local.esp});
        std::memcpy(scratch,prior,sizeof(prior));
    }
    const bool accepted=readable(w,0x1a8) && word(base,w)==NewGameType &&
        base[w+0x140] && base[w+0x1a4] && !word(base,w+0x128) && word(base,w+0x150)==4;
    LOGR("Enclave: native campaign transition observed=%d",int(accepted));
}
} // namespace
} // namespace xb03d
