#pragma once
// Executed at the Xbox input hook on the game thread. Only the input ticket crosses threads.
namespace xb03d {
namespace {
namespace equipment {
struct Slot {
    uint32_t client=0, registry=0, row=0, group=0, gold=0;
    std::string character, item;
    bool operator==(const Slot&) const = default;
};
struct Option {
    std::string id;
    unsigned price;
    bool operator==(const Option&) const = default;
};
struct Decision { std::string id; bool sell=false; };

std::string upper(std::string text) {
    for (auto& ch:text) if (ch>='a' && ch<='z') ch-=32;
    return text;
}
bool identifier(const std::string& text) {
    return !text.empty() && text.size()<=30 && text.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==text.npos;
}
bool number(std::string_view text,unsigned radix,uint32_t& result) {
    if (text.empty() || text.size()>6) return false;
    result=0;
    for (auto c:text) {
        unsigned digit=c>='0' && c<='9' ? c-'0' : c>='A' && c<='F' ? c-'A'+10 : 16;
        if (digit>=radix) return false;
        result=result*radix+digit;
    }
    return true;
}
// Both pane rows and registry nodes store a counted vector of pointers.
bool vectorAt(uint8_t* base,uint32_t list,uint32_t type,uint32_t& size,uint32_t& data) {
    if (!readable(list,28) || word(base,list)!=type || word(base,list+16)!=4) return false;
    size=word(base,list+4);
    data=word(base,list+24);
    return size && size<=96 && size<=word(base,list+8) && readable(data,4*size);
}
uint32_t selected(uint8_t* base,uint32_t gear,bool roster) {
    if (!readable(gear,0x218) || word(base,gear)!=GearType || base[gear+0x16d] ||
        word(base,gear+0x11c) || word(base,gear+0x1c8)!=3) return 0;
    const auto panel=word(base,gear+0x130), other=word(base,gear+0x134);
    if (!readable(panel,0x17c) || !readable(other,0x4c) ||
        word(base,panel)!=GearSlots || word(base,other)!=GearChoices ||
        word(base,panel+0x148)!=gear || (word(base,panel+0x48)&9)!=1 ||
        !(word(base,other+0x48)&8) || (roster ? word(base,panel+0x174)!=2 : word(base,panel+0x174)>1)) return 0;
    uint32_t size,data,target=0;
    if (!vectorAt(base,word(base,panel+0x170),0x3c8728,size,data) || (roster && size<2)) return 0;
    for (uint32_t i=0;i<size;++i) {
        auto row=word(base,data+4*i);
        if (!readable(row,0x1e4) || word(base,row)!=0x3c8744 ||
            word(base,row+0x174)!=gear || word(base,row+0x178)!=panel) return 0;
        if (!(word(base,row+0x48)&1)) continue;
        if (target || (word(base,row+0x48)&8) || base[row+0x1d6] ||
            word(base,row+0x1d8)!=i+1) return 0;
        target=row;
    }
    return target;
}

using Nodes=std::vector<std::pair<std::string,uint32_t>>;
bool children(uint8_t* base,uint32_t node,Nodes& out) {
    uint32_t n,data;
    if (!readable(node,0x34) || word(base,node)!=0x3d9d9c ||
        !vectorAt(base,word(base,node+0x30),0x3c9694,n,data)) return false;
    for (uint32_t i=0;i<n;++i) {
        const auto child=word(base,data+4*i);
        if (!readable(child,0x34) || word(base,child)!=0x3d9d9c) return false;
        out.emplace_back(cstr(base,child+12),child);
    }
    return true;
}
uint32_t lookup(const Nodes& nodes,const std::string& key) {
    uint32_t found=0;
    for (auto& [name,addr]:nodes) if (name==key) {
        if (found) return 0;
        found=addr;
    }
    return found;
}
bool snapshot(uint8_t* base,View view,Slot& slot,uint32_t& response) {
    if (view.page!=MenuPage::Equipment || !view.row || selected(base,view.owner)!=view.row) return false;
    const auto gear=view.owner, row=view.row, panel=word(base,gear+0x130);
    // +1e1 opens a family. Only its individual subslots may cycle.
    if (base[row+0x1e1]) return false;
    auto key=upper(cstr(base,row+0x198));
    if (!key.starts_with("0X") || !number(key.substr(2),16,slot.group)) return false;
    const auto group=slot.group;
    const bool child=word(base,panel+0x174)==1;
    if (child) {
        auto parent=word(base,panel+0x178);
        if (!((parent==0x8120 && group>=0x120 && group<=0x124) ||
              (parent==0x8110 && group>=0x110 && group<=0x112))) return false;
    } else if (group!=0 && group!=9 && group!=0x10 && group!=0x11 && group!=0x20 && group!=0x21)
        return false;
    slot.row=row;
    slot.client=word(base,gear+0x104);
    if (!readable(slot.client,0x16c0) || word(base,slot.client)!=ClientType ||
        word(base,slot.client+0x16bc)!=gear || word(base,slot.client+0x1638)!=1) return false;
    slot.registry=word(base,slot.client+0x2ec);
    Nodes root,character;
    if (!children(base,slot.registry,root) || !children(base,lookup(root,"CHARACTER"),character)) return false;
    response=lookup(root,"CURRENT_ITEMGROUP");
    const auto gold=lookup(character,"GOLD"), name=lookup(character,"NAME");
    if (!gold || !name || !number(cstr(base,gold+20),10,slot.gold) ||
        slot.gold!=word(base,gear+0x15c) || slot.gold>word(base,gear+0x160)) return false;
    slot.character=cstr(base,name+20);
    slot.item=upper(cstr(base,row+0x1b0));
    if (slot.character.empty() || (slot.item.empty()!=bool(base[row+0x1d5])) ||
        (!slot.item.empty() && !identifier(slot.item))) return false;
    // The arrow subslot index in CHARACTER includes bolts, unlike the visible rows.
    // Match its group and current item instead of indexing by the cursor.
    unsigned matches=0;
    for (auto& [field,node]:character) if (field.starts_with(child ? "SUBSLOT" : "ITEMSLOT")) {
        auto line=upper(cstr(base,node+20));
        if (!line.starts_with(key+",")) continue;
        if (!slot.item.empty() ? !line.ends_with(","+slot.item) : std::count(line.begin(),line.end(),',')>2)
            return false;
        ++matches;
    }
    return matches==1;
}

// Read the same CURRENT_ITEMGROUP response as the Xbox choices pane. Check both
// the group and the low word of its campaign cache tag before accepting any row.
bool options(uint8_t* base,uint32_t response,uint32_t group,std::vector<Option>& out) {
    Nodes nodes;
    if (!response || word(base,response+28)!=group || !children(base,response,nodes)) return false;
    auto crc=lookup(nodes,"CRC");
    if (!crc || (word(base,crc+28)&0xffff)!=group || nodes.size()<2) return false;
    for (size_t i=0;i+1<nodes.size();++i) {
        auto child=lookup(nodes,"ITEM"+std::to_string(i));
        if (!child) return false;
        auto line=cstr(base,child+20);
        auto first=line.find(','), last=line.rfind(',');
        Option opt{upper(line.substr(0,first)),0};
        if (first==line.npos || last<=first || !identifier(opt.id) ||
            !number(line.substr(last+1),10,opt.price)) return false;
        for (auto& old:out) if (old.id==opt.id) return false;
        out.push_back(opt);
    }
    return true;
}

Decision choose(const Slot& s,const std::vector<Option>& list,int step) {
    if (list.empty() || (step!=1 && step!=-1)) return {};
    int i=step>0 ? -1 : int(list.size());
    auto budget=s.gold;
    if (!s.item.empty()) {
        auto here=std::find_if(list.begin(),list.end(),[&](const Option& o){return o.id==s.item;});
        if (here==list.end()) return {};
        budget+=here->price;
        i=int(here-list.begin());
    }
    for (i+=step;i>=0 && i<int(list.size());i+=step) {
        if (list[i].price<=budget) return {list[i].id,false};
    }
    return s.item.empty() ? Decision{} : Decision{s.item,true};
}

// Xbox client methods bound to equip_buy and equip_sell. Construct a native
// CStr on temporary guest stack space, release it and restore the caller's bytes.
bool submit(X86Context& ctx,uint8_t* base,uint32_t client,const Decision& d) {
    if (!identifier(d.id) || ctx.esp<0x12000 || !readable(ctx.esp-0x2000,0x2000)) return false;
    uint8_t prior[64];
    const auto obj=ctx.esp-uint32_t(sizeof(prior));
    std::memcpy(prior,base+obj,sizeof(prior));
    const auto call=[&](uint32_t self,uint32_t fn,std::initializer_list<uint32_t> args) {
        auto local=ctx;
        local.esp=obj;
        local.ecx=self;
        kernel::CallGuest(local,fn,args);
    };
    call(obj,0x24680,{});
    bool ok=word(base,obj)==0x3c24bc && !word(base,obj+4);
    if (ok) {
        std::memcpy(base+obj+8,d.id.c_str(),d.id.size()+1);
        call(obj,0x20740,{obj+8});
        ok=cstr(base,obj)==d.id;
        if (ok) call(client,d.sell ? 0xd20f0 : 0xd20c0,{obj});
        call(obj,0x24980,{});
    }
    std::memcpy(base+obj,prior,sizeof(prior));
    return ok;
}

#include "equipment_requests.h"
} // namespace equipment
} // namespace
} // namespace xb03d
