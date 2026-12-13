#ifdef SC2_TEST_V6
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif
// Standalone native Win32 workloads. No rendering, SC2 process, or real input.
#define main previous_v9_main
#include "bench_v9_controls.cpp"
#undef main
#include <numeric>
#include <random>
#include <cstdint>

namespace lab {
static thread_local bool withObserver=false;
struct ClearCheck {
    HWND h;
    unsigned notifications=0;
};
static LRESULT CALLBACK countClear(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR context) {
    auto& state=*reinterpret_cast<ClearCheck*>(context);
    if(msg==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->hwndFrom==state.h && (n->code==TVN_DELETEITEMW || n->code==TVN_DELETEITEMA))
            ++state.notifications;
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static thread_local size_t calls=0;
static LRESULT CALLBACK observeOnlyThisThread(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp) {
        ++calls;
#ifdef SC2_V10_TRIAL
        catalog::observeWindow(*reinterpret_cast<const CWPSTRUCT*>(lp));
#else
        catalog::observe(*reinterpret_cast<const CWPSTRUCT*>(lp));
#endif
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

static void probeTree(HWND view,unsigned count) {
    HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    auto desktop=GetThreadDesktop(GetCurrentThreadId());
    assert(done && desktop);
    std::thread reader([=]{
        assert(SetThreadDesktop(desktop));
        DWORD_PTR reply=0;
        assert(SendMessageTimeoutW(view,TVM_GETCOUNT,0,0,SMTO_BLOCK,5000,&reply));
        assert(reply==count);
        assert(SetEvent(done));
    });
    for(;;) {
        auto wake=MsgWaitForMultipleObjectsEx(1,&done,6000,QS_SENDMESSAGE,MWMO_INPUTAVAILABLE);
        if(wake==WAIT_OBJECT_0) break;
        assert(wake==WAIT_OBJECT_0+1);
        MSG msg{};
        PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE|PM_QS_SENDMESSAGE);
    }
    reader.join();
    assert(CloseHandle(done));
    assert(GetPropW(view,catalog::navigationProperty));
}

struct Traffic {
    unsigned parent=0,sibling=0,child=0,text=0,state=0,write=0,insert=0;
};
thread_local Traffic traffic;
LRESULT CALLBACK monitor(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==TVM_GETNEXTITEM) {
        if(wp==TVGN_PARENT) ++traffic.parent;
        if(wp==TVGN_CHILD || wp==TVGN_ROOT) ++traffic.child;
        if(wp==TVGN_NEXT || wp==TVGN_PREVIOUS) ++traffic.sibling;
    } else if(m==TVM_GETITEMW) {
        auto flags=reinterpret_cast<TVITEMW*>(lp)->mask;
        traffic.text+=!!(flags&TVIF_TEXT);
        traffic.state+=!!(flags&TVIF_STATE);
    } else if(m==TVM_GETITEMSTATE) ++traffic.state;
    else if(m==TVM_SETITEMW) ++traffic.write;
    else if(m==TVM_INSERTITEMW) ++traffic.insert;
    return DefSubclassProc(h,m,wp,lp);
}

struct Usage {
    unsigned long long cpu=0,cycles=0;
    size_t priv=0,rss=0;
    DWORD handles=0,gui=0;
    void read() {
        PROCESS_MEMORY_COUNTERS_EX data{};
        auto p=GetCurrentProcess();
        assert(GetProcessMemoryInfo(p,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&data),sizeof(data)));
        priv=data.PrivateUsage;rss=data.WorkingSetSize;
        assert(GetProcessHandleCount(p,&handles));
        gui=GetGuiResources(p,GR_USEROBJECTS)+GetGuiResources(p,GR_GDIOBJECTS);
        FILETIME creation{},end{},kernel{},user{};
        assert(GetProcessTimes(p,&creation,&end,&kernel,&user));
        auto ticks=[](FILETIME t){return ((unsigned long long)t.dwHighDateTime<<32)+t.dwLowDateTime;};
        cpu=ticks(kernel)+ticks(user);
        assert(QueryThreadCycleTime(GetCurrentThread(),&cycles));
    }
};

struct Measure {
    int n,width,round;
    const char* workload;
    unsigned long long fingerprint=0;
    size_t num=0,bytes=0,hits=0,misses=0;
    double start=0;
    Usage baseline{};
    void begin(){
        baseline.read();
        traffic={}; hits=misses=0; num=allocations;bytes=allocated;start=clockMs();
    }
    void end(const char* op,int sequence=-1,double duration=-1) {
        double ms=duration>=0?duration:clockMs()-start;
        Usage after;
        after.read();
        printf("%s,%s,%d,%d,%d,%d,%.7f,%.4f,%llu,%zu,%zu,%zu,%zu,%ld,%ld,%u,%u,%u,%u,%u,%u,%u,%llu,%zu,%zu\n",
            workload,op,n,width,round,sequence,ms,(after.cpu-baseline.cpu)/10000.,
            after.cycles-baseline.cycles,allocations-num,allocated-bytes,after.priv,after.rss,
            long(after.handles),long(after.gui),traffic.parent,traffic.sibling,traffic.child,
            traffic.text,traffic.state,traffic.write,traffic.insert,fingerprint,hits,misses);
        fflush(stdout);
    }
};
static std::wstring name(int n) {return L"Узел / Trigger / Model / unit "+std::to_wstring(n);}
static bool nativeLookup=false;
static HTREEITEM lookup(HWND h,std::wstring& path) {
    if(nativeLookup) {
        // Plain Win32 reference. No injected catalog or generated tree model.
        HTREEITEM current=nullptr;
        std::wstring name;
        for(auto part=path.c_str();part<path.c_str()+path.size();part+=wcslen(part)+1) {
            auto child=current?TreeView_GetChild(h,current):TreeView_GetRoot(h);
            current=nullptr;
            for(;child;child=TreeView_GetNextSibling(h,child)) {
                if(!catalog::catalogLabel(h,child,name)) return nullptr;
                if(name==part) {
                    if(current) return nullptr;
                    current=child;
                }
            }
            if(!current) return nullptr;
        }
        return current;
    }
    COPYDATASTRUCT req{catalog::navigationTag,(DWORD)((path.size()+1)*sizeof(wchar_t)),path.data()};
    return reinterpret_cast<HTREEITEM>(SendMessageW(h,WM_COPYDATA,0,(LPARAM)&req));
}
static std::wstring getText(HWND h,HTREEITEM node) {
    wchar_t text[160]{};
    TVITEMW t{};t.mask=TVIF_TEXT;t.pszText=text;t.cchTextMax=_countof(text);t.hItem=node;
    assert(TreeView_GetItem(h,&t));
    return text;
}
static void renameItem(HWND h,HTREEITEM node,std::wstring value) {
    TVITEMW t{};t.mask=TVIF_TEXT;t.pszText=value.data();t.hItem=node;
    assert(TreeView_SetItem(h,&t));
}

#include "bench_v10_catalog.h"
static void trial(const char* scenario,int n,int width,int round,bool count,bool native){
    if(!strcmp(scenario,"palette")) return paletteTrial(scenario,n,width,round,native);
    if(!strcmp(scenario,"typing")) return filterTrial(scenario,n,width,round);
    if(listCase(scenario)) return tableTrial(scenario,n,width,round,native);
    if(!strcmp(scenario,"tables")||!strcmp(scenario,"properties")||!strcmp(scenario,"repeated"))
        return widthsTrial(scenario,n,width,round,native);
    const bool reset=!strcmp(scenario,"reset")||!strcmp(scenario,"resetEdit")||!strcmp(scenario,"resetPaint");
    const bool paint=!strcmp(scenario,"paint")||!strcmp(scenario,"paintSort")||!strcmp(scenario,"resetPaint");
    const bool siblings=!strcmp(scenario,"siblings");
    const bool editable=!strcmp(scenario,"editable")||!strcmp(scenario,"resetEdit");
    const bool varied=!strcmp(scenario,"varied")||editable;
    const bool changing=!strcmp(scenario,"churn");
    const bool burst=!strcmp(scenario,"burst");
    const bool rebuild=!strcmp(scenario,"rebuild");
    const bool owned=!strcmp(scenario,"owned");
    const bool sorted=!strcmp(scenario,"sorted")||!strcmp(scenario,"paintSort")||rebuild||owned||reset;
    const bool deep=!strcmp(scenario,"deep");
    const bool access=!strcmp(scenario,"access");
    const bool mixed=!strcmp(scenario,"mixed");
    assert(sorted||access||deep||mixed||paint||siblings||changing||burst||varied);
    const int groups=n/width;
    assert(groups>=2 && n%width==0 && width>=4 && width<=4096);
    const bool triggers=deep || mixed;
    SetWindowTextW(root,triggers?L"Triggers - [Offline.SC2Map]":L"UI - [Offline.SC2Map]");
    auto h=control(WC_TREEVIEW,triggers?28:18,WS_VISIBLE|TVS_HASBUTTONS|(editable?TVS_EDITLABELS:0));
    if(paint) {
        ShowWindow(root,SW_SHOWNA);
        assert(IsWindowVisible(h));UpdateWindow(root);UpdateWindow(h);
    }
    if(count) assert(SetWindowSubclass(h,monitor,41,0));
    if(!native && !withObserver) {
        catalog::observe({0,0,TVM_INSERTITEMW,h});
        assert(GetPropW(h,catalog::navigationProperty));
    }
    std::vector<HTREEITEM> nodes(groups),targets(groups),tops(groups);
    std::vector<std::wstring> paths(groups);
    std::vector<HTREEITEM> leaves(varied?n:width);
    std::vector<int> order(width);
    std::iota(order.begin(),order.end(),0);
    std::mt19937 random(847163+round);
    std::shuffle(order.begin(),order.end(),random);
    int target=width*2/3;
    Measure m{n,width,round,scenario};
    for(int i=0;i<groups;++i) {
        paths[i]=name(i);
        if(deep) for(int j=0;j<5;++j) paths[i]+=L'\0'+name(n+j);
        paths[i]+=L'\0'+name(target);
    }
    // The test harness owns this entire loop, unlike editor-originated
    // TVM_INSERTITEM callbacks. Never span independent actions in the DLL.
    if(rebuild) {
        m.begin();
        for(int i=0;i<groups;++i) {
            auto warm=insert(h,TVI_ROOT,name(i));
            for(int j:order) assert(insert(h,warm,name(j)));
        }
        m.end("priorBuild");
        m.begin();
        assert(TreeView_DeleteAllItems(h));
        assert(TreeView_GetCount(h)==0);
        m.end("priorClear");
    }
    wchar_t gate[2]{};
    const bool pause=owned && GetEnvironmentVariableW(L"SC2_ACCEL_TEST_REDRAW",gate,2)==1 && gate[0]==L'1';
    if(owned) {
        ShowWindow(root,SW_SHOWNA);
        assert(IsWindowVisible(h));UpdateWindow(root);UpdateWindow(h);
    }
    m.begin();
    if(pause) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    for(int i=0;i<groups;++i){
        auto parent=tops[i]=insert(h,TVI_ROOT,name(i));
        if(deep) for(int j=0;j<5;++j) parent=insert(h,parent,name(n+j));
        nodes[i]=parent;
        for(int j:order) {
            auto item=insert(h,parent,name(j));
            if(j==target) targets[i]=item;
            if(varied) leaves[i*width+j]=item;
            else if(!i) leaves[j]=item;
            TVITEMW update{};update.hItem=item;update.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            update.iImage=j%7;update.iSelectedImage=8;
            assert(TreeView_SetItem(h,&update));
        }
    }
    if(pause) {
        SendMessageW(h,WM_SETREDRAW,TRUE,0);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN);
    }
    if(paint||owned) UpdateWindow(h);
    if(owned) assert(IsWindowVisible(h));
    m.end("build");
    assert(TreeView_GetCount(h)==unsigned(n+groups*(deep?6:1)));
    if(sorted||mixed){
        m.begin();
        for(auto parent:nodes) assert(TreeView_SortChildren(h,parent,FALSE));
        if(paint) UpdateWindow(h);
        m.end("sort");
    }
    if(withObserver && !native) {
        assert(calls>=static_cast<size_t>(n));
        m.begin();
        probeTree(h,unsigned(n+groups*(deep?6:1)));
        m.end("probe");
    }
    nativeLookup=native;
    {
        // Individual observed actions. Read back the selection and text before stopping.
        for(int pass=0;pass<2;++pass){
            for(int j=0;j<100;++j) {
                int i=pass?(j%2):((j*37+round)%groups);
                if(burst) i=(j%12)%groups;
                if(siblings) i=0;
                if(varied) i=(j*31+round+pass)%groups;
                int leaf=siblings||varied ? (j*17+pass)%width : target;
                auto selected=varied?leaves[i*width+leaf]:(siblings?leaves[leaf]:targets[i]);
                auto expected=name(leaf);
                auto current=siblings||varied ? name(i)+L'\0'+expected : paths[i];
                if(reset) {
                    auto transient=insert(h,TVI_ROOT,L"Temporary");
                    assert(TreeView_DeleteItem(h,transient));
                    assert(TreeView_GetCount(h)==unsigned(n+groups));
                    if(paint) UpdateWindow(h);
                }
                m.begin();
                if(changing) {
                    renameItem(h,targets[i],L"Renamed");
                    assert(!lookup(h,current));
                    renameItem(h,targets[i],expected);
                }
                auto item=lookup(h,current);
                assert(item==selected);
                TreeView_EnsureVisible(h,item);
                assert(TreeView_SelectItem(h,item));
                assert(TreeView_GetSelection(h)==item && TreeView_GetParent(h,item)==nodes[i]);
                assert(getText(h,item)==expected);
                assert(TreeView_GetItemState(h,nodes[i],TVIS_EXPANDED)&TVIS_EXPANDED);
                if(paint) UpdateWindow(h);
                m.end(!pass && !j?"first":(changing?"rename":(burst?"revisit":
                    (siblings?"sameParent":(pass?"repeat":"navigate")))),j+pass*100);
                m.fingerprint=(m.fingerprint*131+static_cast<unsigned>(i))*131+static_cast<unsigned>(leaf);
                assert(TreeView_Expand(h,tops[i],TVE_COLLAPSE));
            }
        }
    }
    if(sorted||mixed){
        // Validate every sorted label and node identity independently of insertion order.
        std::vector<std::wstring> reference;
        for(int i=0;i<groups;++i) {
            int k=0;
            for(auto item=TreeView_GetChild(h,nodes[i]);item;item=TreeView_GetNextSibling(h,item)){
                auto text=getText(h,item);
                assert(k<width);
                if(!i) {
                    reference.push_back(text);
                    for(auto c:text) m.fingerprint=m.fingerprint*131+c;
                } else assert(reference[k]==text);
                if(text==name(target)) assert(item==targets[i]);
                ++k;
            }
            assert(k==width);
        }
        auto expected=reference;
        std::sort(expected.begin(),expected.end());
        for(int j=0;j<width;++j) assert(std::binary_search(expected.begin(),expected.end(),name(j)));
    }
    {
        auto path=paths[0];
        auto duplicate=insert(h,nodes[0],name(target));
        assert(!lookup(h,path));
        renameItem(h,duplicate,L"moved");
        assert(lookup(h,path)==targets[0]);
        renameItem(h,targets[0],L"new value");
        assert(!lookup(h,path));
        renameItem(h,targets[0],name(target));
        assert(lookup(h,path)==targets[0]);
        assert(TreeView_DeleteItem(h,duplicate));
        assert(lookup(h,path)==targets[0]);
        assert(TreeView_SelectItem(h,targets[1]));
        m.begin();
        assert(TreeView_DeleteItem(h,tops[0]));
        m.end("removeBranch");
        assert(!lookup(h,path));
        assert(TreeView_GetSelection(h)==targets[1]);
    }
    wchar_t gateClear[2]{};
    bool clearing=GetEnvironmentVariableW(L"SC2_ACCEL_TEST_CLEAR",gateClear,2)==1;
    const bool ownClear=clearing && gateClear[0]==L'1';
    ClearCheck tracker{h};
    unsigned pending=0;
    if(clearing) {
        assert(IsWindowVisible(h));
        UpdateWindow(h);
        pending=TreeView_GetCount(h);
        assert(SetWindowSubclass(root,countClear,83,reinterpret_cast<DWORD_PTR>(&tracker)));
    }
    m.begin();
    if(ownClear) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    assert(TreeView_DeleteAllItems(h));
    if(ownClear) {
        SendMessageW(h,WM_SETREDRAW,TRUE,0);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN);
    }
    if(clearing) UpdateWindow(h);
    m.end("clear");
    if(clearing) {
        assert(RemoveWindowSubclass(root,countClear,83));
        assert(tracker.notifications==pending && IsWindowVisible(h) && !TreeView_GetSelection(h));
    }
    assert(!TreeView_GetCount(h));
    assert(!lookup(h,paths[1]));
    if(paint||owned) ShowWindow(root,SW_HIDE);
    assert(DestroyWindow(h));
    m.begin();m.end("destroyed");
}
static void run(int argc,char** argv){
    assert(argc==7);
    auto old=GetThreadDesktop(GetCurrentThreadId());
    wchar_t id[128]{};
    swprintf_s(id,L"SC2OfflineTree-%lu",GetCurrentProcessId());
    auto desk=CreateDesktopW(id,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desk && SetThreadDesktop(desk));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,400,400,nullptr,nullptr,nullptr,nullptr);
    assert(root);
    withObserver=GetEnvironmentVariableW(L"SC2_ACCEL_TEST_MESSAGE",nullptr,0)>1;
    HHOOK observer=nullptr;
    if(withObserver && !atoi(argv[6])){
        // Private standalone process. No remote thread or editor is involved.
        observer=SetWindowsHookExW(WH_CALLWNDPROC,observeOnlyThisThread,nullptr,GetCurrentThreadId());
        assert(observer);
    }
    puts("scenario,op,n,width,round,sequence,ms,cpu_ms,cycles,allocations,bytes,private,rss,handles,gui,parent,sibling,child,text,state,writes,inserts,hash,hits,misses");
    for(int i=0;i<atoi(argv[4]);++i)
        trial(argv[1],atoi(argv[2]),atoi(argv[3]),i,atoi(argv[5])!=0,atoi(argv[6])!=0);
    if(observer) assert(UnhookWindowsHookEx(observer));
    DestroyWindow(root);
    assert(SetThreadDesktop(old));assert(CloseDesktop(desk));
}
}
int main(int argc,char** argv){
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::thread t(lab::run,argc,argv);
    t.join();
}
