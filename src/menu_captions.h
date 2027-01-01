// Included inside xb03d::prompts after the Xbox string helpers.
// Only the two P3 button-help lists use these decisions. Do not filter
// localized text at the global string table, or hide ordinary menu items.
constexpr unsigned Caption=12, LoadWidth=16, LoadDraw=17;

bool navigation(const std::string& text) {
    return text=="\xa7LMENU_RESUME" || text=="\xa7LMENU_SHOWBRIEFING" ||
           text=="\xa7LMENU_RESTARTMISSION" || text=="\xa7LMENU_QUITTOMAP" ||
           text=="\xa7LMENU_QUITTOMENU" || text=="\xa7LMENU_BRIEFINGQUIT" ||
           text=="\xa7LMENU_GOTO" || text=="\xa7LMENU_OK" || text=="\xa7LMENU_BACK" ||
           text=="\xa7LMENU_GOBACK" || text=="\xa7LMENU_SELECT" ||
           text=="\xa7LMENU_CHANGEITEM" || text=="\xa7LMENU_ENTERCATEGORY" ||
           text=="\xa7LMENU_STARTGAME" || text=="\xa7LMENU_CUTSCENEQUIT";
}

uint32_t pcPrompt(X86Context& ctx,uint8_t* base,unsigned phase) {
    // For a populated save the front end sets A=OK, X=Delete, B=Back.
    // Supply Load game to both concatenations without changing the row.
    if (phase==LoadWidth || phase==LoadDraw) {
        if (!batch.loadAction || batch.path!=Front) return 0;
        const bool width=phase==LoadWidth;
        if (ctx.esp!=batch.stack-(width ? 0u : 0x28u) ||
            (width ? ctx.ecx : ctx.eax)!=batch.panel+offsets[A]) return 0;
        return batch.loadAction;
    }
    // Keep the native font, measurement and draw calls for real actions.
    if (phase==Prefix+A || phase==Prefix+B)
        decisions::caption(base,ctx,batch.stack,batch.path,batch.pair,batch.leftChoice,phase==Prefix+A);
    if (phase==Prefix+X) menuArt::alignDelete(ctx,base);
    if (phase<Icon || phase>=Caption+4 ||
        ctx.esp!=batch.stack || ctx.esi!=batch.panel) return 0;
    const unsigned slot=phase%4;
    if (phase<Caption) {
        const bool hide=(batch.pcIcons>>slot)&1u;
        if (hide) menuArt::icon(base,slot);
        return hide;
    }

    const auto text=cstr(base,batch.panel+offsets[slot]);
    if (text.empty()) return 0;
    batch.pcIcons|=1u<<slot;
    if (batch.path==Front && slot==A && text=="\xa7LMENU_OK" &&
        cstr(base,batch.panel+offsets[X])=="\xa7LMENU_DELETEGAME" &&
        cstr(base,batch.panel+offsets[B])=="\xa7LMENU_BACK") {
        batch.loadAction=styleObject(ctx,base,A,"\xa7LMENU_LOADGAME",true);
        // Even if allocation fails, leave OK visible beside Delete.
        if (!batch.loadAction) LOGR_FIRST(1,"Enclave: keeping original save action");
        else LOGR_FIRST(1,"Enclave: save action ready");
        return 0;
    }
    const bool hide=navigation(text);
    const unsigned bit=1u<<(5+2*batch.path+unsigned(hide));
    if (!(bank.logged&bit)) {
        LOGR("Enclave: PC menu path=%u slot=%u action=%s",batch.path,slot,hide ? "hide" : "keep");
        bank.logged|=bit;
    }
    return hide;
}
