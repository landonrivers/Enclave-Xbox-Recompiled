#pragma once
namespace xb03d {
namespace nameFx {
void edited(uint8_t*,uint32_t,uint32_t,unsigned,size_t);
void viewport(uint32_t);
}
namespace {
using xb03::MenuPage;
using xb03::View;
using MenuPress = xb03::MenuInput::Press;
constexpr uint32_t NameKeyType = 0x3c695c, GearType = 0x3c8614;
constexpr uint32_t GearSlots = 0x3c898c, GearChoices = 0x3c8aac;

bool readyGrid(uint8_t* base, uint32_t w) {
    if (!readable(w,0x1a8) || word(base,w)!=NewGameType || word(base,w+0x150)!=3 ||
        !base[w+0x104] || !base[w+0x110]) return false;
    const uint32_t dialog = word(base,w+0x1a0);
    return !dialog || (readable(dialog,0x11a) && !base[dialog+0x119]);
}

namespace equipment { uint32_t selected(uint8_t*,uint32_t,bool roster=false); }
View activeView(X86Context& ctx,uint8_t* base,bool* playing=nullptr) {
    if (playing) *playing=false;
    if (word(base,ctx.ecx+0x54)!=2) return {};
    const auto router=word(base,ctx.esi+0x678);
    if (!readable(router,0x12c) || word(base,router)!=RouterType) return {};
    const auto front=word(base,router+0x128);
    if (front && (!readable(front,12) || word(base,front)!=FrontType)) return {};
    const auto w=front ? word(base,front+8) : 0;
    if (w) {
        if (const auto pair=decisions::focusedPair(base,w); pair.paired()) return pair;
        switch (word(base,w)) {
            case 0: case 0x3c60e4: return {}; // intro
            case 0x3c5fb4: return {MenuPage::Title,w};
            case 0x3c6724: return {MenuPage::Main,w};
            case NewGameType:
                if (readyGrid(base,w)) return {MenuPage::Grid,w};
                if (campaignWindow(base,w)) return {MenuPage::Campaign,w};
                return {MenuPage::Menu,w};
            default: return {MenuPage::Menu,w};
        }
    }
    if (!hasPlayer(base,router)) return {};
    const auto slots=word(base,word(base,router+0x124)+0x18);
    const auto player=word(base,slots);
    if (!readable(player,0x16c0)) return {};
    const auto menu=word(base,player+0x1638);
    if (playing) *playing=menu==0;
    if (menu!=1) return {};
    const auto gear=word(base,player+0x16bc);
    if (const auto pair=decisions::focusedPair(base,gear); pair.paired()) return pair;
    if (!readable(gear,0x218) || word(base,gear)!=GearType) return {};
    const auto left=word(base,gear+0x130), right=word(base,gear+0x134);
    // 00071895 / 000718BC skip each pane when its hidden bit is set.
    if (readable(left,0x4c) && readable(right,0x4c) && word(base,left)==GearSlots &&
        word(base,right)==GearChoices && (word(base,left+0x48)&8) &&
        !(word(base,right+0x48)&8) && !base[gear+0x16d]) return {MenuPage::Choices,right};
    if (auto roster=equipment::selected(base,gear,true)) return {MenuPage::Roster,gear,roster};
    return {MenuPage::Equipment,gear,equipment::selected(base,gear)};
}

namespace backRow { void syncLocked(uint8_t*); }
void refreshView(X86Context& ctx,uint8_t* base) {
    bool playing=false;
    auto view=activeView(ctx,base,&playing);
    std::lock_guard guard(xb03::lock);
    xb03::missionView=playing && !blocked();
    xb03::updateLookLocked();
    auto& c=xb03::controls;
    if (view.paired() && (!c.config.prompts || c.config.showKeys)) view={MenuPage::Menu,view.owner};
    if (view!=c.view) {
        if (view.paired() || c.view.paired()) {
            // Discard queued Enter and emulated pad edges (e.g. a gameplay Q
            // that would become A). Keep the actual controller and its state.
            c.clear();
            if (view.paired()) LOGR("Enclave: keyboard choice %s, default right",
                view.page==MenuPage::Confirm ? "Yes / No" : "Replay / advance");
        }
        if (view.page==MenuPage::Grid || view.page==MenuPage::Choices || view.page==MenuPage::Equipment)
            LOGR("Enclave: %s",view.page==MenuPage::Grid ? "name typing ready" :
                 view.page==MenuPage::Choices ? "equipment choices ready" : "equipment slots ready");
        c.darkLetters=0;
        c.lights={};
        c.view=view;
        c.typing=false;
    }
    if (c.last==xb03::Device::Controller) c.typing=false;
    backRow::syncLocked(base);
}

bool textMessage(UINT msg,WPARAM wp,LPARAM lp) {
    if (msg!=WM_KEYDOWN && msg!=WM_CHAR) return false;
    std::lock_guard guard(xb03::lock);
    auto& c=xb03::controls;
    if (!xb03::focused || xb03::assigned.load()!=0) return false;
    const bool repeat=(lp&(1LL<<30))!=0;
    if (msg==WM_KEYDOWN && campaignKey(wp,repeat)) return true;
    if (!c.gridInput(msg,wp,repeat))
        return false;
    c.last=xb03::Device::KeyboardMouse;
    return true;
}

// Look up the original direct child by TPKC and TPK. Never assume XRG row order.
uint32_t gridButton(uint8_t* base,uint32_t w,unsigned symbol) {
    const unsigned kind = symbol==VK_RETURN ? 5 : symbol==127 ? 4 :
                          symbol==VK_BACK ? 3 : symbol==' ' ? 2 : 1;
    const auto list=word(base,w+12);
    if (!readable(list,0x1c)) return 0;
    const auto count=word(base,list+4), slots=word(base,list+0x18);
    if (!count || count>96 || !readable(slots,4*count)) return 0;
    for (uint32_t i=0;i<count;++i) {
        const auto k=word(base,slots+4*i);
        if (!readable(k,0x184) || word(base,k)!=NameKeyType || word(base,k+0x10)!=w ||
            word(base,k+0x180)!=kind || (word(base,k+0x44)&0x40)) continue;
        if (kind==1) {
            auto text=cstr(base,k+0x170);
            if (text.size()!=1 || uint8_t(text[0])!=symbol) continue;
        }
        return k;
    }
    return 0;
}

bool clickNameKey(X86Context& ctx,uint8_t* base,uint32_t w,unsigned symbol) {
    // Recheck after Clear since a callback may change the current window.
    if (activeView(ctx,base)!=View{MenuPage::Grid,w}) return false;
    const auto key=gridButton(base,w,symbol);
    if (!key || ctx.esp<0x12000 || !readable(ctx.esp-0x2000,0x2000)) return false;
    // Same 64-byte P3 message as 00042A31. The ordinary GUI_OK path at
    // 0003E4AA calls button slot F0. The game owns the string and validates Done.
    uint32_t message[16]{3,0x458dc0,0xe4}, prior[16];
    X86Context local=ctx;
    local.ecx=key;
    local.esp-=sizeof(message);
    auto* scratch=base+local.esp;
    std::memcpy(prior,scratch,sizeof(prior));
    std::memcpy(scratch,message,sizeof(message));
    const auto length=cstr(base,w+0x138).size();
    kernel::CallGuest(local,0x5f7e0,{local.esp});
    std::memcpy(scratch,prior,sizeof(prior));
    if (activeView(ctx,base)==View{MenuPage::Grid,w})
        nameFx::edited(base,w,key,symbol,length);
    return true;
}

bool defaultName(const std::string& name) {
    // This revision generates a localized "Game" plus an optional decimal suffix.
    return name.starts_with("Game") && name.find_first_not_of(" 0123456789",4)==name.npos;
}

void editName(X86Context& ctx,uint8_t* base,const MenuPress& press) {
    const auto w=press.target.owner;
    const auto ch=press.symbol;
    if (press.target.page!=MenuPage::Grid || activeView(ctx,base)!=press.target) return;
    if (ch>=32 && ch<127 && defaultName(cstr(base,w+0x138))) {
        // Resolve the replacement before clearing the generated label.
        if (!gridButton(base,w,ch) || !clickNameKey(ctx,base,w,127)) {
            LOGR("Enclave: name grid unavailable, use the original arrows");
            return;
        }
    }
    if (!clickNameKey(ctx,base,w,ch)) {
        LOGR("Enclave: name key unavailable, use the original arrows");
    } else if (ch==VK_RETURN) {
        LOGR("Enclave: name Done returned");
    } else {
        LOGR_FIRST(1,"Enclave: name edit returned");
    }
}

struct Hint { std::string key, label; };
std::vector<Hint> keyHints() {
    using namespace xb03;
    Config cfg;
    MenuPage page;
    bool typing;
    {
        std::lock_guard guard(xb03::lock);
        const auto& c=controls;
        if (blocked() || app::panel::IsOpen() || !focused || assigned.load()!=0 ||
            !c.config.hints || c.last!=Device::KeyboardMouse || c.view.page==MenuPage::None) return {};
        cfg=c.config;
        page=c.view.page;
        typing=c.typing || (cfg.prompts && !cfg.showKeys);
    }
    const auto key=[&](Action a) {return xb03::name(cfg.keys[a]);};
    const auto pair=[&](Action a,Action b) {return key(a)+" / "+key(b);};
    Hint ok{key(Accept),"Confirm"}, back{key(Pause),"Back"};
    switch (page) {
        case MenuPage::Title: return {{key(Start),"Start"}};
        case MenuPage::Main: return {ok,{"F10","Settings"}};
        case MenuPage::Grid: return {{"A-Z  0-9","Type"},{key(Cancel),"Erase"},{"Del","Clear"},
                                 {key(Accept),typing ? "Done" : "Select"},back};
        case MenuPage::Confirm:
        case MenuPage::Results:
        case MenuPage::Campaign: return {{pair(DLeft,DRight),"Choose"},ok,back};
        case MenuPage::Equipment: return {{pair(Up,Down),"Move"},ok,back};
        case MenuPage::Roster:
        case MenuPage::Choices: return {{pair(DLeft,DRight),"Browse"},ok,back};
        case MenuPage::Menu: return {ok,back};
        default: return {};
    }
}

// Keyboard-only guide in the bottom margin. The original controller art is untouched.
void drawHints() {
    const auto hints=keyHints();
    if (hints.empty()) return;
    auto size=ImGui::GetIO().DisplaySize;
    if (size.x<260 || size.y<160) return;
    auto* font=ImGui::GetFont();
    const auto width=[&](const std::string& s) {
        return font->CalcTextSizeA(16.f,10000.f,0.f,s.c_str()).x;
    };
    float total=12;
    for (const auto& h:hints) total+=width(h.key)+width(h.label)+38;
    const float scale=std::min(std::clamp(size.y/900.f,0.81f,1.4f),(size.x-20)/total);
    if (scale<0.55f) return;
    auto* dl=ImGui::GetForegroundDrawList();
    float x=std::floor((size.x-total*scale)/2), y=std::floor(size.y-42*scale);
    const auto p=[&](float dx,float dy){return ImVec2(x+dx*scale,y+dy*scale);};
    dl->AddRectFilled(p(0,0),p(total,34),IM_COL32(20,17,14,223),4*scale);
    dl->AddLine(p(5,0),p(total-5,0),IM_COL32(172,139,86,215),scale);
    x+=12*scale;
    for (const auto& h:hints) {
        const float w=width(h.key)+12;
        dl->AddRectFilled(p(0,6),p(w,28),IM_COL32(77,62,43,255),3*scale);
        dl->AddRect(p(0,6),p(w,28),IM_COL32(161,133,86,220),3*scale);
        dl->AddText(font,16*scale,p(6,9),IM_COL32(255,226,166,255),h.key.c_str());
        dl->AddText(font,16*scale,p(w+7,9),IM_COL32(239,235,221,255),h.label.c_str());
        x+=(w+width(h.label)+26)*scale;
    }
}
} // namespace
} // namespace xb03d
