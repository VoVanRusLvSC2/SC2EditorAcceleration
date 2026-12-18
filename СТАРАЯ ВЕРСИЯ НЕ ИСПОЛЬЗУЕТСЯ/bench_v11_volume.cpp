// Cost of synchronous traversal on the GUI thread. All handles are test-owned.
#define wmain path_fixture_entry
#include "bench_v11_path_host.cpp"
#undef wmain
#include <vector>
#include <thread>
#ifdef VOLUME_FORWARD
#include "bench_v11_relay.h"
#endif

namespace volume {
using namespace host;
static unsigned mode{};
static Tick calls=0;
static LRESULT CALLBACK observeCount(int code,WPARAM wp,LPARAM lp) {
#ifdef PATH_LOCAL
    if(code==HCBT_CREATEWND) ++calls;
#else
    if(code==HC_ACTION) ++calls;
#endif
    if(mode==1) return CallNextHookEx(nullptr,code,wp,lp);
    return observe(code,wp,lp);
}
constexpr int actions=6;
static unsigned count=0,width=0,repeats=0;
static std::vector<HTREEITEM> nodes;
static std::vector<std::wstring> values;
static std::vector<unsigned> locate;
static unsigned traversed=0;

static Tick loop(int which,unsigned turn) {
    auto begin=locate[turn];
    auto item=nodes[begin];
    TVITEMW it{};
    wchar_t text[64]{};
    it.mask=TVIF_TEXT|TVIF_PARAM;
    it.pszText=text;
    it.cchTextMax=_countof(text);
    Tick value=0;
    for(unsigned i=begin;i<begin+width;++i) {
        switch(which) {
            case 0:
                value+=static_cast<Tick>(SendMessageW(dependent,WM_NULL,0,0));
                break;
            case 1:
                value+=static_cast<Tick>(SendMessageW(dependent,WM_GETTEXTLENGTH,0,0));
                break;
            case 2:
                value+=TreeView_GetCount(target);
                break;
            case 3:
                assert(item==nodes[i]);
                item=TreeView_GetNextSibling(target,item);
                value+=unsigned(item!=nullptr);
                break;
            case 4:
                it.hItem=nodes[i];
                assert(TreeView_GetItem(target,&it) && it.lParam==LPARAM(i+1) && text==values[i]);
                value+=it.lParam;
                break;
            case 5:
                assert(item==nodes[i]);
                it.hItem=item;
                assert(TreeView_GetItem(target,&it) && it.lParam==LPARAM(i+1) && text==values[i]);
                value+=it.lParam;
                item=TreeView_GetNextSibling(target,item);
                break;
            default: assert(false);
        }
    }
    if(which>=3 && which!=4) assert(!item);
    const Tick expected[]={0,width,Tick(count)*width,width-1,Tick(2*begin+width+1)*width/2,
                           Tick(2*begin+width+1)*width/2};
    assert(value==expected[which]);
    ++traversed;
    return value;
}
static void fill() {
    root=CreateWindowW(L"SC2V11Volume",L"UI - [Offline.SC2Map] - StarCraft II Editor",WS_OVERLAPPEDWINDOW,
                       20,30,640,420,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(root);
    target=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS,
                         4,4,392,340,root,HMENU(INT_PTR(18)),nullptr,nullptr);
    dependent=CreateWindowW(L"Static",L"0",WS_CHILD|WS_VISIBLE,410,12,120,28,root,
                             HMENU(INT_PTR(60)),nullptr,nullptr);
    assert(target && dependent);
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_REQUIRE_FORWARD",nullptr,0)) {
        const auto record=catalog::dispatch::active.find(target);
        assert(record && record->forwarded);
    }
#endif
#ifdef VOLUME_FORWARD
    if(mode>=3) relay::install(target,mode);
#endif
    nodes.reserve(count);
    values.reserve(count);
    for(unsigned i=0;i<count;++i) {
        values.push_back(L"Section "+std::to_wstring(i+1));
        TVINSERTSTRUCTW x{};
        x.hParent=TVI_ROOT;
        x.hInsertAfter=nodes.empty()?TVI_FIRST:nodes.back();
        x.item.mask=TVIF_TEXT|TVIF_PARAM;
        x.item.lParam=LPARAM(i+1);
        x.item.pszText=values.back().data();
        auto h=TreeView_InsertItem(target,&x);
        assert(h);
        nodes.push_back(h);
    }
    ShowWindow(root,SW_SHOWNOACTIVATE);
    UpdateWindow(root);
    assert(IsWindowVisible(target) && TreeView_GetCount(target)==count);
    // Each run scans a suffix of the sibling chain. Use the same length for all modes.
    locate.assign(repeats,count-width);
    assert(TreeView_SelectItem(target,nodes.front()));
    assert(TreeView_GetSelection(target)==nodes.front() && selected==1 && notices==writes && notices);
}

static void lateQuery() {
    auto signal=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(signal);
    std::thread sender([&]{
        DWORD_PTR reply=0;
        assert(SendMessageTimeoutW(target,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG,5000,&reply));
        assert(reply==count);
        SetEvent(signal);
    });
    for(;;) {
        auto result=MsgWaitForMultipleObjects(1,&signal,FALSE,5500,QS_SENDMESSAGE);
        if(result==WAIT_OBJECT_0) break;
        assert(result==WAIT_OBJECT_0+1);
        MSG msg{};
        PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
    }
    sender.join();
    CloseHandle(signal);
    assert(GetPropW(target,catalog::navigationProperty));
    assert(GetPropW(target,catalog::verifyPathProperty));
#ifdef PATH_LOCAL
    assert(!!catalog::opened::windows.find(target)==!!GetEnvironmentVariableW(L"SC2_V11_TREE_ACTIVE",nullptr,0));
#endif
    assert(TreeView_GetSelection(target)==nodes.front());
}

static void probe(int which) {
    std::vector<Tick> elapsed;
    elapsed.reserve(repeats);
    Tick checksum=0,base=calls;
    auto c0=cycles();
    auto start=qpc();
    for(unsigned i=0;i<repeats;++i) {
        auto begin=qpc();
        checksum+=loop(which,i);
        elapsed.push_back(qpc()-begin);
    }
    auto end=qpc();
    auto c1=cycles();
    auto observed=calls-base;
    assert(TreeView_GetCount(target)==count && TreeView_GetSelection(target)==nodes.front());
    printf("%d %llu %llu %llu %llu %llu",which,start,end,c1-c0,observed,checksum);
    for(auto item:elapsed) printf(" %llu",item);
    printf("\n");
    fflush(stdout);
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace volume;
    if(argc<7 || argc>6+actions) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    mode=unsigned(_wtoi(argv[2]));
    count=unsigned(_wtoi(argv[3]));
    width=unsigned(_wtoi(argv[4]));
    repeats=unsigned(_wtoi(argv[5]));
#ifdef VOLUME_FORWARD
    if(mode>5) return 4;
#else
    if(mode>2) return 4;
#endif
    if(count<10 || count>50000 || width<4 || width>count || repeats<1 || repeats>1000) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=owner;
    cls.lpszClassName=L"SC2V11Volume";
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
#ifdef PATH_LOCAL
    constexpr int type=WH_CBT;
#else
    constexpr int type=WH_CALLWNDPROC;
#endif
    HHOOK hook=nullptr;
    if(mode && mode<=2) {
        hook=SetWindowsHookExW(type,observeCount,nullptr,GetCurrentThreadId());
        assert(hook);
    }
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_PROFILE",nullptr,0)) {
        assert(catalog::diagnostic::session.connect());
        catalog::trace(nullptr,"extension-ready");
    }
#endif
    auto begin=qpc();
    fill();
    if(GetEnvironmentVariableW(L"SC2_V11_TEST_NAV",nullptr,0)) lateQuery();
    auto ready=qpc();
    printf("%lu,%lu,%llu,%llu,%llu,%llu,%u\n",GetCurrentProcessId(),GetCurrentThreadId(),
            Tick(hz.QuadPart),begin,ready,calls,GetPropW(target,catalog::navigationProperty)?1u:0u);
    for(int i=6;i<argc;++i) {
        auto which=_wtoi(argv[i]);
        if(which<0 || which>=actions) return 5;
        probe(which);
    }
    assert(traversed==unsigned(argc-6)*repeats);
    auto active=GetPropW(target,catalog::navigationProperty)!=nullptr;
    assert(TreeView_SelectItem(target,nodes[1]));
    assert(TreeView_GetSelection(target)==nodes[1] && selected==2 && notices==writes);
    assert(DestroyWindow(root));
#ifdef VOLUME_FORWARD
    if(mode>=3) assert(!relay::own && !relay::previous && relay::visits>count);
#endif
    if(hook) assert(UnhookWindowsHookEx(hook));
#ifdef PATH_LOCAL
    assert(!catalog::opened::windows.count);
    catalog::diagnostic::session.disconnect();
#endif
    printf("end %d",int(active));
    memory();
    printf("\n");
    return 0;
}
