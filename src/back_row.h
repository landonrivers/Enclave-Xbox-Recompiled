#pragma once
// The guest owns all equipment, description, inventory and focus objects.
// Only the Back selection survives a frame. Guest addresses stay on the game thread.
namespace xb03d {
namespace {
namespace backRow {
using Selection=xb03::MenuInput::BackRow;
using xb03::controls;
constexpr uint32_t Button=0x3c8744, Str=0x3c24bc, Frame=0x3c71f4;
constexpr uint32_t Draw=0x70430, Highlight=0x70950, Focus=0x3de60;
constexpr uint32_t Step=25;
thread_local bool drawing=false;

bool enabledLocked() {
    return xb03::focused && !xb03::assigned.load() && !blocked() && !app::panel::IsOpen() &&
           controls.last==xb03::Device::KeyboardMouse && controls.config.prompts;
}

// A normal item list belongs to the right pane. Only mode 1 of the left
// pane contains nested slots. The root, roster and Done have other actions.
Selection inspect(uint8_t* base,View view) {
    const bool choices=view.page==MenuPage::Choices;
    if (!choices && view.page!=MenuPage::Equipment) return {};
    const auto gear=choices ? word(base,view.owner+0x148) : view.owner;
    if (!readable(gear,0x218) || word(base,gear)!=GearType || base[gear+0x16d] ||
        word(base,gear+0x11c) || word(base,gear+0x1c8)!=3) return {};
    const auto pane=word(base,gear+(choices ? 0x134 : 0x130));
    const auto hidden=word(base,gear+(choices ? 0x130 : 0x134));
    if (!readable(pane,0x180) || !readable(hidden,0x4c) ||
        word(base,pane)!=(choices ? GearChoices : GearSlots) ||
        word(base,hidden)!=(choices ? GearSlots : GearChoices) || !(base[hidden+0x48]&8) ||
        (base[pane+0x48]&9)!=1 || word(base,pane+0x148)!=gear ||
        (choices ? pane!=view.owner : word(base,pane+0x174)!=1)) return {};
    uint32_t count,rows;
    if (!equipment::vectorAt(base,word(base,pane+0x170),0x3c8728,count,rows) ||
        count>9 || (choices && (word(base,pane+0x174)!=0 || word(base,pane+0x17c)!=count))) return {};
    Selection list{pane,word(base,pane+0x14c),word(base,rows),word(base,rows+4*(count-1)),0,
                   word(base,pane+0x178)};
    if (word(base,list.frame)!=Frame || list.first!=word(base,pane+0x15c) ||
        list.last!=word(base,pane+0x160)) return {};
    for (unsigned i=0;i<count;++i) {
        const auto row=word(base,rows+4*i);
        if (!readable(row,0x1ec) || word(base,row)!=Button || word(base,row+0x10)!=list.frame ||
            word(base,row+0x174)!=gear || word(base,row+0x178)!=pane || base[row+0x1d6] ||
            (base[row+0x48]&8) || !(base[row+0x44]&4) ||
            (!choices && word(base,row+0x1d8)!=i+1)) return {};
        if (base[row+0x48]&1) {
            if (list.focus) return {};
            list.focus=row;
        }
    }
    const auto row=list.last;
    // Complete one-page menus only. Preserve the gold band and fall back
    // to native navigation while a list is being rebuilt or scrolled.
    if (!list.focus || word(base,row+0x78)>320-2*Step ||
        word(base,row+0x78)!=word(base,list.first+0x78)+(count-1)*Step ||
        word(base,row+0x80)!=word(base,row+0x78)+Step ||
        word(base,row+0x7c)!=word(base,row+0x74)+word(base,pane+0x108) ||
        word(base,row+0x74)>320 || word(base,row+0x7c)>620 ||
        cstr(base,row+0xac)!="\xa7LMENU_BACK") return {};
    for (auto field:{0xac,0x1a0,0x1a8,0x1bc,0x1c4,0x1cc})
        if (word(base,row+field)!=Str) return {};
    return list;
}

void syncLocked(uint8_t* base) {
    if (controls.back.pane && (!enabledLocked() || controls.back!=inspect(base,controls.view)))
        controls.clearBack();
}

// The native P3 button translates E0/E1 to vertical movement. Intercept
// just the two ends, after its focus and key-up guards. Retain key repeat.
enum Route : unsigned { Native, Handled, Cancel };
unsigned key(X86Context& ctx,uint8_t* base) {
    const auto code=word(base,ctx.esp+0x14)&0xff;
    uint32_t target=0;
    {
        std::lock_guard guard(xb03::lock);
        if (!enabledLocked()) return Native;
        const auto list=inspect(base,controls.view);
        if (!list.pane || list.focus!=ctx.esi) return Native;
        if (!controls.back.pane) {
            if (!((code==0xe1 && list.focus==list.last) ||
                  (code==0xe0 && list.focus==list.first))) return Native;
            controls.cancelCycle();
            controls.back=list;
            LOGR("Enclave: Back selected in %s",controls.view.page==MenuPage::Choices ?
                 "item choices" : "nested slots");
            return Handled;
        }
        if (controls.back!=list) {
            controls.clearBack();
            return Handled;
        }
        if (code==0xe4 || code==0xe8 || code==0xe5 || code==0xe9) {
            controls.clearBack();
            return Cancel;
        }
        if (code!=0xe0 && code!=0xe1) return Handled;
        target=code==0xe0 ? list.last : list.first;
        controls.clearBack();
    }
    // Same set-focus method as 6CC10/6CC30. Never hold the input lock
    // across a callback, or activate a button to move between endpoints.
    if (target!=ctx.esi) {
        auto ui=ctx;
        ui.ecx=target;
        kernel::CallGuest(ui,Focus,{});
    }
    return Handled;
}

bool parked(uint8_t* base,uint32_t row) {
    if (drawing) return false;
    std::lock_guard guard(xb03::lock);
    if (!controls.back.pane || controls.back.focus!=row) return false;
    syncLocked(base);
    return controls.back.pane!=0;
}

// Draw an extra native button without ever linking it to a guest object
// tree. The last button already holds the localized Back string at +AC.
// Copy its clip and advance the origin, top and bottom by one row. Keep
// the local extent, renderer, font lookup and translations unchanged.
bool paint(X86Context& ctx,uint8_t* base) {
    if (drawing) return true;
    const auto row=ctx.ecx;
    if (!readable(row,0x1ec) || word(base,row)!=Button) return false;
    const auto pane=word(base,row+0x178);
    if (!readable(pane,0x164) || word(base,pane+0x160)!=row) return parked(base,row);
    bool selected;
    {
        std::lock_guard guard(xb03::lock);
        if (!enabledLocked()) return false;
        const auto list=inspect(base,controls.view);
        if (list.last!=row) return false;
        selected=controls.back==list;
    }
    constexpr uint32_t scratchSize=0x200;
    if (ctx.esp<scratchSize+0x400 || !readable(ctx.esp-scratchSize-0x400,scratchSize+0x430))
        return false;
    uint32_t args[11];
    std::memcpy(args,base+ctx.esp+4,sizeof(args));
    if (!args[0]) return false;
    for (unsigned i:{2,4,6}) args[i]+=Step;
    auto ui=ctx;
    const auto scratch=ctx.esp-scratchSize;
    std::array<uint8_t,scratchSize> saved;
    std::memcpy(saved.data(),base+scratch,saved.size());
    std::memcpy(base+scratch,base+row,0x1ec);
    const auto write=[&](uint32_t offset,uint32_t value) {
        std::memcpy(base+scratch+offset,&value,4);
    };
    for (unsigned i:{0x58,0x60,0x78,0x80}) write(i,word(base,row+i)+Step);
    for (unsigned i:{0x1a0,0x1bc,0x1c4,0x1cc}) write(i+4,0);
    write(0x1ac,word(base,row+0xb0));
    write(0x1dc,word(base,row+0x1dc)+1);
    base[scratch+0x1b8]=0;
    base[scratch+0x48]=(base[row+0x48]&~0x21) | unsigned(selected);
    // Both label and price advance the equipment menu's shared sine phase.
    // Restore it so that adding Back does not speed up the original labels.
    const auto clock=word(base,row+0x174)+0x200;
    const auto phase=word(base,clock);
    drawing=true;
    ui.ecx=ui.esp=scratch;
    kernel::CallGuest(ui,Draw,args,11);
    if (selected) {
        ui=ctx;
        ui.ecx=ui.esp=scratch;
        write(0x194,phase);
        kernel::CallGuest(ui,Highlight,args,11);
    }
    drawing=false;
    std::memcpy(base+clock,&phase,4);
    std::memcpy(base+scratch,saved.data(),saved.size());
    return selected;
}
} // backRow
} // anonymous
} // xb03d

extern "C" __declspec(dllexport) unsigned xb10e_back(X86Context& ctx,uint8_t* base,bool glow) {
    if (glow) return xb03d::backRow::parked(base,ctx.ecx);
    return xb03d::backRow::key(ctx,base);
}
