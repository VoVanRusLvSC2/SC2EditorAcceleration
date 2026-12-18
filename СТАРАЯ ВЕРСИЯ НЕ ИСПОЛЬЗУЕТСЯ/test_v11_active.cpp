// Compare navigation with and without the ordinary subclass above a direct tree.
// Use local controls only, including a deliberate overflow of the 16 active slots.
#define V11_PATH_HELPERS
#include "test_v11_path.cpp"
#undef V11_PATH_HELPERS

namespace suite {
using namespace lab;
static unsigned complete=0,retired=0,directHits=0;
static constexpr UINT sentinel=WM_APP+911;

static LRESULT CALLBACK observer(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_NCDESTROY) {
        ++retired;
        assert(RemoveWindowSubclass(h,observer,key));
    }
    if(code==sentinel) return 551;
    return DefSubclassProc(h,code,wp,lp);
}

struct TestWindow {
    HWND h{},frame{};
    HTREEITEM branch{},leaf{},spare{};
    bool hooked=false;
    void start(int id,bool direct,bool prior,bool after) {
        auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                           L"Triggers - [Test.SC2Map] - StarCraft II Editor";
        frame=root(title);
        h=child(frame,WC_TREEVIEWW,id,0);
        auto r=catalog::dispatch::active.find(h);
        assert(r && r->forwarded);
        if(prior) assert(SetWindowSubclass(h,observer,999,0));
        branch=put(h,TVI_ROOT,L"Section",11);
        leaf=put(h,branch,L"Child",12);
        spare=put(h,branch,L"Other",13);
        late(h,3);
        assert(!!catalog::opened::windows.find(h)==direct);
        directHits+=unsigned(direct);
        DWORD_PTR data=0;
        assert(!!GetWindowSubclass(h,catalog::treeProc,1,&data)==!direct);
        assert(GetPropW(h,catalog::candidatePathProperty));
        if(after) assert(SetWindowSubclass(h,observer,999,0));
        hooked=prior || after;
        if(hooked) assert(SendMessageW(h,sentinel,0,0)==551);
        assert(!catalog::dispatch::active.find(h));
        assert(TreeView_Expand(h,branch,TVE_EXPAND));
        assert(TreeView_SelectItem(h,leaf));
        assert(TreeView_GetSelection(h)==leaf);
    }
    void verify() {
        auto path=std::wstring(L"Section")+L'\0'+L"Child";
        auto candidate=[&]{return query(h,catalog::candidatePathTag,path);};
        auto selected=[&]{return query(h,catalog::verifyPathTag,path);};
        assert(candidate()==leaf && selected()==leaf);
        rename(h,spare,L"Child");
        assert(!candidate() && !selected());
        rename(h,spare,L"Other");
        assert(candidate()==leaf && selected()==leaf);
        assert(TreeView_SortChildren(h,branch,FALSE));
        assert(candidate()==leaf && selected()==leaf);
        assert(TreeView_DeleteItem(h,spare));
        spare=put(h,branch,L"Other",13);
        assert(candidate()==leaf && selected()==leaf && TreeView_GetCount(h)==3);
        if(hooked) assert(SendMessageW(h,sentinel,0,0)==551);
    }
    void close(bool reparent) {
        auto checkpoint=retired;
        if(reparent) {
            auto next=root(L"UI - [Other.SC2Map] - StarCraft II Editor");
            assert(SetParent(h,next)==frame);
            auto path=std::wstring(L"Section")+L'\0'+L"Child";
            assert(!query(h,catalog::candidatePathTag,path));
            assert(DestroyWindow(frame));
            assert(!query(h,catalog::candidatePathTag,path));
            frame=next;
        }
        assert(DestroyWindow(frame));
        assert(!IsWindow(h) && !catalog::opened::windows.find(h) && !catalog::dispatch::active.find(h));
        assert(!catalog::live.contains(h));
        assert(retired==checkpoint+unsigned(hooked));
        ++complete;
    }
};
static void group(bool option) {
    assert(!catalog::opened::windows.count);
    std::array<TestWindow,24> trees{};
    int i=0;
    for(auto& tree:trees) {
        tree.start(i%2?18:28,option && i<16,false,i%2);
        ++i;
    }
    assert(catalog::opened::windows.count==(option?16u:0u));
    for(auto& tree:trees) tree.verify();
    for(i=0;i<16;i+=2) trees[i].close(i%4==0);
    assert(catalog::opened::windows.count==(option?8u:0u));
    for(i=0;i<16;i+=2) trees[i].start(i%4?18:28,option,false,true);
    for(auto& tree:trees) tree.verify();
    for(i=23;i>=0;--i) trees[i].close(i%3==0);
    assert(!catalog::opened::windows.count);
    for(int id:{18,28}) {
        TestWindow tree{};
        tree.start(id,false,true,false);
        tree.verify();
        tree.close(false);
        for(int variant:{0,81,82,83,84}) {
            complete+=proof::run(id,variant%2!=0,false,variant,true);
            assert(!catalog::opened::windows.count);
        }
        for(bool delayed:{false,true}) for(bool editable:{false,true}) {
            groups(id,delayed,editable);
            ++complete;
            assert(!catalog::opened::windows.count);
        }
    }
    assert(!catalog::lastTree);
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=4) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    int rounds=_wtoi(argv[3]);
    if(rounds<1 || rounds>120) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    wchar_t readMode[2]{};
    assert(catalog::dispatch::forward::fastRead()==
           (GetEnvironmentVariableW(L"SC2_V11_TREE_READ",readMode,2)==1 && readMode[0]==L'1'));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),rounds);
    for(int i=0;i<rounds;++i) {
        suite::group(_wtoi(argv[2])!=0);
        auto self=GetCurrentProcess();
        DWORD handles=0;
        assert(GetProcessHandleCount(self,&handles));
        PROCESS_MEMORY_COUNTERS_EX m{};
        assert(K32GetProcessMemoryInfo(self,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)));
        printf("%d %u %u %u %lu %lu %lu %llu\n",i,suite::complete,suite::directHits,suite::retired,
               handles,GetGuiResources(self,GR_GDIOBJECTS),GetGuiResources(self,GR_USEROBJECTS),
               static_cast<unsigned long long>(m.PrivateUsage));
        fflush(stdout);
    }
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
