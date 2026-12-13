// Cost of selection, scrolling, text notification and paint in a real Win32 tree.
// Only private controls. No interaction with the editor or another process.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace choose {
using namespace lab;
using Tick=unsigned long long;
static Tick now() {
    LARGE_INTEGER q{};
    assert(QueryPerformanceCounter(&q));
    return q.QuadPart;
}
static Tick cycles() {
    ULONG64 n=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&n));
    return n;
}
static HWND detail=nullptr,tree=nullptr;
static unsigned selected=0,notices=0,expanded=0,paints=0;
static Tick writing=0,painting=0;
static LRESULT CALLBACK owner(HWND frame,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_NCDESTROY) assert(RemoveWindowSubclass(frame,owner,key));
    if(code==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->code==TVN_SELCHANGEDW && n->hwndFrom==tree) {
            auto change=reinterpret_cast<const NMTREEVIEWW*>(lp);
            if(change->itemNew.hItem) {
                auto a=now();
                selected=static_cast<unsigned>(change->itemNew.lParam);
                ++notices;
                assert(SetWindowTextW(detail,std::to_wstring(selected).c_str()));
                writing+=now()-a;
            }
        }
        if(n->code==TVN_ITEMEXPANDEDW && n->hwndFrom==tree) ++expanded;
    }
    return DefSubclassProc(frame,code,wp,lp);
}

static LRESULT CALLBACK paint(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_NCDESTROY) assert(RemoveWindowSubclass(h,paint,key));
    if(code!=WM_PAINT) return DefSubclassProc(h,code,wp,lp);
    ++paints;
    auto a=now();
    auto result=DefSubclassProc(h,code,wp,lp);
    painting+=now()-a;
    return result;
}

static void drain() {
    MSG msg{};
    unsigned count=0;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        assert(++count<10000);
        DispatchMessageW(&msg);
    }
}
static unsigned value(HTREEITEM h) {
    TVITEMW row{};
    row.mask=TVIF_PARAM;
    row.hItem=h;
    assert(h && TreeView_GetItem(tree,&row));
    return unsigned(row.lParam);
}
struct Result {
    Tick prepare,selection,write,verify,update,paint,cpu;
    unsigned number,changed,opened,draws,first,last;
    int y;
};

static void trial(int id,unsigned mode,unsigned route,unsigned count,unsigned events) {
    const auto frame=root(id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                               L"Triggers - [Test.SC2Map] - StarCraft II Editor");
    assert(SetWindowSubclass(frame,owner,809,0));
    tree=child(frame,WC_TREEVIEWW,id,TVS_HASBUTTONS);
    detail=child(frame,L"Static",999,0);
    assert(MoveWindow(detail,435,10,140,26,FALSE));
    if(mode && mode!=6) assert(catalog::dispatch::active.find(tree)->forwarded);
    std::vector<HTREEITEM> nodes(count);
    std::vector<Result> results;
    results.reserve(events);
    const auto stride=route==3?25u:1u;
    SendMessageW(tree,WM_SETREDRAW,FALSE,0);
    for(unsigned i=0;i<count;++i) {
        auto parent=i%stride?nodes[i-i%stride]:TVI_ROOT;
        nodes[i]=put(tree,parent,(L"Узел "+std::to_wstring(i+1)).c_str(),i+1);
    }
    SendMessageW(tree,WM_SETREDRAW,TRUE,0);
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    UpdateWindow(frame);
    UpdateWindow(tree);
    drain();
    assert(TreeView_GetCount(tree)==count && TreeView_GetVisibleCount(tree)>=8);
    assert(TreeView_SelectItem(tree,nodes[0]));
    drain();
    if(mode && mode!=6) {
        late(tree,count);
        assert(catalog::opened::windows.find(tree) && GetPropW(tree,catalog::candidatePathProperty));
    }
    if(mode==6) TreeView_SetExtendedStyle(tree,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
    auto initialTime=TreeView_GetScrollTime(tree);
    if(mode==3 || mode==4) TreeView_SetScrollTime(tree,mode==3?0u:1u);
    auto actualTime=TreeView_GetScrollTime(tree);
    const auto buffered=!!(TreeView_GetExtendedStyle(tree)&TVS_EX_DOUBLEBUFFER);
    printf("%u %u %u\n",unsigned(initialTime),unsigned(actualTime),unsigned(buffered));
    assert(SetWindowSubclass(tree,paint,123,0));
    RECT client{};
    assert(GetClientRect(tree,&client));
    for(unsigned i=0;i<events;++i) {
        const auto j=route==0?(i+1)%8:route==1?(i+1)%count:route==2?(i*37+7)%count:
                       ((i*3)%(count/stride))*stride+1+i%(stride-1);
        auto h=nodes[j];
        const auto prior=TreeView_GetSelection(tree);
        auto head=value(TreeView_GetFirstVisible(tree));
        auto n=notices,e=expanded;
        writing=painting=0;
        paints=0;
        auto c0=cycles();
        auto a=now();
        if(mode==2) TreeView_EnsureVisible(tree,h);
        auto b=now();
        assert(TreeView_SelectItem(tree,h));
        auto c=now();
        assert(TreeView_GetSelection(tree)==h && selected==j+1 && notices==n+unsigned(prior!=h));
        wchar_t out[32]{};
        assert(GetWindowTextW(detail,out,_countof(out)) && out==std::to_wstring(j+1));
        auto d=now();
        UpdateWindow(tree);
        UpdateWindow(detail);
        drain();
        auto f=now();
        auto cpu=cycles()-c0;
        RECT rect{};
        assert(TreeView_GetItemRect(tree,h,&rect,TRUE));
        assert(rect.bottom>0 && rect.top<client.bottom && TreeView_GetSelection(tree)==h);
        assert(value(h)==selected);
        auto end=value(TreeView_GetFirstVisible(tree));
        results.push_back({b-a,c-b,writing,d-c,f-d,painting,cpu,j+1,notices-n,expanded-e,
                           paints,head,end,rect.top});
    }
    if(mode==3 || mode==4) {
        TreeView_SetScrollTime(tree,initialTime);
        assert(TreeView_GetScrollTime(tree)==initialTime);
    }
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.count && !catalog::dispatch::active.find(tree));
    for(const auto& r:results) {
        printf("%llu %llu %llu %llu %llu %llu %llu %u %u %u %u %u %u %d\n",
            r.prepare,r.selection,r.write,r.verify,r.update,r.paint,r.cpu,
            r.number,r.changed,r.opened,r.draws,r.first,r.last,r.y);
    }
}
}
int wmain(int argc,wchar_t**argv) {
    if(argc!=7) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    int id=_wtoi(argv[2]);
    unsigned mode=_wtoi(argv[3]),route=_wtoi(argv[4]),count=_wtoi(argv[5]),events=_wtoi(argv[6]);
    if((id!=18 && id!=28) || mode>6 || route>3 || count<100 || count>5000 || count%25 ||
       !events || events>1000) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    HHOOK hook=nullptr;
    if(mode && mode!=6) {
        hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),choose::Tick(hz.QuadPart));
    choose::trial(id,mode,route,count,events);
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
