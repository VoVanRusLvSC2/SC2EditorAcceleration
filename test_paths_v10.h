#include <cassert>
struct DynamicTextV10 {
    HWND h;
    const wchar_t* caption;
    unsigned reads=0;
};
static LRESULT CALLBACK dynamicLabelV10(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
    auto& label=*reinterpret_cast<DynamicTextV10*>(data);
    if(msg==WM_NOTIFY && lp) {
        auto* n=reinterpret_cast<NMTVDISPINFOW*>(lp);
        if(n->hdr.hwndFrom==label.h && n->hdr.code==TVN_GETDISPINFOW && (n->item.mask&TVIF_TEXT)){
            assert(n->item.pszText && n->item.cchTextMax>0);
            wcsncpy_s(n->item.pszText,n->item.cchTextMax,label.caption,_TRUNCATE);
            ++label.reads;
            return 0;
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}

struct NestedReadV10 {
    HTREEITEM item;
    bool destroy, fired=false;
};
static LRESULT CALLBACK nestedReadV10(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& test=*reinterpret_cast<NestedReadV10*>(data);
    if(msg!=TVM_GETITEMW || test.fired) return DefSubclassProc(h,msg,wp,lp);
    test.fired=true;
    LRESULT result=DefSubclassProc(h,msg,wp,lp);
    assert(RemoveWindowSubclass(h,nestedReadV10,id));
    if(test.destroy) {
        assert(DestroyWindow(h));
    } else {
        TVITEMW change{};
        change.mask=TVIF_TEXT;
        change.hItem=test.item;
        change.pszText=const_cast<LPWSTR>(L"Changed");
        assert(TreeView_SetItem(h,&change));
    }
    return result;
}
// Called from the isolated common-control test desktop.
template<typename Factory>
static void checkPathsV10(HWND parent, Factory make){
    using namespace catalog;
    if(experiment(BlockLabels)) {
        LabelBlocks pool;
        BlockText a,b,c;
        a.assign(L"Заголовок",&pool);
        b.assign(L"Second",&pool);
        assert(a.owner==b.owner && a==L"Заголовок");
        std::wstring huge(LabelBlocks::limit+5,L'x');
        c.assign(huge.c_str(),&pool);
        assert(c.owner!=a.owner && c==huge.c_str());
        pool.reset();
        b=L"New";
        assert(a==L"Заголовок" && b==L"New");
        a=a.c_str();
        assert(a==L"Заголовок");
    }
    SetWindowTextW(parent,L"UI - [Paths.SC2Map]");
    auto attach=[&](HWND view){
        observe({0,0,TVM_INSERTITEMW,view});
        DWORD_PTR stored=0;
        assert(GetWindowSubclass(view,treeProc,1,&stored));
        return reinterpret_cast<Tree*>(stored);
    };
    auto add=[](HWND view,HTREEITEM p,LPCWSTR text){
        TVINSERTSTRUCTW x{};x.hParent=p;x.hInsertAfter=TVI_LAST;
        x.item.mask=TVIF_TEXT;x.item.pszText=const_cast<LPWSTR>(text);
        return TreeView_InsertItem(view,&x);
    };
    auto ask=[](HWND view, const std::wstring& path) {
        COPYDATASTRUCT req{navigationTag,(DWORD)((path.size()+1)*sizeof(wchar_t)),
                           const_cast<LPWSTR>(path.c_str())};
        return reinterpret_cast<HTREEITEM>(SendMessageW(view,WM_COPYDATA,0,(LPARAM)&req));
    };
    const std::wstring path(L"Top\0Leaf",8);
    const bool index=experiment(EagerText) &&
        (experiment(RootNames)||experiment(BranchNames)||experiment(RecentPaths));
    for(int repeat=0;repeat<32;++repeat){
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE);
        auto state=attach(view);
        assert(state->fixedLabels==index);
        auto top=add(view,TVI_ROOT,L" Top\u3000");
        auto target=add(view,top,L"Leaf");
        assert(target && ask(view,path)==target);
        assert(ask(view,path)==target);
        if(index){
            assert(state->paths);
            assert(!ask(view,std::wstring(L"Top\0\0Leaf",9)));
            auto cache=state->paths;
            assert(TreeView_SelectItem(view,target));
            assert(state->paths==cache);
            // Simulate an actual hash collision. The final comparison still checks the label.
            if(experiment(RootNames) && !experiment(RecentPaths) && !experiment(CaptureNames)){
                cache->groups[0].names[0].key=PathIndex::key(L"Other",5);
                assert(!ask(view,std::wstring(L"Other\0Leaf",10)));
                cache->groups[0].names[0].key=PathIndex::key(L"Top",3);
            }
        }
        auto conflict=add(view,top,L"\tLeaf  ");
        assert(!state->paths && conflict && !ask(view,path));
        assert(TreeView_DeleteItem(view,conflict) && ask(view,path)==target);
        auto other=add(view,TVI_ROOT,L"Top");
        assert(other && !ask(view,path));
        assert(TreeView_DeleteItem(view,other) && ask(view,path)==target);
        TVITEMW update{};update.hItem=top;
        update.mask=TVIF_TEXT;update.pszText=const_cast<LPWSTR>(L"Renamed");
        assert(TreeView_SetItem(view,&update) && !ask(view,path));
        update.pszText=const_cast<LPWSTR>(L"Top");
        assert(TreeView_SetItem(view,&update) && ask(view,path)==target);
        auto extra=add(view,top,L"Alpha");
        assert(extra && TreeView_SortChildren(view,top,FALSE) && ask(view,path)==target);
        assert(TreeView_GetChild(view,top)==extra);
        assert(TreeView_Expand(view,top,TVE_EXPAND));
        assert(TreeView_Expand(view,top,TVE_COLLAPSE|TVE_COLLAPSERESET));
        assert(!ask(view,path));
        assert(TreeView_DeleteAllItems(view));
        assert(!state->paths && !ask(view,path));
        auto fresh=add(view,TVI_ROOT,L"Top");
        auto updated=add(view,fresh,L"Leaf");
        assert(updated && ask(view,path)==updated);
        if(index){
            if(repeat%3==0) {
                assert(add(view,fresh,LPSTR_TEXTCALLBACKW));
            } else if(repeat%3==1) {
                TVITEMA change{};change.mask=TVIF_TEXT;change.hItem=updated;
                char ansi[]="Different";change.pszText=ansi;
                assert(SendMessageW(view,TVM_SETITEMA,0,(LPARAM)&change));
                assert(!ask(view,path));
            } else {
                update.hItem=updated;update.pszText=LPSTR_TEXTCALLBACKW;
                assert(TreeView_SetItem(view,&update));
            }
            assert(!state->fixedLabels && !state->paths);
        }
        assert(DestroyWindow(view));
        assert(lastTree!=view && !live.contains(view));
    }
    if(experiment(AppendTail)) {
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE);
        auto state=attach(view);
        auto first=add(view,TVI_ROOT,L"First");
        auto second=add(view,TVI_ROOT,L"Second");
        assert(first && second && TreeView_GetNextSibling(view,first)==second);
        std::vector<HTREEITEM> order;
        for(int i=2047;i>=0;--i) {
            auto item=add(view,first,(L"Line "+std::to_wstring(i)).c_str());
            assert(item);
            order.push_back(item);
        }
        assert(state->tail && state->tail->item==order.back());
        auto child=TreeView_GetChild(view,first);
        for(auto old:order) {
            assert(child==old);
            child=TreeView_GetNextSibling(view,child);
        }
        assert(!child);
        assert(TreeView_DeleteItem(view,order.back()) && !state->tail->item);
        auto last=add(view,first,L"Last");
        assert(last && TreeView_GetNextSibling(view,order[order.size()-2])==last);
        assert(TreeView_SortChildren(view,first,FALSE));
        assert(!state->tail->item);
        auto extra=add(view,second,L"Extra");
        assert(extra && TreeView_GetChild(view,second)==extra);
        TVINSERTSTRUCTW insert{};
        insert.hParent=second;
        insert.hInsertAfter=TVI_FIRST;
        insert.item.mask=TVIF_TEXT;
        insert.item.pszText=const_cast<LPWSTR>(L"Before");
        auto before=TreeView_InsertItem(view,&insert);
        assert(before && TreeView_GetChild(view,second)==before && !state->tail->item);
        auto after=add(view,second,L"After");
        assert(after && TreeView_GetNextSibling(view,extra)==after);
        assert(TreeView_DeleteAllItems(view) && !state->tail->item);
        assert(DestroyWindow(view));
    }
    if(experiment(BlockLabels)||experiment(LearnSize)||experiment(ChildLists)){
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE);
        auto state=attach(view);
        for(int pass=0;pass<4;++pass) {
            auto top=add(view,TVI_ROOT,L"Top");
            auto other=add(view,TVI_ROOT,L"Other");
            std::vector<HTREEITEM> order;
            for(int i=0;i<2048;++i) {
                auto text=L"Pending name 00000 " + std::to_wstring(i);
                auto item=add(view,top,text.c_str());
                assert(item);
                if(i%4==0) assert(TreeView_DeleteItem(view,item));
                else order.push_back(item);
            }
            auto check=add(view,other,L"Check");
            assert(check);
            assert(TreeView_SortChildren(view,top,FALSE));
            if(state->defer) {
                assert(!state->pendingChildren.count(top));
                assert(state->pendingChildren.count(other));
            }
            wchar_t data[128]{};
            TVITEMW info{};info.mask=TVIF_TEXT;info.pszText=data;info.cchTextMax=128;
            for(int i=0,k=0;i<2048;++i) {
                if(i%4==0) continue;
                info.hItem=order[k++];
                assert(TreeView_GetItem(view,&info));
                assert(L"Pending name 00000 " + std::to_wstring(i)==data);
                assert(TreeView_GetParent(view,info.hItem)==top);
            }
            assert(TreeView_DeleteAllItems(view));
            assert(state->pending.empty() && state->pendingChildren.empty());
            if(experiment(LearnSize) && state->defer) assert(lastBuildSize[1]>=2048);
        }
        assert(DestroyWindow(view));
    }
    if(index) {
        {
            PathIndex bounded;
            for(size_t n=1;n<180;++n) {
                std::vector<PathIndex::Entry> group(4096);
                bounded.add(reinterpret_cast<HTREEITEM>(UINT_PTR(n)),group);
                if(experiment(MoreGroups)) assert(bounded.slots<=PathIndex::entryLimit);
            }
            HWND view=make(WC_TREEVIEW,18,WS_VISIBLE);
            auto state=attach(view);
            std::vector<HTREEITEM> nodes;
            for(int i=0;i<96;++i) {
                auto p=add(view,TVI_ROOT,(L"Ветка "+std::to_wstring(i)).c_str());
                assert(p);
                auto leaf=add(view,p,L"\\Сцена 𝄞 ");
                assert(leaf);
                nodes.push_back(leaf);
            }
            for(int pass=0;pass<4;++pass) for(int j=0;j<96;++j) {
                int i=(j*31+pass*5)%96;
                auto query=L"Ветка "+std::to_wstring(i)+L'\0'+L"\\Сцена 𝄞";
                assert(ask(view,query)==nodes[i]);
            }
            assert(TreeView_DeleteAllItems(view));
            assert(!state->paths);
            std::wstring longName(510,L'Я');
            auto large=add(view,TVI_ROOT,longName.c_str());
            assert(large && ask(view,longName)==large);
            longName+=L'Я';
            assert(add(view,TVI_ROOT,longName.c_str()));
            assert(!ask(view,longName));
            assert(!ask(view,std::wstring(2049,L'X')));
            assert(TreeView_DeleteAllItems(view));
            auto rootItem=add(view,TVI_ROOT,L"Top");
            auto leafItem=add(view,rootItem,L"Leaf");
            assert(ask(view,path)==leafItem);
            assert(TreeView_SelectItem(view,leafItem));
            auto style=GetWindowLongPtrW(view,GWL_STYLE);
            SetWindowLongPtrW(view,GWL_STYLE,style|TVS_EDITLABELS);
            assert(!state->fixedLabels && !state->paths);
            assert(TreeView_GetSelection(view)==leafItem);
            assert(DestroyWindow(view));
        }
        for(bool close:{false,true}) {
            HWND view=make(WC_TREEVIEW,18,WS_VISIBLE);
            auto state=attach(view);
            auto top=add(view,TVI_ROOT,L"Top");
            auto target=add(view,top,L"Leaf");
            auto sibling=add(view,top,L"Other");
            assert(ask(view,path)==target);
            auto cache=state->paths;
            assert(cache);
            if(experiment(CaptureNames) && IsWindowUnicode(view)) {
                assert(state->captured && state->captured->complete);
                auto entries=state->captured->find(top);
                assert(entries && entries->names.size()==2);
                assert(TreeView_SortChildren(view,top,FALSE));
                assert(ask(view,path)==target);
                cache=state->paths;
            }
            TVITEMW change{};change.mask=TVIF_TEXT;change.hItem=sibling;
            change.pszText=const_cast<LPWSTR>(L"Leaf");
            assert(TreeView_SetItem(view,&change));
            if(experiment(LocalRename) && experiment(RootNames) && !experiment(CaptureNames)) {
                assert(cache==state->paths && cache->find(TVI_ROOT));
                if(!experiment(PatchLabel)) assert(!cache->find(top));
            }
            assert(!ask(view,path)); // A renamed sibling made the cached hit ambiguous.
            change.pszText=const_cast<LPWSTR>(L"Other");
            assert(TreeView_SetItem(view,&change));
            assert(TreeView_DeleteItem(view,sibling));
            NestedReadV10 test{target,close};
            assert(SetWindowSubclass(view,nestedReadV10,52,reinterpret_cast<DWORD_PTR>(&test)));
            assert(!ask(view,path) && test.fired);
            if(!close) {
                assert(!ask(view,path));
                assert(ask(view,std::wstring(L"Top\0Changed",11))==target);
                assert(DestroyWindow(view));
            }
            assert(!IsWindow(view) && !live.contains(view));
        }
    }
    for(bool close:{false,true}) {
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE|TVS_EDITLABELS);
        auto state=attach(view);
        assert(!state->fixedLabels);
        auto top=add(view,TVI_ROOT,L"Top");
        auto target=add(view,top,L"Leaf");
        NestedReadV10 test{target,close};
        assert(SetWindowSubclass(view,nestedReadV10,52,reinterpret_cast<DWORD_PTR>(&test)));
        assert(!ask(view,path) && test.fired);
        if(!close) {
            assert(ask(view,std::wstring(L"Top\0Changed",11))==target);
            assert(DestroyWindow(view));
        }
        assert(!IsWindow(view) && !live.contains(view));
    }
    if(experiment(ChildHandles)||experiment(ReuseFallback)){
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE|TVS_EDITLABELS);
        auto state=attach(view);
        TreeView_SetUnicodeFormat(view,TRUE);
        DynamicTextV10 dynamic{view,L"Other"};
        assert(SetWindowSubclass(parent,dynamicLabelV10,62,reinterpret_cast<DWORD_PTR>(&dynamic)));
        auto top=add(view,TVI_ROOT,L"Top");
        auto target=add(view,top,L"Leaf");
        auto callback=add(view,top,LPSTR_TEXTCALLBACKW);
        assert(callback && target && ask(view,path)==target);
        assert(dynamic.reads>0);
        unsigned before=dynamic.reads;
        if(experiment(ChildHandles)) assert(state->topology && state->topology->find(top));
        dynamic.caption=L"Leaf";
        assert(!ask(view,path));
        assert(dynamic.reads>before);
        dynamic.caption=L"Current";
        assert(ask(view,std::wstring(L"Top\0Current",11))==callback);
        assert(TreeView_DeleteItem(view,callback));
        assert(!state->topology && ask(view,path)==target);
        assert(TreeView_DeleteAllItems(view) && !state->topology);
        assert(DestroyWindow(view));
        assert(RemoveWindowSubclass(parent,dynamicLabelV10,62));
    }
    for(bool editable:{false,true}){
        HWND view=make(WC_TREEVIEW,18,WS_VISIBLE|(editable?TVS_EDITLABELS:0));
        if(!editable) assert(add(view,TVI_ROOT,L"Preexisting"));
        assert(!attach(view)->fixedLabels);
        assert(DestroyWindow(view));
    }
}
