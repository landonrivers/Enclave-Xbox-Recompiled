#pragma once
// Included in the host dispatch unit and a synthetic fixture. All addresses are specific to Xbox.
#include <bit>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace xb03 {
constexpr uint32_t LookTick = 0xd3a30, Look = 0xd3d90, Press = 0xd3f50, Release = 0xd3fb0, Command = 0xb9820;
constexpr uint32_t ClientTable = 0x3cbe5c;
void profile(bool second);
void consume(float& x, float& y, uint32_t* command);

// This registry query chooses Config_Xbox_1.mpp or Config_Xbox_2.mpp. Observe its actual result.
inline bool profileQuery(const X86Context& ctx, uint8_t* base) {
    return ctx.ecx == ctx.eax && ctx.esp >= 0x10000 && ctx.esp <= 0xfffffff0 &&
           X86_MEM32(ctx.esp) == 0x2b270 && X86_MEM32(ctx.esp + 4) == 0x42db90;
}

// Run on the game's existing client callbacks, never the window thread or device poller.
// The direct look handler takes two floats in a thiscall and scales them by MOUSESPEED and +/-65536.
// The normal stick integrator is still called and sees its original arguments.
inline void beforeInput(X86Context& ctx, uint8_t* base, uint32_t fn) {
    if (fn != LookTick && fn != Press && fn != Release && fn != Command) return;
    if (X86_MEM32(ctx.ecx) != ClientTable) return;
    uint32_t argument = fn == Command ? X86_MEM32(ctx.esp + 4) : 0;
    float x = 0, y = 0;
    consume(x, y, fn == Command ? &argument : nullptr);
    if (fn == Command) X86_MEM32(ctx.esp + 4) = argument;
    if (!x && !y) return;

    // Decouple the mouse from the Xbox sensitivity and invert options. 100% uses the supplied
    // user.cfg's 0.000500 per count. Split very fast sweeps before the signed 16-bit conversion.
    float sx = X86_MEMF32(ctx.ecx + 0x8e8), sy = X86_MEMF32(ctx.ecx + 0x8ec);
    auto axis = [](float delta, float scale) {
        if (!std::isfinite(scale) || std::abs(scale) < 1e-9f) return 0.0f;
        return std::clamp(delta * 0.0005f, -2.0f, 2.0f) / scale;
    };
    int parts = std::clamp(int(std::ceil(std::max(std::abs(x), std::abs(y)) / 750.f)), 1, 6);
    float dx = axis(x, sx) / parts, dy = axis(y, sy) / parts;
    if (!dx && !dy) return;
    // The SDK callback keeps ECX (this), builds the guest stack and restores the caller's registers.
    // Use a copy to preserve scratch flags, FP state and the original indirect-call marker as well.
    X86Context local = ctx;
    for (int i = 0; i < parts; i++)
        kernel::CallGuest(local, Look, {std::bit_cast<uint32_t>(dx), std::bit_cast<uint32_t>(dy)});
}
} // namespace xb03
