#define CATALOG_TEST
#include "catalog_controls.h"
#include "catalog_command16.h"
#include "catalog_first16.h"
#ifdef SC2_V17
#include "catalog_browse17.h"
#include "catalog_map17.h"
#endif
#include <cassert>
#include <thread>
static int changed=0,changing=0;
#ifdef SC2_GRID_AUDIT17
static bool veto=false;
static HWND subject=nullptr;
static unsigned renamed=0;
static void CALLBACK countName(HWINEVENTHOOK,DWORD,HWND h,LONG object,LONG child,DWORD,DWORD){
    if(h==subject && object==OBJID_CLIENT && child==1)++renamed;
}
static void drainEvents(){
    DWORD start=GetTickCount();
    do{
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        Sleep(1);
    }while(GetTickCount()-start<25);
}
#endif
static LRESULT CALLBACK owner(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==WM_COMMAND && !lp && wp==88)
        assert(GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_ABOVE_NORMAL);
    if(m==WM_NOTIFY && lp) {
        auto n=reinterpret_cast<NMHDR*>(lp);
        if(n->code==LVN_ITEMCHANGED)++changed;
        if(n->code==LVN_ITEMCHANGING)++changing;
#ifdef SC2_GRID_AUDIT17
        if(veto && n->code==LVN_ITEMCHANGING && n->hwndFrom==subject)return TRUE;
#endif
    }
    return DefSubclassProc(h,m,wp,lp);
}
#include "replay16.h"
#include "test_creation16.h"
static void check(){
    auto name=L"Grid-test-"+std::to_wstring(GetCurrentProcessId());
    auto d=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    auto previous=GetThreadDesktop(GetCurrentThreadId());
    assert(d && SetThreadDesktop(d));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,480,480,nullptr,nullptr,nullptr,nullptr);
    assert(root && SetWindowSubclass(root,owner,1,0));
    auto previousPriority=GetThreadPriority(GetCurrentThread());
    {
        command16::Scope first;
        assert(first.changed && GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_ABOVE_NORMAL);
        command16::Scope nested;
        assert(!nested.changed);
    }
    assert(GetThreadPriority(GetCurrentThread())==previousPriority);
    HMENU menu=CreateMenu(),sub=CreatePopupMenu();
    for(int id:{71,85,88,454,607})assert(AppendMenuW(sub,MF_STRING,id,L"Module"));
    assert(AppendMenuW(menu,MF_POPUP,UINT_PTR(sub),L"Modules"));
    assert(SetMenu(root,menu));
#ifdef SC2_V17
    {
        assert(SetEnvironmentVariableW(L"SC2_V17_MAP_OPEN",L"1"));
        auto dialog=CreateWindowW(L"STATIC",L"Open Document",WS_POPUP,0,0,300,200,nullptr,nullptr,nullptr,nullptr);
        assert(dialog && !map17::dialog(dialog));
        auto ok=CreateWindowW(L"Button",L"",WS_CHILD,0,0,10,10,dialog,HMENU(11),nullptr,nullptr);
        assert(ok && CreateWindowW(L"Button",L"",WS_CHILD,0,0,10,10,dialog,HMENU(15),nullptr,nullptr));
        auto list=CreateWindowW(WC_LISTVIEW,L"",WS_CHILD,0,0,10,10,dialog,HMENU(19),nullptr,nullptr);
        assert(list && map17::dialog(dialog));
        LVITEMW row{};row.mask=LVIF_PARAM;
        assert(ListView_InsertItem(list,&row)==0);
        ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
        assert(ListView_GetSelectedCount(list)==1);
        map17::attach(dialog);
        DWORD_PTR ref{};
        assert(GetWindowSubclass(dialog,map17::route,1719,&ref));
        SendMessageW(dialog,WM_COMMAND,11,LPARAM(ok));
        assert(GetThreadPriority(GetCurrentThread())==previousPriority);
        assert(SetWindowTextW(dialog,L"Save As") && !map17::dialog(dialog));
        assert(DestroyWindow(dialog));
    }
#endif
    testFirstCreation(root);
    command16::attach(root);
    DWORD_PTR tag=0;
    assert(GetWindowSubclass(root,command16::route,160,&tag));
    SendMessage(root,WM_COMMAND,88,0);
    assert(GetThreadPriority(GetCurrentThread())==previousPriority);
    auto h=CreateWindowW(WC_LISTVIEW,L"",WS_CHILD|WS_VISIBLE|LVS_REPORT|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS,
        0,0,320,320,root,HMENU(1025),nullptr,nullptr);
    assert(h);
    first16::readyGrid(root);
    assert(!GetPropW(h,grid16::prop));
    auto child=[&](int id,LPCWSTR type){
        return CreateWindowW(type,L"",WS_CHILD,0,0,80,40,root,HMENU(INT_PTR(id)),nullptr,nullptr);
    };
    assert(child(18,L"Edit") && child(2020,L"Edit") && child(13,L"Static"));
    assert(SetEnvironmentVariableW(L"SC2_V16_FIRST_GRID",L"1"));
    assert(child(2025,WC_LISTVIEW));
    first16::sibling(root,2023);
    assert(!GetPropW(h,grid16::prop));
    assert(child(2026,WC_LISTVIEW));
    first16::sibling(root,18);
    assert(!GetPropW(h,grid16::prop));
    assert(SetEnvironmentVariableW(L"SC2_V16_FIRST_GRID",L"0"));
    first16::sibling(root,2023);
    assert(!GetPropW(h,grid16::prop));
    // The creation test covers the new path. Exercise the original
    // first-command fallback in both cell-cache settings as well.
    assert(first16::readyGrid(root) && first16::readyGrid(root));
    assert(GetWindowSubclass(GetDlgItem(root,18),jump16::edit,161,&tag));
    assert(GetPropW(h,grid16::prop) && !grid16::attach(h));
    auto* cache=static_cast<grid16::Grid*>(GetPropW(h,grid16::prop));assert(cache);
#ifdef SC2_V18
    cache->opening=true;
    for(int id:{DEFAULT_GUI_FONT,ANSI_FIXED_FONT}){
        auto font=GetStockObject(id);
        SendMessageW(h,WM_SETFONT,WPARAM(font),FALSE);
        for(int i=0;i<3;++i)assert(SendMessageW(h,WM_GETFONT,0,0)==LRESULT(font));
    }
    assert(cache->fontHits==4 && cache->changes==2);
    cache->finishOpening();
    assert(!cache->font && !cache->opening);
#endif
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=100;
    for(int j=0;j<3;++j)assert(ListView_InsertColumn(h,j,&col)==j);
    LVITEMW item{};item.mask=LVIF_PARAM;item.lParam=101;
    assert(ListView_InsertItem(h,&item)==0);
    SendMessage(h,WM_SETREDRAW,FALSE,0);
    for(int j=0;j<3;++j){
        item.mask=LVIF_TEXT;item.iSubItem=j;
        wchar_t value[]=L"Marine";
        item.pszText=value;
        for(int pass=0;pass<2;++pass){
            changed=changing=0;
            assert(ListView_SetItem(h,&item));
            assert(changing==(j==0) && changed==(j==0));
        }
    }
    assert(!cache->initial && cache->skipped==(cache->cells?2u:0u));
    if(!cache->cells)assert(!cache->pages[0]);
#ifdef SC2_GRID_AUDIT17
    {
        subject=h;
        auto hook=SetWinEventHook(EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE,nullptr,countName,
                                  GetCurrentProcessId(),GetCurrentThreadId(),WINEVENT_OUTOFCONTEXT);
        assert(hook);
        cache->audit=cache->trial=true;
        cache->observing=SetWindowSubclass(root,grid16::observePrimary,17025,0)!=FALSE;
        assert(cache->observing);
        wchar_t value[]=L"Marine";
        item.iSubItem=0;item.pszText=value;
        changing=changed=0;
        for(int i=0;i<65;++i)assert(ListView_SetItem(h,&item));
        drainEvents();
        assert(changing==65 && changed==65 && renamed==65);
        fprintf(stderr,"qual=%u reused=%u diff=%u unexpected=%u reentry=%u msg=%u trial=%d owner=%u\n",
            cache->qualified,cache->reusedPrimary,cache->diff,cache->unexpected,cache->reentry,
            cache->nestedCode,int(cache->trial),cache->ownerNested);
        assert(cache->qualified==64 && cache->reusedPrimary==1 && !cache->diff && !cache->unexpected);
        assert(ListView_SetItem(h,&item));
        veto=true;
        assert(!ListView_SetItem(h,&item));
        veto=false;
        drainEvents();
        assert(changing==67 && changed==66 && renamed==66 && !cache->trial);
        wchar_t other[]=L"Морпех";item.pszText=other;
        assert(ListView_SetItem(h,&item));
        wchar_t actual[20]{};
        ListView_GetItemText(h,0,0,actual,20);
        assert(!wcscmp(actual,other));
        assert(UnhookWinEvent(hook));
        cache->audit=false;
        item.iSubItem=2;
        subject=nullptr;
    }
#endif
    assert(!ListView_GetItemState(h,0,LVIS_SELECTED));
    ListView_SetItemState(h,0,LVIS_SELECTED,LVIS_SELECTED);
    assert(ListView_GetItemState(h,0,LVIS_SELECTED)==LVIS_SELECTED);
    RECT first{},second{};
    assert(ListView_GetItemRect(h,0,&first,LVIR_BOUNDS));
    assert(ListView_GetItemRect(h,0,&second,LVIR_BOUNDS));
    assert(EqualRect(&first,&second) && cache->rects==1);
#ifdef SC2_V17
    cache->geometry=true;
    for(bool audit:{true,false}){
        cache->audit=audit;
        for(int width:{81,113}){
            assert(ListView_SetColumnWidth(h,1,width));
            assert(ListView_GetColumnWidth(h,1)==width);
            assert(ListView_GetColumnWidth(h,1)==width);
        }
        for(int j=1;j<=32;++j){
            LVITEMW row{};row.iItem=j;row.mask=LVIF_PARAM;
            assert(ListView_InsertItem(h,&row)==j);
        }
        assert(ListView_GetItemRect(h,31,&first,LVIR_BOUNDS));
        assert(ListView_GetItemRect(h,30,&second,LVIR_BOUNDS));
        assert(ListView_GetItemRect(h,31,&second,LVIR_BOUNDS));
        assert(EqualRect(&first,&second) && cache->repeated && cache->widthHits && !cache->mismatches);
        for(int j=32;j>0;--j)assert(ListView_DeleteItem(h,j));
        assert(!ListView_GetItemRect(h,31,&first,LVIR_BOUNDS));
    }
#endif
    wchar_t replacement[]=L"Марин";
    ListView_SetItemText(h,0,2,replacement);
    wchar_t initial[]=L"Marine";
    item.pszText=initial;
    assert(ListView_SetItem(h,&item));
    wchar_t result[300]{};
    ListView_GetItemText(h,0,2,result,300);
    assert(!wcscmp(result,initial));
    assert(ListView_DeleteItem(h,0));
    LVITEMW another{};another.mask=LVIF_PARAM;another.lParam=56;
    assert(ListView_InsertItem(h,&another)==0);
    assert(ListView_SetItem(h,&item));
    ListView_GetItemText(h,0,2,result,300);
    assert(!wcscmp(result,initial));
    auto longText=std::wstring(270,L'a');
    item.pszText=longText.data();
    assert(ListView_SetItem(h,&item));
    item.pszText=initial;
    assert(ListView_SetItem(h,&item));
    ListView_GetItemText(h,0,2,result,300);
    assert(!wcscmp(result,initial));
    SendMessage(h,WM_SETREDRAW,TRUE,0);
    assert(!cache->blocked && !cache->pages[0]);
    {
        ListView_SetItemText(h,0,0,initial);
        jump16::Search jump{h,{},false};
        assert(jump.load() && jump.valid(0) && !jump.valid(-1) && !jump.valid(1));
        assert(jump.rows[0].name==L"Marine" && jump.choose(0));
        wchar_t other[]=L"Морпех";
        ListView_SetItemText(h,0,0,other);
        assert(!jump.valid(0) && !jump.choose(0));
        LVITEMW newItem{};
        newItem.mask=LVIF_PARAM|LVIF_TEXT;newItem.pszText=initial;newItem.iItem=1;newItem.lParam=45;
        assert(ListView_InsertItem(h,&newItem)==1);
        assert(jump.load() && jump.choose(1));
        assert(ListView_GetSelectedCount(h)==1 && ListView_GetNextItem(h,-1,LVNI_SELECTED)==1);
        // A hidden test host needs no dialog manager or per-thread IME.
        assert(FindResourceW(nullptr,MAKEINTRESOURCEW(160),RT_DIALOG));
        auto box=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,120,100,root,nullptr,nullptr,nullptr);
        assert(box);
        for(auto id:{161,162,163,IDOK}){
            LPCWSTR cls=id==162?L"LISTBOX":L"STATIC";
            assert(CreateWindowW(cls,L"",WS_CHILD,0,0,80,40,box,HMENU(INT_PTR(id)),nullptr,nullptr));
        }
        auto match=[&](LPCWSTR text,int expected,int index){
            assert(SetDlgItemTextW(box,161,text));
            jump.filter(box);
            assert(SendDlgItemMessageW(box,162,LB_GETCOUNT,0,0)==expected);
            assert(bool(IsWindowEnabled(GetDlgItem(box,IDOK)))==bool(expected));
            if(expected)assert(SendDlgItemMessageW(box,162,LB_GETITEMDATA,0,0)==index);
        };
        match(L"ari",1,1);match(L"МОРП",1,0);match(L"not found",0,-1);match(L"",0,-1);
#ifdef SC2_V17
        {
            assert(SetEnvironmentVariableW(L"SC2_V17_JUMP",L"1"));
            assert(SetEnvironmentVariableW(L"SC2_V17_DATA_INDEX",L"1"));
            assert(SetEnvironmentVariableW(L"SC2_V17_DATA_PARALLEL",L"1"));
            jump16::Search many{h,{},false};
            many.rows.resize(5000);
            for(auto& row:many.rows)row.name=L"Alpha";
            many.rows[4817].name=L"Морпех";
            assert(SetDlgItemTextW(box,161,L"Alpha"));many.request(box);
            assert(SetDlgItemTextW(box,161,L"МОРП"));many.request(box);
            assert(many.pending.valid());
            for(int n=0;n<1000 && many.pending.valid();++n){Sleep(2);many.receive(box);}
            assert(!many.pending.valid());
            assert(SendDlgItemMessageW(box,162,LB_GETCOUNT,0,0)==1);
            assert(SendDlgItemMessageW(box,162,LB_GETITEMDATA,0,0)==4817);
            assert(many.candidates && many.candidates->size()==1);
            assert(SetDlgItemTextW(box,161,L"МОРПЕ"));many.request(box);
            for(int n=0;n<1000 && many.pending.valid();++n){Sleep(2);many.receive(box);}
            assert(!many.pending.valid() && many.candidates && many.candidates->size()==1);
            assert(many.candidates->front()==4817);
            assert(SetDlgItemTextW(box,161,L"Alpha"));many.request(box);
            for(int n=0;n<1000 && many.pending.valid();++n){Sleep(2);many.receive(box);}
            assert(!many.pending.valid() && many.candidates && std::is_sorted(many.candidates->begin(),many.candidates->end()));
            many.cancel(box);
        }
#endif
        assert(DestroyWindow(box));
        newItem.mask=LVIF_PARAM;newItem.lParam=46;
        assert(ListView_SetItem(h,&newItem) && !jump.choose(1));
        ListView_SetItemState(h,0,LVIS_SELECTED,LVIS_SELECTED);
        assert(!jump.load());
    }
    DestroyWindow(GetDlgItem(root,18));
    auto tree=CreateWindowW(WC_TREEVIEW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS,
        0,0,320,320,root,HMENU(18),nullptr,nullptr);
    assert(tree && opening16::attach(tree));
    auto context=GetPropW(tree,opening16::prop);assert(context);
    auto state=*reinterpret_cast<opening16::Owner*>(context);
    auto add=[&](HTREEITEM parent,HTREEITEM after,int n){
        auto name=L"Узел №"+std::to_wstring(n);
        TVINSERTSTRUCTW x{};x.hParent=parent;x.hInsertAfter=after;
        x.item.mask=TVIF_TEXT;x.item.pszText=name.data();
        auto id=TreeView_InsertItem(tree,&x);assert(id);
        TVITEMW it{};it.mask=TVIF_PARAM;it.hItem=id;it.lParam=n;
        assert(TreeView_SetItem(tree,&it));
        it.lParam=0;assert(TreeView_GetItem(tree,&it) && it.lParam==n);
        it.mask=TVIF_TEXT;it.pszText=result;it.cchTextMax=300;
        assert(TreeView_GetItem(tree,&it) && result==name);
        return id;
    };
    auto a=add(TVI_ROOT,TVI_LAST,1);
    auto b=add(a,TVI_LAST,2);
    auto c=add(a,TVI_LAST,3);
    auto middle=add(a,b,4);
    auto head=add(a,TVI_FIRST,5);
    assert(!opening16::attach(tree));
    assert(state->params==5 && state->labels==5 && state->tails==1);
    auto verify=[&]{
        assert(TreeView_GetChild(tree,a)==head);
        assert(TreeView_GetNextSibling(tree,head)==b);
        assert(TreeView_GetNextSibling(tree,b)==middle);
        assert(TreeView_GetNextSibling(tree,middle)==c);
        assert(TreeView_GetParent(tree,c)==a);
    };
    verify();
    assert(state->edges==5);
    TVITEMW change{};change.hItem=b;change.mask=TVIF_TEXT;change.pszText=replacement;
    assert(TreeView_SetItem(tree,&change));
    change.pszText=result;change.cchTextMax=300;
    assert(TreeView_GetItem(tree,&change) && !wcscmp(result,replacement));
    SendMessageW(tree,WM_PAINT,0,0);
    assert(state->stopped && !GetPropW(tree,opening16::prop));
    verify();
    assert(TreeView_DeleteAllItems(tree) && opening16::attach(tree));
    add(TVI_ROOT,TVI_SORT,10);
    assert(!GetPropW(tree,opening16::prop));
    assert(TreeView_DeleteAllItems(tree));
    auto x=add(nullptr,nullptr,1);
    auto y=add(nullptr,nullptr,2);
    auto z=add(nullptr,nullptr,3);
    assert(TreeView_GetRoot(tree)==x && TreeView_GetNextSibling(tree,y)==z);
    assert(TreeView_DeleteAllItems(tree) && opening16::attach(tree));
    x=add(nullptr,nullptr,1);y=add(nullptr,nullptr,2);z=add(nullptr,nullptr,3);
    assert(TreeView_GetRoot(tree)==x && TreeView_GetNextSibling(tree,y)==z);
    assert(TreeView_DeleteAllItems(tree));
    // A real TreeView determines the order. Re-read after insertion, sorting,
    // a null child becoming non-empty and an item being removed.
    assert(links16::attach(tree) && !links16::attach(tree));
    auto linkState=[&]{
        DWORD_PTR data=0;
        GetWindowSubclass(tree,links16::observe,links16::token,&data);
        return reinterpret_cast<links16::Pass*>(data);
    };
    auto links=linkState();assert(links);
    auto outer=add(TVI_ROOT,TVI_LAST,7);
    auto leaf=add(outer,TVI_FIRST,8);
    for(int i=0;i<130;++i)assert(TreeView_GetChild(tree,outer)==leaf);
    assert(links->slots && links->hits==2 && links->misses==1);
    assert(!TreeView_GetChild(tree,leaf) && !TreeView_GetChild(tree,leaf));
    assert(!TreeView_GetNextSibling(tree,leaf) && !TreeView_GetNextSibling(tree,leaf));
    assert(TreeView_GetParent(tree,leaf)==outer && TreeView_GetParent(tree,leaf)==outer);
#ifdef SC2_V17
    // Deliberately alias five synthetic keys without sending them to Windows.
    {
        links16::Pass table;
        table.slots=std::make_unique<links16::Entry[]>(links16::Pass::size);
        std::vector<HTREEITEM> keys;
        for(UINT_PTR i=1;keys.size()<5;++i){
            auto k=HTREEITEM(i);
            if(!links16::Pass::index(k))keys.push_back(k);
        }
        for(auto k:keys){
            auto& e=table.locate(k);e.item=k;e.generation=table.generation;
        }
        assert(table.evicted==1);
        for(unsigned i=1;i<5;++i)assert(table.locate(keys[i]).item==keys[i]);
        table.changed();
        assert(table.locate(keys[1]).generation!=table.generation);
    }
#endif
    auto hits=links->hits;
    auto childLeaf=add(leaf,TVI_LAST,9);
    auto sibling=add(outer,leaf,10);
    auto before=add(outer,TVI_FIRST,11);
    assert(TreeView_GetChild(tree,outer)==before && TreeView_GetChild(tree,leaf)==childLeaf);
    assert(TreeView_GetNextSibling(tree,leaf)==sibling && links->hits==hits);
    assert(TreeView_GetNextSibling(tree,leaf)==sibling && links->hits==hits+1);
    assert(TreeView_SelectItem(tree,outer) && TreeView_GetSelection(tree)==outer);
    assert(TreeView_SelectItem(tree,leaf) && TreeView_GetSelection(tree)==leaf);
    assert(TreeView_SortChildren(tree,outer,FALSE));
    assert(!linkState() && TreeView_DeleteAllItems(tree));
    assert(links16::attach(tree));
    outer=add(TVI_ROOT,TVI_LAST,10);
    leaf=add(outer,TVI_LAST,9);
    for(int i=0;i<150;++i)assert(TreeView_GetChild(tree,outer)==leaf);
    assert(TreeView_DeleteItem(tree,leaf));
    assert(!linkState() && !TreeView_GetChild(tree,outer));
    assert(TreeView_DeleteAllItems(tree) && links16::attach(tree));
    SendMessageW(tree,WM_PAINT,0,0);
    assert(!linkState());
#ifdef SC2_V17
    {
        assert(SetEnvironmentVariableW(L"SC2_V17_BROWSE",L"1"));
        auto dialog=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,200,100,nullptr,nullptr,nullptr,nullptr);
        auto make=[&](LPCWSTR type,UINT_PTR id){
            auto ctrl=CreateWindowW(type,L"",WS_CHILD,0,0,180,60,dialog,HMENU(id),nullptr,nullptr);
            assert(ctrl);return ctrl;
        };
        make(L"Static",13);make(L"Edit",16);
        auto view=make(WC_TREEVIEWW,17);
        DWORD_PTR ctx=0;
        browse17::sibling(dialog,19);
        assert(!GetWindowSubclass(view,browse17::observe,browse17::tag,&ctx));
        make(WC_LISTVIEWW,18);
        browse17::sibling(dialog,19);
        assert(GetWindowSubclass(view,browse17::observe,browse17::tag,&ctx));
        auto append=[&](HTREEITEM p,HTREEITEM after,wchar_t ch){
            TVINSERTSTRUCTW x{};x.hParent=p;x.hInsertAfter=after;
            wchar_t name[]={ch,0};x.item.mask=TVIF_TEXT;x.item.pszText=name;
            auto id=TreeView_InsertItem(view,&x);assert(id && x.hInsertAfter==after);return id;
        };
        auto top=append(TVI_ROOT,TVI_LAST,L'Z');
        auto entryA=append(top,TVI_LAST,L'B');
        auto entryB=append(top,TVI_LAST,L'A');
        assert(TreeView_GetNextSibling(view,entryA)==entryB);
        assert(reinterpret_cast<browse17::Pass*>(ctx)->fast>0);
        auto firstNode=append(top,TVI_FIRST,L'C');
        assert(TreeView_GetChild(view,top)==firstNode);
        assert(TreeView_DeleteItem(view,entryB));
        auto end=append(top,TVI_LAST,L'D');
        assert(TreeView_GetNextSibling(view,entryA)==end);
        assert(TreeView_SortChildren(view,top,FALSE));
        auto tail=append(top,TVI_LAST,L'A');
        assert(TreeView_GetNextSibling(view,end)==tail);
        assert(TreeView_DeleteAllItems(view));
        assert(append(TVI_ROOT,TVI_LAST,L'A') && TreeView_GetCount(view)==1);
        assert(DestroyWindow(dialog));
    }
#endif
    puts("Grid and opening tree checks passed");
    if(GetEnvironmentVariableW(L"SC2_REPLAY16",nullptr,0)>1){
        for(int i=0;i<4;++i){
            bool fast=i==1||i==2;
            replay(root,fast,false);replay(root,fast,true);dataReplay(root,fast);
        }
    }
    DestroyWindow(root);
    assert(SetThreadDesktop(previous));
    assert(CloseDesktop(d));
}
int main(){_set_error_mode(_OUT_TO_STDERR);std::thread t(check); t.join();}
