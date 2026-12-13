// Check timing boundaries, nested insertion, late queries and identity retirement.
#define wmain dispatch_fixture_entry
#include "test_v11_dispatch.cpp"
#undef wmain

namespace edge {
using namespace lab;
static LRESULT CALLBACK nested(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==TVM_GETCOUNT) {
        assert(RemoveWindowSubclass(h,nested,key));
        put(h,TVI_ROOT,L"Nested",1);
    }
    return DefSubclassProc(h,code,wp,lp);
}

void scenario(bool wait,int id,int mode) {
    const auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                            L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(mode==1?L"Loading":title);
    auto h=child(frame,WC_TREEVIEWW,id,mode==2?TVS_EDITLABELS:0);
    if(mode==3) ShowWindow(frame,SW_SHOWNOACTIVATE);
    if(mode==4) assert(SetWindowSubclass(h,nested,2,0));
    const bool early=mode!=4 && mode!=5;
    const bool expect=early && mode!=1 && (!wait || mode==3);
    if(early) {
        late(h,0);
        assert(!!GetPropW(h,catalog::navigationProperty)==expect);
        assert(tracking(h)!=expect);
    }
    if(mode==1) assert(SetWindowTextW(frame,title));
    auto branch=put(h,TVI_ROOT,L"Root",7);
    HTREEITEM leaf=nullptr;
    for(int i=1;i<128;++i) leaf=put(h,branch,(L"Unit "+std::to_wstring(i)).c_str(),i+10);
    auto r=catalog::dispatch::active.find(h);
    if(!expect) {
        assert(r && r->measured.complete==128 && r->measured.nested==unsigned(mode==4));
        assert(r->measured.maximum && r->measured.maximum<=r->measured.total);
        assert(!!r->frame==(mode!=2 && mode!=4));
    }
    if(mode!=3) ShowWindow(frame,SW_SHOWNOACTIVATE);
    assert(TreeView_Expand(h,branch,TVE_EXPAND));
    assert(TreeView_SelectItem(h,leaf) && TreeView_GetSelection(h)==leaf);
    auto count=mode==4?129:128;
    late(h,count);
    assert(GetPropW(h,catalog::navigationProperty) && !tracking(h));
    assert(!catalog::dispatch::active.find(h));
    assert(query(h,catalog::navigationTag,std::wstring(L"Root")+L'\0'+L"Unit 127")==leaf);
    assert(TreeView_GetSelection(h)==leaf && TreeView_GetCount(h)==unsigned(count));
    assert(DestroyWindow(frame));
    assert(!catalog::dispatch::batch::holding);
}
}

int wmain(int argc,wchar_t**argv) {
    using namespace lab;
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto& p=catalog::diagnostic::session;
    assert(p.connect());
    auto hook=SetWindowsHookExW(WH_CBT,creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%llu\n",GetCurrentProcessId(),GetCurrentThreadId(),catalog::diagnostic::now());
    for(int id:{18,28}) for(int mode=0;mode<6;++mode) edge::scenario(_wtoi(argv[2])!=0,id,mode);
    assert(UnhookWindowsHookEx(hook));
    p.disconnect();
    return 0;
}
