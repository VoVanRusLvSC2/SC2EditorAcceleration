// Same creation path as EditorLayoutTest, limited to this private test thread.
static LRESULT CALLBACK createProbe(int code,WPARAM wp,LPARAM lp){
    if(code==HCBT_CREATEWND && wp && lp){
        auto cs=reinterpret_cast<CBT_CREATEWNDW*>(lp)->lpcs;
        if(cs && (cs->style&WS_CHILD))first16::control(HWND(wp),*cs);
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

static void testFirstCreation(HWND root){
    auto child=[&](int id,LPCWSTR type,LONG style=0){
        auto w=CreateWindowW(type,L"",WS_CHILD|WS_VISIBLE|style,0,0,120,100,root,
                             HMENU(INT_PTR(id)),nullptr,nullptr);
        assert(w);
        return w;
    };
    auto setting=[](LPCWSTR name,LPCWSTR value){assert(SetEnvironmentVariableW(name,value));};
    setting(L"SC2_V16_LINKS",L"1");
    setting(L"SC2_V16_TREE",L"0");
    setting(L"SC2_V16_FIRST_GRID",L"1");
    auto hook=SetWindowsHookExW(WH_CBT,createProbe,nullptr,GetCurrentThreadId());
    assert(hook);
#ifdef SC2_V17
    // Actual 98745 Data initialization fills the sibling controls before
    // the Modules menu exists. A partial signature must never attach.
    auto menu=GetMenu(root);
    assert(menu && SetMenu(root,nullptr));
#endif
    auto table=child(1025,WC_LISTVIEWW,LVS_REPORT);
    auto edit=child(18,L"Edit");
    auto fields=child(2020,L"Edit");
    auto label=child(13,L"Static");
#ifdef SC2_V17
    auto unrelated=child(1030,WC_LISTVIEWW,LVS_REPORT);
    assert(!GetPropW(table,grid16::prop) && DestroyWindow(unrelated));
#endif
    auto left=child(2025,WC_LISTVIEWW,LVS_REPORT);
    auto right=child(2026,WC_LISTVIEWW,LVS_REPORT);
    assert(!GetPropW(table,grid16::prop));
    auto last=child(2023,WC_LISTVIEWW,LVS_REPORT);
    auto grid=static_cast<grid16::Grid*>(GetPropW(table,grid16::prop));
    DWORD_PTR tag=0;
    assert(grid && grid->initial && GetWindowSubclass(edit,jump16::edit,161,&tag));
#ifdef SC2_V17
    assert(SetMenu(root,menu));
#endif
    SendMessageW(table,WM_SETREDRAW,FALSE,0);
    assert(grid->blocked);
    LVCOLUMNW column{};column.mask=LVCF_WIDTH;column.cx=80;
    assert(ListView_InsertColumn(table,0,&column)==0);
    assert(ListView_InsertColumn(table,1,&column)==1);
    LVITEMW it{};it.mask=LVIF_PARAM;it.lParam=7;
    assert(ListView_InsertItem(table,&it)==0);
    wchar_t repeated[]=L"Identical";
    it.mask=LVIF_TEXT;it.pszText=repeated;it.iSubItem=1;
    assert(ListView_SetItem(table,&it) && ListView_SetItem(table,&it));
    assert(grid->skipped==1 && grid->checked==0);
    wchar_t labelText[]=L"Changed";
    ListView_SetItemText(table,0,1,labelText);
    assert(ListView_SetItem(table,&it));
    wchar_t value[32]{};
    ListView_GetItemText(table,0,1,value,32);
    assert(!wcscmp(value,repeated) && grid->skipped==1 && grid->checked==0);
    RECT first{},second{};
    assert(ListView_GetItemRect(table,0,&first,LVIR_BOUNDS));
    assert(ListView_GetItemRect(table,0,&second,LVIR_BOUNDS));
    assert(grid->rects==1 && EqualRect(&first,&second));
    SendMessageW(table,WM_SETREDRAW,TRUE,0);
    assert(!grid->blocked && !grid->rectValid && !grid->initial && !grid->pages[0]);
    for(auto h:{table,edit,fields,label,left,right,last})assert(DestroyWindow(h));
    assert(!first16::hook);

    auto tree=child(18,WC_TREEVIEWW);
    assert(first16::hook);
    auto branch=child(28,WC_TREEVIEWW);
    auto actions=child(38,WC_TREEVIEWW);
    TVINSERTSTRUCTW item{};
    wchar_t text[]=L"Root";
    item.item.mask=TVIF_TEXT;
    item.item.pszText=text;
    auto firstNode=TreeView_InsertItem(tree,&item);
    assert(firstNode && !first16::hook && GetWindowSubclass(tree,links16::observe,links16::token,&tag));
    // Deliberately use arbitrary prior handles, including an explicit sibling.
    item.hParent=firstNode;
    auto c=TreeView_InsertItem(tree,&item);
    assert(c);
    item.hParent=TVI_ROOT;
    item.hInsertAfter=firstNode;
    auto r=TreeView_InsertItem(tree,&item);
    assert(r);
    for(int i=0;i<256;++i){
        assert(TreeView_GetNextSibling(tree,firstNode)==r && TreeView_GetChild(tree,firstNode)==c);
        assert(TreeView_GetParent(tree,c)==firstNode);
    }
    assert(reinterpret_cast<links16::Pass*>(tag)->hits>0);
    assert(!GetPropW(tree,opening16::prop));
    SendMessageW(tree,WM_PAINT,0,0);
    assert(!GetWindowSubclass(tree,links16::observe,links16::token,&tag));
    for(auto h:{tree,branch,actions})assert(DestroyWindow(h));

    // Reusing the ID in an unrelated panel cannot change its behavior.
    tree=child(18,WC_TREEVIEWW);
    item.hParent=TVI_ROOT;item.hInsertAfter=TVI_LAST;
    assert(TreeView_InsertItem(tree,&item) && !first16::hook);
    assert(!GetWindowSubclass(tree,links16::observe,links16::token,&tag));
    assert(DestroyWindow(tree));
    assert(UnhookWindowsHookEx(hook));
    setting(L"SC2_V16_LINKS",nullptr);
    setting(L"SC2_V16_FIRST_GRID",nullptr);
}
