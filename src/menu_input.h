// Included in controls.h, inside namespace xb03.
// The game thread publishes a small snapshot. The message thread never reads guest memory.
enum class MenuPage { None, Title, Main, Menu, Grid, Campaign, Equipment, Choices, Roster, Confirm, Results };
struct View {
    MenuPage page = MenuPage::None;
    uint32_t owner = 0, row = 0;
    bool paired() const { return page==MenuPage::Confirm || page==MenuPage::Results; }
    // On PC, Yes is on the left, but Next Page and End Mission are on the right.
    bool useA(bool left) const { return page==MenuPage::Confirm ? left : !left; }
    bool operator==(const View&) const = default;
};

struct MenuInput {
    struct Press {
        Action action;
        Ms at;
        View target;
        unsigned symbol = 0;
    };
    View view,cycleView;
    // Only the game thread follows these addresses. The window thread just
    // checks for a selection and queues a cancel bound to that selection.
    struct BackRow {
        uint32_t pane=0, frame=0, first=0, last=0, focus=0, group=0;
        bool operator==(const BackRow&) const = default;
    } back;
    static constexpr unsigned BackAction=0x101;
    void clearBack() {
        if (!back.pane) return;
        back={};
        std::erase_if(menu,[](const Press& p) { return p.symbol==BackAction; });
    }
    bool leftChoice=false;
    static constexpr unsigned DarkAction=0x100;
    uint8_t darkLetters=0;
    struct NameLights {
        struct Spot { unsigned left=0, top=0; Ms start=0; };
        std::array<Spot,4> spots{};
        unsigned x=0,y=0,w=0,h=0;
    } lights;
    Action cycleKey=Count;
    uint64_t cycleGeneration=0;
    Ms cycleAt=0;
    std::deque<std::pair<Action,Ms>> following;
    void cancelCycle() {
        if (cycleKey!=Count) ++cycleGeneration;
        cycleKey=Count;
        following.clear();
    }
    bool typing = false;
    std::deque<Press> menu;
    void enqueue(Action a, unsigned symbol = 0) {
        const auto now = GetTickCount64();
        while (!menu.empty() && now-menu.front().at > 500) menu.pop_front();
        if (menu.size() < 32) menu.push_back({a,now,view,symbol});
    }
    bool onMenuKey(Action a, bool cycle) {
        if (back.pane) {
            cancelCycle();
            // Keep the Xbox vertical repeat. Never cycle or equip the item
            // whose native focus is parked underneath the Back selection.
            if (a==Accept || a==Cancel || a==Pause) enqueue(Cancel,BackAction);
            return a!=Up && a!=Down && a!=Forward && a!=Backward;
        }
        if (view.paired()) {
            cancelCycle();
            if (a==DLeft || a==Left) leftChoice=true;
            else if (a==DRight || a==Right) leftChoice=false;
            // Resolve at key down so a later arrow cannot redirect an earlier Enter.
            else if (a==Accept) enqueue(view.useA(leftChoice) ? Accept : Cancel);
            else if (a==Pause || a==Cancel) enqueue(Cancel);
            // No gameplay alias (e.g. Q mapped to A) may bypass the choice.
            return true;
        }
        if (cycle && view.page==MenuPage::Equipment && view.row &&
            (a==DLeft || a==DRight || a==Left || a==Right)) {
            const auto now=GetTickCount64();
            if (cycleKey!=Count && cycleView==view && now-cycleAt<=500) {
                if (following.size()<2) following.emplace_back(a,now);
                return true;
            }
            following.clear();
            ++cycleGeneration;
            cycleKey=a;
            cycleView=view;
            cycleAt=now;
            return true;
        }
        cancelCycle();
        if (a==Up || a==Down || a==DLeft || a==DRight) typing=false;
        if ((view.page==MenuPage::Choices || view.page==MenuPage::Roster) &&
            (a==DLeft || a==DRight || a==Left || a==Right)) {
            enqueue(a==DLeft || a==Left ? DLeft : DRight);
            return true;
        }
        if (a!=Accept && a!=Pause && a!=Cancel) return false;
        if (view.page==MenuPage::Grid && a==Cancel) {
            typing=true;
            enqueue(a, VK_BACK);
        } else if (view.page==MenuPage::Grid && a==Accept && typing) {
            enqueue(a,VK_RETURN);
        } else enqueue(a);
        return true;
    }
    // Only printable keys belonging to the Xbox grid override gameplay bindings.
    // TranslateMessage supplies WM_CHAR, including the user's actual keyboard layout.
    bool gridInput(unsigned msg, uintptr_t key, bool repeat) {
        if (view.page!=MenuPage::Grid) return false;
        if (msg==WM_KEYDOWN) {
            if (key==VK_DELETE) {
                if (!repeat) { typing=true; enqueue(Count,127); }
                return true;
            }
            return (key>='A' && key<='Z') || (key>='0' && key<='9') || key==VK_SPACE ||
                   (key>=VK_NUMPAD0 && key<=VK_NUMPAD9);
        }
        if (msg!=WM_CHAR || key<32) return false;
        if (key>='a' && key<='z') key-='a'-'A';
        if (!repeat && ((key>='A' && key<='Z') || (key>='0' && key<='9') || key==' ')) {
            typing=true;
            enqueue(Count,unsigned(key));
        }
        return true;
    }
};
