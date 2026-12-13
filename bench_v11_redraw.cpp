// Characterize WM_SETREDRAW on the private common-controls v6 fixture.
// No production intervention or communication with any other process.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cassert>
#include <cwchar>
#include <cstdio>

namespace lab {
constexpr wchar_t prefix[]=L"SC2V11-Lab-";
struct Seen {
    unsigned paints{},hidden{},shown{},posHide{},posShow{},style{},held{},released{};
};
static LRESULT CALLBACK observe(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR token,DWORD_PTR data) {
    auto& seen=*reinterpret_cast<Seen*>(data);
    switch(message) {
        case WM_SHOWWINDOW: if(wp) ++seen.shown; else ++seen.hidden;break;
        case WM_WINDOWPOSCHANGING:
            if(lp) {
                auto p=reinterpret_cast<WINDOWPOS*>(lp);
                if(p->flags&SWP_HIDEWINDOW) ++seen.posHide;
                if(p->flags&SWP_SHOWWINDOW) ++seen.posShow;
            }
            break;
        case WM_STYLECHANGED:
            if(lp && static_cast<int>(wp)==GWL_STYLE) {
                auto style=reinterpret_cast<STYLESTRUCT*>(lp);
                if((style->styleOld^style->styleNew)&WS_VISIBLE) ++seen.style;
            }
            break;
        case WM_SETREDRAW: if(wp) ++seen.released;else ++seen.held; break;
        case WM_PAINT: ++seen.paints;break;
        case WM_NCDESTROY: RemoveWindowSubclass(h,observe,token);break;
        default: break;
    }
    return DefSubclassProc(h,message,wp,lp);
}

void sample(bool list,unsigned mode) {
    Seen seen{};
    auto parent=CreateWindowW(L"Static",L"Offline",WS_POPUP,0,0,500,500,nullptr,nullptr,nullptr,nullptr);
    assert(parent);
    bool showFirst=(mode&1)!=0;
    bool hiddenChild=(mode&2)!=0;
    auto h=CreateWindowW(list?WC_LISTVIEWW:WC_TREEVIEWW,L"",WS_CHILD|(hiddenChild?0:WS_VISIBLE)|
            (list?LVS_REPORT:TVS_HASBUTTONS),0,0,390,400,parent,HMENU(18),nullptr,nullptr);
    assert(h && SetWindowSubclass(h,observe,7,DWORD_PTR(&seen)));
    auto mark=[&](unsigned i){
        auto style=GetWindowLongW(h,GWL_STYLE);
        printf("%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",int(list),mode,i,
            !!(style&WS_VISIBLE),!!IsWindowVisible(h),!!GetPropW(h,L"SysSetRedraw"),
            seen.paints,seen.hidden,seen.shown,seen.posHide,seen.posShow,seen.style,seen.held,seen.released);
    };
    if(showFirst) ShowWindow(parent,SW_SHOWNOACTIVATE);
    mark(0);
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    mark(1);
    wchar_t text[]=L"Row";
    if(list) {
        LVITEMW item{};
        item.mask=LVIF_TEXT;
        item.pszText=text;
        assert(ListView_InsertItem(h,&item)==0);
    } else {
        TVINSERTSTRUCTW x{};
        x.hParent=TVI_ROOT;
        x.hInsertAfter=TVI_LAST;
        x.item.mask=TVIF_TEXT;
        x.item.pszText=text;
        assert(TreeView_InsertItem(h,&x));
    }
    if(mode&4) ShowWindow(h,SW_HIDE);
    if(mode&8) ShowWindow(parent,SW_SHOWNOACTIVATE);
    if(mode&16) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    mark(2);
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    mark(3);
    ShowWindow(parent,SW_SHOWNOACTIVATE);
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_UPDATENOW);
    mark(4);
    assert(list?ListView_GetItemCount(h)==1:TreeView_GetCount(h)==1);
    assert(DestroyWindow(parent));
}
}
int wmain(int argc,wchar_t**argv) {
    if(argc!=2) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    printf("%lu,%lu,test\n",GetCurrentProcessId(),GetCurrentThreadId());
    for(unsigned type=0;type<=1;++type)
        for(unsigned mode=0;mode<32;++mode) lab::sample(type!=0,mode);
    return 0;
}
