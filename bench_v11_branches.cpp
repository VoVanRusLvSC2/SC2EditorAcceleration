// Cost of handling unopened branches. Isolated Win32 controls owned by this process.
// Optional policies are selected by a private test build, never in the editor.
#define V11_SORT_LAB
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace branches {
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
static Tick bytes() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb=sizeof(m);
    auto self=GetCurrentProcess();
    assert(K32GetProcessMemoryInfo(self,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)));
    return Tick(m.PrivateUsage);
}
static HWND detail=nullptr,tree=nullptr;
static unsigned notices=0,expanded=0,removed=0;
static HTREEITEM selected=nullptr;
static LRESULT CALLBACK owner(HWND frame,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_NCDESTROY) assert(RemoveWindowSubclass(frame,owner,key));
    if(code==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->hwndFrom==tree) {
            if(n->code==TVN_SELCHANGEDW) {
                auto change=reinterpret_cast<const NMTREEVIEWW*>(lp);
                selected=change->itemNew.hItem;
                if(selected) {
                    ++notices;
                    std::wstring label;
                    assert(catalog::catalogLabel(tree,selected,label));
                    assert(SetWindowTextW(detail,label.c_str()));
                }
            }
            if(n->code==TVN_ITEMEXPANDEDW) ++expanded;
            if(n->code==TVN_DELETEITEMW) ++removed;
        }
    }
    return DefSubclassProc(frame,code,wp,lp);
}
static HTREEITEM insert(HTREEITEM parent,std::wstring& label) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT;
    x.item.pszText=label.data();
    auto r=TreeView_InsertItem(tree,&x);
    assert(r);
    return r;
}
static catalog::Tree* current() {
    if(auto p=catalog::opened::windows.find(tree)) return p;
    DWORD_PTR context=0;
    if(!GetWindowSubclass(tree,catalog::treeProc,1,&context)) return nullptr;
    return reinterpret_cast<catalog::Tree*>(context);
}
static void drain() {
    MSG msg{};
    unsigned count=0;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        assert(++count<10000);
        DispatchMessageW(&msg);
    }
}
static std::wstring label(unsigned n,bool root) {
    auto number=std::to_wstring(n);
    return std::wstring(root?L"Раздел ":L"Объект ")+std::wstring(6-number.size(),L'0')+number+L" \U0001f600";
}
static void check(HTREEITEM h,const std::wstring& text) {
    std::wstring actual;
    assert(catalog::catalogLabel(tree,h,actual) && actual==text);
}
static std::wstring path(const std::wstring& a,const std::wstring& b) {
    return a+wchar_t(0)+b;
}

static void trial(int id,unsigned mode,unsigned groups,unsigned stride,unsigned action) {
    const auto count=groups*stride;
    const auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                            L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    const bool early=mode>=2;
    const bool deferred=early && !catalog::experiment(catalog::EagerText);
    const bool capture=early && catalog::experiment(catalog::CaptureNames);
    const bool reserve=mode==3;
    std::vector<std::wstring> values(count);
    std::vector<HTREEITEM> nodes(count);
    for(unsigned i=0;i<count;++i) {
        const auto pos=i%stride;
        values[i]=label(pos?stride-pos:i/stride,!pos);
    }
    auto initialBytes=bytes();
    auto cpu0=cycles();
    auto start=now();
    const auto frame=root(title);
    assert(SetWindowSubclass(frame,owner,809,0));
    tree=child(frame,WC_TREEVIEWW,id,TVS_HASBUTTONS);
    detail=child(frame,L"Static",999,0);
    assert(MoveWindow(detail,435,10,140,26,FALSE));
    if(mode) assert(catalog::dispatch::active.find(tree)->forwarded);
    auto created=now();
    if(early) {
        late(tree,0);
        auto module=current();
        assert(module && module->defer==deferred);
        assert(bool(module->captured)==capture && module->fixedLabels==!deferred);
        if(reserve) {
            // Optimistic upper bound: a host with exact knowledge of the final shape.
            assert(deferred);
            module->pending.reserve(count-groups);
            module->pendingChildren.reserve(groups);
        }
    } else assert(!current());
    unsigned sorts=0,heldBefore=0,heldAfter=0;
    auto inBatch=[] {
        auto slot=catalog::dispatch::active.find(tree);
        return slot && slot->frame;
    };
    const bool sorted=action==1 || action==3;
    auto begin=now();
    for(unsigned i=0;i<count;++i) {
        const auto pos=i%stride;
        nodes[i]=insert(pos?nodes[i-pos]:TVI_ROOT,values[i]);
        if(action==3 && pos+1==stride) {
            ++sorts;
            if(inBatch()) ++heldBefore;
            assert(TreeView_SortChildren(tree,nodes[i-pos],FALSE));
            if(inBatch()) ++heldAfter;
        }
    }
    auto filled=now();
    auto memAfterFill=bytes();
    auto state=current();
    const auto held=state?state->pending.size():0;
    const auto recorded=state && state->captured?state->captured->items:0;
    assert(held==(deferred && action!=3?count-groups:0));
    assert(recorded==(capture?count:0));
    assert(TreeView_GetCount(tree)==count && !IsWindowVisible(tree));
    auto sortStart=now();
    if(action==1) {
        for(unsigned i=0;i<count;i+=stride) assert(TreeView_SortChildren(tree,nodes[i],FALSE));
    }
    if(action==2) {
        for(unsigned i=0;i<100;++i) {
            const unsigned pos=(i%groups)*stride+1;
            values[pos]=label(100000+i,false);
            rename(tree,nodes[pos],values[pos].c_str());
            check(nodes[pos],values[pos]);
        }
    }
    auto arranged=now();
    const auto rest=state?state->pending.size():0;
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    UpdateWindow(frame);
    UpdateWindow(tree);
    drain();
    auto shown=now();
    assert(!inBatch() && IsWindowVisible(tree));
    auto first=nodes[sorted?stride-1:1];
    const auto& expected=values[sorted?stride-1:1];
    assert(TreeView_GetRoot(tree)==nodes[0]);
    assert(TreeView_GetChild(tree,nodes[0])==first);
    assert(TreeView_Expand(tree,nodes[0],TVE_EXPAND));
    auto revealed=now();
    assert(TreeView_SelectItem(tree,first));
    UpdateWindow(tree);
    UpdateWindow(detail);
    drain();
    assert(selected==first && TreeView_GetSelection(tree)==first && notices && expanded);
    RECT bounds{};
    assert(TreeView_GetItemRect(tree,first,&bounds,TRUE) && bounds.top>=0 && bounds.bottom<=370);
    wchar_t currentLabel[128]{};
    assert(GetWindowTextW(detail,currentLabel,_countof(currentLabel)) && currentLabel==expected);
    check(first,expected);
    auto used=now();
    auto cpu1=cycles();
    auto activeMemory=bytes();
    auto attach=now();
    if(mode && !early) late(tree,count);
    auto queryStart=now();
    state=current();
    assert(!!state==!!mode);
    if(mode) assert(state->fixedLabels==!deferred && state->defer==deferred);
    const auto afterOpen=state?state->pending.size():0;
    const auto other=count-stride;
    auto firstQuery=path(values[other],values[other+1]);
    if(mode) assert(query(tree,catalog::navigationTag,firstQuery)==nodes[other+1]);
    auto resolved=now();
    assert(TreeView_GetSelection(tree)==first);
    assert(TreeView_Expand(tree,nodes[other],TVE_EXPAND));
    assert(TreeView_SelectItem(tree,nodes[other+1]));
    UpdateWindow(tree);
    UpdateWindow(detail);
    drain();
    assert(TreeView_GetSelection(tree)==nodes[other+1] && selected==nodes[other+1]);
    assert(GetWindowTextW(detail,currentLabel,_countof(currentLabel)) && currentLabel==values[other+1]);
    auto second=now();
    auto cpu2=cycles();
    auto usedMemory=bytes();
    // 100 same-thread checks in other groups. Compare actual leaf identity every time.
    std::array<Tick,100> lookup{};
    for(unsigned i=0;i<lookup.size();++i) {
        const unsigned base=(i*17%groups)*stride;
        const unsigned goal=base+1+(i*7%(stride-1));
        auto request=path(values[base],values[goal]);
        if(mode) {
            auto a=now();
            assert(query(tree,catalog::navigationTag,request)==nodes[goal]);
            lookup[i]=now()-a;
        }
        check(nodes[goal],values[goal]);
    }
    assert(TreeView_GetCount(tree)==count && TreeView_GetSelection(tree)==nodes[other+1]);
    assert(TreeView_GetItemState(tree,nodes[0],TVIS_EXPANDED)&TVIS_EXPANDED);
    if(sorted) {
        for(unsigned i=0;i<count;i+=stride) {
            auto node=TreeView_GetChild(tree,nodes[i]);
            for(unsigned j=stride;j-->1;) {
                assert(node==nodes[i+j]);
                node=TreeView_GetNextSibling(tree,node);
            }
            assert(!node);
        }
    }
    auto close=now();
    assert(DestroyWindow(frame));
    auto end=now();
    assert(!catalog::opened::windows.count && !catalog::dispatch::active.find(tree));
    assert(removed==count);
    printf("%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu\n",
        start,created,begin,filled,sortStart,arranged,shown,revealed,used,attach,queryStart,resolved,
        second,close,end);
    printf("%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %u %u %u\n",
        initialBytes,memAfterFill,activeMemory,usedMemory,bytes(),cpu1-cpu0,cpu2-cpu0,
        Tick(held),Tick(recorded),Tick(rest),Tick(afterOpen),notices,expanded,removed);
    if(action==3) printf("%u %u %u\n",sorts,heldBefore,heldAfter);
    for(auto time:lookup) printf("%llu ",time);
    printf("\n");
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=7) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    int id=_wtoi(argv[2]);
    unsigned mode=_wtoi(argv[3]),groups=_wtoi(argv[4]),stride=_wtoi(argv[5]),action=_wtoi(argv[6]);
    if((id!=18 && id!=28) || mode>3 || groups<2 || groups>4000 || stride<3 || stride>4096 ||
       groups*stride>50000 || action>3) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    HHOOK hook=nullptr;
    if(mode) {
        hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),branches::Tick(hz.QuadPart));
    branches::trial(id,mode,groups,stride,action);
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
