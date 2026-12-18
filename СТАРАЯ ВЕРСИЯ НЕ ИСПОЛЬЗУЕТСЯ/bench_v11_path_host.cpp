// An isolated host for paired cold and repeated navigation. No editor or real files.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <catalog_controls.h>
#include <cassert>
#include <psapi.h>
#include <cwchar>
#include <cstdio>
namespace host {
using Tick=unsigned long long;
static HWND root{},target{},dependent{};
static unsigned selected{},notices{},external{},writes{};
constexpr wchar_t prefix[]=L"SC2V11-Lab-";
static Tick qpc() {
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}
static Tick cycles() {
    ULONG64 n=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&n));
    return n;
}
static void memory() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb=sizeof(m);
    auto h=GetCurrentProcess();
    assert(K32GetProcessMemoryInfo(h,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)));
    DWORD handles=0;
    assert(GetProcessHandleCount(h,&handles));
    printf(" %llu %llu %lu %lu %lu",Tick(m.PrivateUsage),Tick(m.PeakWorkingSetSize),
           handles,GetGuiResources(h,GR_GDIOBJECTS),GetGuiResources(h,GR_USEROBJECTS));
}

static LRESULT CALLBACK observe(int code,WPARAM wp,LPARAM lp) {
#ifdef PATH_LOCAL
    if(code==HCBT_CREATEWND && wp && lp) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs) catalog::dispatch::created(reinterpret_cast<HWND>(wp),*event->lpcs);
    }
#else
    if(code==HC_ACTION && lp) {
        auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
#ifdef PATH_NINE
        catalog::observe(m);
#else
        catalog::observeWindow(m);
#endif
    }
#endif
    return CallNextHookEx(nullptr,code,wp,lp);
}

static LRESULT CALLBACK owner(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(target && n->hwndFrom==target && n->code==TVN_SELCHANGEDW) {
            auto change=reinterpret_cast<NMTREEVIEWW*>(lp);
            if(change->itemNew.hItem) {
                ++notices;
                selected=static_cast<unsigned>(change->itemNew.lParam);
                if(dependent) {
                    assert(SetWindowTextW(dependent,std::to_wstring(selected).c_str()));
                    ++writes;
                }
            }
        }
    }
    if(msg==WM_APP+10) {
        wchar_t value[32]{};
        assert(GetWindowTextW(dependent,value,32));
        return _wtoi(value);
    }
    return DefWindowProcW(h,msg,wp,lp);
}

HTREEITEM insert(HWND h,HTREEITEM parent,const std::wstring& label,unsigned value) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    x.item.lParam=LPARAM(value);
    x.item.pszText=const_cast<wchar_t*>(label.c_str());
    auto item=TreeView_InsertItem(h,&x);
    assert(item);
    return item;
}

void run(int n,int depth,int width,int flags,int arm) {
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=owner;
    cls.lpszClassName=L"SC2V11PathHost";
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    const bool late=(flags&1)!=0,editable=(flags&2)!=0,multi=(flags&4)!=0;
    const bool triggers=(flags&8)!=0,visible=(flags&16)!=0,hold=(flags&32)!=0;
    auto title=triggers?L"Triggers - [Offline.SC2Map] - StarCraft II Editor":
                        L"UI - [Offline.SC2Map] - StarCraft II Editor";
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
#ifdef PATH_LOCAL
    constexpr int type=WH_CBT;
#else
    constexpr int type=WH_CALLWNDPROC;
#endif
    HHOOK hook=nullptr;
    if(arm) {
        hook=SetWindowsHookExW(type,observe,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    auto c0=cycles(),start=qpc();
    root=CreateWindowW(cls.lpszClassName,late?L"Loading":title,WS_OVERLAPPEDWINDOW,
                 20,30,640,420,nullptr,nullptr,cls.hInstance,nullptr);
    assert(root);
    auto make=[&](bool show){
        auto h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|TVS_HASBUTTONS|(editable?TVS_EDITLABELS:0)|
                    (show?WS_VISIBLE:0),4,4,392,340,root,HMENU(INT_PTR(triggers?28:18)),cls.hInstance,nullptr);
        assert(h);
        return h;
    };
    target=make(true);
    HWND spare=multi?make(false):nullptr;
    dependent=CreateWindowW(L"Static",L"0",WS_CHILD|WS_VISIBLE,410,12,120,28,root,
                            HMENU(INT_PTR(60)),cls.hInstance,nullptr);
    assert(dependent);
    if(visible) ShowWindow(root,SW_SHOWNOACTIVATE);
    if(hold) SendMessageW(target,WM_SETREDRAW,FALSE,0);
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_REQUIRE_FORWARD",nullptr,0)) {
        auto record=catalog::dispatch::active.find(target);
        assert(record && record->forwarded);
    }
#endif
    auto before=qpc();
    const int stride=depth+width,groups=n/stride;
    HTREEITEM parent=nullptr,other=nullptr,first=nullptr;
    for(int i=0;i<n;++i) {
        const int group=i/stride,pos=i%stride;
        if(!pos) parent=other=TVI_ROOT;
        auto name=!pos?L"Раздел "+std::to_wstring(group):
                  pos<depth?L"Уровень "+std::to_wstring(pos):
                            L"Объект "+std::to_wstring(pos-depth);
        auto node=insert(target,parent,name,i+1);
        auto alt=spare?insert(spare,other,name,i+1):nullptr;
        if(!first) first=node;
        if(pos<depth){parent=node;other=alt;}
    }
    auto after=qpc();
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_REQUIRE_BATCH",nullptr,0)) {
        auto record=catalog::dispatch::active.find(target);
        assert(record && !!record->frame==(n>=64 && !late && !editable && !visible && !hold));
    }
#endif
    if(hold) SendMessageW(target,WM_SETREDRAW,TRUE,0);
    if(late) assert(SetWindowTextW(root,title));
    if(!visible) ShowWindow(root,SW_SHOWNOACTIVATE);
    UpdateWindow(root);
    assert(IsWindowVisible(target));
    auto shown=qpc();
    TreeView_SelectItem(target,nullptr);
    assert(TreeView_SelectItem(target,first) && TreeView_GetSelection(target)==first);
    assert(selected==1 && notices==writes && notices>0);
    auto choice=qpc(),c1=cycles();
    const bool connected=GetPropW(target,catalog::navigationProperty)!=nullptr;
    printf("%lu %lu %llu %llu %llu %d %d %llu %llu %llu %llu %llu %llu",
        GetCurrentProcessId(),GetCurrentThreadId(),Tick(root),Tick(target),Tick(hz.QuadPart),groups,
        int(connected),start,before,after,shown,choice,c1-c0);
    memory();
    printf("\n");
    fflush(stdout);
    auto timer=SetTimer(nullptr,0,60000,nullptr);
    assert(timer);
    MSG msg{};
    bool done=false;
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        if(msg.hwnd==root && msg.message==WM_CLOSE) {done=true;break;}
        if(!msg.hwnd && msg.message==WM_TIMER && msg.wParam==timer) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(nullptr,timer);
    assert(done);
    bool attached=GetPropW(target,catalog::navigationProperty)!=nullptr;
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_REQUIRE_ACTIVE",nullptr,0))
        assert(catalog::opened::windows.find(target));
#endif
    bool literal=GetPropW(target,L"SC2AccelSelectedPathV10")!=nullptr;
    bool certified=GetPropW(target,L"SC2AccelCandidatePathV11")!=nullptr;
    assert(notices==writes && TreeView_GetCount(target)==unsigned(n));
    auto stop=qpc(),c2=cycles();
    assert(DestroyWindow(root));
    auto end=qpc(),c3=cycles();
#ifdef PATH_LOCAL
    assert(!catalog::opened::windows.count);
#endif
    if(hook) assert(UnhookWindowsHookEx(hook));
    printf("%d %d %d %u %u %llu %llu %llu %llu",int(attached),int(literal),int(certified),
           notices,selected,stop,end,c2-c1,c3-c2);
    memory();
    printf("\n");
}
}
int wmain(int argc,wchar_t**argv) {
    if(argc!=7) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,host::prefix,wcslen(host::prefix)) || wcscmp(current,argv[1])) return 3;
    int n=_wtoi(argv[2]),depth=_wtoi(argv[3]),width=_wtoi(argv[4]),flags=_wtoi(argv[5]),arm=_wtoi(argv[6]);
    if(n<8 || n>50000 || depth<1 || depth>32 || width<3 || width>4096 ||
       n<depth+width || flags<0 || flags>63 || arm<0 || arm>1) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    host::run(n,depth,width,flags,arm);
    return 0;
}
