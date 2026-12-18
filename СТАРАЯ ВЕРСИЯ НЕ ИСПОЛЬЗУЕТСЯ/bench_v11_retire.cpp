// Lab only. Observe teardown and the first useful selection independently.
// No editor, access to other processes or changes to module code.
#define wmain path_fixture_entry
#define PATH_LOCAL
#include "bench_v11_path_host.cpp"
#undef wmain

namespace closing {
using namespace host;
static unsigned action=0,deleted=0,writesDuringClose=0,count=0;
static bool closingFrame=false;
static Tick beginDestroy=0,endDestroy=0,beginNC=0,endNC=0;
static Tick fingerprint=14695981039346656037ull;
static std::vector<unsigned char> seen;
static LRESULT CALLBACK observeDelete(HWND h,UINT code,WPARAM wp,LPARAM lp) {
    if(code==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->hwndFrom==target && n->code==TVN_DELETEITEMW) {
            const auto& item=reinterpret_cast<NMTREEVIEWW*>(lp)->itemOld;
            const auto v=unsigned(item.lParam);
            assert(v>=1 && v<=count && !seen[v]);
            seen[v]=1;
            ++deleted;
            fingerprint=(fingerprint^v)*1099511628211ull;
        }
    }
    return owner(h,code,wp,lp);
}

static LRESULT CALLBACK observeClose(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_SETREDRAW && closingFrame) ++writesDuringClose;
    if(code==WM_DESTROY) {
        assert(closingFrame && !beginDestroy);
        beginDestroy=qpc();
        if(action==1) SendMessageW(h,WM_SETREDRAW,FALSE,0);
        auto result=DefSubclassProc(h,code,wp,lp);
        endDestroy=qpc();
        return result;
    }
    if(code==WM_NCDESTROY) {
        assert(closingFrame && !beginNC);
        beginNC=qpc();
        assert(RemoveWindowSubclass(h,observeClose,key));
        auto result=DefSubclassProc(h,code,wp,lp);
        endNC=qpc();
        return result;
    }
    return DefSubclassProc(h,code,wp,lp);
}

static HTREEITEM put(HTREEITEM parent,const std::wstring& label,unsigned value) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_FIRST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    x.item.lParam=LPARAM(value);
    x.item.pszText=const_cast<wchar_t*>(label.c_str());
    auto r=TreeView_InsertItem(target,&x);
    assert(r);
    return r;
}

static void trial(unsigned mode,unsigned width,int id) {
    seen.assign(count+1,0);
    const auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                            L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto app=GetModuleHandleW(nullptr);
    std::vector<std::wstring> values(count);
    for(unsigned i=0;i<count;++i) values[i]=L"Объект "+std::to_wstring(i);
    const auto start=qpc();
    root=CreateWindowW(L"SC2V11CloseLab",title,WS_OVERLAPPEDWINDOW,
                 20,30,640,420,nullptr,nullptr,app,nullptr);
    assert(root);
    target=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS,
                         4,4,392,340,root,HMENU(INT_PTR(id)),app,nullptr);
    dependent=CreateWindowW(L"Static",L"0",WS_CHILD|WS_VISIBLE,410,12,120,28,root,
                            HMENU(INT_PTR(60)),app,nullptr);
    assert(target && dependent);
    if(mode) {
        auto r=catalog::dispatch::active.find(target);
        assert(r && r->forwarded);
    }
    assert(SetWindowSubclass(target,observeClose,453,0));
    SendMessageW(target,WM_SETREDRAW,FALSE,0);
    const auto begin=qpc();
    HTREEITEM top=nullptr,leaf=nullptr;
    for(unsigned g=count/width;g-->0;) {
        const auto i=g*width;
        top=put(TVI_ROOT,values[i],i+1);
        leaf=top;
        for(unsigned j=width;j-->1;) leaf=put(top,values[i+j],i+j+1);
    }
    const auto filled=qpc();
    SendMessageW(target,WM_SETREDRAW,TRUE,0);
    const auto resumed=qpc();
    ShowWindow(root,SW_SHOWNOACTIVATE);
    UpdateWindow(root);
    UpdateWindow(target);
    const auto shown=qpc();
    assert(TreeView_GetCount(target)==count && TreeView_GetRoot(target)==top && IsWindowVisible(target));
    if(width>1) assert(TreeView_Expand(target,top,TVE_EXPAND));
    if(TreeView_GetSelection(target)==leaf) TreeView_SelectItem(target,nullptr);
    assert(TreeView_SelectItem(target,leaf));
    UpdateWindow(target);
    UpdateWindow(dependent);
    const auto number=width>1?2u:1u;
    assert(TreeView_GetSelection(target)==leaf && selected==number && notices && writes==notices);
    assert(SendMessageW(root,WM_APP+10,0,0)==number);
    const auto ready=qpc();
    const auto cpu=cycles();
    const auto close=qpc();
    closingFrame=true;
    if(action==2) SendMessageW(target,WM_SETREDRAW,FALSE,0);
    if(action==3 || action==4) {
        if(action==4) SendMessageW(target,WM_SETREDRAW,FALSE,0);
        assert(TreeView_DeleteAllItems(target));
        assert(TreeView_GetCount(target)==0);
    }
    const auto prepared=qpc();
    assert(DestroyWindow(root));
    const auto done=qpc();
    const auto cpuAfter=cycles();
    assert(!IsWindow(root) && !IsWindow(target) && !IsWindow(dependent));
    assert(!catalog::dispatch::active.find(target) && !catalog::dispatch::batch::holding);
    assert(beginDestroy && endDestroy && beginNC && endNC);
    printf("%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %u %u %llu %u",
        start,begin,filled,resumed,shown,ready,close,prepared,beginDestroy,endDestroy,
        beginNC,endNC,done,cpuAfter-cpu,selected,deleted,fingerprint,writesDuringClose);
    memory();
    printf("\n");
}
}

int wmain(int argc,wchar_t**argv) {
    using namespace closing;
    if(argc!=7) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    int id=_wtoi(argv[2]);
    count=unsigned(_wtoi(argv[3]));
    auto width=unsigned(_wtoi(argv[4])),mode=unsigned(_wtoi(argv[5]));
    action=unsigned(_wtoi(argv[6]));
    if((id!=18 && id!=28) || !width || !count || count>50000 || count%width || mode>1 || action>4)
        return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=observeDelete;
    cls.lpszClassName=L"SC2V11CloseLab";
    cls.hbrBackground=HBRUSH(COLOR_WINDOW+1);
    assert(RegisterClassW(&cls));
    HHOOK hook=nullptr;
    if(mode) {
        hook=SetWindowsHookExW(WH_CBT,observe,nullptr,GetCurrentThreadId());
        assert(hook);
    }
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),Tick(hz.QuadPart));
    trial(mode,width,id);
    if(hook) assert(UnhookWindowsHookEx(hook));
    return 0;
}
