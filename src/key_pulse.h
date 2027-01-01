#pragma once
// Select one extra *paint* at the original focus test. Nothing writes the
// focus bit, changes the current child, or sends a direction/confirm action.
namespace xb03d::nameFx {
bool litKey(uint8_t* base,uint32_t key) {
    if (!readable(key,0x184) || word(base,key)!=NameKeyType ||
        word(base,key+0x180)!=1 || (word(base,key+0x44)&0xc0)) return false;
    const auto w=word(base,key+0x10);
    const auto x=word(base,key+0x54),y=word(base,key+0x58);
    {
        std::lock_guard guard(xb03::lock);
        const auto& last=controls.lights.spots[0];
        if (!last.left || x!=last.left || y!=last.top || !enabledLocked(w)) return false;
    }
    return readyGrid(base,w) && word(base,key+0x5c)==x+30 && word(base,key+0x60)==y+30;
}

// The selected controller button still reaches this callback. Suppress
// its glow in keyboard mode unless it's also the last accepted character.
// Let the stock renderer handle its own texture, sine, blend and timing.
bool skipRing(uint8_t* base,uint32_t key) {
    if (!nameField::hideOption(base,key,true)) return false;
    if (!litKey(base,key)) return true;
    LOGR_FIRST(1,"Enclave: native keyboard ring paint selected");
    return false;
}
} // namespace xb03d::nameFx
