#pragma once
// Continues equipment.h inside xb03d::equipment. This state belongs to the game thread.
struct Pending {
    Slot slot;
    uint64_t generation=0;
    xb03::Ms sent=0;
    bool active=false;
    std::vector<Option> previous;
};
struct Receipt {
    Slot before;
    View view;
    std::string expected;
    xb03::Ms sent=0;
    bool active=false;
};
struct Warmup {
    View view;
    xb03::Ms since=0, requested=0;
    bool checked=false;
};
thread_local Pending query;
thread_local Receipt submittedSlot;
thread_local Warmup warmup;

// Get the campaign item independently of the last caption painted by the menu.
// Empty rows have an icon and no fourth field. The localized name is opaque.
bool campaignItem(uint8_t* base,const Slot& slot,std::string& item) {
    Nodes root,character;
    if (!readable(slot.client,0x16c0) || word(base,slot.client)!=ClientType ||
        word(base,slot.client+0x2ec)!=slot.registry || !children(base,slot.registry,root) ||
        !children(base,lookup(root,"CHARACTER"),character)) return false;
    const auto name=lookup(character,"NAME"), gold=lookup(character,"GOLD");
    uint32_t balance=0;
    auto gear=word(base,slot.client+0x16bc);
    if (!name || cstr(base,name+20)!=slot.character || !gold || !readable(gear,0x218) ||
        !number(cstr(base,gold+20),10,balance) || balance!=word(base,gear+0x15c)) return false;
    unsigned matches=0;
    const char* prefix=slot.group>=0x110 ? "SUBSLOT" : "ITEMSLOT";
    for (auto& [field,node]:character) {
        if (!field.starts_with(prefix)) continue;
        auto line=upper(cstr(base,node+20));
        const auto comma=line.find(',');
        uint32_t group=0;
        if (comma==line.npos || comma<3 || !line.starts_with("0X") ||
            !number(line.substr(2,comma-2),16,group) || group!=slot.group) continue;
        const auto n=std::count(line.begin(),line.end(),',');
        if (n<1 || n>3 || line.back()==',') return false;
        item=n==3 ? line.substr(line.rfind(',')+1) : "";
        if (!item.empty() && !identifier(item)) return false;
        ++matches;
    }
    return matches==1;
}

// The original equipment window polls gold, but skips its slot refresh for a
// same-character change (0006C904). +114 on the slots pane updates both levels
// in place from CHARACTER. The normal draw path then updates the focused preview.
bool reconcile(X86Context& ctx,uint8_t* base,View current,xb03::Ms now) {
    auto& order=submittedSlot;
    if (!order.active) return true;
    const auto& slot=order.before;
    if (now-order.sent>=1000 || current.owner!=order.view.owner ||
        current.page!=MenuPage::Equipment || word(base,current.owner+0x104)!=slot.client) {
        LOGR("Enclave: cycle wait ended group=%03X ms=%llu",slot.group,now-order.sent);
        order={};
        return false;
    }
    if (!current.row || selected(base,current.owner)!=current.row) return false;
    std::string actual;
    if (!campaignItem(base,slot,actual) || actual!=order.expected) return false;
    const auto panel=word(base,current.owner+0x130);
    if (!readable(panel,0x17c) || word(base,panel)!=GearSlots ||
        word(base,panel+0x148)!=current.owner || !word(base,panel+0x14c) ||
        ctx.esp<0x12000 || !readable(ctx.esp-0x2000,0x2000)) return false;
    // Always update the visible pane, even if the cursor has moved since the key.
    // Pass no old row pointer to guest code, and never resubmit a transaction.
    const auto group=slot.group;
    const bool stillOnOrder=current==order.view;
    const auto elapsed=now-order.sent;
    order={};
    X86Context local=ctx;
    local.ecx=panel;
    kernel::CallGuest(local,0x6d3b0,{});
    const auto updated=activeView(ctx,base);
    const bool same=current==updated;
    // Only claim agreement for the same live selection. The caller will discard
    // queued taps if the campaign changed but the row still contains the old ID.
    Slot visible;
    uint32_t response=0;
    const int matched=!same || !stillOnOrder ? -1 :
        int(snapshot(base,updated,visible,response) && visible.group==group && visible.item==actual);
    LOGR("Enclave: cycle applied group=%03X ms=%llu focusKept=%d rowMatch=%d",
         group,elapsed,int(same),matched);
    return same && matched!=0;
}

void requestGroup(X86Context& ctx,const Slot& slot,bool ahead) {
    auto local=ctx;
    local.ecx=slot.client;
    kernel::CallGuest(local,0xd4370,{slot.group});
    LOGR("Enclave: cycle %s group=%03X gold=%u",ahead ? "prefetch" : "request",slot.group,slot.gold);
}

void advance(X86Context& ctx,uint8_t* base) {
    using namespace xb03;
    View view;
    Action key=Count;
    uint64_t generation=0;
    const Ms now=GetTickCount64();
    const auto allowed=[](const Controls& c) {
        return !c.back.pane && c.config.cycle && c.view.page==MenuPage::Equipment && c.view.row &&
               c.menu.empty() && c.last==Device::KeyboardMouse && focused &&
               !app::panel::IsOpen() && !assigned.load() && !blocked();
    };
    bool enabled;
    {
        std::lock_guard guard(xb03::lock);
        auto& c=controls;
        view=c.view;
        enabled=allowed(c);
        if (!enabled || c.cycleView!=view || now-c.cycleAt>500) c.cancelCycle();
        key=c.cycleKey;
        generation=c.cycleGeneration;
    }
    // A dispatched order needs its display refresh even with no new input.
    const bool ready=reconcile(ctx,base,view,now);
    if (!enabled) { warmup={}; query={}; return; }
    if (warmup.view!=view) warmup={view,now};
    if (!ready) {
        if (!submittedSlot.active) {
            std::lock_guard guard(xb03::lock);
            if (controls.cycleGeneration==generation) controls.cancelCycle();
        }
        return;
    }
    if (key==Count) {
        query.active=false;
        // One speculative read per settled keyboard selection. No automatic buy,
        // no menu transition and no persistent inventory cache.
        if (warmup.checked || now-warmup.since<90) return;
        warmup.checked=true;
        Slot slot;
        uint32_t response=0;
        std::vector<Option> list;
        if (snapshot(base,view,slot,response) && !options(base,response,slot.group,list)) {
            warmup.requested=now;
            requestGroup(ctx,slot,true);
        }
        return;
    }

    auto consume=[&](bool more) {
        std::lock_guard guard(xb03::lock);
        auto& c=controls;
        if (c.cycleGeneration!=generation || c.cycleKey!=key) return false;
        bool accepted=allowed(c) && c.view==view && c.cycleView==view;
        if (accepted && more && !c.following.empty()) {
            c.cycleKey=c.following.front().first;
            c.cycleAt=c.following.front().second;
            c.following.pop_front();
            ++c.cycleGeneration;
        } else c.cancelCycle();
        query.active=false;
        return accepted;
    };
    Slot slot;
    uint32_t response=0;
    if (activeView(ctx,base)!=view || !snapshot(base,view,slot,response)) {
        consume(false); // Never choose from mixed states.
        return;
    }
    const bool first=!query.active || query.generation!=generation;
    if (first) query={slot,generation,now,true};
    if (query.slot!=slot || now-query.sent>=400) {
        LOGR("Enclave: cycle canceled group=%03X ms=%llu",slot.group,now-query.sent);
        consume(false);
        return;
    }
    std::vector<Option> list;
    if (!options(base,response,slot.group,list)) {
        query.previous.clear();
        if (first && (!warmup.requested || now-warmup.requested>=350)) {
            warmup={view,now,now,true};
            requestGroup(ctx,slot,false);
        }
        return;
    }
    warmup={view,now,0,true};
    if (list!=query.previous) { query.previous=std::move(list); return; }
    auto decision=choose(slot,list,key==DLeft || key==Left ? -1 : 1);
    if (!consume(!decision.id.empty())) return;
    if (decision.id.empty()) {
        LOGR("Enclave: cycle unchanged group=%03X rows=%u",slot.group,unsigned(list.size()));
        return;
    }
    bool sent=submit(ctx,base,slot.client,decision);
    if (sent) submittedSlot={slot,view,decision.sell ? "" : decision.id,now,true};
    else {
        std::lock_guard guard(xb03::lock);
        controls.cancelCycle();
    }
    LOGR("Enclave: cycle group=%03X rows=%u %s %s sent=%d waitMs=%llu",slot.group,unsigned(list.size()),
         decision.sell ? "sell" : "buy",decision.id.c_str(),int(sent),now-query.sent);
}
