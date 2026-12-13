// Counts calls made by the catalog, excluding all fixture reads.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#include "bench_v11_census.h"
namespace lab {
using namespace census;
constexpr wchar_t prefix[]=L"SC2V11-Lab-";
static LRESULT CALLBACK watch(int code,WPARAM wp,LPARAM lp) {
#ifdef CENSUS_LOCAL
    if(code==HCBT_CREATEWND && wp && lp) {
        Level level;
        hit(Created);
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs) catalog::dispatch::created(reinterpret_cast<HWND>(wp),*event->lpcs);
    }
#else
    (void)wp;
    if(code==HC_ACTION && lp) {
        Level level;
        hit(Delivery);
        auto& m=*reinterpret_cast<const CWPSTRUCT*>(lp);
#ifdef CENSUS_9
        catalog::observe(m);
#else
        catalog::observeWindow(m);
#endif
    }
#endif
    return CallNextHookEx(nullptr,code,wp,lp);
}

void emit(const char* stage,unsigned flags,const std::vector<HWND>& trees) {
    unsigned attached=0,literal=0;
    for(auto h:trees) {
        if(GetPropW(h,catalog::navigationProperty)) ++attached;
        if(GetPropW(h,L"SC2AccelSelectedPathV10")) ++literal;
    }
    printf("%u,%s,%u,%u",flags,stage,attached,literal);
    for(auto n:counters.n) printf(",%llu",n);
    printf("\n");
    counters={};
}
void external(HWND tree,unsigned n) {
    hit(External);
    auto signal=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(signal);
    std::thread reader([&]{
        DWORD_PTR count=0;
        assert(SendMessageTimeoutW(tree,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG,3000,&count));
        assert(count==n);
        SetEvent(signal);
    });
    for(;;) {
        DWORD rc=MsgWaitForMultipleObjects(1,&signal,FALSE,3500,QS_SENDMESSAGE);
        if(rc==WAIT_OBJECT_0) break;
        assert(rc==WAIT_OBJECT_0+1);
        MSG msg{};
        PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
    }
    reader.join();
    CloseHandle(signal);
}

void exercise(unsigned n,unsigned flags) {
    const bool late=(flags&1)!=0,editable=(flags&2)!=0,multi=(flags&4)!=0;
    const bool triggers=(flags&8)!=0,early=(flags&16)!=0,swap=(flags&32)!=0;
    const bool interleaved=(flags&64)==0;
    const auto title=triggers?L"Triggers - [Test.SC2Map] - StarCraft II Editor":
                              L"UI - [Test.SC2Map] - StarCraft II Editor";
    counters={};
    auto frame=CreateWindowW(L"Static",late?L"Waiting":title,WS_POPUP,
                             0,0,500,500,nullptr,nullptr,nullptr,nullptr);
    assert(frame);
    std::vector<HWND> trees;
    const auto id=triggers?28:18;
    const unsigned size=multi?2u:1u;
    std::vector<HTREEITEM> roots(size),parents(size);
    for(unsigned j=0;j<size;++j) {
        auto h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS|(editable?TVS_EDITLABELS:0),
                             j*225,0,224,370,frame,HMENU(INT_PTR(id)),nullptr,nullptr);
        assert(h);
        trees.push_back(h);
    }
    emit("create",flags,trees);
    if(early) for(auto h:trees) external(h,0);
    emit("early",flags,trees);
    wchar_t text[]=L"Branch";
    for(unsigned k=0;k<size*n;++k) {
        auto j=interleaved?k%size:k/n;
        auto i=interleaved?k/size:k%n;
        TVINSERTSTRUCTW x{};
        x.hParent=i%25?parents[j]:TVI_ROOT;
        x.hInsertAfter=TVI_LAST;
        x.item.mask=TVIF_TEXT|TVIF_PARAM;
        x.item.lParam=LPARAM(i+1);
        x.item.pszText=text;
        auto item=TreeView_InsertItem(trees[j],&x);
        assert(item);
        if(i==0) roots[j]=item;
        if(!(i%25)) parents[j]=item;
    }
    emit("fill",flags,trees);
    if(late) assert(SetWindowTextW(frame,title));
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    for(unsigned j=0;j<size;++j) {
        auto h=trees[j];
        assert(TreeView_SelectItem(h,roots[j]));
        assert(TreeView_GetSelection(h)==roots[j]);
        if(swap) {
            ShowWindow(frame,SW_HIDE);
            assert(SetWindowTextW(frame,L"Waiting"));
            assert(SetWindowTextW(frame,title));
            ShowWindow(frame,SW_SHOWNOACTIVATE);
            assert(TreeView_GetSelection(h)==roots[j]);
        }
    }
    emit("select",flags,trees);
    for(auto h:trees) external(h,n);
    emit("probe",flags,trees);
    for(unsigned j=0;j<size;++j) {
        auto h=trees[j];
        wchar_t value[32]{};
        TVITEMW result{};
        result.mask=TVIF_PARAM|TVIF_TEXT;
        result.pszText=value;
        result.cchTextMax=32;
        result.hItem=roots[j];
        assert(TreeView_GetItem(h,&result));
        assert(result.lParam==1 && !wcscmp(value,text) && TreeView_GetSelection(h)==roots[j]);
    }
    emit("read",flags,trees);
    assert(DestroyWindow(frame));
    for(auto h:trees) assert(!catalog::live.contains(h));
    emit("close",flags,{});
    fflush(stdout);
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace lab;
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    int count=_wtoi(argv[2]);
    if(count<2 || count>5000) return 4;
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),count);
#ifdef CENSUS_LOCAL
    constexpr int type=WH_CBT;
#else
    constexpr int type=WH_CALLWNDPROC;
#endif
    auto hook=SetWindowsHookExW(type,watch,nullptr,GetCurrentThreadId());
    assert(hook);
    for(auto flags:{0,1,2,4,5,6,8,9,10,12,16,17,20,21,32,36,68,69}) exercise(unsigned(count),flags);
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
