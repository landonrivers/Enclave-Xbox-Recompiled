#pragma once
#include <string_view>

// 000904FB is the sole narrow format input in CDialogueItem's subtitle
// renderer. Match whole English lines here, before native wrapping/shadows.
namespace xb03d::tutorial {
using namespace xb03;
enum class Cue {
    Lever, Equip, Shield, Duck, Leap, Unlock, NextItem, Torch, Health, Cannon,
    NextWeapon, Low, Ladder, Switch
};
// Length and FNV-1a identify the source cues without embedding the disc dialogue.
struct Source { Cue cue; unsigned length; uint64_t fingerprint; };
constexpr Source originals[] = {
    {Cue::Lever, 37, 0xe15905edfa22df29ULL},
    {Cue::Equip, 73, 0x62be34c19b428143ULL},
    {Cue::Shield, 85, 0x2351ff8b0dccca49ULL},
    {Cue::Duck, 33, 0xaa3390805729b30fULL},
    {Cue::Leap, 32, 0x6399055577c708a2ULL},
    {Cue::Unlock, 30, 0x3bd710c11226de3cULL},
    {Cue::NextItem, 32, 0x5ac464eae057d3e5ULL},
    {Cue::Torch, 33, 0xff3e62827e79f099ULL},
    {Cue::Health, 40, 0x077bff9b31dfb026ULL},
    {Cue::Cannon, 37, 0x6caddbdcbe648c61ULL},
    {Cue::NextWeapon, 37, 0x2f696bd362c1220dULL},
    {Cue::Low, 36, 0x9fc2e2d6575fcd5cULL},
    {Cue::Ladder, 52, 0x14109ff8b4aaf9f2ULL},
    {Cue::Switch, 35, 0x751be7f65eae1c4eULL},
};

const Source* match(const uint8_t* base,uint32_t p) {
    if (!p || !readable(p,1)) return nullptr;
    uint64_t value=14695981039346656037ULL;
    for (unsigned n=0;n<192;++n) {
        if (p>UINT32_MAX-n-1 || !readable(p+n,1)) return nullptr;
        const auto ch=base[p+n];
        if (!ch || (ch==' ' && readable(p+n,2) && !base[p+n+1])) {
            for (const auto& src:originals)
                if (src.length==n && src.fingerprint==value && (!ch || src.cue==Cue::Health))
                    return &src;
            if (!ch) break;
        }
        value=(value^ch)*1099511628211ULL;
    }
    return nullptr;
}

std::string instruction(const prompts::Batch& input,Action action,const char* purpose) {
    const auto key=input.config.keys[action];
    if (!allowed(key)) return {};
    std::string verb;
    switch (key) {
        case VK_LBUTTON: verb="Left-click"; break;
        case VK_RBUTTON: verb="Right-click"; break;
        case VK_MBUTTON: verb="Middle-click"; break;
        default: {
            auto label=prompts::keyText(input,action);
            if (label.empty() || label.find_first_of("%|")!=label.npos) return {};
            verb="Press "+label;
        }
    }
    return verb+" to "+purpose;
}

std::string caption(const prompts::Batch& input,Cue cue) {
    auto line=[&](Action a,const char* purpose) { return instruction(input,a,purpose); };
    auto pair=[](std::string first,std::string second) -> std::string {
        if (first.empty() || second.empty()) return {};
        return first+"|"+second;
    };
    switch (cue) {
        case Cue::Lever: return line(Secondary,"activate the lever");
        case Cue::Equip: return pair(line(Weapon,"equip a weapon"),line(Primary,"attack"));
        case Cue::Shield: return pair(line(Item,"switch to your shield"),line(Secondary,"block"));
        case Cue::Duck: case Cue::Low: return line(Crouch,"crouch");
        case Cue::Leap: return line(Jump,"jump");
        case Cue::Unlock: return line(Secondary,"use the key");
        case Cue::NextItem: return line(Item,"switch items");
        case Cue::Torch: return line(Item,"use the torch");
        case Cue::Health: return line(Potion,"drink a health potion");
        case Cue::Cannon: return line(Secondary,"use the cannon");
        case Cue::NextWeapon: return line(Weapon,"switch weapons");
        case Cue::Ladder: return line(Jump,"jump up to the ladder");
        case Cue::Switch: return line(Secondary,"use the lever");
    }
    return {};
}

// Only log transitions for known tutorial cues. No player text or bindings.
void note(Cue id,const char* mode) {
    static thread_local const char* lastMode=nullptr;
    static thread_local Cue lastCue{};
    if (mode==lastMode && lastCue==id) return;
    lastCue=id;
    lastMode=mode;
    LOGR("Enclave: tutorial cue=%u mode=%s",unsigned(id),mode);
}

uint32_t render(const X86Context& ctx,uint8_t* base) {
    const auto original=ctx.eax;
    if (!readable(ctx.esp,0x18)) return original;
    const auto item=word(base,ctx.esp+0x14);
    if (!readable(item,0x1c) || word(base,item)!=0x3c98f8 ||
        word(base,item+8)!=0x3c24bc || !original ||
        uint64_t(word(base,item+12))+2!=original) return original;
    const auto* src=match(base,original);
    if (!src) return original;
    prompts::Batch input;
    if (!prompts::keyboard(input)) {
        note(src->cue,"original");
        return original;
    }
    auto text=caption(input,src->cue);
    // 000130A0 formats into a 252-byte temporary. Keep a separate part
    // of the per-thread prompt page beyond the four CStrs and title.
    constexpr unsigned offset=512, limit=160;
    static_assert(offset+limit<=mem::kPage);
    if (text.empty() || text.size()>=limit || text.find('%')!=text.npos ||
        prompts::bank.busy || !prompts::storage(base)) {
        note(src->cue,"fallback");
        return original;
    }
    const auto target=prompts::bank.start+offset;
    std::memcpy(base+target,text.c_str(),text.size()+1);
    note(src->cue,"keyboard");
    return target;
}
} // namespace xb03d::tutorial

extern "C" __declspec(dllexport) uint32_t xb08_tutorial(X86Context& ctx,uint8_t* base) {
    return xb03d::tutorial::render(ctx,base);
}
