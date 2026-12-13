// Exercises the real query handler on fixtures only. No external editor.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace proofQuery {
using namespace lab;
using catalog::PathIndex;
static HTREEITEM nested=nullptr;
static LRESULT CALLBACK change(HWND h,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(code==TVM_GETITEMW && nested) {
        const auto victim=nested;
        nested=nullptr;
        rename(h,victim,L"Nested");
    }
    if(code==WM_NCDESTROY) assert(RemoveWindowSubclass(h,change,key));
    return DefSubclassProc(h,code,wp,lp);
}

static std::wstring name(unsigned n) {
    return L"Пункт "+std::to_wstring(n)+L" \U0001f600";
}
static HTREEITEM add(HWND h,HTREEITEM parent,const std::wstring& label,unsigned value) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_FIRST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    x.item.lParam=LPARAM(value);
    x.item.pszText=const_cast<wchar_t*>(label.c_str());
    auto r=TreeView_InsertItem(h,&x);
    assert(r);
    return r;
}

static void exercise(int id,bool depth,int mode) {
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(title);
    auto h=child(frame,WC_TREEVIEWW,id,TVS_HASBUTTONS);
    auto parent=depth?put(h,TVI_ROOT,L"   Раздел  ",1):TVI_ROOT;
    auto pathPrefix=depth?std::wstring(L"Раздел")+wchar_t(0):L"";
    std::array<HTREEITEM,4096> nodes{};
    for(auto j=nodes.size();j-->0;) nodes[j]=add(h,parent,name(unsigned(j)),unsigned(j)+2);
    assert(TreeView_GetCount(h)==nodes.size()+unsigned(depth));
    late(h,static_cast<unsigned>(nodes.size()+depth));
    assert(GetPropW(h,catalog::candidatePathProperty));
    auto module=catalog::opened::windows.find(h);
    assert(module && module->fixedLabels && !module->paths);
    auto match=[&](const std::wstring& label,HTREEITEM expected) {
        const auto prior=TreeView_GetSelection(h);
        assert(query(h,catalog::candidatePathTag,pathPrefix+label)==expected);
        assert(TreeView_GetSelection(h)==prior);
    };
    for(unsigned j=0;j<20;++j) match(name(j),nodes[j]);
    auto state=module->paths;
    assert(state && state->order==!!(mode&2) && state->groupSize==((mode&1)?65536:4096));
    auto group=state->find(parent);
    assert(group && group->ordered==!!(mode&2) && group->names.size()==nodes.size());
    assert(bool(group->offsets)==state->buckets);
    assert(TreeView_SelectItem(h,nodes[7]));
    assert(query(h,catalog::verifyPathTag,pathPrefix+name(7))==nodes[7]);
    // Inject a false hash candidate while retaining the genuine, unique target.
    auto hash=[](unsigned j){auto v=name(j);return PathIndex::key(v.data(),v.size());};
    auto it=std::find_if(group->names.begin(),group->names.end(),[&](auto& e){return e.item==nodes[520];});
    assert(it!=group->names.end());
    // Inject only before rebuilding the partition. Never mutate a live partition.
    group->offsets.reset();
    group->scans=0;
    it->key=hash(500);
    group->ordered=false;
    for(unsigned j=40;j<51;++j) match(name(j),nodes[j]);
    assert(bool(group->offsets)==state->buckets);
    match(name(500),nodes[500]);
    rename(h,nodes[520],name(520).c_str());
    assert(!group->offsets);
    match(name(520),nodes[520]);
    assert(!group->dirty);
    // Duplicate paths must remain ambiguous even when the previous scan
    // stopped before visiting the last renamed sibling.
    rename(h,nodes[91],name(7).c_str());
    rename(h,nodes[99],name(7).c_str());
    rename(h,nodes[529],L"Updated");
    for(unsigned j=0;j<12;++j) {
        match(name(7),nullptr);
        assert(!query(h,catalog::verifyPathTag,pathPrefix+name(7)));
    }
    match(L"Updated",nodes[529]);
    assert(!group->dirty);
    assert(TreeView_GetSelection(h)==nodes[7]);
    rename(h,nodes[91],L"Restored");
    match(name(7),nullptr);
    rename(h,nodes[99],name(99).c_str());
    match(name(7),nodes[7]);
    match(name(91),nullptr);
    match(L"Restored",nodes[91]);
    for(unsigned j=70;j<87;++j) match(name(j),nodes[j]);
    assert(group->ordered==!!(mode&2));
    assert(TreeView_SortChildren(h,parent,FALSE));
    assert(!module->paths);
    assert(TreeView_GetSelection(h)==nodes[7]);
    match(name(7),nodes[7]);
    assert(TreeView_DeleteItem(h,nodes[91]));
    match(L"Restored",nullptr);
    auto other=add(h,parent,L"Restored",1);
    match(L"Restored",other);
    if(depth) {
        auto twin=put(h,TVI_ROOT,L"Раздел",0);
        match(name(7),nullptr);
        assert(TreeView_DeleteItem(h,twin));
        match(name(7),nodes[7]);
    }
    for(unsigned j=130;j<145;++j) match(name(j),nodes[j]);
    assert(SetWindowSubclass(h,change,197,0));
    nested=nodes[167];
    match(name(168),nullptr);
    assert(!nested);
    match(name(168),nodes[168]);
    match(name(167),nullptr);
    match(L"Nested",nodes[167]);
    assert(TreeView_GetSelection(h)==nodes[7]);
    assert(RemoveWindowSubclass(h,change,197));
    assert(TreeView_DeleteAllItems(h));
    match(name(7),nullptr);
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.find(h) && !catalog::dispatch::active.find(h));
}

static void boundary(int mode) {
    auto frame=root(L"UI - [Test.SC2Map] - StarCraft II Editor");
    auto h=child(frame,WC_TREEVIEWW,18,TVS_HASBUTTONS);
    auto limit=(mode&1)?65536u:32768u;
    const unsigned depth=32;
    auto parent=TVI_ROOT;
    auto leaf=parent;
    std::wstring path;
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    for(unsigned level=0;level<depth;++level) {
        const auto label=name(level);
        if(level) path.push_back(0);
        path+=label;
        parent=leaf;
        leaf=add(h,parent,label,level+1);
        for(unsigned j=1;j<limit/depth;++j) add(h,parent,L"Other",level+1);
    }
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    late(h,limit);
    assert(TreeView_GetCount(h)==limit);
    assert(query(h,catalog::candidatePathTag,path)==leaf);
    auto module=catalog::opened::windows.find(h);
    assert(module && module->paths && module->paths->visitLimit==limit);
    assert(module->paths->slots>=limit && module->paths->slots<=PathIndex::entryLimit);
    const auto extra=add(h,parent,L"Beyond",limit+1);
    assert(!module->paths);
    assert(!query(h,catalog::candidatePathTag,path));
    assert(!query(h,catalog::candidatePathTag,path));
    assert(TreeView_DeleteItem(h,extra));
    assert(query(h,catalog::candidatePathTag,path)==leaf);
    auto duplicate=add(h,parent,name(depth-1),limit+1);
    assert(!query(h,catalog::candidatePathTag,path));
    assert(TreeView_DeleteItem(h,duplicate));
    assert(query(h,catalog::candidatePathTag,path)==leaf);
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.count);
}

static void longGroup(int mode) {
    auto frame=root(L"Triggers - [Test.SC2Map] - StarCraft II Editor");
    auto h=child(frame,WC_TREEVIEWW,28,TVS_HASBUTTONS);
    auto parent=put(h,TVI_ROOT,L"Top",1);
    auto key=std::wstring(L"Top")+wchar_t(0);
    const auto full=std::wstring(508,L'ж')+L"\U0001f600";
    const auto longLabel=full+L"X";
    auto leaf=add(h,parent,full,2);
    auto other=add(h,parent,L"Other",3);
    for(unsigned i=4;i<=6200;++i) add(h,parent,L"Предмет",i);
    late(h,6200);
    auto module=catalog::opened::windows.find(h);
    assert(module && module->observedRows==6200);
    assert(query(h,catalog::candidatePathTag,key+full)==leaf);
    auto cache=module->paths;
    assert(cache && cache->inlineRead==!!(mode&4) && cache->inlineLarge==!!(mode&16));
    assert(cache->reserveHint==0);
    const auto group=cache->find(parent);
    assert(!!group==!!(mode&1));
    if(group) {
        assert(group->names.size()==6199);
        if(mode&8) assert(group->names.capacity()==6200);
    }
    rename(h,other,full.c_str());
    assert(!query(h,catalog::candidatePathTag,key+full));
    rename(h,other,L"Other");
    assert(query(h,catalog::candidatePathTag,key+full)==leaf);
    // A structural change disqualifies both the index and its old size hint.
    auto bad=add(h,parent,longLabel,6201);
    assert(!module->observedRows && !module->paths);
    assert(!query(h,catalog::candidatePathTag,key+full));
    assert(!query(h,catalog::candidatePathTag,key+longLabel));
    assert(TreeView_DeleteItem(h,bad));
    assert(query(h,catalog::candidatePathTag,key+full)==leaf);
    assert(!module->paths->reserveHint);
    assert(DestroyWindow(frame));
    assert(!catalog::opened::windows.count);
}

static void memory() {
    PathIndex index;
    index.configure();
    const auto count=index.groupSize;
    for(unsigned i=0;i<140;++i) {
        std::vector<PathIndex::Entry> names(count);
        auto parent=reinterpret_cast<HTREEITEM>(UINT_PTR(i+1));
        index.add(parent,names);
        assert(index.slots<=index.entryLimit);
        if(i==0) assert(index.find(parent) && names.empty());
        size_t used=0;
        for(auto& g:index.groups) used+=g.names.capacity();
        assert(used==index.slots);
    }
    std::vector<PathIndex::Entry> tooMany(count+1);
    index.add(TVI_ROOT,tooMany);
    assert(!index.find(TVI_ROOT));
}
}
int wmain(int argc,wchar_t**argv) {
    if(argc!=4) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    auto mode=_wtoi(argv[2]), rounds=_wtoi(argv[3]);
    if(mode<0 || mode>=32 || rounds<1 || rounds>120) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),mode);
    proofQuery::memory();
    if(mode<4 || mode>=28) proofQuery::boundary(mode);
    proofQuery::longGroup(mode);
    unsigned cases=0;
    for(int cycle=0;cycle<rounds;++cycle) {
        for(int id:{18,28}) for(bool nested:{false,true}) {
            proofQuery::exercise(id,nested,mode);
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
