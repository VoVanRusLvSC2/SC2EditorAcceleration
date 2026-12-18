// Standalone Win32 navigation rehearsal. The primary desktop is explicitly disallowed.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <array>

namespace {
constexpr wchar_t name[]=L"SC2V11RouteTest";
constexpr wchar_t lab[]=L"SC2V11-Lab-";
constexpr const wchar_t* modules[]={L"Text",L"UI",L"Triggers",L"Data"};
constexpr int order[]={0,1,2,3,0,1,2,3,0};
constexpr int leave=990;
constexpr int first=500;
struct State {
    HWND h{},control{},dependent{};
    HTREEITEM root{};
    int reads{},selections{};
} frames[4];
int step{};
int fault{};
HINSTANCE inst;
LRESULT CALLBACK observe(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& frame=frames[data];
    if(InSendMessage()) {
        if(message==TVM_GETCOUNT || message==LVM_GETITEMCOUNT) ++frame.reads;
        if(message==TVM_SELECTITEM) ++frame.selections;
    }
    if(message==WM_NCDESTROY) RemoveWindowSubclass(h,observe,id);
    return DefSubclassProc(h,message,wp,lp);
}

HWND build(int n,bool hidden) {
    auto& f=frames[n];
    auto file=CreatePopupMenu(),menu=CreateMenu(),mod=CreatePopupMenu();
    assert(AppendMenuW(file,MF_STRING,leave,L"E&xit"));
    for(int i=0;i<4;i++) assert(AppendMenuW(mod,MF_STRING,first+i,modules[i]));
    assert(AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(file),L"&File"));
    assert(AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(mod),L"&Module"));
    std::wstring caption=modules[n];
    caption+=L" - [Synthetic.SC2Map] - StarCraft II Editor";
    f.h=CreateWindowW(name,caption.c_str(),WS_OVERLAPPEDWINDOW,10+n*5,10,700,400,nullptr,menu,inst,nullptr);
    assert(f.h);
    int id=n==0?105:n==1?18:n==2?28:1025;
    bool tree=n==1||n==2;
    f.control=CreateWindowW(tree?WC_TREEVIEWW:WC_LISTVIEWW,L"",WS_VISIBLE|WS_CHILD|
        (tree?TVS_HASBUTTONS:LVS_REPORT),8,8,325,300,f.h,HMENU(INT_PTR(id)),inst,nullptr);
    assert(f.control);
    assert(SetWindowSubclass(f.control,observe,90,n));
    f.dependent=CreateWindowW(L"Static",L"Details",WS_VISIBLE|WS_CHILD|WS_DISABLED,
                      355,32,175,40,f.h,HMENU(INT_PTR(470)),inst,nullptr);
    assert(f.dependent);
    if(!hidden && n==1) ShowWindow(f.h,SW_SHOWNOACTIVATE);
    if(tree) {
        TVINSERTSTRUCTW x{};
        x.hParent=TVI_ROOT;
        x.hInsertAfter=TVI_LAST;
        wchar_t label[]=L"Example";
        x.item.mask=TVIF_TEXT;
        x.item.pszText=label;
        for(int i=0;i<500;++i) {
            if(i%20==0) x.hParent=TVI_ROOT;
            auto item=TreeView_InsertItem(f.control,&x);
            assert(item);
            if(!i) f.root=item;
            if(i%20==0) x.hParent=item;
        }
        TreeView_SelectItem(f.control,nullptr);
        EnableWindow(f.dependent,FALSE);
    } else {
        wchar_t label[]=L"Field";
        LVCOLUMNW col{};
        col.mask=LVCF_WIDTH|LVCF_TEXT;
        col.cx=240;
        col.pszText=label;
        assert(ListView_InsertColumn(f.control,0,&col)==0);
        LVITEMW item{};
        item.mask=LVIF_TEXT;
        item.pszText=label;
        assert(ListView_InsertItem(f.control,&item)==0);
        ListView_SetItemState(f.control,0,LVIS_SELECTED,LVIS_SELECTED);
    }
    return f.h;
}

void navigate(int n) {
    assert(step<9 && n==order[step]);
    if(!frames[n].h) build(n,false);
    auto h=frames[n].h;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    assert(SetWindowPos(h,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE));
    if(n==1 && step==1) {
        auto w=CreateWindowExW(WS_EX_TOOLWINDOW,fault>=4?L"#32770":L"Static",
          fault==5?L"Unknown dialog":L"Messages - StarCraft II Editor",
          WS_POPUP|WS_VISIBLE,100,100,120,70,h,nullptr,inst,nullptr);
        assert(w);
        if(fault==1) SetWindowTextW(h,L"UI - [Wrong.SC2Map] - StarCraft II Editor");
        if(fault==2) {
            auto duplicate=CreateWindowW(name,L"UI - [Synthetic.SC2Map] - StarCraft II Editor",
                WS_OVERLAPPEDWINDOW|WS_VISIBLE,10,10,700,400,nullptr,CreateMenu(),inst,nullptr);
            assert(duplicate);
        }
        if(fault==3) assert(SetTimer(h,73,230,nullptr));
    }
    ++step;
}

LRESULT CALLBACK module(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
        case WM_COMMAND:
            if(wp>=first && wp<first+4) {
                navigate(int(wp)-first);
                return 0;
            }
            if(wp==leave) {
                int code=step==9?0:80;
                for(int n=0;n<4;++n) {
                    auto& f=frames[n];
                    if(f.reads) code=81;
                    if((n==1 || n==2) && (f.selections!=1 || !IsWindowEnabled(f.dependent) ||
                       TreeView_GetSelection(f.control)!=f.root)) code=82;
                }
                for(auto& f:frames) if(f.h) DestroyWindow(f.h);
                PostQuitMessage(code);
                return 0;
            }
            break;
        case WM_TIMER:
            if(wp==73) {
                KillTimer(h,73);
                DestroyWindow(h);
                return 0;
            }
            break;
        case WM_NOTIFY: {
            auto* p=reinterpret_cast<NMHDR*>(lp);
            if(p && p->code==TVN_SELCHANGEDW) {
                for(auto& f:frames)
                    if(f.h==h && p->hwndFrom==f.control && f.dependent &&
                       reinterpret_cast<NMTREEVIEWW*>(lp)->itemNew.hItem==f.root)
                        EnableWindow(f.dependent,TRUE);
            }
            break;
        }
    }
    return DefWindowProcW(h,msg,wp,lp);
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab,wcslen(lab))!=0 || wcscmp(current,argv[1])) return 3;
    fault=_wtoi(argv[2]);
    if(fault<0 || fault>5) return 4;
    inst=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance=inst;
    cls.lpszClassName=name;
    cls.lpfnWndProc=module;
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    build(2,true);
    navigate(0);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}
