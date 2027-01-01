#pragma once
#include "menu_frame.h"
// The P3 hooks run on the game thread. Publish only geometry for this frame.
// No window, registry node, texture or string pointer goes to the UI thread.
namespace xb03d::menuArt {
using namespace xb03;
using nameFx::Layout;
using nameFx::Lights;
std::mutex frameLock;
Presentation pending;
thread_local Presentation onScreen;

Presentation take() {
    std::lock_guard guard(frameLock);
    auto frame=pending;
    pending={};
    return frame;
}
void present(const Presentation& frame) { onScreen=frame; }
bool enabledLocked() {
    const auto& c=controls;
    return focused && assigned.load()==0 && c.last==Device::KeyboardMouse &&
           c.config.prompts && !c.config.showKeys && !blocked() && !app::panel::IsOpen();
}

void publish(Mark m,unsigned slot=4) {
    if (m.kind==Kind::None) return;
    gpu::Viewport vp;
    {
        std::lock_guard guard(d3d::Lock());
        vp=d3d::State().viewport;
    }
    std::lock_guard guard(frameLock);
    pending.x=vp.x; pending.y=vp.y; pending.w=vp.w; pending.h=vp.h;
    if (slot<4) pending.actions[slot]=m;
    else pending.row=m;
}

bool loadRow(uint8_t* base) {
    using namespace prompts;
    return batch.path==Front && cstr(base,batch.panel+offsets[A])=="\xa7LMENU_OK" &&
           cstr(base,batch.panel+offsets[X])=="\xa7LMENU_DELETEGAME" &&
           cstr(base,batch.panel+offsets[B])=="\xa7LMENU_BACK";
}

// The native Delete action is X above A. On the populated save list only,
// reuse the hidden Back caption's left anchor for the Delete text and cross.
// Change only x,y in this draw's by-value arguments, never the input mapping.
void alignDelete(const X86Context& ctx,uint8_t* base) {
    using namespace prompts;
    const uint32_t sp=batch.stack;
    if (ctx.esp!=sp-0x2c || ctx.edx!=sp+0x58 || !readable(ctx.esp,0x2c) ||
        word(base,ctx.esp)!=batch.panel+offsets[X] || !loadRow(base)) return;
    const uint32_t x=word(base,sp+0x1c),y=word(base,sp+0x20)+word(base,batch.panel+0xc4);
    if (x<32 || x>155 || y>454 || word(base,ctx.esp+16)+35!=y) return;
    std::memcpy(base+ctx.esp+12,&x,4);
    std::memcpy(base+ctx.esp+16,&y,4);
    batch.deleteLeft=true;
}

void icon(uint8_t* base,unsigned slot) {
    using namespace prompts;
    if (slot>=4) return;
    auto token=cstr(base,batch.panel+offsets[slot]);
    Kind kind=Kind::None;
    if (token=="\xa7LMENU_YES" || token=="\xa7LMENU_ENDMISSION" || token=="\xa7LMENU_LOADGAME")
        kind=Kind::Check;
    if (token=="\xa7LMENU_NO" || token=="\xa7LMENU_SCOREREPLAY" || token=="\xa7LMENU_REPLAY" ||
        token=="\xa7LMENU_DELETEGAME") kind=Kind::Cross;
    if (slot==A && (token=="\xa7LMENU_NEXTPAGE" || (token=="\xa7LMENU_OK" && loadRow(base))))
        kind=Kind::Check;
    if (kind==Kind::None) return;
    // The two P3 functions have distinct local layouts. X and Y are one
    // line above A and B. InfoScreen uses a signed vertical displacement.
    const auto anchor=(slot==X && batch.deleteLeft) ? B : slot;
    const auto pos=batch.stack+(batch.path==Front ? 0x3cu : 0x38u)+(anchor>=B ? 12u : 0u);
    const auto x=word(base,pos);
    const auto y=word(base,pos+4)+word(base,batch.panel+0xc4)-((anchor==X || anchor==Y) ? 35u : 0u);
    if (!x || !y || x>608 || y>448) return;
    Mark mark{kind,int(x),int(y)};
    if (batch.pair.paired() && (slot==A || slot==B)) {
        mark.dim=batch.pair.useA(batch.leftChoice)!=(slot==A);
        if (batch.pair.page==MenuPage::Confirm) mark.x=decisions::iconX(slot==A);
    }
    publish(mark,slot);
    LOGR_FIRST(6,"Enclave: PC action slot=%u mark=%u at %u %u",slot,unsigned(kind),unsigned(mark.x),y);
}

unsigned available(uint8_t* base,View view,bool direct) {
    using namespace equipment;
    const auto button=view.row;
    if (!button || !readable(button,0x1e4) || word(base,button)!=0x3c8744 ||
        (word(base,button+0x48)&9)!=1 || base[button+0x1d6]) return 0;
    if (view.page==MenuPage::Roster)
        return selected(base,view.owner,true)==button ? 3 : 0;
    if (view.page==MenuPage::Choices) {
        const auto pane=view.owner;
        const auto gear=word(base,button+0x174);
        if (!readable(pane,0x180) || word(base,pane)!=GearChoices || (word(base,pane+0x48)&9)!=1 ||
            word(base,button+0x178)!=pane || !readable(gear,0x218) || word(base,gear)!=GearType ||
            word(base,gear+0x134)!=pane || base[gear+0x16d] || word(base,gear+0x11c)) return 0;
        uint32_t size,rows;
        if (!vectorAt(base,word(base,pane+0x170),0x3c8728,size,rows) || size<2) return 0;
        for (unsigned i=0;i<size;++i)
            if (word(base,rows+4*i)==button) return 3;
        return 0;
    }
    if (!direct || view.page!=MenuPage::Equipment) return 0;
    Slot slot;
    uint32_t response=0;
    std::vector<Option> list;
    // Observe the same validated group as the shortcut. No request, focus
    // change, speculative sale or other side effect is allowed at paint.
    if (!snapshot(base,view,slot,response) || !options(base,response,slot.group,list)) return 0;
    return unsigned(!choose(slot,list,-1).id.empty()) | (unsigned(!choose(slot,list,1).id.empty())<<1);
}

void collect(uint8_t* base,uint32_t button) {
    if (!readable(button,0x1e4) || !(base[button+0x48]&1)) return;
    View view;
    bool direct;
    {
        std::lock_guard guard(xb03::lock);
        if (!enabledLocked()) return;
        view=controls.view;
        direct=controls.config.cycle;
    }
    if (view.page==MenuPage::Choices) view.row=button;
    if (view.row!=button) return;
    const unsigned bits=available(base,view,direct);
    if (!bits) return;
    // Absolute client rectangle. The relative rectangle at +54 omits both
    // the chain frame and the current scroll offset.
    const auto x=word(base,button+0x74),y=word(base,button+0x78);
    const auto r=word(base,button+0x7c),b=word(base,button+0x80);
    if (x<16 || x>=r || r>624 || y<18 || y>=b || b>462 ||
        r-x<64 || r-x>460 || b-y<14 || b-y>48) return;
    const bool roster=view.page==MenuPage::Roster;
    publish({roster ? Kind::Character : Kind::Browse,int(x),int(y),int(r),int(b),bits});
    if (roster) LOGR_FIRST(2,"Enclave: character brackets at %u,%u,%u,%u",x,y,r,b);
    if (view.page==MenuPage::Choices) LOGR_FIRST(2,"Enclave: choice brackets at %u,%u,%u,%u",x,y,r,b);
    if (view.page==MenuPage::Equipment) LOGR_FIRST(2,"Enclave: equipped row brackets at %u,%u,%u,%u",x,y,r,b);
}

void brackets(ImDrawList& draw,const Layout& layout,Mark m) {
    const bool red=m.kind==Kind::Character;
    const float cy=(m.y+m.bottom)*0.5f;
    const float radius=red ? 8.f : 3.6f, dx=red ? 9.f : 6.f;
    const float thickness=std::max(1.f,layout.sy*(red ? 2.6f : 1.45f));
    for (int side:{1,-1}) {
        if (!(m.directions&(side==1 ? 1u : 2u))) continue;
        const float x=side==1 ? m.x-dx-3.f : m.right+dx+3.f;
        const ImVec2 line[]={layout.point(x+dx*side,cy-radius),layout.point(x,cy),
                             layout.point(x+dx*side,cy+radius)};
        draw.AddPolyline(line,3,IM_COL32(19,12,8,195),0,thickness+2.f*layout.sy);
        if (red) draw.AddPolyline(line,3,IM_COL32(245,48,36,90),0,thickness+1.6f*layout.sy);
        draw.AddPolyline(line,3,red ? IM_COL32(255,106,93,240) : IM_COL32(255,232,204,244),0,thickness);
    }
}

// A small brass lozenge, with high contrast strokes independent of the
// game's texture collection. The whole mark fades with its caption.
void mark(ImDrawList& draw,const Layout& layout,const Mark& m) {
    const int opacity=m.dim ? decisions::inactive : 255;
    const bool cross=m.kind==Kind::Cross;
    auto point=[&](float x,float y) { return layout.point(m.x+16.f+x,m.y+16.f+y); };
    const auto metal=IM_COL32(183,141,77,opacity*4/5);
    const auto ink=IM_COL32(20,16,14,opacity*4/5);
    const auto light=cross ? IM_COL32(255,110,65,opacity) : IM_COL32(150,242,82,opacity);
    const auto glaze=cross ? IM_COL32(255,206,136,opacity) : IM_COL32(229,255,169,opacity);
    const ImVec2 rim[]={point(0,-14),point(13,0),point(0,14),point(-13,0)};
    draw.AddConvexPolyFilled(rim,4,ink);
    draw.AddPolyline(rim,4,metal,ImDrawFlags_Closed,std::max(1.f,layout.sy));
    auto stroke=[&](ImVec2 a,ImVec2 b) {
        draw.AddLine(a,b,ink,4.9f*layout.sy);
        draw.AddLine(a,b,light,3.2f*layout.sy);
        draw.AddLine(a,b,glaze,1.f*layout.sy);
    };
    if (cross) {
        stroke(point(-8,-9),point(8,9));
        stroke(point(-8,9),point(8,-9));
    } else {
        stroke(point(-9,0),point(-3,7));
        stroke(point(-3,7),point(11,-10));
    }
}

void draw() {
    const auto frame=onScreen;
    onScreen={};
    bool any=frame.row.kind!=Kind::None;
    for (auto m:frame.actions) any|=m.kind!=Kind::None;
    if (!any) return;
    {
        std::lock_guard guard(xb03::lock);
        if (!enabledLocked()) return;
    }
    auto& io=ImGui::GetIO();
    if (io.DisplaySize.x<=0 || io.DisplaySize.y<=0) return;
    Lights viewport{};
    viewport.x=frame.x; viewport.y=frame.y; viewport.w=frame.w; viewport.h=frame.h;
    const auto layout=nameFx::layout(viewport,io.DisplaySize,gpu::g_shown_aspect);
    auto* draw=ImGui::GetBackgroundDrawList();
    draw->PushClipRect(layout.point(0,0),layout.point(640,480),true);
    if (frame.row.kind!=Kind::None) brackets(*draw,layout,frame.row);
    for (auto m:frame.actions) if (m.kind!=Kind::None) {
        mark(*draw,layout,m);
    }
    draw->PopClipRect();
}
} // namespace xb03d::menuArt

#include "back_row.h"

extern "C" __declspec(dllexport) void xb10_row(X86Context& ctx,uint8_t* base) {
    if (!xb03d::backRow::paint(ctx,base)) xb03d::menuArt::collect(base,ctx.ecx);
}
