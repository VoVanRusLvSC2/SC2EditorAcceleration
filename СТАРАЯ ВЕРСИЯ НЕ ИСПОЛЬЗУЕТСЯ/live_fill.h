// Temporary measurement on the owned offscreen worker only.
namespace {
thread_local HHOOK firstRow=nullptr;
thread_local DWORD since=0;
constexpr UINT_PTR layoutId=0x13245;
struct Fill {
    HWND h,owner;
    unsigned rows;
    bool internal;
};
static thread_local Fill pending{};
static LRESULT CALLBACK parentProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static LRESULT CALLBACK fillProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static void release(bool restore,UINT reason) {
    auto state=pending;
    if(!state.h) return;
    pending={};
    RemoveWindowSubclass(state.owner,parentProc,layoutId);
    RemoveWindowSubclass(state.h,fillProc,layoutId);
    catalog::sessionMark(restore?"fill-end":"owner",GetDlgCtrlID(state.h),state.rows);
    catalog::sessionMark("reason",GetDlgCtrlID(state.h),reason);
    if(restore && IsWindow(state.h) && GetAncestor(state.h,GA_ROOT)==state.owner) {
        SendMessageW(state.h,WM_SETREDRAW,TRUE,0);
        RedrawWindow(state.h,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE);
    }
}
static LRESULT CALLBACK parentProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if(pending.owner==h && (msg==WM_SHOWWINDOW || msg==WM_PAINT || msg==WM_CLOSE ||
         msg==WM_NCDESTROY || msg==WM_ACTIVATE || msg==WM_SETFOCUS ||
         (msg==WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW))))
        release(true,msg);
    return DefSubclassProc(h,msg,wp,lp);
}
static LRESULT CALLBACK fillProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if(h==pending.h) {
        if(msg==TVM_INSERTITEMW) ++pending.rows;
        else if(msg==WM_NCDESTROY || (msg==WM_SETREDRAW && !pending.internal)) release(false,msg);
        else if(msg==WM_PAINT || msg==WM_SETFOCUS || msg==WM_SHOWWINDOW || msg==TVM_EDITLABELW ||
                msg==WM_PRINT || msg==WM_LBUTTONDOWN || msg==WM_KEYDOWN) release(true,msg);
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static void beginFill(HWND h) {
    auto owner=GetAncestor(h,GA_ROOT);
    if(pending.h || !owner || IsWindowVisible(h) || (GetWindowLongW(owner,GWL_STYLE)&WS_VISIBLE) ||
       !(GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE) || GetPropW(h,L"SysSetRedraw") ||
       GetWindowThreadProcessId(owner,nullptr)!=GetCurrentThreadId()) return;
    if(!SetWindowSubclass(owner,parentProc,layoutId,0)) return;
    if(!SetWindowSubclass(h,fillProc,layoutId,0)) {
        RemoveWindowSubclass(owner,parentProc,layoutId);
        return;
    }
    pending={h,owner,0,true};
    catalog::sessionMark("fill-start",GetDlgCtrlID(h));
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    pending.internal=false;
}
static LRESULT CALLBACK onRow(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp && firstRow) {
        const auto* m=reinterpret_cast<const CWPSTRUCT*>(lp);
        if(GetTickCount()-since>10000 || m->message==TVM_INSERTITEMW) {
            UnhookWindowsHookEx(firstRow);
            firstRow=nullptr;
            if(m->message==TVM_INSERTITEMW) {
                auto h=m->hwnd;
                auto id=GetDlgCtrlID(h);
                auto style=GetWindowLongW(h,GWL_STYLE);
                wchar_t cls[64]{};
                GetClassNameW(h,cls,64);
                catalog::sessionMark("initial-style",id,DWORD(style));
                if((id==18 || id==25) && !_wcsicmp(cls,WC_TREEVIEWW) && TreeView_GetCount(h)==0)
                    beginFill(h);
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
}
extern "C" __declspec(dllexport) LRESULT CALLBACK EditorLayoutTest(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp && ready() && !firstRow) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs && (event->lpcs->style&WS_CHILD)) {
            auto id=reinterpret_cast<UINT_PTR>(event->lpcs->hMenu);
            wchar_t cls[64]{};
            if((id==18 || id==25) && GetClassNameW(HWND(wp),cls,64) && !_wcsicmp(cls,WC_TREEVIEWW)) {
                since=GetTickCount();
                firstRow=SetWindowsHookExW(WH_CALLWNDPROC,onRow,nullptr,GetCurrentThreadId());
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
