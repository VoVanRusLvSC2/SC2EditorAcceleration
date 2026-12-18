#ifdef SC2_GRID16
#include "catalog_command16.h"
#include "catalog_first16.h"
#ifdef SC2_V17
#include "catalog_browse17.h"
#include "catalog_map17.h"
#endif
#endif
// Experimental Cutscenes profile. Install the existing asset table cache at the first tree insertion,
// when the dialog has already created its children and assigned control IDs.
namespace {
thread_local HHOOK firstRow=nullptr;
thread_local DWORD since=0;
thread_local HWND candidate=nullptr;
static LRESULT CALLBACK onRow(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp && firstRow) {
        const auto* m=reinterpret_cast<const CWPSTRUCT*>(lp);
        if(GetTickCount()-since>10000 || m->message==TVM_INSERTITEMW) {
            UnhookWindowsHookEx(firstRow);
            firstRow=nullptr;
            if(m->message==TVM_INSERTITEMW && m->hwnd==candidate && GetDlgCtrlID(m->hwnd)==25) {
                HWND frame=GetAncestor(m->hwnd,GA_ROOT);
                auto list=GetDlgItem(frame,26);
                if(GetWindowThreadProcessId(frame,nullptr)!=GetCurrentThreadId() ||
                   GetDlgItem(frame,25)!=m->hwnd || !catalog::feature(L"SC2_ACCEL_CATALOG") ||
                   !catalog::feature(L"SC2_V11_ASSETS")) return CallNextHookEx(nullptr,code,wp,lp);
                if(list && GetDlgItem(frame,38) && GetDlgItem(frame,40) && GetWindowThreadProcessId(list,nullptr)==GetCurrentThreadId()) {
                    catalog::sessionMark("asset-list-style",26,DWORD(GetWindowLongW(list,GWL_STYLE)));
#ifdef SC2_TRAFFIC
                    traffic::attach(frame,m->hwnd,list);
#endif
                    try {catalog::observe({0,0,LVM_SETITEMCOUNT,list});}
                    catch(const std::bad_alloc&) {}
#if defined(SC2_TEST_TREE) || defined(SC2_INDEX14)
                    try {catalog::observe(*m);}
                    catch(const std::bad_alloc&) {}
#endif
                }
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
}
extern "C" __declspec(dllexport) LRESULT CALLBACK EditorLayoutTest(int code,WPARAM wp,LPARAM lp) {
#if defined(SC2_GRID16) && defined(SC2_V17)
    if(code==HCBT_ACTIVATE && wp && ready())map17::attach(HWND(wp));
#endif
    if(code==HCBT_CREATEWND && wp && lp && ready()) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs && (event->lpcs->style&WS_CHILD)) {
            auto id=reinterpret_cast<UINT_PTR>(event->lpcs->hMenu);
#ifdef SC2_INDEX14
#ifdef SC2_GRID16
#ifdef SC2_V17
            if(id==11 || id==15 || id==19)map17::attach(event->lpcs->hwndParent);
            browse17::sibling(event->lpcs->hwndParent,id);
#endif
            if(first16::control(HWND(wp),*event->lpcs))return CallNextHookEx(nullptr,code,wp,lp);
#endif
            if(id!=25 && id!=26) catalog::dispatch::created(HWND(wp),*event->lpcs);
            if(id!=25 || !catalog::feature(L"SC2_V14_ASSETS"))return CallNextHookEx(nullptr,code,wp,lp);
#endif
            wchar_t cls[64]{};
            if(!firstRow && id==25 && GetClassNameW(HWND(wp),cls,64) && !_wcsicmp(cls,WC_TREEVIEWW)) {
                candidate=HWND(wp);
                since=GetTickCount();
                firstRow=SetWindowsHookExW(WH_CALLWNDPROC,onRow,nullptr,GetCurrentThreadId());
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
#ifdef SC2_GRID16
// Called only on the GUI thread started by the launcher. Inspect the message
// type and target frame, never keyboard or mouse data.
extern "C" __declspec(dllexport) LRESULT CALLBACK EditorCommands16(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && (wp&PM_REMOVE) && lp){
        const auto& msg=*reinterpret_cast<const MSG*>(lp);
        if(msg.hwnd && (msg.message==WM_COMMAND || msg.message==WM_NCLBUTTONDOWN ||
           msg.message==WM_LBUTTONDOWN || msg.message==WM_RBUTTONDOWN || msg.message==WM_KEYDOWN ||
           msg.message==WM_SYSKEYDOWN) && ready()){
            auto frame=GetAncestor(msg.hwnd,GA_ROOT);
            command16::attach(frame);
            first16::readyGrid(frame);
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
#endif
