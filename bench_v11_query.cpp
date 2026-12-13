// Query an actual tree owned by the current UI thread on an isolated test desktop.
// Separates path lookup, selection and live confirmation from Python transport.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace measurements {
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
static SIZE_T bytes() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb=sizeof(m);
    auto self=GetCurrentProcess();
    assert(K32GetProcessMemoryInfo(self,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)));
    return m.PrivateUsage;
}
static HWND detail=nullptr,tree=nullptr;
static unsigned selected=0,notices=0;

static LRESULT CALLBACK owner(HWND frame,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_NCDESTROY) {
        assert(RemoveWindowSubclass(frame,owner,key));
    }
    if(code==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->code==TVN_SELCHANGEDW && n->hwndFrom==tree) {
            auto change=reinterpret_cast<const NMTREEVIEWW*>(lp);
            if(change->itemNew.hItem) {
                selected=static_cast<unsigned>(change->itemNew.lParam);
                ++notices;
                assert(SetWindowTextW(detail,std::to_wstring(selected).c_str()));
            }
        }
    }
    return DefSubclassProc(frame,code,wp,lp);
}

static HTREEITEM first(HTREEITEM parent,const std::wstring& label,unsigned value) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_FIRST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    x.item.lParam=LPARAM(value);
    x.item.pszText=const_cast<wchar_t*>(label.c_str());
    auto r=TreeView_InsertItem(tree,&x);
    assert(r);
    return r;
}

static std::wstring heading(unsigned group,unsigned level) {
    return level?L"Группа "+std::to_wstring(level):L"Раздел "+std::to_wstring(group);
}
static std::wstring label(unsigned member) {
    return L"Имя "+std::to_wstring(member)+L" \U0001f600";
}

struct Request {
    HTREEITEM expected;
    unsigned number;
    std::wstring path;
};

struct Result {
    Tick lookup,select,verify,cpu;
    unsigned value;
    bool found;
};

static void run(int id,unsigned groups,unsigned depth,unsigned width,unsigned runs,unsigned route) {
    const auto total=groups*(width+depth);
    const auto frame=root(id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                               L"Triggers - [Test.SC2Map] - StarCraft II Editor");
    assert(SetWindowSubclass(frame,owner,809,0));
    tree=child(frame,WC_TREEVIEWW,id,TVS_HASBUTTONS);
    detail=child(frame,L"Static",999,0);
    assert(MoveWindow(detail,435,10,140,26,FALSE));
    assert(catalog::dispatch::active.find(tree)->forwarded);
    std::vector<HTREEITEM> nodes(width*groups);
    std::vector<Request> requests;
    std::vector<Result> results;
    results.reserve(runs);
    requests.reserve(runs);
    SendMessageW(tree,WM_SETREDRAW,FALSE,0);
    auto fillStart=now();
    for(auto g=groups;g-->0;) {
        auto parent=TVI_ROOT;
        for(unsigned i=0;i<depth;++i) parent=first(parent,L" "+heading(g,i)+L" ",1+g*(width+depth)+i);
        for(auto j=width;j-->0;)
            nodes[g*width+j]=first(parent,label(j),1+g*(width+depth)+depth+j);
    }
    auto fill=now()-fillStart;
    SendMessageW(tree,WM_SETREDRAW,TRUE,0);
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    UpdateWindow(frame);
    UpdateWindow(tree);
    assert(TreeView_GetCount(tree)==total && !GetPropW(tree,catalog::navigationProperty));
    assert(TreeView_SelectItem(tree,TreeView_GetRoot(tree)));
    auto initial=TreeView_GetSelection(tree);
    assert(initial);
    for(unsigned i=0;i<runs;++i) {
        const auto g=route==0?0:route==1?i%groups:(i%4)%groups;
        const auto j=route==2?(i%4)%width:(i*37+7)%width;
        std::wstring path;
        for(unsigned k=0;k<depth;++k) {
            path+=heading(g,k);
            path.push_back(0);
        }
        path+=label(j);
        requests.push_back({nodes[g*width+j],1+g*(width+depth)+depth+j,std::move(path)});
    }
    bool firstOnly=GetEnvironmentVariableW(L"SC2_V11_QUERY_FIRST",nullptr,0)>0;
    bool cold=GetEnvironmentVariableW(L"SC2_V11_QUERY_COLD",nullptr,0)>0;
    auto baseline=bytes();
    auto begin=now();
    late(tree,total);
    auto attached=now();
    assert(GetPropW(tree,catalog::navigationProperty) && GetPropW(tree,catalog::candidatePathProperty));
    auto module=catalog::opened::windows.find(tree);
    assert(module && module->fixedLabels && module->navigation && !module->defer);
    for(const auto& r:requests) {
        // Artificial invalidation deliberately excludes recycling previous labels.
        // No changes to the control itself or the measured requests.
        if(cold) module->paths.reset();
        auto prior=TreeView_GetSelection(tree);
        auto count=notices;
        auto c0=cycles();
        auto a=now();
        auto value=query(tree,catalog::candidatePathTag,r.path);
        auto b=now();
        assert(TreeView_GetSelection(tree)==prior && notices==count);
        assert(!value || value==r.expected);
        const bool pick=value && (!firstOnly || results.empty());
        if(pick) {
            assert(TreeView_SelectItem(tree,value));
        }
        auto c=now();
        if(pick) {
            assert(query(tree,catalog::verifyPathTag,r.path)==value);
            assert(TreeView_GetSelection(tree)==value && selected==r.number);
            assert(notices==count+unsigned(prior!=value));
            wchar_t out[32]{};
            assert(GetWindowTextW(detail,out,_countof(out)) && out==std::to_wstring(r.number));
        }
        auto d=now();
        if(!pick) assert(TreeView_GetSelection(tree)==prior && notices==count);
        auto c1=cycles();
        results.push_back({b-a,c-b,d-c,c1-c0,r.number,!!value});
    }
    auto used=bytes();
    auto paths=module->paths;
    const auto slots=paths?paths->slots:0;
    const auto visits=paths?paths->last:0;
    paths.reset();
    assert(TreeView_GetCount(tree)==total);
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.count && !catalog::dispatch::active.find(tree));
    auto end=bytes();
    printf("%llu %llu %llu %llu %llu %llu %llu\n",fill,attached-begin,
           Tick(baseline),Tick(used),Tick(end),Tick(slots),Tick(visits));
    for(auto& row:results) printf("%llu %llu %llu %llu %u %u\n",row.lookup,row.select,row.verify,
                                 row.cpu,row.value,unsigned(row.found));
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=8) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    int id=_wtoi(argv[2]);
    unsigned groups=_wtoi(argv[3]),depth=_wtoi(argv[4]),width=_wtoi(argv[5]);
    unsigned runs=_wtoi(argv[6]),route=_wtoi(argv[7]);
    if((id!=18 && id!=28) || !groups || groups>50000 || depth>47 || !width || width>50000 ||
       groups*(depth+width)>50000 || (!depth && groups!=1) || !runs || runs>1000 || route>2) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),measurements::Tick(hz.QuadPart));
    measurements::run(id,groups,depth,width,runs,route);
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
