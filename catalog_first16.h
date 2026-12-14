#pragma once
#include "catalog_grid16.h"
#include "catalog_jump16.h"
#include "catalog_opening16.h"
namespace first16 {
static thread_local HHOOK hook=nullptr;
static thread_local HWND candidate=nullptr;
static thread_local DWORD tick=0;
static bool is(HWND root,int id,LPCWSTR type){
    wchar_t cls[64]{};
    auto h=GetDlgItem(root,id);
    return h && GetClassNameW(h,cls,64) && !_wcsicmp(cls,type);
}
// The initial Data constructor has not yet finished assigning child IDs at
// creation time. Use the complete signature when the first user command arrives.
[[maybe_unused]] static void readyGrid(HWND root){
    if(!root || !catalog::feature(L"SC2_V16_GRID") || !catalog::feature(L"SC2_V11_DATA") ||
       !catalog::feature(L"SC2_ACCEL_DATA") || !catalog::feature(L"SC2_ACCEL_CATALOG"))return;
    auto h=GetDlgItem(root,1025);
    if(!h || GetPropW(h,grid16::prop) || GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       !is(root,1025,WC_LISTVIEWW) || !is(root,18,L"Edit") || !is(root,2020,L"Edit") ||
       !GetDlgItem(root,13) || !is(root,2025,WC_LISTVIEWW) || !is(root,2026,WC_LISTVIEWW))return;
    if(grid16::attach(h)){jump16::attach(root);catalog::sessionMark("grid16-attached",1025);}
}
static LRESULT CALLBACK begin(int c,WPARAM wp,LPARAM lp){
    if(c==HC_ACTION && hook && lp){
        const auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
        bool disable=m.message==WM_SETREDRAW && !m.wParam && m.hwnd==candidate && GetDlgCtrlID(m.hwnd)==1025 &&
            GetDlgItem(GetAncestor(m.hwnd,GA_ROOT),2026);
        if(disable || (m.hwnd==candidate && (m.message==TVM_INSERTITEMW || m.message==LVM_SETITEMCOUNT || m.message==WM_NCDESTROY)) || GetTickCount()-tick>8000){
            UnhookWindowsHookEx(hook);hook=nullptr;
            int id=GetDlgCtrlID(m.hwnd);
            auto root=GetAncestor(m.hwnd,GA_ROOT);
            if(m.hwnd==candidate && root && GetDlgItem(root,id)==m.hwnd &&
               GetWindowThreadProcessId(root,nullptr)==GetCurrentThreadId()){
                command16::attach(root);
                if(m.message==TVM_INSERTITEMW && m.lParam && id==18 && is(root,18,WC_TREEVIEWW)){
                    bool layout=is(root,19,L"Scintilla") && is(root,15,L"Edit") && is(root,16,L"ComboBox");
                    bool triggers=is(root,28,WC_TREEVIEWW) && is(root,38,WC_TREEVIEWW);
                    auto& x=*reinterpret_cast<const TVINSERTSTRUCTW*>(m.lParam);
                    catalog::sessionMark("opening16-profile",int(layout)+2*int(triggers),!x.hInsertAfter?0:x.hInsertAfter==TVI_LAST?1:2);
                    if(((layout && catalog::feature(L"SC2_ACCEL_UI") && catalog::feature(L"SC2_V11_UI")) || (triggers && catalog::feature(L"SC2_ACCEL_TRIGGERS") && catalog::feature(L"SC2_V11_TRIGGERS"))) &&
                       opening16::attach(m.hwnd))catalog::sessionMark("opening16-attached",layout?1:2);
                }
                if(id==1025 && (disable || m.message==LVM_SETITEMCOUNT) && is(root,1025,WC_LISTVIEWW) &&
                   is(root,18,L"Edit") && is(root,2020,L"Edit") && GetDlgItem(root,13) &&
                   is(root,2025,WC_LISTVIEWW) && is(root,2026,WC_LISTVIEWW) && grid16::attach(m.hwnd))
                    catalog::sessionMark("grid16-attached",1025);
            }
        }
    }
    return CallNextHookEx(nullptr,c,wp,lp);
}
[[maybe_unused]] static void created(HWND h,UINT_PTR id){
    wchar_t cls[64]{};
    if(!hook && GetClassNameW(h,cls,64) && !_wcsicmp(cls,id==18?WC_TREEVIEWW:WC_LISTVIEWW)){
        candidate=h;tick=GetTickCount();hook=SetWindowsHookExW(WH_CALLWNDPROC,begin,nullptr,GetCurrentThreadId());
    }
}
}
