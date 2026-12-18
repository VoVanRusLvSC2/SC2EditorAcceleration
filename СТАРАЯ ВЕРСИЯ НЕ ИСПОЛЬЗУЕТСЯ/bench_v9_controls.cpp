// Standalone Win32 control trials. The editor and 3D APIs are not used.
#if !defined(V9_FINAL) && !defined(V9_REFERENCE)
#define V9_BENCH
#endif
#include <catalog_controls.h>
#ifdef V9_REFERENCE
// All candidate flags are zero when compiling against the V8 header.
enum {MultiControl=0,WidthHot=0,WidthCapacity=0,PartialEvict=0,WidthReserve=0,
      DirectLabel=0,RootHandles=0,ReuseLabel=0,ReserveTree=0,RepeatOpen=0,FastReveal=0,
      TableLookup=0,CompactMove=0,TableReserve=0};
#endif
#include <thread>
#include <cassert>
#include <algorithm>
#include <psapi.h>
#include <new>
#include <cstdlib>
#ifdef NDEBUG
#error Run the V9 harness with assertions enabled
#endif
static thread_local size_t allocations=0,allocated=0;
void* operator new(size_t n) {
    auto p=std::malloc(n?n:1);
    if(!p) throw std::bad_alloc();
    ++allocations; allocated+=n;
    return p;
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,size_t) noexcept {std::free(p);}

static double clockMs() {
    using namespace std::chrono;
    return duration<double,std::milli>(steady_clock::now().time_since_epoch()).count();
}
static unsigned long long memory(){
    PROCESS_MEMORY_COUNTERS_EX info{};
    assert(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info)));
    return info.PrivateUsage;
}
static HWND root;
static HWND control(LPCWSTR type,int id,DWORD style=0){
    HWND h=CreateWindowW(type,L"",WS_CHILD|style,0,0,320,320,root,reinterpret_cast<HMENU>((INT_PTR)id),nullptr,nullptr);
    assert(h);return h;
}
static HTREEITEM insert(HWND h,HTREEITEM parent,const std::wstring& label) {
    TVINSERTSTRUCTW x{}; x.hParent=parent;x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT;x.item.pszText=const_cast<LPWSTR>(label.c_str());
    auto node=TreeView_InsertItem(h,&x); assert(node);return node;
}
static thread_local int visit=0;
static LRESULT CALLBACK countVisits(HWND h,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){
    if(m==TVM_GETNEXTITEM || m==TVM_GETITEMW) ++visit;
    return DefSubclassProc(h,m,a,b);
}
struct Sample {
    const char* op;
    int count,arm,pair;
    double start;
    unsigned long long mem;
    size_t items,bytes;
    void begin(){
        mem=memory();items=allocations;bytes=allocated;visit=0;start=clockMs();
    }
    void end(size_t hits=0,size_t misses=0){
        auto elapsed=clockMs()-start;
        auto privateBytes=memory();
        printf("%s,%d,%d,%d,%.7f,%zu,%zu,%llu,%lld,%d,%zu,%zu\n",
               op,count,pair,arm,elapsed,allocations-items,allocated-bytes,privateBytes,
               (long long)privateBytes-(long long)mem,visit,hits,misses);
        fflush(stdout);
    }
};
static std::wstring label(int n) {return L"Long model path / Пример / "+std::to_wstring(n);}
static void trees(Sample s,int mode) {
    SetWindowTextW(root,L"UI - [Test.SC2Map] - StarCraft II Editor");
    auto h=control(WC_TREEVIEW,18,WS_VISIBLE);
    assert(SetWindowSubclass(h,countVisits,41,0));
    catalog::observe({0,0,TVM_INSERTITEMW,h});
    DWORD_PTR p=0;assert(GetWindowSubclass(h,catalog::treeProc,1,&p));
    auto tree=reinterpret_cast<catalog::Tree*>(p);
    const int groups=s.count/100;
    std::vector<HTREEITEM> nodes(groups),targets(groups);
    if(mode==0 || mode==5) s.begin();
    if(mode==5 && s.arm) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    for(int i=0;i<groups;++i){
        nodes[i]=insert(h,TVI_ROOT,label(i));
        for(int j=0;j<100;++j) {
            auto node=insert(h,nodes[i],label(j));
            if(j==67) targets[i]=node;
            TVITEMW update{};update.hItem=node;update.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            update.iImage=1;update.iSelectedImage=2;
            assert(TreeView_SetItem(h,&update));
        }
    }
    if(mode==5 && s.arm) SendMessageW(h,WM_SETREDRAW,TRUE,0);
    if(mode==0 || mode==5) s.end();
    assert(tree->pending.size()==s.count);
    if(mode==1 || mode==2) {
        if(mode==2) for(auto node:nodes) tree->expand(node);
        int n=(std::min)(groups,60);
        std::vector<std::wstring> paths;
        for(int i=0;i<n;++i) paths.push_back(label(i)+L'\0'+label(67));
        s.begin();
        for(int loop=0;loop<2;++loop) for(int i=0;i<n;++i){
            auto& path=paths[i];
            COPYDATASTRUCT req{catalog::navigationTag,(DWORD)((path.size()+1)*sizeof(wchar_t)),path.data()};
            assert((HTREEITEM)SendMessageW(h,WM_COPYDATA,0,(LPARAM)&req)==targets[i]);
        }
        s.end();
    } else if(mode==3) {
        s.begin();
        for(auto node:nodes) assert(TreeView_SortChildren(h,node,FALSE));
        s.end();
        assert(tree->pending.empty());
    } else if(mode==4) {
        tree->expand(nodes[0]);
        // Alternate two prepared sibling sets, with a large unrelated deferred tree.
        tree->expand(nodes[1]);
        s.begin();
        for(int i=0;i<s.count;++i) tree->expand(nodes[i%2]);
        s.end();
        assert(tree->pending.size()==s.count-200);
    }
    for(int i=0;i<groups;++i){
        wchar_t buf[128]{};
        TVITEMW t{};t.hItem=targets[i];t.mask=TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE;
        t.pszText=buf;t.cchTextMax=128;
        assert(TreeView_GetItem(h,&t) && label(67)==buf && t.iImage==1 && t.iSelectedImage==2);
        assert(TreeView_GetParent(h,targets[i])==nodes[i]);
    }
    assert(TreeView_DeleteAllItems(h)); assert(tree->pending.empty());
    DestroyWindow(h);
}
static void data(Sample s,int mode){
    SetWindowTextW(root,L"Data - [Test.SC2Map] - StarCraft II Editor");
    HWND grids[5]{};
    for(int i=0;i<5;++i){
        grids[i]=control(WC_LISTVIEW,2022+i,LVS_REPORT|WS_VISIBLE);
        catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grids[i]});
    }
    DWORD_PTR data=0;assert(GetWindowSubclass(grids[0],catalog::widthsProc,5,&data));
    auto state=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(data);
    if(mode==0) {
        s.begin();
        for(int i=0;i<s.count*4;++i)
            catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grids[i%5]});
        s.end();
    } else {
        const int mod=mode==1?192:3000;
        std::vector<std::wstring> keys;
        for(int i=0;i<mod;++i) keys.push_back(label(i));
        auto native=control(WC_LISTVIEW,2222,LVS_REPORT);
        std::vector<int> expected;
        for(auto& text:keys) expected.push_back(ListView_GetStringWidth(native,text.c_str()));
        s.begin();
        for(int i=0;i<s.count;++i) {
            int k=(mode==1?i/12:i)%mod;
            assert(ListView_GetStringWidth(grids[0],keys[k].c_str())==expected[k]);
        }
        s.end(state->hits,state->misses);
        SendMessageW(grids[0],WM_THEMECHANGED,0,0);
        assert(state->widths.empty());
        DestroyWindow(native);
    }
    for(auto g:grids) DestroyWindow(g);
}
static void lists(Sample s,int mode){
    SetWindowTextW(root,L"Cutscenes - [Test.SC2Map] - StarCraft II Editor");
    auto tree=control(WC_TREEVIEW,25);
    auto h=control(WC_LISTVIEW,26,LVS_REPORT);
    LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=80;
    for(int col=0;col<2;++col) assert(ListView_InsertColumn(h,col,&column)==col);
    catalog::observe({0,0,LVM_SETITEMCOUNT,h});
    auto table=(catalog::Table*)GetPropW(h,L"SC2AccelCatalogTable");
    assert(table);
    if(mode==0 || mode==1) s.begin();
    if(mode!=1) ListView_SetItemCount(h,s.count);
    for(int i=0;i<s.count;++i){
        LVITEMW row{};row.iItem=i;row.lParam=i;row.mask=LVIF_PARAM;
        assert(ListView_InsertItem(h,&row)==i);
        for(int col=0;col<2;++col){
            auto text=label(2*i+col);
            row.mask=LVIF_TEXT;row.iSubItem=col;row.pszText=text.data();
            assert(ListView_SetItem(h,&row));
        }
    }
    if(mode==0 || mode==1) s.end();
    assert(table->pending && table->rows.size()==s.count);
    auto keep=mode==3 ? (std::min)(s.count,2000) : 169;
    if(mode==2) s.begin();
    for(int i=s.count-1;i>=keep;--i) assert(ListView_DeleteItem(h,i));
    if(mode==2) s.end();
    if(mode==3) s.begin();
    ShowWindow(h,SW_SHOWNA);
    if(mode==3) s.end();
    assert(ListView_GetItemCount(h)==keep && !table->pending);
    for(int i=0;i<keep;++i) for(int col=0;col<2;++col){
        wchar_t text[100]{};ListView_GetItemText(h,i,col,text,100);
        assert(label(2*i+col)==text);
    }
    DestroyWindow(h);DestroyWindow(tree);
}
static void palette(Sample s,int mode) {
    auto t=control(WC_TREEVIEW,25);
    auto h=control(WC_TREEVIEW,1442);
    catalog::observe({0,0,TVM_INSERTITEMW,h});
    DWORD_PTR p=0;assert(GetWindowSubclass(h,catalog::treeProc,1,&p));
    auto tree=reinterpret_cast<catalog::Tree*>(p);
    assert(tree->hidden);
    if(mode==0) s.begin();
    for(int i=0;i<s.count/100;++i){
        auto top=insert(h,TVI_ROOT,label(i));
        for(int j=0;j<100;++j) insert(h,top,label(j));
    }
    if(mode==0) s.end();
    if(mode==1) s.begin();
    tree->visible();
    if(mode==1) s.end();
    assert(tree->pending.size()==s.count);
    if(mode==2) s.begin();
    assert(TreeView_DeleteAllItems(h));
    if(mode==2) s.end();
    tree->finishRelease(true);
    assert(tree->pending.empty());
    DestroyWindow(h);DestroyWindow(t);
}
static void check(int argc,char** argv){
    wchar_t name[100]{};swprintf_s(name,L"CatalogV9-%lu",GetCurrentProcessId());
    auto old=GetThreadDesktop(GetCurrentThreadId());
    auto desk=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desk && SetThreadDesktop(desk));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,400,400,nullptr,nullptr,nullptr,nullptr);
    assert(root);control(L"EDIT",40);control(L"BUTTON",38);
    using namespace catalog;
    struct Case {const char* name;void (*fn)(Sample,int);int mode;unsigned bit;};
    Case cases[]={
        {"grids",data,0,MultiControl},{"hot",data,1,WidthHot},
        {"capacity",data,2,WidthCapacity},{"eviction",data,2,PartialEvict},
        {"widthreserve",data,2,WidthReserve},{"path",trees,1,DirectLabel},{"roots",trees,1,RootHandles},
        {"scratch",trees,2,ReuseLabel},{"build",trees,0,ReserveTree},
        {"sort",trees,3,ReserveTree},{"expand",trees,4,RepeatOpen},
        {"batch",trees,5,0},{"palette",palette,0,ReserveTree},
        {"reveal",palette,1,FastReveal},{"clear",palette,2,0},
        {"list",lists,0,TableLookup},{"append",lists,0,CompactMove},
        {"reserve",lists,1,TableReserve},{"filter",lists,2,TableLookup},
        {"show",lists,3,TableLookup}
    };
    puts("op,n,pair,arm,ms,allocations,bytes,private,delta,visits,hits,misses");
    for(auto& c:cases) {
        bool release=argc>1 && !strcmp(argv[1],"release");
        if(release) {
            if(strcmp(c.name,"grids") && strcmp(c.name,"capacity") && strcmp(c.name,"path") &&
               strcmp(c.name,"expand") && strcmp(c.name,"list") && strcmp(c.name,"filter") &&
               strcmp(c.name,"show") && strcmp(c.name,"build") && strcmp(c.name,"sort")) continue;
        } else if(argc>1 && strcmp(argv[1],"all") && strcmp(c.name,argv[1])) continue;
        for(int n:{1000,5000,20000,50000}) {
            if(argc>2 && atoi(argv[2]) && n!=atoi(argv[2])) continue;
            for(int i=0;i<(argc>3?atoi(argv[3]):7);++i) for(int k=0;k<(release?1:2);++k) {
                int arm=k^(i&1);
#ifdef V9_BENCH
                trials=arm ? (argc>4?static_cast<unsigned>(atoi(argv[4])):c.bit) : 0;
#endif
                SetEnvironmentVariableW(L"SC2_ACCEL_PARALLEL_CATALOG",
                    arm && !strcmp(c.name,"clear") ? L"1":L"0");
                Sample s{c.name,n,arm,i};
                c.fn(s,c.mode);
            }
        }
    }
    DestroyWindow(root);assert(SetThreadDesktop(old));CloseDesktop(desk);
}
int main(int argc,char** argv){
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::thread t(check,argc,argv);t.join();return 0;
}
