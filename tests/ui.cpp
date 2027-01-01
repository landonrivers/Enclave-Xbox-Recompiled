// Isolated UI test. The only input from the disc is text on standard input.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include "imgui.h"
#include "menu_frame.h"

using namespace xb03d::menuArt;
using Ms = uint64_t;
namespace gpu { float g_shown_aspect = 4.f/3.f; }
constexpr unsigned capacity = 256;
bool readable(uint32_t p, uint32_t n) { return p < capacity && n <= capacity - p; }
#include "parts.inc"

void testCues() {
    int count = 0;
    std::string text;
    for (const auto& src : originals) {
        assert(std::getline(std::cin, text) && !text.empty() && text.size() < capacity - 3);
        std::array<uint8_t,capacity> bytes{};
        std::copy(text.begin(), text.end(), bytes.begin()+1);
        assert(match(bytes.data(), 1) == &src);
        bytes[1] ^= 1;
        assert(!match(bytes.data(), 1));
        bytes[1] ^= 1;
        bytes[1+src.length] = ' ';
        assert(bool(match(bytes.data(), 1)) == (src.cue == Cue::Health));
        bytes.back() = 'x';
        assert(!match(bytes.data(), capacity-1));
        assert(!match(bytes.data(), 0));
        ++count;
    }
    assert(count == 14 && !std::getline(std::cin, text));
}

int main() {
    testCues();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {640,480};
    unsigned char* pixels;
    int w,h;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    ImGui::NewFrame();
    auto& draw = *ImGui::GetBackgroundDrawList();
    const auto& v = draw.VtxBuffer;
    Lights lights;
    int before = v.Size;
    paint(lights, 1050);
    assert(v.Size == before);
    lights.spots[0] = {150,120,1000};
    paint(lights, 999);
    assert(v.Size == before);
    paint(lights, 1050);
    assert(v.Size > before);
    for (int i=before; i<v.Size; ++i) {
        assert(std::abs(v[i].pos.x-180.5f) < 26 && std::abs(v[i].pos.y-145.5f) < 26);
    }
    before = v.Size;
    paint(lights, 1534);
    assert(v.Size == before);
    for (auto k : {Kind::Check,Kind::Cross}) {
        for (bool dim : {false,true}) {
            Mark m{k,32,32};
            m.dim = dim;
            before = v.Size;
            mark(draw,{0,0,1,1},m);
            int peak = 0;
            for (int i=before; i<v.Size; ++i) {
                auto extent = std::max(std::abs(v[i].pos.x-48), std::abs(v[i].pos.y-48));
                // The anti-aliased outline can extend half a pixel past the 32 px box.
                assert(extent <= 16.5f);
                peak = std::max(peak, int(v[i].col >> IM_COL32_A_SHIFT));
            }
            assert(peak == (dim ? 102 : 255));
        }
    }
    lights.x=129; lights.y=24; lights.w=460; lights.h=431;
    const auto center = layout(lights, {1920,1080}, 16.f/9.f).point(320,240);
    assert(std::abs(center.x-957.333f) < .1f && std::abs(center.y-538.875f) < .1f);
    ImGui::EndFrame();
    ImGui::DestroyContext();
    std::cout << "PASS 14 disc cues, changed text, spark timing and placement, check/cross bounds and opacity\n";
}
