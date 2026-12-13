// Failure, nesting and lifetime cases for the CPU-only hidden tree fixture.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain
namespace scope {
using namespace lab;
namespace b=catalog::dispatch::batch;
struct Counters {
    int off{},on{},paint{},mode{};
    bool changed=false;
};
static LRESULT CALLBACK outer(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR token,DWORD_PTR data) {
    auto& test=*reinterpret_cast<Counters*>(data);
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,outer,token);
    if(msg==WM_PAINT) ++test.paint;
    if(msg==WM_SETREDRAW) {
        if(wp) ++test.on;
        else {
            ++test.off;
            if(!test.changed && test.mode==17) {
                test.changed=true;
                ShowWindow(GetAncestor(h,GA_ROOT),SW_SHOWNOACTIVATE);
            }
            if(!test.changed && test.mode==18) {
                test.changed=true;
                return 0; // the host consumed the command
            }
            if(!test.changed && test.mode==25) {
                test.changed=true;
                SendMessageW(h,WM_SETREDRAW,TRUE,0);
            }
            if(!test.changed && test.mode==26) {
                test.changed=true;
                assert(DestroyWindow(h));
                return 0;
            }
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static bool held(HWND h) {
    auto r=catalog::dispatch::active.find(h);
    return r && r->frame;
}
static void drain() {
    MSG msg{};
    unsigned accepted=0;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        assert(++accepted<10000);
        DispatchMessageW(&msg);
    }
}
static HWND make(HWND parent,int id,Counters& seen,bool hidden=false,bool edit=false) {
    auto h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|(hidden?0:WS_VISIBLE)|TVS_HASBUTTONS|
                            (edit?TVS_EDITLABELS:0),0,0,400,320,parent,HMENU(INT_PTR(id)),nullptr,nullptr);
    assert(h && tracking(h));
    assert(SetWindowSubclass(h,outer,51,DWORD_PTR(&seen)));
    return h;
}

[[maybe_unused]] static void trial(int id,int variant,bool enabled) {
    Counters seen{};
    seen.mode=variant;
    const auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                            L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(variant==1?L"Loading":variant==2?L"UI - [Test.SC2Map] - Other":title);
    auto h=make(frame,id,seen,variant==3,variant==4);
    if(variant==5) ShowWindow(frame,SW_SHOWNOACTIVATE);
    if(variant==6 || variant==7) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    if(variant==7) SendMessageW(h,WM_SETREDRAW,TRUE,0);
    auto branch=put(h,TVI_ROOT,L"Group",77);
    HTREEITEM leaf=nullptr;
    for(unsigned i=1;i<100;++i) {
        if(i==63) assert(!held(h));
        if(i==63 && variant==26 && enabled) {
            TVINSERTSTRUCTW x{};
            x.hParent=branch;
            x.hInsertAfter=TVI_LAST;
            x.item.mask=TVIF_TEXT;
            wchar_t name[]=L"Destroyed";
            x.item.pszText=name;
            TreeView_InsertItem(h,&x);
            assert(seen.changed && !IsWindow(h) && !held(h) && !b::holding);
            assert(DestroyWindow(frame));
            drain();
            return;
        }
        auto item=put(h,branch,(L"Unit "+std::to_wstring(i)).c_str(),i);
        if(i==10) leaf=item;
    }
    const bool expect=enabled && (variant==0 || variant>=8);
    if(expect && variant!=17 && variant!=18 && variant!=25) {
        if(!held(h)) {
            printf("Unexpected release %d %d %d %d\n",id,variant,seen.off,seen.on);
            fflush(stdout);
        }
        assert(held(h) && !IsWindowVisible(h));
        assert(seen.off==1 && seen.on==0);
    } else assert(!held(h));
    switch(variant) {
        case 0: ShowWindow(frame,SW_SHOWNOACTIVATE);break;
        case 1: case 2: assert(SetWindowTextW(frame,title));break;
        case 6: assert(seen.off==1 && seen.on==0); SendMessageW(h,WM_SETREDRAW,TRUE,0);break;
        case 8: drain();break;
        case 9: SendMessageW(h,WM_CANCELMODE,0,0);break;
        case 10: assert(SetWindowTextW(frame,L"Renamed"));break;
        case 11:
            SendMessageW(h,WM_SETREDRAW,FALSE,0);
            assert(!held(h) && seen.on==0);
            ShowWindow(frame,SW_SHOWNOACTIVATE);
            drain();
            assert(seen.on==0);
            SendMessageW(h,WM_SETREDRAW,TRUE,0);
            break;
        case 12: SendMessageW(h,WM_SETREDRAW,TRUE,0);break;
        case 13: ShowWindow(h,SW_HIDE);break;
        case 14: assert(TreeView_Expand(h,branch,TVE_EXPAND));break;
        case 15: late(h,100);assert(GetPropW(h,catalog::navigationProperty));break;
        case 16:
            assert(DestroyWindow(h));
            assert(!held(h) && !b::holding);
            assert(DestroyWindow(frame));
            drain();
            return;
        case 17: case 18: case 25: assert(seen.changed==enabled);break;
        case 26: assert(!enabled);break;
        case 27: {
            auto second=root(title);
            ShowWindow(second,SW_SHOWNOACTIVATE);
            assert(SetParent(h,second)==frame);
            assert(!held(h) && !b::holding && IsWindowVisible(h));
            assert(TreeView_GetCount(h)==100);
            assert(DestroyWindow(frame));
            frame=second;
            break;
        }
        case 28: {
            auto second=root(title);
            assert(SetParent(h,second)==frame);
            ShowWindow(second,SW_SHOWNOACTIVATE);
            assert(!held(h) && !b::holding && IsWindowVisible(h));
            assert(DestroyWindow(frame));
            frame=second;
            break;
        }
        case 29:
            SendMessageW(h,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),0);
            break;
        case 30: {
            SendMessageW(h,TVM_ENSUREVISIBLE,0,LPARAM(leaf));
            break;
        }
        case 19: assert(TreeView_SelectItem(h,leaf));break;
        case 20:
            SendMessageW(h,WM_THEMECHANGED,0,0);
            break;
        case 21: assert(TreeView_SortChildren(h,branch,FALSE));break;
        case 22:
            assert(TreeView_DeleteAllItems(h));
            assert(TreeView_GetCount(h)==0);
            assert(!held(h));
            branch=put(h,TVI_ROOT,L"Group",77);
            for(unsigned i=1;i<100;++i) {
                auto item=put(h,branch,(L"Unit "+std::to_wstring(i)).c_str(),i);
                if(i==10) leaf=item;
            }
            break;
        case 23:
            assert(SetWindowPos(frame,nullptr,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|
                              SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER));
            break;
        case 24:
            assert(DestroyWindow(frame));
            assert(!b::holding && !held(h));
            drain();
            return;
    }
    assert(!held(h) && !b::holding);
    drain();
    if(variant==6 || variant==7) assert(seen.off==1 && seen.on==1);
    else if(variant==11) assert(seen.off==1+int(enabled) && seen.on==1);
    else if(variant==12) assert(seen.off==int(enabled) && seen.on==1);
    else assert(seen.off==int(expect) && seen.on==int(expect));
    bool hidden=variant==3 || variant==13;
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    assert(!!IsWindowVisible(h)!=hidden);
    if(hidden) ShowWindow(h,SW_SHOWNOACTIVATE);
    assert(IsWindowVisible(h));
    assert(TreeView_GetCount(h)==100 && TreeView_GetRoot(h)==branch);
    assert(TreeView_SelectItem(h,leaf) && TreeView_GetSelection(h)==leaf);
    wchar_t text[64]{};
    TVITEMW result{};
    result.hItem=leaf;result.mask=TVIF_TEXT|TVIF_PARAM;
    result.pszText=text;result.cchTextMax=64;
    assert(TreeView_GetItem(h,&result) && result.lParam==10 && !wcscmp(text,L"Unit 10"));
    auto paintBefore=seen.paint;
    assert(RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW));
    assert(seen.paint>paintBefore);
    assert(DestroyWindow(frame) && !catalog::dispatch::active.find(h));
    drain();
}
[[maybe_unused]] static void together(bool enabled) {
    auto frame=root(L"UI - [Test.SC2Map] - StarCraft II Editor");
    Counters first{},second{};
    auto a=make(frame,18,first);
    auto h=make(frame,18,second);
    for(int i=0;i<80;++i) {
        put(a,TVI_ROOT,L"A");
        put(h,TVI_ROOT,L"B");
    }
    assert(b::holding==(enabled?2u:0u));
    SendMessageW(a,WM_CANCELMODE,0,0);
    assert(!held(a) && held(h)==enabled);
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    assert(!held(h) && !b::holding && first.on==int(enabled) && second.on==int(enabled));
    assert(TreeView_GetCount(a)==80 && TreeView_GetCount(h)==80);
    assert(DestroyWindow(frame));
    drain();
}
}
#ifndef V11_BATCH_HELPERS
int wmain(int argc,wchar_t**argv) {
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,batch\n",GetCurrentProcessId(),GetCurrentThreadId());
    auto enabled=_wtoi(argv[2])!=0;
    assert(enabled==scope::b::enabled());
    for(int id:{18,28}) for(int i=0;i<=30;++i) {
        printf("%d %d\n",id,i);
        fflush(stdout);
        scope::trial(id,i,enabled);
    }
    scope::together(enabled);
    assert(UnhookWindowsHookEx(hook));
    printf("cases,63\n");
    return 0;
}

#endif
