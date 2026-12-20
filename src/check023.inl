// Included from controlcheck020.cpp, no editor process.
void checks23(){
    const auto plan=parse({L"--mode",L"Experimental",L"--workers",L"8",L"--enable",L"fast23"});
    require(plan.has(L"pack22") && plan.has(L"scene") && plan.has(L"open22"),"0.23 dependency");
    for(const auto& [key,v]:plan.flags())SetEnvironmentVariableW(key.c_str(),v.c_str());
    catalog::assets14::Live first(false),second(false);
    first.enable23();second.enable23();
    auto label=first.label(0,0,L"Root");
    require(label==second.label(0,0,L"Root") && second.hits23==1 &&
            label!=second.label(0,0,L"ROOT"),"Exact dictionary");
    auto a=HTREEITEM(0x15000000001ULL),b=HTREEITEM(0x15000000003ULL),c=HTREEITEM(0x15000000005ULL);
    first.handles={a,b,c};first.root.first=a;first.links.resize(3);
    first.links[0].first=b;first.links[1].next=c;
    first.rows={{0,label},{1,first.label(1,1,L"Test")},{1,first.label(2,1,L"test")}};
    first.dirty=true;first.submit();
    require(!first.task.valid() && first.find({L"Root",L"test"},3)==c &&
        !first.find({L"Root",L"test"},2) && !first.find({L"missing"},3),"Exact scene path");
    first.rows[1].text=first.rows[2].text;
    require(!first.find({L"Root",L"test"},3),"Ambiguous siblings");
    first.links[1].next=b;
    require(!first.find({L"Root",L"test"},3),"Cycle");
    first.reset();
    require(!first.find({L"Root"},3) && *label==L"Root","Reset");
    {
        Fixture scene;
        auto tree=scene.child(WC_TREEVIEWW,25);
        tree17::attach(tree,true);
        DWORD_PTR ref=0;
        require(GetWindowSubclass(tree,catalog::treeProc,1,&ref)!=FALSE && ref,"Scene test binding");
        auto state=reinterpret_cast<catalog::Tree*>(ref)->scene;
        opening18::finish(false);
        state->module=0;
        state->model->enable23();
        auto insert=[&](HTREEITEM parent,W labelText,LPARAM param){
            TVINSERTSTRUCTW in{};in.hParent=parent;in.hInsertAfter=TVI_LAST;
            in.item.mask=TVIF_TEXT;in.item.pszText=labelText.data();
            auto id=TreeView_InsertItem(tree,&in);
            TVITEMW change{};change.hItem=id;change.mask=TVIF_PARAM;change.lParam=param;
            require(state->owns(id) && TreeView_SetItem(tree,&change),"Scene row");
            return id;
        };
        auto root=insert(TVI_ROOT,L"Root",0);
        auto z=insert(root,L"Z",1);
        auto leaf=insert(z,L"Child",0);
        auto aa=insert(root,L"A",2);
        wchar_t buf[3]{};
        TVITEMW read{};read.mask=TVIF_TEXT;read.hItem=leaf;read.pszText=buf;read.cchTextMax=3;
        require(TreeView_GetItem(tree,&read) && W(buf)==L"Ch" && state->text23==1,"Literal truncation");
        require(TreeView_SortChildren(tree,root,FALSE) && TreeView_GetChild(tree,root)==aa &&
            TreeView_GetNextSibling(tree,aa)==z && !state->native(leaf),"Text sort touched descendants");
        TVSORTCB compare{root,[](LPARAM x,LPARAM y,LPARAM)->int{return (x>y)-(x<y);},0};
        require(TreeView_SortChildrenCB(tree,&compare,FALSE) && TreeView_GetChild(tree,root)==z &&
            TreeView_GetNextSibling(tree,z)==aa && !state->flat && !state->native(leaf),"Callback order");
        require(TreeView_DeleteAllItems(tree) && !state->owns(leaf),"Scene reset");
    }
    Fixture f;
    auto h=f.child(WC_LISTVIEWW,1025,LVS_REPORT);
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=96;
    require(ListView_InsertColumn(h,0,&col)==0 && grid16::attach(h,true),"Grid23 attach");
    auto owner=reinterpret_cast<grid16::Grid*>(GetPropW(h,grid16::prop));
    require(owner && owner->report22 && owner->report22->grid23,"Grid23 flags");
    require(owner->geometry,"Missing geometry policy");
    auto& r=*owner->report22;
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    for(int count:{1097,1599,2047}){
        ListView_SetItemCount(h,count);
        require(!r.active && !r.cache.stats.submitted,"No small Units capture");
    }
    ListView_SetItemCount(h,2048);
    require(r.active,"Expected catalog at fast23 threshold");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    require(!r.active,"Stale capture across redraw");
    for(int i=0;i<100;++i)require(ListView_GetItemCount(h)==0,"Capacity is not size");
    require(owner->count19.served,"Count never cached");
    LVITEMW row{};row.mask=LVIF_PARAM;
    require(ListView_InsertItem(h,&row)==0 && ListView_GetItemCount(h)==1,"Stale count");
    for(int i=0;i<5;++i)require(ListView_GetColumnWidth(h,0)==96,"Column width");
    require(owner->widthHits>0 && ListView_SetColumnWidth(h,0,123) &&
        ListView_GetColumnWidth(h,0)==123,"Stale column geometry");
    ListView_SetItemCount(h,4096);
    require(r.active,"Expected catalog");
    for(unsigned i=0;i<4096;++i)r.cache.append(i,1,L"Model");
    r.high=4095;
    wchar_t caption[]=L"Title";
    col.mask=LVCF_TEXT;col.pszText=caption;
    require(ListView_SetColumn(h,0,&col) && r.cache.stats.submitted==8,"Header dispatch");
    r.cache.forget(160,1);
    bool background=false;
    require(!r.cache.lookup(160,1,background).data(),"Stale column");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    std::cout<<"0.23 scene identity, exact paths, duplicates, count, early batch and invalidation OK\n";
}
