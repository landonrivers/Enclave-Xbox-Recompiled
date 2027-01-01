#pragma once
#include "gpu/backend.h"
#include "xdk/d3d8.h"

// The game thread publishes layout coordinates only. The UI thread samples
// the four animations without following guest pointers or changing focus.
namespace xb03d::nameFx {
using namespace xb03;
using Lights = MenuInput::NameLights;
bool enabledLocked(uint32_t w) {
    const auto& c=controls;
    return focused && assigned.load()==0 && c.last==Device::KeyboardMouse &&
           c.view==View{MenuPage::Grid,w} && c.config.prompts && !c.config.showKeys &&
           !blocked() && !app::panel::IsOpen();
}

void edited(uint8_t* base,uint32_t w,uint32_t k,unsigned ch,size_t before) {
    if (ch==VK_BACK) return;
    const bool printable=(ch>='A' && ch<='Z') || (ch>='0' && ch<='9');
    unsigned x=0,y=0;
    if (printable) {
        // Only after the native callback accepted the new character.
        if (cstr(base,w+0x138).size()!=before+1 || !readable(k,0x184) ||
            word(base,k)!=NameKeyType || word(base,k+0x10)!=w || word(base,k+0x180)!=1) return;
        x=word(base,k+0x54);
        y=word(base,k+0x58);
        if (x<46 || x>558 || y<46 || y>300 ||
            word(base,k+0x5c)!=x+30 || word(base,k+0x60)!=y+30) return;
    }
    std::lock_guard guard(xb03::lock);
    if (!enabledLocked(w)) return;
    auto& spots=controls.lights.spots;
    if (!printable) { spots={}; return; }
    std::move_backward(spots.begin(),spots.end()-1,spots.end());
    spots[0]={x,y,GetTickCount64()};
    LOGR_FIRST(1,"Enclave: accepted name effect queued");
}

// Sample once at the Space caption during grid paint. Never acquire the
// renderer lock while holding the input lock, or retain a device reference.
void viewport(uint32_t w) {
    gpu::Viewport v;
    {
        std::lock_guard guard(d3d::Lock());
        v=d3d::State().viewport;
    }
    std::lock_guard guard(xb03::lock);
    if (!enabledLocked(w)) return;
    auto& l=controls.lights;
    l.x=v.x; l.y=v.y; l.w=v.w; l.h=v.h;
    LOGR_FIRST(1,"Enclave: name viewport %u %u %u %u",v.x,v.y,v.w,v.h);
}

struct Layout {
    float x,y,sx,sy;
    ImVec2 point(float u,float v) const { return {x+u*sx,y+v*sy}; }
};

Layout layout(const Lights& l,ImVec2 display,float aspect) {
    // Same centered presentation as the D3D11, D3D12 and Vulkan blits.
    const float w=std::min(display.x,display.y*aspect),h=w/aspect;
    const float left=(display.x-w)*0.5f,top=(display.y-h)*0.5f;
    // The UI is inset inside the Xbox target. The centered viewport
    // rounds down by up to two pixels (Xbox 121948, 720 x 480).
    const unsigned total=l.x*2+l.w, rows=l.y*2+l.h;
    if (l.x<180 && l.y<64 && l.w>=400 && l.h>=360 && l.h<470 &&
        rows>=476 && rows<=484 && ((total>=716 && total<=724) || (total>=636 && total<=644))) {
        const float dx=w/(total>680 ? 720.f : 640.f),dy=h/480.f;
        return {left+l.x*dx,top+l.y*dy,l.w*dx/640.f,l.h*dy/480.f};
    }
    // The first edit can arrive before a complete paint. Use the measured
    // widescreen layout or a centered 4:3 safe area until it does.
    if (aspect>1.5f)
        return {left+129*w/720,top+24*h/480,460*w/(720*640),431*h/(480*480)};
    return {left+.05f*w,top+.05f*h,.9f*w/640,.9f*h/480};
}

// Give every accepted character its own deterministic shower of sparks.
// The disc renderer still pulses the last key. Only the short trails are new.
void paint(const Lights& lights,Ms now) {
    if (!lights.spots[0].left) return;
    const auto& io=ImGui::GetIO();
    if (io.DisplaySize.x<=0 || io.DisplaySize.y<=0) return;
    const auto box=layout(lights,io.DisplaySize,gpu::g_shown_aspect);
    auto* draw=ImGui::GetBackgroundDrawList();
    draw->PushClipRect(box.point(0,0),box.point(640,480),true);
    for (const auto& spot:lights.spots) {
        if (!spot.left || now<spot.start || now-spot.start>=534) continue;
        const float time=float(now-spot.start)*.001f;
        for (int i=0;i<19;++i) {
            const float t=time-.009f*(i%5);
            const float life=.30f+.0235f*((i*5)%9);
            if (t<0 || t>=life) continue;
            const float angle=2.39996f*i+.007f*spot.left;
            const float speed=34.f+float((i*53)%70);
            const float vx=std::cos(angle)*speed;
            const float vy=std::sin(angle)*speed-32.f;
            const float x=spot.left+15.f+std::cos(angle)*10.f+vx*t;
            const float y=spot.top+15.f+std::sin(angle)*10.f+vy*t+201.f*t*t;
            const int alpha=int(245.f*(1.f-t/life));
            const auto tip=box.point(x,y);
            const auto tail=box.point(x-.025f*vx,y-.025f*(vy+402.f*t));
            draw->AddCircleFilled(tip,2.7f*box.sy,IM_COL32(252,137,38,alpha/4),8);
            draw->AddLine(tail,tip,IM_COL32(255,181,64,alpha*2/3),1.1f*box.sy);
            draw->AddCircleFilled(tip,1.05f*box.sy,IM_COL32(255,238,177,alpha),8);
        }
    }
    draw->PopClipRect();
}

void draw() {
    Lights l;
    {
        std::lock_guard guard(xb03::lock);
        if (!controls.lights.spots[0].left || !enabledLocked(controls.view.owner)) return;
        l=controls.lights;
    }
    paint(l,GetTickCount64());
}
} // namespace xb03d::nameFx
