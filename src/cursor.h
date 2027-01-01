// Included in windows_input.h. Only the window thread calls Windows cursor APIs.
// Publish the result of the guest UI check under the existing controls lock.
bool missionView=false, mouseLook=false;
void updateLookLocked() {
    const bool next=missionView && controls.last==Device::KeyboardMouse;
    if (mouseLook==next) return;
    mouseLook=next;
    PostMessageW(static_cast<HWND>(app::Window()),syncCursor,0,0);
}

bool sizing=false, closing=false, centered=false; // window thread only
RECT ownedClip{};
bool sameRect(const RECT& a,const RECT& b) {
    return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
}

void releaseClip() {
    if (clipped) {
        RECT current{};
        // Another window can already own a different desktop-wide clip on Alt-Tab.
        if (!GetClipCursor(&current) || sameRect(current,ownedClip)) ClipCursor(nullptr);
    }
    clipped=centered=false;
}

void syncWindow(HWND hwnd,bool forceRelease=false) {
    const bool front=!forceRelease && !closing && GetForegroundWindow()==hwnd &&
                     GetFocus()==hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
    // Both desktop window modes can have a taskbar in front of the client.
    const bool windowed=app::Get().display_mode!=app::DisplayMode::Fullscreen;
    bool want;
    {
        std::lock_guard guard(lock);
        if (front!=focused) resetLocked();
        focused=front;
        const int port=assigned.load();
        want=front && !sizing && raw && controls.config.confine && !app::panel::IsOpen() &&
             (windowed ? port==0 && mouseLook : port>=0);
    }
    RECT r{};
    if (!want || !GetClientRect(hwnd,&r) || r.right-r.left<3 || r.bottom-r.top<3) {
        releaseClip();
        return;
    }
    if (windowed) {
        // The taskbar can overlap a perfectly valid client edge. Pin the OS
        // pointer to one interior pixel. WM_INPUT remains the only aim source.
        const LONG x=r.left+(r.right-r.left)/2, y=r.top+(r.bottom-r.top)/2;
        r={x,y,x+1,y+1};
    }
    MapWindowPoints(hwnd,nullptr,reinterpret_cast<POINT*>(&r),2);
    RECT current{};
    if (clipped && sameRect(r,ownedClip) && GetClipCursor(&current) && sameRect(current,r)) return;
    if (r.right<=r.left || r.bottom<=r.top || !ClipCursor(&r)) {
        LOGR_FIRST(2,"Enclave: cursor confinement unavailable");
        releaseClip();
        return;
    }
    ownedClip=r;
    clipped=true;
    centered=windowed;
    if (centered) LOGR_FIRST(4,"Enclave: windowed gameplay cursor centered");
}

void checkMouseClip(HWND hwnd) {
    // Windows can clear a clip independently of a resize/focus message.
    // Bound the check even on high polling rate mice. Never warp the pointer
    // on every packet or turn a synthetic WM_MOUSEMOVE into an aim delta.
    static ULONGLONG nextCheck=0;
    const auto now=GetTickCount64();
    if (now<nextCheck) return;
    nextCheck=now+100;
    if (centered || !clipped) syncWindow(hwnd);
}
