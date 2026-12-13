// Verify redraw ownership and text fidelity. Private, synthetic controls only.
#define V11_BATCH_HELPERS
#include "test_v11_batch.cpp"
#undef V11_BATCH_HELPERS

namespace scripts {
using namespace scope;
struct Case {
    unsigned first,second,expectedFirst,expectedFrequent;
    const wchar_t* symbol;
};
constexpr wchar_t emoji[]=L"\U0001f600";
constexpr Case cases[]={
    {0,0,0,0,L""},
    {2,3,2,3,emoji},
    {63,64,63,64,emoji},
    {64,65,64,65,emoji},
    {65,66,65,66,emoji},
    {73,89,73,89,emoji},
    {73,90,73,0,emoji},
    {118,120,118,120,emoji},
    {120,0,120,0,emoji},
    {1,11,0,0,emoji},
    {42,43,42,43,L"\u8d44\u6e90"},
    {73,76,73,76,L"\u2605"},
    {32,33,32,33,L"e\u0301"},
    {89,90,89,90,L"\u0645\u062B\u0627\u0644"},
    {65,70,0,0,L"Группа"},
    {75,76,0,0,L"Café"},
    {73,79,0,0,L""}, // exactly 255 code units
    {73,79,73,79,L""}, // 256 code units
    {0,0,32,32,emoji}, // rename
    {0,0,76,76,emoji},
    {0,0,0,0,L""}, // state without a label
    {0,0,0,0,L""}, // ordinary branch sort must release
    {0,0,0,0,emoji}, // one per branch
    {0,0,0,0,emoji}, // four labels before activation
    {0,0,0,0,emoji}, // fourth label after activation
    {0,0,0,0,emoji}, // replenish once
    {0,0,0,0,emoji}, // replenish repeatedly
    {0,0,0,0,emoji}, // a late dense patch
};
static bool patch(unsigned index,unsigned i) {
    switch(index) {
        case 22:return i%10==2;
        case 23:return i>=52 && i<=55;
        case 24:return i>=62 && i<=65;
        case 25:return (i>=62 && i<=64) || i==72 || i==73;
        case 26:return (i>=42 && i<=44) || i==52 || i==62 || i==72 || i==73;
        case 27:return i>=116 && i<=119;
        default:return false;
    }
}
static unsigned run(int id,unsigned index,unsigned policy) {
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(title);
    Counters seen{};
    auto h=make(frame,id,seen);
    auto& t=cases[index];
    auto stop=policy==1?t.expectedFirst:policy==2?t.expectedFrequent:0;
    if(policy==3) {
        if(index==1 || index==18 || index==19) stop=t.expectedFrequent;
        constexpr unsigned expected[]={0,55,65,73,73,119};
        if(index>=22) stop=expected[index-22];
    }
    if(index==21) stop=76;
    std::array<std::wstring,121> labels;
    std::array<HTREEITEM,121> items{};
    HTREEITEM parent=nullptr;
    unsigned began=0,ended=0;
    for(unsigned i=1;i<=120;++i) {
        const bool top=(i-1)%10==0;
        labels[i]=L"Имя "+std::to_wstring(i);
        if(t.first==i || t.second==i || patch(index,i)) {
            labels[i]+=t.symbol;
            if(index==16 || index==17) labels[i].resize(index==16?255:256,L'X');
        }
        items[i]=put(h,top?TVI_ROOT:parent,labels[i].c_str(),i);
        if(top) parent=items[i];
        if((index==18 && i==32) || (index==19 && i==76)) {
            labels[2]+=emoji;
            rename(h,items[2],labels[2].c_str());
        }
        if(index==20 && i==76) {
            TVITEMW change{};
            change.hItem=items[2];
            change.mask=TVIF_PARAM;
            change.lParam=2;
            assert(TreeView_SetItem(h,&change));
        }
        if(index==21 && i==76) assert(TreeView_SortChildren(h,items[1],FALSE));
        auto active=held(h);
        if(active && !began) began=i;
        if(!active && began && !ended) ended=i;
        assert(active==(i>=64 && (!stop || i<stop)));
        assert(!IsWindowVisible(h));
    }
    assert(began==((stop && stop<=64)?0u:64u));
    assert(ended==(began?stop:0));
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    drain();
    assert(!held(h) && !b::holding && IsWindowVisible(h));
    assert(seen.off==int(began!=0) && seen.off==seen.on);
    assert(TreeView_GetCount(h)==120);
    for(unsigned i=1;i<=120;++i) {
        wchar_t text[300]{};
        TVITEMW item{};
        item.hItem=items[i];
        item.mask=TVIF_PARAM|TVIF_TEXT;
        item.pszText=text;
        item.cchTextMax=_countof(text);
        assert(TreeView_GetItem(h,&item) && item.lParam==i && labels[i]==text);
    }
    assert(TreeView_Expand(h,items[1],TVE_EXPAND));
    assert(TreeView_SelectItem(h,items[2]) && TreeView_GetSelection(h)==items[2]);
    assert(TreeView_SortChildren(h,items[1],FALSE));
    assert(TreeView_GetSelection(h)==items[2]);
    late(h,120);
    std::wstring path=labels[1]+wchar_t(0)+labels[2];
    assert(query(h,catalog::candidatePathTag,path)==items[2]);
    assert(query(h,catalog::verifyPathTag,path)==items[2]);
    rename(h,items[3],labels[2].c_str());
    assert(!query(h,catalog::candidatePathTag,path));
    assert(TreeView_DeleteItem(h,items[3]));
    assert(query(h,catalog::verifyPathTag,path)==items[2]);
    assert(DestroyWindow(frame));
    drain();
    assert(!catalog::opened::windows.count && !catalog::dispatch::active.find(h));
    return began?ended?1:2:0;
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    auto policy=unsigned(_wtoi(argv[2]));
    if(policy>3 || scope::b::textPolicy()!=policy) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%u\n",GetCurrentProcessId(),GetCurrentThreadId(),policy);
    unsigned result[3]{};
    for(int id:{18,28}) for(unsigned i=0;i<(policy==3?_countof(scripts::cases):22);++i) {
        printf("%d %u\n",id,i);
        fflush(stdout);
        ++result[scripts::run(id,i,policy)];
    }
    assert(UnhookWindowsHookEx(hook));
    printf("cases %u %u %u\n",result[0],result[1],result[2]);
    return 0;
}
