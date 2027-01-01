#pragma once
// Called from the existing end of the Xbox input loop. No guest calls on the window thread.
namespace xb03d {
#include "decisions.h"
namespace {
constexpr uint32_t GuiOK = 0xe4, GuiCancel = 0xe5, GuiBack = 0xe9, CtrlZ = 0x42c;
constexpr uint32_t RouterType = 0x3c261c, FrontType = 0x3c57c4, ClientType = 0x3cbe5c;
constexpr uint32_t NewGameType = 0x3c6844;

bool hasPlayer(uint8_t* base, uint32_t router) {
    // Same list, size and first slot as 0001B794. Only Player 1 owns these menu commands.
    const auto list = word(base,router+0x124);
    if (!readable(list,0x1c)) return false;
    const auto count = word(base,list+4);
    if (!count || count > 4) return false;
    const auto slots = word(base,list+0x18);
    const auto first = word(base,slots);
    return word(base,first) == ClientType;
}

void menuKeys(X86Context& ctx, uint8_t* base) {
    xb03::MenuInput::Press press{};
    {
        std::lock_guard guard(xb03::lock);
        auto& q = xb03::controls.menu;
        if (q.empty()) return;
        if (!xb03::focused || app::panel::IsOpen() || xb03::assigned.load() != 0 ||
            blocked() || word(base,ctx.ecx+0x54) != 2) {
            q.clear();
            return;
        }
        const auto now = GetTickCount64();
        while (!q.empty() && now-q.front().at > 500) q.pop_front();
        if (q.empty()) return;
        // The initial light-side animation temporarily declines input.
        // Keep the ordinary queue's expiry and drop stale page requests.
        if (q.front().symbol==xb03::MenuInput::DarkAction && q.front().target==xb03::controls.view &&
            word(base,q.front().target.owner+0x154)==2) return;
        press = q.front();
        q.pop_front();
        if (press.symbol==xb03::MenuInput::BackAction) {
            if (!xb03::controls.back.pane || press.target!=xb03::controls.view ||
                xb03::controls.last!=xb03::Device::KeyboardMouse) return;
            LOGR("Enclave: Back requested native cancel");
            press.symbol=0;
            xb03::controls.clearBack();
        }
        if (press.target.paired() && (press.target!=xb03::controls.view ||
            xb03::controls.last!=xb03::Device::KeyboardMouse)) return;
        // Do not let a queued horizontal key advance the next page or
        // move focus after the player has picked up the controller.
        if (press.action==xb03::DLeft || press.action==xb03::DRight) {
            const auto& c=xb03::controls;
            if (c.last!=xb03::Device::KeyboardMouse || press.target.page!=c.view.page ||
                press.target.owner!=c.view.owner) return;
        }
        if ((press.symbol || press.target.page==xb03::MenuPage::Choices ||
             press.target.page==xb03::MenuPage::Grid) && press.target!=xb03::controls.view) return;
    }
    if (press.symbol==xb03::MenuInput::DarkAction) { darkCampaign(ctx,base,press); return; }
    if (press.symbol) { editName(ctx,base,press); return; }
    const auto action = press.action;

    // P3 can change windows during dispatch. Hold no locks across callbacks.
    // Only honor the developer accelerator while that exact window is active.
    const auto router = word(base,ctx.esi+0x678);
    if (!readable(router,0x12c) || word(base,router) != RouterType) {
        LOGR("Enclave: menu key ignored, no input router");
        return;
    }
    const auto front = word(base,router+0x128);
    if (front && (!readable(front,12) || word(base,front) != FrontType)) {
        LOGR("Enclave: menu key ignored, unknown front end");
        return;
    }
    const auto window = front ? word(base,front+8) : 0;
    const auto type = word(base,window);
    uint32_t scan = action == xb03::Accept ? GuiOK : GuiCancel;
    if (action == xb03::DLeft) scan = 0xe0;
    if (action == xb03::DRight) scan = 0xe1;
    if (action == xb03::Pause && window) {
        // The name grid binds Back, leaving Cancel free for character edits.
        // DEVMENU is a generic P3Menu with its own Ctrl+Z accelerator.
        if (type == NewGameType) scan = GuiBack;
        else if (window == devWindow.load()) scan = CtrlZ;
    }

    // Replay ONLY the UI half of 0002C5CB. The return value is AL, not EAX.
    // Direct GUI codes pass the converter once and never create Xbox A/B reports.
    X86Context ui = ctx;
    ui.ecx = router;
    const bool handled = (kernel::CallGuest(ui,0x1b630,{0x3c1eac,scan,0,0,0,0,0,0}) & 255) != 0;
    bool pause = action == xb03::Pause && !handled && !window && !blocked() &&
        word(base,ctx.esi+0x678) == router && word(base,router+0x128) == front &&
        (!front || !word(base,front+8)) && word(base,ctx.ecx+0x54) == 2 && hasPlayer(base,router);
    if (pause) {
        std::lock_guard guard(xb03::lock);
        pause = xb03::focused && !app::panel::IsOpen() && xb03::assigned.load() == 0 && !blocked();
    }
    LOGR("Enclave: %s gui=%03X windowType=%08X handled=%d pause=%d",
         action == xb03::DLeft || action == xb03::DRight ? "browse" : action == xb03::Accept ? "confirm" : action == xb03::Cancel ? "cancel" : "back",
         scan,type,int(handled),int(pause));
    if (!pause) return;

    // The client declined Cancel. Feed the existing gameplay binding for axis 08
    // a balanced press/release (0002C615, mode 2). No GUI_START reaches a menu.
    for (uint32_t code : {0x88u,0x8088u}) {
        X86Context binding = ctx;
        kernel::CallGuest(binding,0x252b10,{0x3c1eac,code,0,0,0,0,0,0,2});
    }
}
} // namespace
} // namespace xb03d
