// Owned Win32 fixture. Refuse the default desktop, never open any map or game.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <vector>
#include <string>
#include <cwchar>
#include <cassert>
#include <algorithm>
#include <utility>
#ifdef V11_FIXTURE_CATALOG
#include <catalog_controls.h>
#endif

namespace fixture {
constexpr UINT open=WM_APP+10, dismiss=WM_APP+11, recycle=WM_APP+12,
               resume=WM_APP+13, stow=WM_APP+14, done=WM_APP+15, pulse=WM_APP+16;
constexpr int firstId=1337;
constexpr wchar_t hostClass[]=L"SC2V11OwnedFixture";
constexpr wchar_t title[]=L"UI - [Synthetic.SC2Map] - StarCraft II Editor";
constexpr wchar_t path[]=L"SC2V11-Lab-";
static HWND host,frame,tree,detail,notice,loaded;
static FILE* outFile=nullptr;
static HANDLE ready;
static int scenario,roundNumber;
static bool requested;
static uint64_t generation, countReads;
static HTREEITEM first;
static LARGE_INTEGER hz;
static std::wstring prefix;
static uint64_t now() {
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    return tick.QuadPart;
}

struct Mark {
    const char* name;
    uint64_t time;
    int64_t value;
};
static std::vector<Mark> marks;
static void mark(const char* label,int64_t data=0) {
    marks.push_back({label,now(),data});
}
static void flush() {
    for (auto& m:marks) {
        fprintf(outFile,"%d,%d,%llu,%s,%llu,%lld\n",roundNumber,scenario,
             (unsigned long long)generation,m.name,(unsigned long long)m.time,(long long)m.value);
    }
    marks.clear();
    fflush(outFile);
}

static LRESULT CALLBACK observeCount(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if(message==TVM_GETCOUNT) {
        ++countReads;
        if(InSendMessage()) mark("count-external",countReads);
    }
    if(message==TVM_SELECTITEM && InSendMessage()) mark("select-external");
    if(message==WM_NCDESTROY) RemoveWindowSubclass(h,observeCount,33);
    return DefSubclassProc(h,message,wp,lp);
}

static LRESULT CALLBACK module(HWND h,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
        case WM_CREATE: mark("wm-create");break;
        case WM_SHOWWINDOW: mark(wp?"wm-show":"wm-hide");break;
        case WM_SETTEXT: mark("wm-title");break;
        case WM_PAINT: if(frame && requested) {mark("wm-paint");requested=false;}break;
        case WM_NULL: if(InSendMessage()) mark("null");break;
        case WM_NOTIFY: {
            auto* p=reinterpret_cast<NMHDR*>(lp);
            if(p && p->hwndFrom==tree && p->code==TVN_SELCHANGEDW) {
                auto* change=reinterpret_cast<NMTREEVIEWW*>(lp);
                if(change->itemNew.hItem && change->itemNew.hItem==first) {
                    mark("selection");
                    SetWindowTextW(detail,L"First node details");
                    EnableWindow(detail,TRUE);
                    mark("dependent-ready");
                }
            }
            break;
        }
        case WM_CLOSE: return 0;
        case WM_NCDESTROY: mark("destroy");break;
    }
    return DefWindowProcW(h,message,wp,lp);
}

static void drop() {
    if(frame) {
        mark("close");
        assert(DestroyWindow(frame));
        frame=tree=detail=loaded=nullptr;
        first=nullptr;
    }
    // Owned popups were destroyed by DestroyWindow(frame).
    notice=nullptr;
}

struct PaintGuard {
    HWND h;
    explicit PaintGuard(HWND target):h(target) {
        if(h) {
            assert(IsWindowVisible(h));
            SendMessageW(h,WM_SETREDRAW,FALSE,0);
        }
    }
    void end() {
        if(!h) return;
        auto target=h;
        h=nullptr;
        SendMessageW(target,WM_SETREDRAW,TRUE,0);
        assert(IsWindowVisible(target));
        RedrawWindow(target,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE|RDW_ALLCHILDREN);
    }
    ~PaintGuard(){end();}
};

static void fill(int n) {
    mark("fill-start");
    PaintGuard scoped(scenario==6?tree:nullptr);
    HTREEITEM parent=TVI_ROOT;
    for(int i=0;i<n;++i) {
        std::wstring text=L"Row "+std::to_wstring(i);
        TVINSERTSTRUCTW x{};
        if(i%25==0) parent=TVI_ROOT;
        x.hParent=parent;
        x.hInsertAfter=TVI_LAST;
        x.item.mask=TVIF_TEXT|TVIF_PARAM;
        x.item.pszText=text.data();
        x.item.lParam=firstId+i;
        HTREEITEM node=TreeView_InsertItem(tree,&x);
        assert(node);
        if(i==0) first=node;
        if(i%25==0) parent=node;
        if(i==0) mark("insert-first");
    }
    mark("last-node",n);
    scoped.end();
    mark("fill-end",n);
    EnableWindow(loaded,TRUE);
}
static void construct(int n) {
    assert(!frame && n>=0 && n<=50000);
    ++generation;
    first=nullptr;
    countReads=0;
    requested=true;
    mark("create-start");
    auto menu=CreateMenu();
    assert(menu && AppendMenuW(menu,MF_STRING,1,L"Test"));
    frame=CreateWindowExW(0,L"SC2V11FixtureModule",scenario==1?L"Loading":title,
             WS_OVERLAPPEDWINDOW,10,10,680,470,nullptr,menu,GetModuleHandleW(nullptr),nullptr);
    assert(frame);
    mark("created");
    tree=CreateWindowExW(0,WC_TREEVIEWW,nullptr,WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS,
             0,0,350,380,frame,HMENU(INT_PTR(18)),GetModuleHandleW(nullptr),nullptr);
    assert(tree && SetWindowSubclass(tree,observeCount,33,0));
    detail=CreateWindowExW(0,L"Static",L"Waiting",WS_CHILD|WS_VISIBLE|WS_DISABLED,
             350,0,250,100,frame,HMENU(INT_PTR(470)),GetModuleHandleW(nullptr),nullptr);
    assert(detail);
    // A confirmed empty set is different from a still-empty initializing control.
    loaded=CreateWindowExW(0,L"Static",L"Data ready",WS_CHILD|WS_VISIBLE|WS_DISABLED,
             350,150,240,40,frame,HMENU(INT_PTR(471)),GetModuleHandleW(nullptr),nullptr);
    assert(loaded);
    mark("children");
    if(scenario==2 || scenario==4 || scenario==6) {
        ShowWindow(frame,SW_SHOWNOACTIVATE);
        mark("visible-early");
    }
    if(scenario==3) {
        for(int i=0;i<64;++i) {
            HWND tip=CreateWindowExW(WS_EX_TOOLWINDOW,L"Static",L"",WS_POPUP|WS_VISIBLE,
                0,0,5,5,frame,nullptr,GetModuleHandleW(nullptr),nullptr);
            assert(tip && DestroyWindow(tip));
        }
    }
    if(scenario==4) {
        // Deliberately model a document whose content appears after the first response.
        assert(SetTimer(frame,77,65,nullptr));
        SetPropW(frame,L"SC2V11Later",HANDLE(INT_PTR(n+1)));
    } else fill(n);
    if(scenario==1) {
        assert(SetWindowTextW(frame,title));
        mark("title-final");
    }
    if(scenario==5) {
        notice=CreateWindowExW(WS_EX_TOOLWINDOW,L"Static",L"Messages - StarCraft II Editor",
                WS_POPUP|WS_VISIBLE,100,100,210,90,frame,nullptr,GetModuleHandleW(nullptr),nullptr);
        assert(notice);
    }
    if(scenario!=2 && scenario!=4 && scenario!=6) ShowWindow(frame,SW_SHOWNOACTIVATE);
    mark("show-return");
    if(first) TreeView_SelectItem(tree,nullptr);
    EnableWindow(detail,FALSE);
    mark("return");
}

static LRESULT CALLBACK controller(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
        case open:
            assert(!frame && wp<=6 && lp>=0 && lp<=50000);
            ++roundNumber;
            scenario=int(wp);
            mark("command");
            construct(static_cast<int>(lp));
            return 0;
        case dismiss:
            mark("total-queries",countReads);
            drop();
            flush();
            SetEvent(ready);
            return 0;
        case stow:
            assert(frame);
            ShowWindow(frame,SW_HIDE);
            mark("hidden");
            SetEvent(ready);
            return 0;
        case resume:
            assert(frame);
            mark("return-command");
            ShowWindow(frame,SW_SHOWNOACTIVATE);
            mark("reshown");
            return 0;
        case recycle:
            drop();
            construct(static_cast<int>(lp));
            SetEvent(ready);
            return 0;
        case pulse:
            mark("pulse");
            return 1;
        case done:
            drop();
            flush();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
} // namespace fixture

int wmain(int argc,wchar_t**argv) {
    using namespace fixture;
    if(argc!=4) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,path,wcslen(path))!=0 || wcscmp(current,argv[1])) return 3;
    prefix=current;
    ready=OpenEventW(EVENT_MODIFY_STATE,FALSE,(prefix+L"-ready").c_str());
    if(!ready) return 4;
    if(_wfopen_s(&outFile,argv[2],L"wx") || !outFile) return 5;

    QueryPerformanceFrequency(&hz);
    marks.reserve(1024);
    fprintf(outFile,"round,scenario,generation,event,qpc,value\n");
    INITCOMMONCONTROLSEX icc{sizeof(icc),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&icc));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=controller;
    cls.lpszClassName=hostClass;
    assert(RegisterClassW(&cls));
    cls.lpszClassName=L"SC2V11FixtureModule";
    cls.lpfnWndProc=module;
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    host=CreateWindowW(hostClass,prefix.c_str(),0,0,0,0,0,nullptr,nullptr,cls.hInstance,nullptr);
    assert(host);
    FILE* report=nullptr;
    if(_wfopen_s(&report,argv[3],L"wx")||!report) return 6;
    fprintf(report,"%llu %llu\n",(unsigned long long)(UINT_PTR)host,(unsigned long long)hz.QuadPart);
    fclose(report);
    SetEvent(ready);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        if(msg.message==WM_TIMER && msg.hwnd==frame && msg.wParam==77) {
            KillTimer(frame,77);
            int n=int(INT_PTR(RemovePropW(frame,L"SC2V11Later")))-1;
            assert(n>=0 && n<=50000);
            fill(n);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(host);
    CloseHandle(ready);
    fclose(outFile);
    return 0;
}
