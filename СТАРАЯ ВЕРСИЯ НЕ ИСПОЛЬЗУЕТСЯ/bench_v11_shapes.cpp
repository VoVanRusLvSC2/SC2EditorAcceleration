// Compare the cost of insertion vs. first layout and first verified use. Private windows only.
#define wmain path_fixture_entry
#include "bench_v11_path_host.cpp"
#undef wmain
#include <vector>
#ifdef V11_GATE
#include "bench_v11_gate.h"
#endif

namespace shapes {
using namespace host;
constexpr unsigned maxDepth=32;
static unsigned rows=0,mode=0,flags=0;
static LARGE_INTEGER hz{};
static HWND mainWindow=nullptr;

static std::wstring name(unsigned i,unsigned stride,unsigned depth) {
    auto offset=i%stride;
    auto code=offset?offset:i/stride;
    auto value=std::to_wstring(code);
    if(flags&1) return L"Example";
    if(flags&2) return (offset?L"Node ":L"Group ")+value;
    if(flags&4) return (offset?L"Дочерняя строка и её дополнительные параметры ":
                           L"Окно редактора пользовательского интерфейса ")+value;
    return (offset==0?L"Раздел ":offset<depth?L"Уровень ":L"Объект ")+value;
}

static void drain() {
    MSG msg{};
    unsigned processed=0;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        assert(++processed<5000);
        DispatchMessageW(&msg);
    }
}

static void test(unsigned stride,unsigned depth) {
    assert(stride && depth && depth<=maxDepth && (depth<stride || (stride==1 && depth==1)));
    assert(stride<=rows && rows<=50000);
    drain();
    target=root=dependent=nullptr;
    selected=notices=writes=0;
    const bool trigger=flags&8,shown=flags&16,owned=flags&32,late=flags&64,editable=flags&128;
    const auto title=(flags&512)?L"Триггеры - [Offline.SC2Map] - StarCraft II Editor":trigger?L"Triggers - [Offline.SC2Map] - StarCraft II Editor":
                            L"UI - [Offline.SC2Map] - StarCraft II Editor";
    auto app=GetModuleHandleW(nullptr);
    std::vector<std::wstring> values;
    values.reserve(rows);
    wchar_t sample[8]{};
    const auto sampleLen=GetEnvironmentVariableW(L"SC2_V11_LAB_SCRIPT",sample,_countof(sample));
    assert(sampleLen<_countof(sample));
    const auto textMode=sampleLen?unsigned(_wtoi(sample)):0u;
    constexpr unsigned periods[]={4,8,16,17,100,50001};
    assert(textMode<10+_countof(periods));
    const unsigned period=textMode<10?0u:periods[textMode-10];
    auto number=[](const wchar_t* key) {
        wchar_t buf[8]{};
        const auto size=GetEnvironmentVariableW(key,buf,_countof(buf));
        assert(size<_countof(buf));
        return size?unsigned(_wtoi(buf)):0u;
    };
    const auto offset=number(L"SC2_V11_LAB_OFFSET");
    const auto width=number(L"SC2_V11_LAB_WIDTH");
    const auto middle=number(L"SC2_V11_LAB_MIDDLE");
    assert(!width || (!textMode && offset>=100 && offset<rows && width<=rows-offset &&
                      middle>depth && middle<=rows && (stride>depth || (stride==1 && depth==1))));
    const auto position=[=](unsigned i) {
        if(!width || i<offset) return i%stride;
        if(i<offset+width) return (i-offset)%middle;
        return (i-offset-width)%stride;
    };
    for(unsigned i=0;i<rows;++i) {
        if(width && i>=offset) {
            const auto group=i<offset+width?middle:stride;
            values.push_back(name(position(i),group,depth));
            if(!position(i)) values.back()=L"Раздел "+std::to_wstring(i);
        } else values.push_back(name(i,stride,depth));
        auto& current=values.back();
        if(textMode==1 || (textMode==2 && !(i%stride)) || (textMode==3 && (i%stride)) ||
           (textMode==7 && i>=1000) || (textMode==8 && i+1==rows) ||
           (period && i%stride && i%period==1)) current+=L" \U0001f600";
        if(textMode==4) current+=L" \u8D44\u6E90";
        if(textMode==5) current+=L" e\u0301";
        if(textMode==6) current+=L" \u0645\u062B\u0627\u0644";
        if(textMode==9) current+=L" \u2605";
    }
    const bool hint=GetEnvironmentVariableW(L"SC2_V11_LAB_HINT",nullptr,0)>0;
    wchar_t buffering[2]{};
    const auto bufferMode=GetEnvironmentVariableW(L"SC2_V11_LAB_BUFFER",buffering,2)==1
                         ?unsigned(buffering[0]-L'0'):0u;
    assert(bufferMode<=3);
    auto buffer=[] {
        TreeView_SetExtendedStyle(target,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
        assert(TreeView_GetExtendedStyle(target)&TVS_EX_DOUBLEBUFFER);
    };
    HTREEITEM lastRoot=nullptr,lastSibling=nullptr,lastParent=nullptr;
    unsigned adjusted=0;
    wchar_t readOption[8]{};
    auto len=GetEnvironmentVariableW(L"SC2_V11_LAB_READBACK",readOption,_countof(readOption));
    assert(len<_countof(readOption));
    unsigned reads=len?unsigned(_wtoi(readOption)):0;
    assert(reads<=256);
    unsigned confirmed=0;
    TVITEMW query{};
    wchar_t observed[128]{};
    query.mask=TVIF_TEXT|TVIF_PARAM;
    query.pszText=observed;
    query.cchTextMax=_countof(observed);
    auto c0=cycles();
    auto begin=qpc();
    root=CreateWindowW(L"SC2V11Shapes",late?L"Loading":title,WS_OVERLAPPEDWINDOW,
                 20,30,640,420,nullptr,nullptr,app,nullptr);
    assert(root);
    target=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS|(editable?TVS_EDITLABELS:0),
                         4,4,392,340,root,HMENU(INT_PTR(trigger && !(flags&256)?28:18)),app,nullptr);
    dependent=CreateWindowW(L"Static",L"0",WS_CHILD|WS_VISIBLE,410,12,120,28,root,
                             HMENU(INT_PTR(60)),app,nullptr);
    assert(target && dependent);
    if(bufferMode==1) buffer();
    if(shown) ShowWindow(root,SW_SHOWNOACTIVATE);
    if(owned) SendMessageW(target,WM_SETREDRAW,FALSE,0);
    auto created=qpc();
    HTREEITEM parent=TVI_ROOT,chain[maxDepth]{},leaf=nullptr;
    const auto wanted=stride==1?0:depth;
    for(unsigned i=0;i<rows;++i) {
        const auto pos=position(i);
        if(!pos) parent=TVI_ROOT;
        auto previous=parent==TVI_ROOT?lastRoot:(parent==lastParent?lastSibling:nullptr);
        HTREEITEM h=nullptr;
        if(hint && previous) {
            TVINSERTSTRUCTW x{};
            x.hParent=parent;
            x.hInsertAfter=previous;
            x.item.mask=TVIF_TEXT|TVIF_PARAM;
            x.item.lParam=LPARAM(i+1);
            x.item.pszText=values[i].data();
            h=TreeView_InsertItem(target,&x);
            assert(h);
            ++adjusted;
        } else h=insert(target,parent,values[i],i+1);
        if(reads) {
            query.hItem=h;
            for(unsigned pass=0;pass<reads;++pass) {
                assert(TreeView_GetCount(target)==i+1);
                assert(TreeView_GetParent(target,h)==(parent==TVI_ROOT?nullptr:parent));
                assert(TreeView_GetItem(target,&query));
                assert(query.lParam==LPARAM(i+1) && observed==values[i]);
                confirmed+=3;
            }
        }
        if(parent==TVI_ROOT) lastRoot=h;
        lastParent=parent;
        lastSibling=h;
        if(i<depth) chain[i]=h;
        if(i==wanted) leaf=h;
        if(pos<depth) parent=h;
    }
    auto filled=qpc();
    auto cFill=cycles();
    bool batch=false,fast=false;
    unsigned long long heldSince=0;
#ifdef PATH_LOCAL
    if(mode) {
        auto slot=catalog::dispatch::active.find(target);
        assert(slot && slot->inserts==rows);
        batch=slot->frame!=nullptr;
        fast=slot->forwarded;
        heldSince=slot->heldSince; // Include batches already released during fill.
    }
#endif
    if(owned) SendMessageW(target,WM_SETREDRAW,TRUE,0);
    if(bufferMode==2) buffer();
    if(late) assert(SetWindowTextW(root,title));
    if(!shown) ShowWindow(root,SW_SHOWNOACTIVATE);
    auto present=qpc();
    UpdateWindow(root);
    UpdateWindow(target);
    auto paint=qpc();
    assert(IsWindowVisible(target) && leaf);
    if(bufferMode==3) buffer();
    if(stride!=1) for(unsigned i=0;i<depth;++i) {
        assert(TreeView_Expand(target,chain[i],TVE_EXPAND));
    }
    auto expanded=qpc();
    if(TreeView_GetSelection(target)==leaf) TreeView_SelectItem(target,nullptr);
    assert(TreeView_SelectItem(target,leaf));
    assert(TreeView_GetSelection(target)==leaf && selected==wanted+1 && notices==writes && notices);
    assert(SendMessageW(root,WM_APP+10,0,0)==selected);
    auto choice=qpc();
    UpdateWindow(target);
    RECT bounds{};
    assert(TreeView_GetItemRect(target,leaf,&bounds,TRUE) && bounds.bottom>bounds.top);
    auto ready=qpc();
    auto c1=cycles();
#ifdef V11_GATE
    assert(SetEvent(gate::done));
    gate::pump(gate::release);
#endif
    assert(TreeView_GetRoot(target)==chain[0] && TreeView_GetCount(target)==rows);
    if(stride!=1) {
        assert(TreeView_GetParent(target,leaf)==chain[depth-1]);
        for(unsigned i=0;i<depth;++i)
            assert(TreeView_GetItemState(target,chain[i],TVIS_EXPANDED)&TVIS_EXPANDED);
    }
    TVITEMW result{};
    wchar_t text[100]{};
    result.mask=TVIF_TEXT|TVIF_PARAM;
    result.pszText=text;
    result.cchTextMax=_countof(text);
    result.hItem=leaf;
    assert(TreeView_GetItem(target,&result) && text==values[wanted] && result.lParam==LPARAM(wanted+1));
    assert(!GetPropW(target,catalog::navigationProperty));
    if(bufferMode) assert(TreeView_GetExtendedStyle(target)&TVS_EX_DOUBLEBUFFER);
    {
        auto check=TreeView_GetRoot(target);
        auto current=check;
        for(unsigned i=0;i<rows;++i) {
            auto pos=position(i);
            if(!pos) {
                if(i) check=TreeView_GetNextSibling(target,check);
                current=check;
            } else if(pos<=depth) current=TreeView_GetChild(target,current);
            else current=TreeView_GetNextSibling(target,current);
            result.hItem=current;
            assert(current && TreeView_GetItem(target,&result) && text==values[i] && result.lParam==LPARAM(i+1));
        }
    }
    auto validated=qpc();
    assert(DestroyWindow(root));
    auto end=qpc();
#ifdef PATH_LOCAL
    assert(!catalog::dispatch::active.find(target) && !catalog::dispatch::batch::holding);
#endif
    printf("%u %u %u %u %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
        stride,depth,unsigned(batch),unsigned(fast),heldSince,begin,created,filled,present,paint,
        expanded,choice,ready,validated,end,cFill-c0,c1-c0);
    memory();
    assert(confirmed==3*reads*rows);
    if(width && len) printf(" %u %u %u %u %u\n",adjusted,confirmed,offset,width,middle);
    else if(textMode && len) printf(" %u %u %u\n",adjusted,confirmed,textMode);
    else if(len) printf(" %u %u\n",adjusted,confirmed);
    else printf(" %u\n",adjusted);
    fflush(stdout);
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace shapes;
    if(argc<7 || argc>54 || argc%2==0) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    rows=unsigned(_wtoi(argv[2]));
    mode=unsigned(_wtoi(argv[3]));
    flags=unsigned(_wtoi(argv[4]));
    if(!rows || rows>50000 || mode>1 || flags>1023) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=owner;
    cls.lpszClassName=L"SC2V11Shapes";
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    QueryPerformanceFrequency(&hz);
#ifdef PATH_LOCAL
    constexpr int type=WH_CBT;
#else
    constexpr int type=WH_CALLWNDPROC;
#endif
    HHOOK hook=nullptr;
    if(mode) {
        hook=SetWindowsHookExW(type,observe,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    mainWindow=CreateWindowW(cls.lpszClassName,L"Text - [Offline.SC2Map] - StarCraft II Editor",
             WS_OVERLAPPEDWINDOW,10,10,450,350,nullptr,nullptr,cls.hInstance,nullptr);
    assert(mainWindow);
    ShowWindow(mainWindow,SW_SHOWNOACTIVATE);
    UpdateWindow(mainWindow);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),Tick(hz.QuadPart));
#ifdef V11_GATE
    assert(argc==7);
    gate::init(argv[1]);
    fflush(stdout);
    gate::pump(gate::begin);
#endif
    for(int i=5;i<argc;i+=2) test(unsigned(_wtoi(argv[i])),unsigned(_wtoi(argv[i+1])));
    drain();
#ifdef V11_GATE
    gate::finish();
#endif
    assert(DestroyWindow(mainWindow));
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
