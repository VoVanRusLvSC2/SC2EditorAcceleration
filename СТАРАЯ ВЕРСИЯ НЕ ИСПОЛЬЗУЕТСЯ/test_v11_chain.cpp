// Guard the previous procedure, host subclasses and original tree-owner lifetime.
#define wmain dispatch_fixture_entry
#include "test_v11_dispatch.cpp"
#undef wmain

namespace check {
using namespace lab;
namespace d=catalog::dispatch;
static bool pre=false,twice=false;
static unsigned inserted=0,ended=0,created=0,notices=0,handled=0,forwarded=0;
constexpr UINT test=WM_APP+132;
constexpr LRESULT response=739;
static LRESULT CALLBACK observer(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==WM_CREATE) ++created;
    if(code==TVM_INSERTITEMW) ++inserted;
    if(code==WM_NCDESTROY) {
        ++ended;
        assert(RemoveWindowSubclass(h,observer,key));
    }
    if(code==test) {
        ++handled;
        return response;
    }
    return DefSubclassProc(h,code,wp,lp);
}

static LRESULT CALLBACK early(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs) {
            auto h=reinterpret_cast<HWND>(wp);
            auto id=reinterpret_cast<UINT_PTR>(event->lpcs->hMenu);
            if((event->lpcs->style&WS_CHILD) && (id==18 || id==28)) {
                if(pre) assert(SetWindowSubclass(h,observer,9,0));
                d::created(h,*event->lpcs);
                if(twice) d::created(h,*event->lpcs);
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

static bool registered(HWND owner,HWND h) {
    DWORD_PTR ref=0;
    return GetWindowSubclass(owner,catalog::treeOwner,reinterpret_cast<UINT_PTR>(h),&ref)!=FALSE;
}

static void trial(bool enabled,int id,unsigned variant) {
    bool first=variant&1;
    bool move=variant&2;
    bool oldDies=variant&4;
    bool navigation=variant&8;
    pre=first;
    twice=(variant&16)!=0;
    inserted=ended=created=handled=0;
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto old=root(title);
    auto next=root(title);
    auto h=child(old,WC_TREEVIEWW,id,0);
    auto record=d::active.find(h);
    assert(record && record->forwarded==(enabled && !first));
    forwarded+=unsigned(record->forwarded);
    assert(created==unsigned(first));
    if(!first) assert(SetWindowSubclass(h,observer,9,0));
    auto branch=put(h,TVI_ROOT,L"Section",3);
    HTREEITEM leaf=nullptr;
    for(int i=1;i<100;++i) leaf=put(h,branch,(L"Unit "+std::to_wstring(i)).c_str(),i+10);
    assert(inserted==100 && record->inserts==100);
    assert(SendMessageW(h,test,0,0)==response);
    ShowWindow(old,SW_SHOWNOACTIVATE);
    assert(!d::batch::holding);
    assert(TreeView_Expand(h,branch,TVE_EXPAND));
    assert(TreeView_SelectItem(h,leaf));
    assert(TreeView_GetSelection(h)==leaf);
    auto path=std::wstring(L"Section")+L'\0'+L"Unit 99";
    if(navigation) {
        late(h,100);
        assert(registered(old,h) && !d::active.find(h));
        assert(query(h,catalog::navigationTag,path)==leaf);
    }
    if(move) {
        assert(SetParent(h,next)==old);
        ShowWindow(next,SW_SHOWNOACTIVATE);
        if(navigation) {
            assert(!registered(next,h));
            assert(!query(h,catalog::navigationTag,path));
        }
    }
    if(oldDies) {
        if(move) {
            assert(DestroyWindow(old));
            if(navigation) assert(!query(h,catalog::navigationTag,path));
        } else assert(DestroyWindow(next));
    }
    if(move && !navigation) {
        late(h,100);
        assert(registered(next,h));
        assert(query(h,catalog::navigationTag,path)==leaf);
    }
    assert(SendMessageW(h,test,0,0)==response && handled==2);
    assert(TreeView_GetSelection(h)==leaf);
    assert(TreeView_GetCount(h)==100);
    assert(DestroyWindow(h));
    assert(!d::active.find(h) && !catalog::live.contains(h));
    assert(ended==1);
    for(auto frame:{old,next}) if(IsWindow(frame)) {
        assert(!registered(frame,h));
        auto other=child(frame,WC_TREEVIEWW,19,0);
        auto node=put(other,TVI_ROOT,L"Other");
        assert(TreeView_SelectItem(other,node));
        assert(DestroyWindow(frame));
    }
    ++notices;
}
}

int wmain(int argc,wchar_t**argv) {
    using namespace lab;
    if(argc!=4) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    int rounds=_wtoi(argv[3]);
    if(rounds<1 || rounds>30) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,check::early,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),rounds);
    for(int r=0;r<rounds;++r) {
        for(int id:{18,28}) for(unsigned variant=0;variant<32;++variant)
            check::trial(_wtoi(argv[2])!=0,id,variant);
        auto self=GetCurrentProcess();
        DWORD handles=0;
        assert(GetProcessHandleCount(self,&handles));
        printf("%d %u %u %lu %lu %lu\n",r,check::notices,check::forwarded,handles,
               GetGuiResources(self,GR_GDIOBJECTS),GetGuiResources(self,GR_USEROBJECTS));
        fflush(stdout);
    }
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
