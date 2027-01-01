#pragma once
// Inside xb03d, on the game thread. Mirror P3's focused child lookup at
// 3D720, with bounds for partial trees during a window change.
namespace decisions {
using xb03::View;
using xb03::MenuPage;
constexpr uint32_t Info=0x3c7424, Score=0x3c8bdc;

View identify(uint8_t* base,uint32_t w) {
    const auto type=word(base,w);
    if (type!=Info && type!=Score) return {};
    if (!readable(w,type==Info ? 0x124 : 0x1d0) || (word(base,w+0x48)&9)!=1) return {};
    const auto a=cstr(base,w+0xa4), b=cstr(base,w+0xac);
    if (type==Info) {
        if (!base[w+0x119] || word(base,w+0x114) || a!="\xa7LMENU_YES" || b!="\xa7LMENU_NO")
            return {};
        // A dialog can be reused for a different question. Retain its CStr
        // identity, never a copy of the question or any player text.
        return {MenuPage::Confirm,w,word(base,w+0x120)};
    }
    if (word(base,w+0x1cc) || b!="\xa7LMENU_SCOREREPLAY" ||
        (a!="\xa7LMENU_NEXTPAGE" && a!="\xa7LMENU_ENDMISSION")) return {};
    return {MenuPage::Results,w,word(base,w+0x120)};
}

View focusedPair(uint8_t* base,uint32_t w) {
    for (unsigned depth=0; depth<12; ++depth) {
        if (!readable(w,0x4c) || (word(base,w+0x48)&9)!=1) return {};
        const uint32_t list=word(base,w+12);
        if (!list) return identify(base,w);
        if (!readable(list,0x1c)) return {};
        const auto count=word(base,list+4), items=word(base,list+0x18);
        if (count>128 || (count && !readable(items,count*4))) return {};
        uint32_t next=0;
        for (uint32_t i=0; i<count; ++i) {
            const auto child=word(base,items+4*i);
            if (!readable(child,0x4c)) return {};
            if ((word(base,child+0x48)&9)==1) { next=child; break; }
        }
        if (!next) return identify(base,w);
        w=next;
    }
    return {};
}

// 640 x 480 menu coordinates. Each confirmation icon precedes its word.
// Mission results retain the two original outer anchors.
constexpr unsigned iconX(bool a) { return a ? 218u : 338u; }
constexpr uint8_t inactive=102;

// Only the by-value arguments at the existing two caption draw calls.
// Leave the width measurement, localized strings and native input alone.
void caption(uint8_t* base,const X86Context& ctx,uint32_t stack,unsigned path,
             View view,bool left,bool a) {
    if (!view.paired() || ctx.esp!=stack-0x2c || !readable(ctx.esp,0x2c) ||
        ctx.edx!=stack+(a ? 0x58u : path==0 ? 0x70u : 0x68u) ||
        word(base,ctx.esp)!=view.owner+(a ? 0xa4u : 0xacu) ||
        word(base,ctx.esp+20)!=0x3000 || word(base,ctx.esp+24)!=0xffdddddd ||
        word(base,ctx.esp+28)!=0x60ffffff || word(base,ctx.esp+32)!=0x60000000) return;
    if (view.page==MenuPage::Confirm) {
        const uint32_t x=iconX(a)+40;
        std::memcpy(base+ctx.esp+12,&x,sizeof(x));
    }
    if (view.useA(left)!=a) {
        // ARGB on little-endian Xbox. Scale the glyph and both effect
        // alphas together so no bright outline survives the fade.
        for (unsigned offset:{27u,31u,35u}) {
            auto& alpha=base[ctx.esp+offset];
            alpha=uint8_t((alpha*inactive+127)/255);
        }
    }
}
} // namespace decisions
