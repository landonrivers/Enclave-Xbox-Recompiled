#pragma once
// Included after the Xbox host in the D2 variant only.
namespace xb03d {
namespace {

// Starbreeze's comma, colour and column position sequence from 0044AF6C.
// Preserve the original bytes for the Xbox font. ImGui and the text report
// receive ordinary ASCII, including a readable separator in binding listings.
std::string plain(std::string_view raw) {
    constexpr std::string_view commands = ",\xa7" "ceb8\xa7x200";
    constexpr std::string_view binding = "\xa7" "ceb8\xa7x150";
    std::string text;
    if (auto pos = raw.find(commands); pos != raw.npos) raw.remove_prefix(pos+commands.size());
    while (!raw.empty()) {
        if (raw.starts_with(binding)) {
            text += " ";
            raw.remove_prefix(binding.size());
        } else {
            text += raw.front() == char(0xa7) ? '?' : raw.front();
            raw.remove_prefix(1);
        }
    }
    return text;
}

void load(const void* table) {
    xb03::load(table);
    auto& cfg = *static_cast<const toml::table*>(table);
    nativePrompt = !cfg["developer"]["windows_overlay"].value_or(false);
}
void save(void* table) {
    xb03::save(table);
    auto& cfg = *static_cast<toml::table*>(table);
    cfg.insert_or_assign("developer",toml::table{{"windows_overlay",!nativePrompt.load()}});
}

std::atomic<bool> pageError{}, drewText{};
void options() {
    bool overlay = !nativePrompt.load();
    if (ImGui::Checkbox("Use Windows console overlay", &overlay)) {
        nativePrompt = !overlay;
        app::Save();
    }
    ImGui::TextWrapped("%s",overlay ? "Windows overlay only. Untick for Enclave's wooden console."
                                   : "Original wooden console. PgUp / PgDn scroll through output.");
    if (pageError && !overlay)
        ImGui::TextWrapped("Native text unavailable. Use the Windows overlay to see the captured lines.");
}
void finishCommand(const std::string& cmd, const Capture& cap) {
    // Preserve the parser, history and any real reply. The Xbox cls stub only
    // prints this message, so clear the local scrollback for that exact case.
    if ((cmd == "cls" || cmd == "cls()") && cap.lines.size()==1 &&
        cap.lines.front()=="'cls()' is broken.") {
        std::lock_guard guard(gate);
        screen.lines.clear();
        screen.scroll = 0;
        return;
    }
    for (const auto& s : cap.lines) append(s);
}

// The original 0002D0E9 loop expects newest first. Its input row has a CStr
// at +8, the timestamp at +16, and an older-row pointer at +24. Keep the game
// object's ring untouched. Only the current draw call sees the extra rows.
constexpr uint32_t Stride = 32, Capacity = 64, Scratch = Stride * Capacity;
static_assert(Scratch == 2048 && Scratch + 2048 <= mem::kPage);
struct Page {
    uint32_t start = 0;
    uint32_t count = 0;
    uint32_t initialized = 0;
    bool busy = false;
    std::array<std::string,Capacity> stored;
};
thread_local Page nativeRows;

bool putText(X86Context& ctx, uint8_t* base, uint32_t i, const std::string& line) {
    if (line.empty() || line.size() >= 2048 || line.find('\0') != line.npos) return false;
    const uint32_t obj = nativeRows.start + i*Stride + 8;
    if (i == nativeRows.initialized) {
        X86Context local = ctx;
        local.ecx = obj;
        kernel::CallGuest(local,0x24680,{});
        if (word(base,obj) != 0x3c24bc || word(base,obj+4)) return false;
        ++nativeRows.initialized;
    }
    if (nativeRows.stored[i] != line) {
        // 00020740 is literal assignment, never printf. The game owns and
        // releases each string's buffer on reassignment. No forged refcounts.
        const uint32_t temp = nativeRows.start + Scratch;
        std::memcpy(base+temp,line.c_str(),line.size()+1);
        X86Context local = ctx;
        local.ecx = obj;
        kernel::CallGuest(local,0x20740,{temp});
        if (cstr(base,obj) != line) return false;
        nativeRows.stored[i] = line;
    }
    return true;
}

void error(const char* reason) {
    if (!pageError.exchange(true))
        LOGR("Enclave: native rows unavailable (%s), use F10 Developer for Windows overlay",reason);
}

void present(X86Context& ctx, uint8_t* base) {
    if (nativeRows.busy) return;
    nativeRows.count = 0;
    if (!engaged || !nativePrompt || pageError) return;
    // Exclude the transient four-line notification renderer and any other
    // console. The original prompt flag and CConsole mode must both be on.
    if (!readable(ctx.esp,0x2b4) || !base[ctx.esp+0x1a] || base[ctx.esp+0x1b]) return;
    const uint32_t owner = word(base,ctx.esp+0x2b0);
    if (!owner || owner != activeConsole.load() || !readable(owner,0x58) || word(base,owner+0x54)!=1) return;
    if (word(base,ctx.ebp)!=0x3c5174 || word(base,0x3c5174+0x98)!=0x4b050)
        return error("font dispatch");
    const int height = int(word(base,ctx.esp+0x2c));
    if (height <= 0 || int32_t(ctx.esi) <= -height) return;
    // The engine draws at y, y-height, ... while y > -height.
    const int64_t y = int32_t(ctx.esi);
    const int limit = int(std::min<int64_t>(Capacity,1+(y+height-1)/height));
    std::vector<std::string> rows;
    {
        std::lock_guard guard(gate);
        int end = int(screen.lines.size())-screen.scroll;
        if (end<=0) return;
        rows.reserve(std::min(end,limit));
        for (int i=end; i>0 && int(rows.size())<limit; --i)
            rows.push_back(screen.lines[i-1]);
    }
    // No gate or UI lock across an Xbox callback. A single private page
    // per rendering thread lasts as long as this host's guest memory.
    struct Guard {
        Guard() { nativeRows.busy = true; }
        ~Guard() { nativeRows.busy = false; }
    } guard;
    if (!nativeRows.start) nativeRows.start = mem::AllocSystem(mem::kPage,mem::kPage);
    if (!nativeRows.start || !readable(nativeRows.start,mem::kPage)) return error("scratch");
    for (uint32_t i=0; i<rows.size(); ++i) {
        if (!putText(ctx,base,i,rows[i])) return error("string round trip");
        const uint32_t node = nativeRows.start + i*Stride;
        std::memcpy(base+node+16,base+ctx.esp+0x80,8);
        const uint32_t next = i+1<rows.size() ? node+Stride : ctx.eax;
        std::memcpy(base+node+24,&next,4);
    }
    nativeRows.count = uint32_t(rows.size());
    ctx.eax = nativeRows.start;
}
} // namespace
} // namespace xb03d

extern "C" __declspec(dllexport) void xb03d2_page(X86Context& ctx, uint8_t* base) {
    xb03d::present(ctx,base);
}
extern "C" __declspec(dllexport) void xb03d2_drawn(X86Context& ctx, uint8_t* base) {
    using namespace xb03d;
    if (!nativeRows.busy && nativeRows.count && !drewText && word(base,ctx.esp+0x28) == nativeRows.start &&
        !drewText.exchange(true))
        LOGR("Enclave: original text draw returned, supplied %u rows",nativeRows.count);
}
