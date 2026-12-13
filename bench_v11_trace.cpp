// Private standard-control host. Never connects to another process or the Default desktop.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <catalog_controls.h>
#include <cassert>
#include <cstdint>
#include <cwchar>
#include <string>
#include <array>
namespace {
using Tick=unsigned long long;
Tick qpc() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<Tick>(t.QuadPart);
}
Tick cycles() {
    ULONG64 result=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&result));
    return result;
}
#ifdef V11_SLICES
Tick threadTime() {
    FILETIME creation{},exitTime{},kernel{},user{};
    assert(GetThreadTimes(GetCurrentThread(),&creation,&exitTime,&kernel,&user));
    auto number=[](FILETIME v){return (Tick(v.dwHighDateTime)<<32)|v.dwLowDateTime;};
    return number(kernel)+number(user);
}
void calibrate(Tick hz) {
    auto begin=qpc();
    Sleep(30);
    auto after=qpc();
    while(qpc()-after<hz/100) YieldProcessor();
    printf("cal,%llu,%llu,%llu\n",begin,after,qpc());
}
#endif
int mode=0;
unsigned selected=0;
HTREEITEM expect=nullptr;
HWND tree=nullptr;
bool connected=false;
constexpr wchar_t lab[]=L"SC2V11-Lab-";
constexpr wchar_t host[]=L"SC2V11Trace";
#ifdef V11_LOCAL
static LRESULT CALLBACK localCreate(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp) {
        auto e=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(e->lpcs) catalog::dispatch::created(reinterpret_cast<HWND>(wp),*e->lpcs);
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
#endif
#ifdef V11_CREATED
#include "bench_v11_created.h"
#endif
LRESULT CALLBACK procedure(HWND h,UINT m,WPARAM wp,LPARAM lp) {
    if(m==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->hwndFrom==tree && n->code==TVN_SELCHANGEDW && expect &&
           reinterpret_cast<NMTREEVIEWW*>(lp)->itemNew.hItem==expect) ++selected;
    }
    return DefWindowProcW(h,m,wp,lp);
}
LRESULT CALLBACK self(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp && mode>1) {
        auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
#ifdef V11_REFERENCE
        catalog::observeWindow(m);
#else
        if(mode==2) catalog::observeWindow(m);
        else catalog::measuredWindow(m);
#endif
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
void cycle(unsigned count,unsigned flags,unsigned index) {
    selected=0;
    expect=nullptr;
    auto c0=cycles(),start=qpc();
    bool triggers=(flags&1)!=0,show=(flags&2)!=0,late=(flags&4)!=0;
    bool editable=(flags&8)!=0,redraw=(flags&16)!=0;
    auto title=triggers?L"Triggers - [Synthetic.SC2Map] - StarCraft II Editor":
                        L"UI - [Synthetic.SC2Map] - StarCraft II Editor";
    auto app=GetModuleHandleW(nullptr);
    auto h=CreateWindowW(host,late?L"Loading":title,WS_OVERLAPPEDWINDOW,
                 20,30,640,420,nullptr,nullptr,app,nullptr);
    assert(h);
    tree=CreateWindowW(WC_TREEVIEWW,L"",WS_VISIBLE|WS_CHILD|TVS_HASBUTTONS|
               (editable?TVS_EDITLABELS:0),4,4,300,340,h,
               HMENU(INT_PTR(triggers?28:18)),app,nullptr);
    assert(tree);
    if(show) ShowWindow(h,SW_SHOWNOACTIVATE);
    if(redraw) SendMessageW(tree,WM_SETREDRAW,FALSE,0);
    TVINSERTSTRUCTW x{};
    x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    HTREEITEM first=nullptr,parent=TVI_ROOT,last=nullptr;
    std::wstring name=L"Example";
    auto before=qpc();
    for(unsigned i=0;i<count;++i) {
        x.hParent=(i%25)?parent:TVI_ROOT;
        x.item.lParam=static_cast<LPARAM>(i+1);
        x.item.pszText=name.data();
        last=TreeView_InsertItem(tree,&x);
        assert(last);
        if(!i) first=last;
        if(!(i%25)) parent=last;
    }
    auto after=qpc();
#ifdef V11_LOCAL
    auto held=catalog::dispatch::batch::holding;
    assert(held==unsigned(catalog::dispatch::batch::enabled() && count>=catalog::dispatch::batch::threshold &&
                          !show && !late && !editable && !redraw && catalog::feature(L"SC2_V11_LABELS") &&
                          catalog::feature(triggers?L"SC2_V11_TRIGGERS":L"SC2_V11_UI")));
#endif
    if(redraw) SendMessageW(tree,WM_SETREDRAW,TRUE,0);
    if(late) assert(SetWindowTextW(h,title));
    if(!show) ShowWindow(h,SW_SHOWNOACTIVATE);
    assert(IsWindowVisible(tree));
    UpdateWindow(h);
    auto visible=qpc();
    expect=first;
    selected=0;
    TreeView_SelectItem(tree,nullptr);
    assert(TreeView_SelectItem(tree,first));
    assert(TreeView_GetSelection(tree)==first && selected==1);
    auto choice=qpc();
    assert(TreeView_GetCount(tree)==count && TreeView_GetRoot(tree)==first);
#ifdef V11_LOCAL
    auto r=catalog::dispatch::active.find(tree);
    if(catalog::feature(triggers?L"SC2_V11_TRIGGERS":L"SC2_V11_UI")) {
        assert(r && r->inserts==count &&
               r->labels.literal==(!editable && catalog::feature(L"SC2_V11_LABELS")));
    } else assert(!r);
    assert(!catalog::dispatch::batch::holding);
#endif
    TVITEMW result{};
    result.hItem=last;
    result.mask=TVIF_PARAM;
    assert(TreeView_GetItem(tree,&result) && result.lParam==static_cast<LPARAM>(count));
    assert(DestroyWindow(h));
#ifdef V11_LOCAL
    assert(!catalog::dispatch::active.find(tree));
#endif
    tree=nullptr;
    auto end=qpc(),c1=cycles();
    printf("%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",index,start,before,after,visible,choice,end,c1-c0);
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=6) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab,wcslen(lab)) || wcscmp(current,argv[1])) return 3;
    mode=_wtoi(argv[2]);
    int count=_wtoi(argv[3]),flags=_wtoi(argv[4]),rounds=_wtoi(argv[5]);
    if(mode<0 || mode>7 || count<=0 || count>50000 || flags<0 || flags>31 ||
       rounds<=0 || rounds>400) return 4;
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=host;
    cls.lpfnWndProc=procedure;
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
#ifndef V11_REFERENCE
    if(mode>=5) {
        connected=catalog::diagnostic::session.connect();
        assert(connected);
    }
#endif
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),
           static_cast<Tick>(hz.QuadPart),int(connected));
    HHOOK hook=nullptr;
    if(mode) {
#ifdef V11_LOCAL
        hook=SetWindowsHookExW(WH_CBT,localCreate,nullptr,GetCurrentThreadId());
#elif defined(V11_CREATED)
        hook=SetWindowsHookExW(WH_CBT,created_lab::creating,nullptr,GetCurrentThreadId());
#else
        hook=SetWindowsHookExW(WH_CALLWNDPROC,self,nullptr,GetCurrentThreadId());
#endif
        assert(hook);
    }
    catalog::trace(nullptr,"extension-ready");
#ifdef V11_SLICES
    calibrate(hz.QuadPart);
    for(int i=0;i<rounds;++i) {
        auto before=threadTime();
        cycle(count,flags,i);
        printf("cpu,%d,%llu\n",i,threadTime()-before);
    }
#else
    for(int i=0;i<rounds;++i) cycle(count,flags,i);
#endif
    if(hook) assert(UnhookWindowsHookEx(hook));
#ifdef V11_CREATED
    if(mode>=2) {
        auto x=created_lab::counts;
        if(x.installed!=unsigned(rounds) || x.inserts!=unsigned(rounds*count) ||
                x.dead!=unsigned(rounds) || x.created!=unsigned(rounds) || x.external) {
            printf("Mismatch %u %u %u %u %u %u %u %u\n",x.candidate,x.recognized,x.installed,
                    x.created,x.inserts,x.dead,x.miss,x.external);
            return 15;
        }
    }
#endif
#ifndef V11_REFERENCE
    if(mode==7) {
        for(int i=0;i<9000;++i) catalog::trace(nullptr,"capacity-test",i);
    }
    if(connected) catalog::diagnostic::session.disconnect();
#endif
    return 0;
}
