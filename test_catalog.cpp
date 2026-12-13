#define CATALOG_TEST
#define SC2_INDEX14
#ifdef NDEBUG
#error Assertions must be enabled
#endif
#include "catalog_controls.h"
#include "test_paths_v10.h"
#include "test_observation_v10.h"
#include "test_rows_v10.h"
#include <cassert>
#include <thread>

#include "test_index14.h"
static unsigned nextItemCalls=0;
static LRESULT CALLBACK countTreeReads(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if(msg==TVM_GETNEXTITEM) ++nextItemCalls;
    return DefSubclassProc(h,msg,wp,lp);
}

static void check() {
    checkIndex14();
    wchar_t name[64]{};
    swprintf_s(name,L"SC2CatalogTest-%lu",GetCurrentProcessId());
    HDESK desktop=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    auto previous=GetThreadDesktop(GetCurrentThreadId());
    assert(desktop && SetThreadDesktop(desktop));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,480,480,nullptr,nullptr,nullptr,nullptr);
    assert(root);
    auto control=[&](LPCWSTR type,int id,DWORD style=0) {
        auto h=CreateWindowW(type,L"",WS_CHILD|style,0,0,320,320,root,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),nullptr,nullptr);
        assert(h);
        return h;
    };
    testHiddenRows();
    checkTableCleanup(root,control);
    checkPathsV10(root,control);
    checkObservedNavigation(root,control);
    SetWindowTextW(root,L"");
    HWND tree=control(WC_TREEVIEW,25,WS_VISIBLE);
    HWND table=control(WC_LISTVIEW,26,LVS_REPORT);
    catalog::observe({0,0,LVM_SETITEMCOUNT,table});
    assert(!GetPropW(table,L"SC2AccelCatalogTable"));
    control(L"EDIT",40);
    control(L"BUTTON",38);
    LVCOLUMN column{};
    column.mask=LVCF_WIDTH;
    column.cx=120;
    for(int col=0;col<2;++col) assert(ListView_InsertColumn(table,col,&column)==col);
    catalog::observe({0,0,LVM_SETITEMCOUNT,table});
    auto* state=reinterpret_cast<catalog::Table*>(GetPropW(table,L"SC2AccelCatalogTable"));
    assert(state);
    LVITEMW row{};
    row.mask=LVIF_PARAM;
    row.lParam=766;
    assert(ListView_InsertItem(table,&row)==0);
    row.mask=LVIF_TEXT;
    wchar_t label[]=L"Marine";
    row.pszText=label;
    assert(ListView_SetItem(table,&row));
    row.iSubItem=1;
    assert(ListView_SetItem(table,&row));
    ListView_SetItemState(table,-1,0,LVIS_SELECTED);
    ListView_SetSelectionMark(table,-1);
    wchar_t text[80]{};
    row.pszText=text;
    row.cchTextMax=80;
    assert(ListView_GetItem(table,&row) && wcscmp(text,label)==0);
    assert(ListView_GetItemCount(table)==1 && state->pending);
    wchar_t replacement[]=L"Модель 01";
    ListView_SetItemText(table,0,1,replacement);
    row.pszText=text;row.cchTextMax=4;
    assert(SendMessageW(table,LVM_GETITEMTEXTW,0,reinterpret_cast<LPARAM>(&row))==3 && !wcscmp(text,L"Мод"));
    row.pszText=text;row.cchTextMax=80;
    assert(SendMessageW(table,LVM_GETITEMTEXTW,0,reinterpret_cast<LPARAM>(&row))==9 && !wcscmp(text,replacement));
    ListView_SetItemText(table,0,1,label);
    assert(state->pending && !state->inserted);
    assert(CallWindowProcW(state->original,table,LVM_GETITEMCOUNT,0,0)==0);
    row.iItem=1;
    row.iSubItem=0;
    row.mask=LVIF_PARAM;
    assert(ListView_InsertItem(table,&row)==1);
    ListView_SetSelectionMark(table,1);
    assert(ListView_DeleteItem(table,0));
    assert(ListView_GetSelectionMark(table)==0 && state->pending);
    assert(ListView_DeleteItem(table,0));
    assert(state->pending && state->rows.empty());
    row.iItem=0;
    assert(ListView_InsertItem(table,&row)==0);
    assert(ListView_DeleteAllItems(table));
    assert(state->pending && state->rows.empty());
    row.iSubItem=0;
    row.mask=LVIF_PARAM;
    assert(ListView_InsertItem(table,&row)==0);
    row.mask=LVIF_TEXT;
    row.pszText=label;
    assert(ListView_SetItem(table,&row));
    for(int i=1;i<=5;++i){
        LVITEMW next{};next.mask=LVIF_PARAM;next.iItem=i;next.lParam=i;
        assert(ListView_InsertItem(table,&next)==i);
    }
    assert(ListView_DeleteItem(table,3));
    state->failAt=2;
    assert(!state->show(table) && state->pending && state->inserted==2);
    assert(ListView_GetItemCount(table)==5 && !state->show(table));
    assert(CallWindowProcW(state->original,table,LVM_GETITEMCOUNT,0,0)==2);
    state->failAt=-1;
    state->failCell=3;
    assert(!state->show(table) && state->pending && state->needsCell && state->inserted==3);
    assert(CallWindowProcW(state->original,table,LVM_GETITEMCOUNT,0,0)==4);
    state->failCell=-1;
    ShowWindow(table,SW_SHOWNA);
    for(int i=1;i<5;++i){
        LVITEMW next{};next.mask=LVIF_PARAM;next.iItem=i;
        assert(ListView_GetItem(table,&next) && next.lParam==(i>=3?i+1:i));
    }
    assert(!state->pending && ListView_GetItemCount(table)==5);
    row.iSubItem=0;
    row.mask=LVIF_PARAM|LVIF_TEXT;
    row.pszText=text;
    row.lParam=0;
    *text=0;
    assert(ListView_GetItem(table,&row) && row.lParam==766 && wcscmp(text,label)==0);
    {
        catalog::Tree detached{};
        detached.h=tree;
        for (int pass=0;pass<4;++pass) {
            for (UINT_PTR i=1;i<=18000;++i) {
                auto& pendingBranch=detached.pending[reinterpret_cast<HTREEITEM>(i)];
                pendingBranch.text=L"Model label with an owned buffer";
            }
            detached.erase(TVI_ROOT);
            assert(detached.pending.empty());
            if (!pass) {
                wchar_t policy[2]{};
                bool parallel=GetEnvironmentVariableW(L"SC2_ACCEL_PARALLEL_CATALOG",policy,2)==1 && policy[0]==L'1';
                assert(detached.releasing.valid()==parallel);
            }
            auto reused=reinterpret_cast<HTREEITEM>(UINT_PTR(42));
            detached.pending[reused].text=L"Replacement";
            detached.finishRelease(true);
            assert(detached.pending.at(reused).text==L"Replacement");
            detached.erase(TVI_ROOT);
        }
    }
    auto exercise=[&](HWND view,bool palette) {
        catalog::observe({0,0,TVM_INSERTITEMW,view});
        DWORD_PTR data=0;
        const bool plain=palette && catalog::experiment(catalog::NativePalette);
        assert(bool(GetWindowSubclass(view,catalog::treeProc,1,&data))!=plain);
        catalog::Tree::Branches none;
        auto& pending=plain?none:reinterpret_cast<catalog::Tree*>(data)->pending;
        const bool deferred=!plain && !(palette && catalog::experiment(catalog::EagerPalette));
        if(plain) assert(GetPropW(view,L"SC2AccelIgnore"));
        else assert(deferred==reinterpret_cast<catalog::Tree*>(data)->defer);
        auto insert=[&](HTREEITEM parent){
            TVINSERTSTRUCTW item{};
            item.hInsertAfter=TVI_LAST;
            item.hParent=parent;
            item.item.mask=TVIF_TEXT;
            item.item.pszText=label;
            auto id=TreeView_InsertItem(view,&item);
            assert(id);
            return id;
        };
        auto top=insert(TVI_ROOT);
        auto folder=insert(top);
        auto leaf=insert(folder);
        if (!palette) {
            assert(GetPropW(view,catalog::lookupProperty));
            const wchar_t path[]=L"P\0Marine\0Marine\0Marine";
            const wchar_t names[]=L"N\0marine";
            auto query=[&](const wchar_t* fields,DWORD bytes) {
                COPYDATASTRUCT payload{catalog::lookupTag,bytes,const_cast<wchar_t*>(fields)};
                return reinterpret_cast<HTREEITEM>(SendMessageW(view,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&payload)));
            };
            assert(query(path,sizeof(path))==leaf && query(names,sizeof(names))==leaf);
            assert(!query(path,sizeof(path)-1) && !query(names,sizeof(names)-sizeof(wchar_t)));
            auto duplicate=insert(folder);
            assert(!query(path,sizeof(path)) && !query(names,sizeof(names)));
            TreeView_DeleteItem(view,duplicate);
            assert(query(path,sizeof(path))==leaf);
            // An unqualified match must use the Unicode-aware picker when
            // another leaf might case-fold to the same spelling.
            auto localized=insert(TVI_ROOT);
            wchar_t unicodeLabel[]=L"\u212A";
            TVITEMW update{};
            update.hItem=localized;
            update.mask=TVIF_TEXT;
            update.pszText=unicodeLabel;
            assert(TreeView_SetItem(view,&update));
            assert(!query(names,sizeof(names)) && query(path,sizeof(path))==leaf);
            TreeView_DeleteItem(view,localized);
            std::vector<HTREEITEM> extra;
            while(TreeView_GetCount(view)<=600) extra.push_back(insert(TVI_ROOT));
            auto index=reinterpret_cast<catalog::Tree*>(data)->assets;
            assert(index);
            index->submit();
            if(index->task.valid())index->task.wait();
            index->submit();
            if(index->task.valid())index->task.wait();
            assert(!query(path,sizeof(path))); // ambiguous root
            wchar_t unique[]=L"Unique";
            update.hItem=top;
            update.pszText=unique;
            assert(TreeView_SetItem(view,&update));
            index->submit();
            if(index->task.valid())index->task.wait();
            const wchar_t fixedPath[]=L"P\0Unique\0Marine\0Marine";
            assert(query(fixedPath,sizeof(fixedPath))==leaf);
            update.pszText=label;
            assert(TreeView_SetItem(view,&update));
            for(auto item:extra) assert(TreeView_DeleteItem(view,item));
            assert(query(path,sizeof(path))==leaf);
        } else {
            assert(!GetPropW(view,catalog::lookupProperty));
        }
        assert(pending.size()==(palette ? (deferred?3:0) : 2));
        TVITEMW item{};
        item.mask=TVIF_TEXT;
        item.hItem=leaf;
        item.pszText=text;
        item.cchTextMax=80;
        *text=0;
        assert(TreeView_GetItem(view,&item) && wcscmp(text,label)==0);
        TreeView_Expand(view,top,TVE_EXPAND);
        if(palette) {
            assert(pending.size()==(deferred?3:0));
            ShowWindow(view,SW_SHOWNA);
        }
        assert(pending.size()==size_t(deferred) && pending.count(leaf)==size_t(deferred));
        TreeView_Expand(view,folder,TVE_EXPAND);
        assert(pending.empty());
        auto sibling=insert(top);
        insert(sibling);
        TreeView_Expand(view,folder,TVE_COLLAPSE);
        auto extra=insert(folder);
        assert(pending.count(extra)==size_t(deferred));
        TreeView_Expand(view,folder,TVE_EXPAND);
        assert(!pending.count(extra) && pending.size()==size_t(deferred));
        TreeView_Expand(view,folder,TVE_COLLAPSE);
        auto selected=insert(folder);
        TreeView_SelectItem(view,selected);
        assert(!pending.count(selected) && TreeView_GetSelection(view)==selected);
        TreeView_SortChildren(view,folder,FALSE);
        TreeView_DeleteItem(view,sibling);
        assert(pending.empty());
        auto other=insert(top);
        insert(other);
        assert(pending.size()==size_t(deferred));
        TreeView_DeleteItem(view,other);
        assert(pending.empty());
        TreeView_DeleteAllItems(view);
    };
    exercise(tree,false);
    // V12 asset burst: do not carry the collapsed state across an expansion,
    // a delete/reinsert sequence, an unrelated parent or a native sort.
    {
        DWORD_PTR ref=0;
        assert(GetWindowSubclass(tree,catalog::treeProc,1,&ref));
        auto& pending=reinterpret_cast<catalog::Tree*>(ref)->pending;
        auto add=[&](HTREEITEM parent) {
            TVINSERTSTRUCTW x{};x.hParent=parent;x.hInsertAfter=TVI_LAST;
            x.item.mask=TVIF_TEXT;x.item.pszText=label;
            auto item=TreeView_InsertItem(tree,&x);assert(item);return item;
        };
        auto top=add(TVI_ROOT);
        for(int i=0;i<256;++i) {
            auto item=add(top);
            if(i%3==0) assert(TreeView_DeleteItem(tree,item));
        }
        assert(!pending.empty());
        assert(TreeView_Expand(tree,top,TVE_EXPAND));
        assert(pending.empty());
        add(top);add(top);assert(pending.empty());
        auto other=add(TVI_ROOT);
        add(other);add(other);add(top);assert(pending.size()==2);
        assert(TreeView_SortChildren(tree,other,FALSE));
        assert(pending.empty());
        assert(TreeView_DeleteAllItems(tree));
    }
    auto hiddenPalette=control(WC_TREEVIEW,1442);
    exercise(hiddenPalette,true);
    if(catalog::experiment(catalog::RememberPalette)) {
        assert(catalog::ignoredPalette==hiddenPalette);
        catalog::observeWindow({0,0,WM_NCDESTROY,hiddenPalette});
        assert(!catalog::ignoredPalette);
    }
    auto foreign=control(WC_LISTVIEW,26,LVS_REPORT);
    catalog::observe({0,0,LVM_SETITEMCOUNT,foreign});
    assert(!GetPropW(foreign,L"SC2AccelCatalogTable"));
    DestroyWindow(foreign);
    DestroyWindow(tree);
    exercise(control(WC_TREEVIEW,25,WS_VISIBLE),false);
    for(int id: {18,28}) {
        SetWindowTextW(root,L"Other - [Test.SC2Map]");
        auto view=control(WC_TREEVIEW,id,WS_VISIBLE);
        assert(SetWindowSubclass(view,countTreeReads,45,0));
        catalog::observe({0,0,TVM_INSERTITEMW,view});
        assert(!GetPropW(view,catalog::navigationProperty));
        SetWindowTextW(root,id==18?L"UI - [Test.SC2Map]":L"Triggers - [Test.SC2Map]");
        catalog::observe({0,0,TVM_INSERTITEMW,view});
        assert(GetPropW(view,catalog::navigationProperty));
        auto add=[&](HTREEITEM parent, LPCWSTR caption) {
            TVINSERTSTRUCTW x{};
            x.hParent=parent;
            x.hInsertAfter=TVI_LAST;
            x.item.mask=TVIF_TEXT;
            x.item.pszText=const_cast<LPWSTR>(caption);
            return TreeView_InsertItem(view,&x);
        };
        auto top=add(TVI_ROOT,L"Top");
        auto original=add(top,L"Leaf");
        wchar_t message[]=L"Top\0Leaf";
        COPYDATASTRUCT req{catalog::navigationTag,sizeof(message),message};
        auto query=[&](){return reinterpret_cast<HTREEITEM>(SendMessageW(view,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&req)));};
        assert(original && query()==original && query()==original);
        auto duplicateRoot=add(TVI_ROOT,L"Top");
        assert(duplicateRoot && !query());
        assert(TreeView_DeleteItem(view,duplicateRoot) && query()==original);
        TVITEMW change{};
        change.hItem=top;
        change.mask=TVIF_TEXT;
        change.pszText=const_cast<LPWSTR>(L"Renamed");
        assert(TreeView_SetItem(view,&change) && !query());
        change.pszText=const_cast<LPWSTR>(L"Top");
        assert(TreeView_SetItem(view,&change) && query()==original);
        TreeView_Expand(view,top,TVE_EXPAND);
        auto another=add(top,L"Another");
        // A collapsed sibling with unfinished labels must not trigger a scan
        // of an already populated branch. Its own sort still needs real text.
        auto unrelated=add(TVI_ROOT,L"Unrelated");
        auto last=add(unrelated,L"Zed");
        auto first=add(unrelated,L"Alpha");
        assert(first && last);
        nextItemCalls=0;
        assert(TreeView_SortChildren(view,top,FALSE) && nextItemCalls==0);
        assert(TreeView_SortChildren(view,unrelated,FALSE));
        assert(TreeView_GetChild(view,unrelated)==first);
        assert(TreeView_DeleteItem(view,unrelated));
        nextItemCalls=0;
        assert(TreeView_SortChildren(view,top,FALSE));
        assert(nextItemCalls==0);
        assert(TreeView_GetChild(view,top)==another && query()==original);
        auto other=add(top,L"Leaf");
        assert(other && !query());
        assert(TreeView_DeleteItem(view,other) && query()==original);
        TreeView_Expand(view,top,TVE_EXPAND);
        assert(TreeView_SelectItem(view,original));
        TVITEMW update{};
        update.hItem=original;
        update.mask=TVIF_TEXT;
        update.pszText=label;
        assert(TreeView_SetItem(view,&update) && !query());
        auto unfinished=add(TVI_ROOT,L"Discard");
        assert(add(unfinished,L"Pending"));
        assert(TreeView_DeleteAllItems(view) && !query());
        DWORD_PTR stored=0;
        assert(GetWindowSubclass(view,catalog::treeProc,1,&stored));
        assert(reinterpret_cast<catalog::Tree*>(stored)->pendingChildren.empty());
        req.cbData-=1;
        assert(!query());
        DestroyWindow(view);
    }
    SetWindowTextW(root,L"Data - [Test.SC2Map]");
    auto grid=control(WC_LISTVIEW,2025,LVS_REPORT|WS_VISIBLE);
    auto before=ListView_GetStringWidth(grid,label);
    assert(before>0);
    catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grid});
    DWORD_PTR data=0;
    assert(GetWindowSubclass(grid,catalog::widthsProc,5,&data));
    assert(ListView_GetStringWidth(grid,label)==before);
    assert(ListView_GetStringWidth(grid,label)==before);
    auto stateWidth=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(data);
    assert(stateWidth->hits==1 && stateWidth->misses==1);
    SendMessageW(grid,WM_THEMECHANGED,0,0);
    assert(stateWidth->widths.empty());
    for(UINT message:{WM_SETFONT,WM_DPICHANGED_AFTERPARENT,WM_FONTCHANGE,WM_SETTINGCHANGE}) {
        assert(ListView_GetStringWidth(grid,label)>0 && !stateWidth->widths.empty());
        SendMessageW(grid,message,0,0);
        assert(stateWidth->widths.empty());
    }
    assert(ListView_GetStringWidth(grid,label)>0);
    LVITEMW newValue{};
    newValue.mask=LVIF_TEXT;
    newValue.pszText=label;
    assert(ListView_InsertItem(grid,&newValue)==0);
    ListView_SetItemText(grid,0,0,label);
    assert(stateWidth->widths.empty());
    assert(ListView_GetStringWidth(grid,label)>0);
    ListView_DeleteAllItems(grid);
    assert(stateWidth->widths.empty());
    if(catalog::gridOption(catalog::ContentEpoch)) {
        auto first=ListView_GetStringWidth(grid,L"First label");
        auto second=ListView_GetStringWidth(grid,L"Second label");
        assert(first>0 && second>0 && stateWidth->widths.size()==2);
        SetWindowTextW(root,L"Data - [Next.SC2Map]");
        assert(stateWidth->widths.empty() && stateWidth->older.empty() && !stateWidth->hot && !stateWidth->charge);
        HFONT larger=CreateFontW(-27,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,0,0,L"Segoe UI");
        assert(larger);
        assert(ListView_GetStringWidth(grid,L"First label")==first);
        SendMessageW(grid,WM_SETFONT,reinterpret_cast<WPARAM>(larger),FALSE);
        assert(stateWidth->widths.empty());
        auto ref=control(WC_LISTVIEW,5555,LVS_REPORT);
        SendMessageW(ref,WM_SETFONT,reinterpret_cast<WPARAM>(larger),FALSE);
        for(auto caption:{L"First label",L"Другое поле",L"  123  "}) {
            auto expect=ListView_GetStringWidth(ref,caption);
            assert(expect>0 && expect==ListView_GetStringWidth(grid,caption));
        }
        assert(DestroyWindow(ref));
        SendMessageW(grid,WM_SETFONT,0,FALSE);
        assert(DeleteObject(larger));
        if(catalog::gridOption(catalog::ChangedText)) {
            assert(ListView_InsertItem(grid,&newValue)==0);
            assert(ListView_GetStringWidth(grid,L"Second label")==second);
            assert(ListView_GetStringWidth(grid,L"First label")==first);
            ListView_SetItemText(grid,0,0,const_cast<LPWSTR>(L"First label"));
            assert(!stateWidth->widths.count(L"First label") && stateWidth->widths.count(L"Second label"));
        }
    }
    assert(catalog::lastGrid==grid);
    assert(catalog::live.contains(grid));
    DestroyWindow(grid);
    assert(catalog::lastGrid==nullptr && !catalog::live.contains(grid));
    SetWindowTextW(root,L"Terrain - [Test.SC2Map]");
    catalog::observe({0,MK_LBUTTON,WM_MOUSEMOVE,root});
    assert(GetPropW(root,L"SC2AccelActiveTick"));
    DestroyWindow(root);
    SetThreadDesktop(previous);
    CloseDesktop(desktop);
}
int main() {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::thread thread(check);
    thread.join();
    puts("Private catalog checks passed");
}
