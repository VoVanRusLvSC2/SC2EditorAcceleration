// Read-only message fast path vs normal delivery, including callback labels and re-entry.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace proofRead {
using namespace lab;
struct State {
    HWND h{};
    HTREEITEM other{};
    unsigned notifications=0,updates=0;
    bool enabled=false,busy=false;
};
static LRESULT CALLBACK owner(HWND frame,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR data) {
    auto& s=*reinterpret_cast<State*>(data);
    if(code==WM_NCDESTROY) {
        assert(RemoveWindowSubclass(frame,owner,key));
    }
    if(code==WM_NOTIFYFORMAT) return NFR_UNICODE;
    if(code==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->code==TVN_GETDISPINFOW) {
            auto& item=reinterpret_cast<NMTVDISPINFOW*>(lp)->item;
            if((item.mask&TVIF_TEXT) && item.pszText && item.cchTextMax>0) {
                if(s.enabled && !s.busy && !s.updates && s.h==n->hwndFrom) {
                    s.busy=true;
                    ++s.updates;
                    assert(TreeView_GetCount(s.h)==3);
                    rename(s.h,s.other,L"Changed");
                    s.busy=false;
                }
                wcsncpy_s(item.pszText,item.cchTextMax,L"From callback",_TRUNCATE);
                ++s.notifications;
            }
            return 0;
        }
    }
    return DefSubclassProc(frame,code,wp,lp);
}

static void text(HWND h,HTREEITEM item,const wchar_t* expected,LPARAM value) {
    wchar_t result[70]{};
    TVITEMW info{};
    info.hItem=item;
    info.mask=TVIF_TEXT|TVIF_PARAM;
    info.pszText=result;
    info.cchTextMax=_countof(result);
    assert(TreeView_GetItem(h,&info));
    assert(wcscmp(result,expected)==0 && info.lParam==value);
    char narrow[70]{};
    TVITEMA ascii{};
    ascii.hItem=item;
    ascii.mask=TVIF_TEXT|TVIF_PARAM;
    ascii.pszText=narrow;
    ascii.cchTextMax=_countof(narrow);
    assert(SendMessageW(h,TVM_GETITEMA,0,reinterpret_cast<LPARAM>(&ascii)));
    assert(ascii.lParam==value);
    wchar_t converted[70]{};
    assert(MultiByteToWideChar(CP_ACP,0,narrow,-1,converted,_countof(converted)));
    assert(wcscmp(converted,expected)==0);
}

static void exercise(int id,bool callback,bool active,bool early,bool delayed) {
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(delayed?L"Loading":title);
    State state{};
    assert(SetWindowSubclass(frame,owner,89,reinterpret_cast<DWORD_PTR>(&state)));
    auto h=state.h=child(frame,WC_TREEVIEWW,id,0);
    assert(catalog::dispatch::active.find(h)->forwarded);
    assert(TreeView_GetCount(h)==0);
    if(early) {
        late(h,0);
        assert(!GetPropW(h,catalog::navigationProperty));
    }
    auto branch=put(h,TVI_ROOT,L"Section",11);
    auto leaf=put(h,branch,callback?LPSTR_TEXTCALLBACKW:L"Fixed",12);
    auto other=state.other=put(h,branch,L"Sibling",13);
    const auto value=callback?L"From callback":L"Fixed";
    assert(TreeView_GetCount(h)==3 && !GetPropW(h,catalog::navigationProperty));
    assert(TreeView_GetRoot(h)==branch && TreeView_GetChild(h,branch)==leaf);
    assert(TreeView_GetNextSibling(h,leaf)==other && !TreeView_GetNextSibling(h,other));
    text(h,leaf,value,12);
    text(h,other,L"Sibling",13);
    if(delayed) {
        late(h,3);
        assert(!GetPropW(h,catalog::navigationProperty));
        assert(SetWindowTextW(frame,title));
    }
    late(h,3);
    assert(GetPropW(h,catalog::navigationProperty));
    assert(!!catalog::opened::windows.find(h)==active);
    assert(!!GetPropW(h,catalog::verifyPathProperty)==!callback);
    state.enabled=true;
    const auto priorNotices=state.notifications;
    for(int i=0;i<5;++i) {
        assert(TreeView_GetCount(h)==3);
        assert(TreeView_GetChild(h,branch)==leaf && TreeView_GetNextSibling(h,leaf)==other);
        text(h,leaf,value,12);
        text(h,other,callback?L"Changed":L"Sibling",13);
    }
    assert(state.updates==unsigned(callback));
    assert((state.notifications>priorNotices)==callback);
    assert(TreeView_Expand(h,branch,TVE_EXPAND));
    assert(TreeView_SelectItem(h,other));
    rename(h,other,L"Renamed");
    text(h,other,L"Renamed",13);
    assert(TreeView_GetSelection(h)==other && TreeView_GetParent(h,other)==branch);
    assert(TreeView_DeleteItem(h,leaf) && TreeView_GetCount(h)==2);
    assert(TreeView_GetChild(h,branch)==other && !TreeView_GetNextSibling(h,other));
    late(h,2);
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.find(h) && !catalog::dispatch::active.find(h));
}
}
int wmain(int argc,wchar_t**argv) {
    if(argc!=4) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    auto mode=_wtoi(argv[2]), rounds=_wtoi(argv[3]);
    if(mode<0 || mode>=8 || rounds<1 || rounds>120) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),mode);
    assert(catalog::dispatch::forward::fastRead()==bool(mode&1));
    assert(catalog::dispatch::forward::fastCount()==bool(mode&2));
    unsigned cases=0;
    for(int cycle=0;cycle<rounds;++cycle) {
        for(int id:{18,28}) for(bool callback:{false,true}) for(bool early:{false,true})
            for(bool delayed:{false,true}) {
                proofRead::exercise(id,callback,(mode&4)!=0,early,delayed);
                ++cases;
            }
        assert(!catalog::opened::windows.count);
        DWORD handles=0;
        auto self=GetCurrentProcess();
        assert(GetProcessHandleCount(self,&handles));
        printf("%d %u %lu %lu %lu\n",cycle,cases,handles,GetGuiResources(self,GR_GDIOBJECTS),
               GetGuiResources(self,GR_USEROBJECTS));
    }
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
