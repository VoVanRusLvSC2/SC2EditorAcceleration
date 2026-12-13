// An owned, noninteractive Win32 route. A single event loop services Text and UI.
// Reuse the synthetic host's WM_NOTIFY and ownership checks, not any editor code.
#define wmain path_fixture_entry
#include "bench_v11_path_host.cpp"
#undef wmain
#include <thread>

namespace route {
using namespace host;
enum Scenario {
    FromText, Direct, Late, Alternating, Editable, ReturnFocus, CountEarly, CountLate,
    Messages, Visible, HostHold, Triggers, TriggersEditable, NoActivation, Secondary,
    LateAndCount, PairedThenOne, TriggersFromText, ShortTitle, TriggersEarly, EarlyAgain, TriggersAgain, End
};
constexpr unsigned action=4010;
static int scenario{};
static unsigned rows{},mode{},checks{};
static HWND text{},notice{},extra{};
static int initial=0,activeAtShow=0;
static Tick begin{},delivered{},created{},firstInsert{},filled{},shown{},returned{},confirmed{},chosen{},finish{},cycle0{},cycle1{};
static Tick started{},present{},focused{},expanded{},selectedAt{},cFill{},cShown{};
static bool scopeObserved=false,connectedBefore=false,connectedAfter=false;
static HTREEITEM section{},leaf{};

static HWND frame(const wchar_t* title,HWND parent=nullptr) {
    auto h=CreateWindowW(L"SC2V11Transition",title,WS_OVERLAPPEDWINDOW,10,10,560,420,
                         parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(h);
    return h;
}
static void activate(HWND h) {
    assert(h && IsWindowVisible(h));
    SetActiveWindow(h);
    assert(GetActiveWindow()==h);
}

static void probe(unsigned expected) {
    assert(target && GetWindowThreadProcessId(target,nullptr)==GetCurrentThreadId());
    auto signal=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(signal);
    std::thread sender([&]{
        DWORD_PTR reply=0;
        assert(SendMessageTimeoutW(target,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG,5000,&reply));
        assert(reply==expected);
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
    ++checks;
}

static void createModule() {
    delivered=qpc();
    const bool late=scenario==Late || scenario==LateAndCount;
    const bool trigger=scenario==Triggers || scenario==TriggersEditable || scenario==TriggersFromText ||
                       scenario==TriggersEarly || scenario==TriggersAgain;
    const bool edit=scenario==Editable || scenario==TriggersEditable;
    const bool visible=scenario==Visible;
    const bool hold=scenario==HostHold;
    const bool multi=scenario==Alternating || scenario==PairedThenOne || scenario==Secondary;
    auto title=trigger?L"Triggers - [Offline.SC2Map] - StarCraft II Editor":
                       L"UI - [Offline.SC2Map] - StarCraft II Editor";
    root=frame(late?L"Loading":scenario==ShortTitle?L"UI - StarCraft II Editor":title);
    auto make=[&](bool primary) {
        auto id=trigger?28:18;
        if(!primary && scenario==Secondary) id=19;
        auto h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|TVS_HASBUTTONS|(primary?WS_VISIBLE:0)|
                          (edit?TVS_EDITLABELS:0),3,3,308,340,root,HMENU(INT_PTR(id)),nullptr,nullptr);
        assert(h);
        return h;
    };
    target=make(true);
#ifdef PATH_LOCAL
    if(GetEnvironmentVariableW(L"SC2_V11_REQUIRE_FORWARD",nullptr,0)) {
        const auto record=catalog::dispatch::active.find(target);
        assert(record && record->forwarded);
    }
#endif
    if(multi) extra=make(false);
    dependent=CreateWindowW(L"Static",L"0",WS_CHILD|WS_VISIBLE,330,12,120,28,root,
                             HMENU(INT_PTR(60)),nullptr,nullptr);
    assert(dependent);
    if(visible) ShowWindow(root,SW_SHOWNOACTIVATE);
    if(hold) SendMessageW(target,WM_SETREDRAW,FALSE,0);
    created=qpc();
    if(scenario==CountEarly || scenario==LateAndCount || scenario==TriggersEarly ||
       scenario==EarlyAgain || scenario==TriggersAgain) probe(0);
    HTREEITEM branch=nullptr,secondary=nullptr;
    auto label=[](unsigned i) {
        return i%25?L"Entry "+std::to_wstring(i%25):L"Section "+std::to_wstring(i/25);
    };
    auto populate=[&](HWND h,unsigned i,HTREEITEM& parent,const std::wstring& value){
        auto item=insert(h,i%25?parent:TVI_ROOT,value,i+1);
        if(!(i%25)) parent=item;
        return item;
    };
    for(unsigned i=0;i<rows;++i) {
        auto name=label(i);
        auto n=populate(target,i,branch,name);
        if(!i){section=n;firstInsert=qpc();}
        if(i==10) leaf=n;
        if(extra && scenario!=PairedThenOne) populate(extra,i,secondary,name);
    }
    if(scenario==PairedThenOne)
        for(unsigned i=0;i<rows;++i) populate(extra,i,secondary,label(i));
    filled=qpc();
    cFill=cycles();
#ifdef PATH_LOCAL
    auto record=catalog::dispatch::active.find(target);
    scopeObserved=record && record->frame;
#endif
    if(hold) SendMessageW(target,WM_SETREDRAW,TRUE,0);
    if(late || scenario==ShortTitle) assert(SetWindowTextW(root,title));
    if(!visible) ShowWindow(root,SW_SHOWNOACTIVATE);
    present=qpc();
    if(scenario!=NoActivation) activate(root);
    if(scenario==ReturnFocus) {
        activate(text);
        activate(root);
    }
    if(scenario==Messages) {
        notice=frame(L"Messages - StarCraft II Editor",root);
        ShowWindow(notice,SW_SHOWNOACTIVATE);
        activate(notice);
    }
    activeAtShow=GetActiveWindow()==root?1:GetActiveWindow()==text?2:GetActiveWindow()==notice?3:0;
    focused=qpc();
    UpdateWindow(root);
    shown=qpc();
    cShown=cycles();
    if(scenario==CountLate || scenario==EarlyAgain || scenario==TriggersAgain) probe(rows);
    connectedBefore=GetPropW(target,catalog::navigationProperty)!=nullptr;
    returned=qpc();
}
static LRESULT CALLBACK controller(HWND h,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_COMMAND && LOWORD(wp)==action && h==text && !lp) {
        createModule();
        return 0;
    }
    return owner(h,message,wp,lp);
}

static void run(int which) {
    started=qpc();
    scenario=which;
    root=target=dependent=extra=notice=text=nullptr;
    section=leaf=nullptr;
    checks=notices=writes=selected=0;
    scopeObserved=connectedBefore=connectedAfter=false;
    delivered=returned=0;
    MSG msg{};
    unsigned serviced=0;
    auto clear=[](MSG& message,unsigned& handled) {
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            assert(++handled<10000);
            DispatchMessageW(&message);
        }
    };
    clear(msg,serviced);
    if(which!=Direct && which!=Triggers) {
        text=frame(L"Text - [Offline.SC2Map] - StarCraft II Editor");
        auto field=CreateWindowW(L"Edit",L"Seed",WS_CHILD|WS_VISIBLE,3,3,120,26,text,HMENU(901),
                                 nullptr,nullptr);
        assert(field);
        SendMessageW(field,EM_SETSEL,1,3);
        ShowWindow(text,SW_SHOWNOACTIVATE);
        activate(text);
        UpdateWindow(text);
        clear(msg,serviced);
    }
    initial=text && GetActiveWindow()==text;
    cycle0=cycles();
    begin=qpc();
    if(text) {
        assert(PostMessageW(text,WM_COMMAND,action,0));
        while(!returned) {
            assert(GetMessageW(&msg,nullptr,0,0)>0);
            DispatchMessageW(&msg);
        }
    } else createModule();
    assert(root && IsWindowVisible(target) && leaf && section);
    if(notice) {
        assert(IsWindowVisible(notice) && IsWindowEnabled(root));
        activate(root);
    }
    if(scenario==NoActivation) assert(GetActiveWindow()==text);
    SendMessageW(root,WM_NULL,0,0);
    confirmed=qpc();
    assert(TreeView_Expand(target,section,TVE_EXPAND));
    expanded=qpc();
    assert(TreeView_SelectItem(target,leaf));
    selectedAt=qpc();
    assert(TreeView_GetSelection(target)==leaf && selected==11 && notices==writes && notices);
    assert(SendMessageW(root,WM_APP+10,0,0)==11);
    chosen=qpc();
    cycle1=cycles();
    connectedAfter=GetPropW(target,catalog::navigationProperty)!=nullptr;
    if(text) {
        activate(text);
        auto field=GetDlgItem(text,901);
        unsigned a{},b{};
        SendMessageW(field,EM_GETSEL,WPARAM(&a),LPARAM(&b));
        assert(a==1 && b==3 && GetWindowTextLengthW(field)==4);
    }
    assert(TreeView_GetSelection(target)==leaf);
    assert(TreeView_GetCount(target)==rows);
    if(extra) assert(TreeView_GetCount(extra)==rows);
    assert(DestroyWindow(root));
    if(text) assert(DestroyWindow(text));
    clear(msg,serviced);
#ifdef PATH_LOCAL
    assert(!catalog::dispatch::batch::holding && !catalog::dispatch::active.find(target));
#endif
    finish=qpc();
    printf("%d %d %d %d %d %d %u %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
        scenario,initial,activeAtShow,int(scopeObserved),int(connectedBefore),int(connectedAfter),checks,
        begin,delivered,created,firstInsert,filled,shown,returned,confirmed,chosen,finish,cycle1-cycle0);
    printf(" %llu %llu %llu %llu %llu %llu %llu",started,present,focused,expanded,selectedAt,cFill-cycle0,cShown-cFill);
    memory();
    printf("\n");
    fflush(stdout);
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace route;
    if(argc<5 || argc>32) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    rows=unsigned(_wtoi(argv[2]));
    mode=unsigned(_wtoi(argv[3]));
    if(rows<25 || rows>50000 || mode>3) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=controller;
    cls.lpszClassName=L"SC2V11Transition";
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),Tick(hz.QuadPart));
#ifdef PATH_LOCAL
    constexpr int type=WH_CBT;
#else
    constexpr int type=WH_CALLWNDPROC;
#endif
    HHOOK hook=nullptr;
    if(mode&1) {
        hook=SetWindowsHookExW(type,observe,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    HWND anchor=nullptr;
    auto initStart=qpc();
    if(mode&2) {
        anchor=frame(L"Main - [Offline.SC2Map] - StarCraft II Editor");
        ShowWindow(anchor,SW_SHOWNOACTIVATE);
        activate(anchor);
        UpdateWindow(anchor);
    }
    printf("%d %llu\n",anchor?1:0,qpc()-initStart);
    for(int i=4;i<argc;++i) {
        int which=_wtoi(argv[i]);
        if(which<0 || which>=End) return 5;
        run(which);
    }
    if(anchor) assert(DestroyWindow(anchor));
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
