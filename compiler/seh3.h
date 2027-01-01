// Offline analysis for the x86 MSVC SEH3 layout used here. No guest code runs.
#pragma once
#include "analysis.h"
#include <algorithm>
#include <initializer_list>

namespace seh3 {
// Require file-backed, decoded instruction boundaries at both ends of each pattern.
inline bool match(const Analysis& a, uint32_t start, std::initializer_list<uint8_t> bytes) {
    auto section = a.img.SectionAt(start);
    auto off = a.img.Offset(start);
    if (!section || off < 0 || uint64_t(off) + bytes.size() > a.img.file.size() ||
        uint64_t(start) + bytes.size() > uint64_t(section->va) + section->rsize ||
        !std::equal(bytes.begin(), bytes.end(), a.img.file.begin() + off)) return false;
    size_t used = 0;
    while (used < bytes.size()) {
        auto insn = a.InsnAt(start + uint32_t(used));
        if (!insn || !insn->len || insn->flow == Flow::Invalid) return false;
        used += insn->len;
    }
    return used == bytes.size();
}

inline bool push32(const Analysis& a, uint32_t va, uint32_t& value) {
    auto i = a.InsnAt(va);
    auto off = a.img.Offset(va);
    return i && i->len == 5 && i->flow == Flow::Normal && off >= 0 &&
           size_t(off) < a.img.file.size() && a.img.file[size_t(off)] == 0x68 && a.img.Read32(va + 1, value);
}

// A function can follow bytes which the gap pass mistook for ordinary instructions.
// Prefer a confirmed exception-chain registration over the preceding-byte heuristic.
// Require a decoded, intact frame setup. Never turn arbitrary immediates into code.
inline bool registration(const Analysis& a, uint32_t f, uint32_t& handler) {
    return push32(a, f, handler) && a.IsCode(handler) &&
           match(a, handler, {0x55, 0x8b, 0xec}) &&                // framed handler
           match(a, f + 5, {0x64, 0xa1, 0, 0, 0, 0, 0x50}) &&     // push the old fs:[0]
           match(a, f + 20, {0x8d, 0x6c, 0x24, 0x10}) &&          // establish ebp
           match(a, f + 32, {0x89, 0x65, 0xe8}) &&                // save esp at [ebp-24]
           match(a, f + 49, {0x8d, 0x45, 0xf0, 0x64, 0xa3, 0, 0, 0, 0, 0xc3});
}

inline void discover(Analysis& a) {
    std::map<uint32_t, uint32_t> transfers;
    for (auto f : a.functions) {
        uint32_t handler;
        if (!registration(a, f, handler)) continue;
        a.functions.insert(handler);
        // Only the accepted-filter branch transfers to a new frame. Ordinary
        // filter and finally callbacks must still return through the caller.
        for (auto va : a.Body(handler)) {
            if (a.InsnAt(va)->flow != Flow::CallIndirect || va < 6 ||
                !match(a, va - 6, {0x8b,0x04,0x8f, 0x89,0x43,0x0c, 0xff,0x54,0x8f,0x08})) continue;
            transfers[f] = va;
        }
    }
    if (transfers.empty()) return;
    for (auto owner : a.functions) {
        auto size = a.InsnAt(owner);
        if (!size || (size->len != 2 && size->len != 5)) continue;
        auto off = a.img.Offset(owner);
        if (off < 0 || size_t(off) >= a.img.file.size() ||
            a.img.file[size_t(off)] != (size->len == 2 ? 0x6a : 0x68)) continue;
        uint32_t table;
        if (!push32(a, owner + size->len, table) || a.IsCode(table) || (table & 3)) continue;
        auto call = a.InsnAt(owner + size->len + 5);
        if (!call || call->flow != Flow::Call || !transfers.count(call->target)) continue;
        // Only the first record has no parent in the observed nested layout.
        // Stop before the next table, even if it is immediately adjacent.
        for (uint32_t i = 0; i < 64 && table <= 0xfffffff3; ++i, table += 12) {
            uint32_t parent, filter, block;
            if (!a.img.Read32(table, parent) || (i == 0 ? parent != UINT32_MAX : parent >= i) ||
                !a.img.Read32(table+4, filter) || !a.img.Read32(table+8, block) ||
                !a.functions.count(block)) break;
            if (!filter) continue;
            if (!a.functions.count(filter) || !match(a, block, {0x8b,0x65,0xe8})) break;
            a.seh_owners.insert(owner);
            a.seh_transfers[transfers.at(call->target)].insert(block);
            a.continuations.insert(block);
        }
    }
}
}  // namespace seh3
