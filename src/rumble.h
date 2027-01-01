#pragma once
// Included by console.h after the host input definitions. One output lock orders
// guest writes and explicit stops. Never hold the input lock across SDL.
namespace xb09 {
std::mutex output;
std::atomic<unsigned> running{};

bool quiet(int port) {
    if (port<0 || port>=4 || port!=xb03::assigned.load()) return false;
    std::lock_guard guard(xb03::lock);
    return !xb03::focused || app::panel::IsOpen() ||
           xb03::controls.last==xb03::Device::KeyboardMouse;
}

// GameInfo::rumble. The SDK also sends zero through here when F10 opens.
void filter(int port,uint16_t& left,uint16_t& right) {
    if (port<0 || port>=4) return;
    // Publish before checking the device. A racing handoff will either see
    // this bit and wait for send(), or already be visible to quiet().
    if (left || right) running.fetch_or(1u<<port);
    if ((left || right) && quiet(port)) {
        LOGR_FIRST(1,"Enclave: suppressed keyboard/mouse rumble");
        left=right=0;
    }
    if (!(left || right)) running.fetch_and(~(1u<<port));
}

// The guest still owns effect timing, the vibration option and completion.
void send(int port,uint16_t left,uint16_t right) {
    std::lock_guard guard(output);
    input::Rumble(port,left,right);
}

void stopIfNeeded() {
    const int port=xb03::assigned.load();
    if (port<0 || port>=4 || !(running.load() & (1u<<port)) || !quiet(port)) return;
    std::lock_guard guard(output);
    if ((running.load() & (1u<<port)) && quiet(port)) {
        input::Rumble(port,0,0);
        LOGR_FIRST(4,"Enclave: rumble stopped on port %d",port+1);
    }
}
} // namespace xb09
