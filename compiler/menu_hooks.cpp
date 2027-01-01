// Apply only our menu and input calls to the player's local translation.
// Refuse a changed toolchain or unknown game revision before compiling any unit.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include "menu_hooks.h"

namespace {
struct Edit {
    size_t line;
    unsigned remove;
    const char* insert;
};
struct Unit {
    unsigned number;
    const char* before;
    const char* after;
    std::vector<Edit> edits;
};
const Unit plan[] = {
#include "hook_plan.inc"
};

std::string fingerprint(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (data.size() > std::numeric_limits<ULONG>::max() ||
        BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Cannot initialize SHA-256");
    std::array<unsigned char,32> bytes{};
    const auto result = BCryptHash(alg, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), ULONG(data.size()), bytes.data(), ULONG(bytes.size()));
    BCryptCloseAlgorithmProvider(alg, 0);
    if (result < 0) throw std::runtime_error("Cannot fingerprint translation");
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (auto b : bytes) {
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

std::string transform(const Unit& patch, const std::string& source) {
    std::string result;
    size_t line = 0, pos = 0;
    auto advance = [&](size_t target) {
        if (target < line) throw std::runtime_error("Overlapping edits");
        const auto from = pos;
        while (line < target) {
            const auto end = source.find('\n', pos);
            if (end == std::string::npos) throw std::runtime_error("Unexpected end of translation");
            pos = end + 1;
            ++line;
        }
        return from;
    };
    for (const auto& edit : patch.edits) {
        const auto from = advance(edit.line);
        result.append(source, from, pos - from);
        result += edit.insert;
        advance(line + edit.remove);
    }
    result.append(source, pos);
    return result;
}
} // namespace

bool ApplyMenuHooks(const std::filesystem::path& output) {
    unsigned number = 0;
    try {
        for (const auto& patch : plan) {
            number = patch.number;
            auto file = output / ("x86_recomp." + std::to_string(number) + ".cpp");
            std::ifstream in(file, std::ios::binary);
            if (!in) throw std::runtime_error("Cannot read translation");
            std::string source((std::istreambuf_iterator<char>(in)), {});
            in.close();
            if (fingerprint(source) != patch.before)
                throw std::runtime_error("Unsupported translation. Check the disc revision and compiler");
            const auto next = transform(patch, source);
            if (fingerprint(next) != patch.after)
                throw std::runtime_error("Hook validation failed");
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out.write(next.data(), next.size());
            out.close();
            if (!out) throw std::runtime_error("Cannot save local translation");
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Enclave hooks, unit %u: %s\n", number, e.what());
        return false;
    }
    std::fprintf(stderr, "Verified all ten Enclave hook units.\n");
    return true;
}
