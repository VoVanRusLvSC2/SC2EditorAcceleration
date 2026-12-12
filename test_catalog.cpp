#define CATALOG_TEST
#ifdef NDEBUG
#error Assertions must be enabled
#endif
#include "catalog_controls.h"
#include <cassert>
#include <thread>

static void check() {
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
    auto exercise=[&](HWND view,bool palette) {
        catalog::observe({0,0,TVM_INSERTITEMW,view});
        DWORD_PTR data=0;
        assert(GetWindowSubclass(view,catalog::treeProc,1,&data));
        auto& pending=reinterpret_cast<catalog::Tree*>(data)->pending;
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
        assert(pending.size()==(palette ? 3 : 2));
        TVITEMW item{};
        item.mask=TVIF_TEXT;
        item.hItem=leaf;
        item.pszText=text;
        item.cchTextMax=80;
        *text=0;
        assert(TreeView_GetItem(view,&item) && wcscmp(text,label)==0);
        TreeView_Expand(view,top,TVE_EXPAND);
        if(palette) {
            assert(pending.size()==3);
            ShowWindow(view,SW_SHOWNA);
        }
        assert(pending.size()==1 && pending.count(leaf));
        TreeView_Expand(view,folder,TVE_EXPAND);
        assert(pending.empty());
        auto sibling=insert(top);
        insert(sibling);
        TreeView_Expand(view,folder,TVE_COLLAPSE);
        auto extra=insert(folder);
        assert(pending.count(extra));
        TreeView_Expand(view,folder,TVE_EXPAND);
        assert(!pending.count(extra) && pending.size()==1);
        TreeView_Expand(view,folder,TVE_COLLAPSE);
        auto selected=insert(folder);
        TreeView_SelectItem(view,selected);
        assert(!pending.count(selected) && TreeView_GetSelection(view)==selected);
        TreeView_SortChildren(view,folder,FALSE);
        TreeView_DeleteItem(view,sibling);
        assert(pending.empty());
        auto other=insert(top);
        insert(other);
        assert(pending.size()==1);
        TreeView_DeleteItem(view,other);
        assert(pending.empty());
        TreeView_DeleteAllItems(view);
    };
    exercise(tree,false);
    exercise(control(WC_TREEVIEW,1442),true);
    auto foreign=control(WC_LISTVIEW,26,LVS_REPORT);
    catalog::observe({0,0,LVM_SETITEMCOUNT,foreign});
    assert(!GetPropW(foreign,L"SC2AccelCatalogTable"));
    DestroyWindow(foreign);
    DestroyWindow(tree);
    exercise(control(WC_TREEVIEW,25,WS_VISIBLE),false);
    DestroyWindow(root);
    SetThreadDesktop(previous);
    CloseDesktop(desktop);
}
int main() {
    std::thread thread(check);
    thread.join();
    puts("Private catalog checks passed");
}
