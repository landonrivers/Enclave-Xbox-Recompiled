#pragma once
// Two New Game button paint sites, and the existing caret's outline call.
// Keep all grid entries available to the game's validation and editing code.
namespace xb03d {
namespace nameField {
using namespace xb03;

bool pcGrid(uint8_t* base,uint32_t w,bool paint=false) {
    if (!readable(w,0x1a8) || word(base,w)!=NewGameType || word(base,w+0x150)!=3) return false;
    if (!paint && !readyGrid(base,w)) return false;
    const auto dialog=word(base,w+0x1a0);
    if (dialog && (!readable(dialog,0x11a) || base[dialog+0x119])) return false;
    std::lock_guard guard(xb03::lock);
    const auto& c=controls;
    return focused && assigned.load()==0 && c.last==Device::KeyboardMouse &&
           c.config.prompts && !c.config.showKeys && (c.view.page==MenuPage::Grid ? c.view.owner==w : paint) && !blocked() && !app::panel::IsOpen();
}

bool hideOption(uint8_t* base,uint32_t key,bool glow) {
    if (!readable(key,0x184) || word(base,key)!=NameKeyType) return false;
    unsigned kind=word(base,key+0x180);
    if (kind<(glow ? 1u : 2u) || kind>5 || !pcGrid(base,word(base,key+0x10),true)) return false;
    if (!glow && kind==2) nameFx::viewport(word(base,key+0x10));
    LOGR_FIRST(1,"Enclave: keyboard name options hidden");
    return true;
}

// Original outline arguments, before the return address is pushed:
// clip (6 words), L/T/R/B, three colors. Preserve the font-derived left
// coordinate and the original 3-of-6 decisecond gate, even while typing.
void caret(const X86Context& ctx,uint8_t* base) {
    if (!pcGrid(base,ctx.ebx)) return;
    const uint32_t sp=ctx.esp;
    if (!readable(sp,52) || ctx.edx!=0x3c5174 || word(base,ctx.ecx)!=ctx.edx ||
        word(base,ctx.edx+0x84)!=0x4d150) {
        LOGR_FIRST(1,"Enclave: unexpected name renderer, keeping original caret");
        return;
    }
    uint32_t rect[7];
    std::memcpy(rect,base+sp+24,sizeof(rect));
    if (rect[0]<320 || rect[0]>638 || rect[1]!=367 || rect[2]!=rect[0] ||
        rect[4]!=0xff808080 || rect[5]!=0xff808080 || rect[6]!=0xff808080) {
        LOGR_FIRST(1,"Enclave: unexpected name outline, keeping original caret");
        return;
    }
    rect[2]=rect[0]+2;
    rect[3]=rect[1]+15;
    rect[4]=rect[5]=rect[6]=0xffffffff;
    std::memcpy(base+sp+24,rect,sizeof(rect));
    LOGR_FIRST(1,"Enclave: native name caret 2x15 ready");
}
} // namespace nameField
} // namespace xb03d

namespace xb03d::nameFx {
bool litKey(uint8_t*,uint32_t);
bool skipRing(uint8_t*,uint32_t);
}
extern "C" __declspec(dllexport) uint32_t xb07c_grid(X86Context& ctx,uint8_t* base,uint32_t phase) {
    if (phase==3) return xb03d::nameFx::litKey(base,ctx.ebx);
    if (phase==2) return xb03d::nameFx::skipRing(base,ctx.esi);
    if (phase==0) return xb03d::nameField::hideOption(base,ctx.esi,false);
    if (phase==1) xb03d::nameField::caret(ctx,base);
    return 0;
}
