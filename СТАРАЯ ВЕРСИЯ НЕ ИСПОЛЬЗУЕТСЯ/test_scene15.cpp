#define CATALOG_TEST
#define SC2_INDEX14
#define SC2_SCENE15
#include "catalog_controls.h"
#ifdef SC2_V17
#include "catalog_tree17.h"
#endif
#include <cassert>
#include <thread>
static int deleted=0;
static HTREEITEM selected=nullptr;
static LRESULT CALLBACK owner(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==WM_NOTIFY && lp){
        auto& n=*reinterpret_cast<NMTREEVIEWW*>(lp);
        if(n.hdr.idFrom==25){
            if(n.hdr.code==TVN_SELCHANGEDW||n.hdr.code==TVN_SELCHANGEDA)selected=n.itemNew.hItem;
            if(n.hdr.code==TVN_DELETEITEMW||n.hdr.code==TVN_DELETEITEMA){
                TVITEMW x{}; x.mask=TVIF_PARAM;x.hItem=n.itemOld.hItem;
                assert(TreeView_GetItem(n.hdr.hwndFrom,&x));
                assert(x.lParam && x.lParam==n.itemOld.lParam);
                ++deleted;
            }
        }
    }
    return DefSubclassProc(h,m,wp,lp);
}
static LRESULT CALLBACK below(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==WM_APP+10)return DefSubclassProc(h,TVM_GETCOUNT,0,0);
    if(m==WM_APP+11)return DefSubclassProc(h,TVM_EXPAND,TVE_EXPAND,lp);
    if(m==WM_APP+12)return DefSubclassProc(h,TVM_SELECTITEM,TVGN_CARET,lp);
    return DefSubclassProc(h,m,wp,lp);
}
static void check(){
    auto name=L"SC2SceneTest-"+std::to_wstring(GetCurrentProcessId());
    auto d=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    auto previous=GetThreadDesktop(GetCurrentThreadId());
    assert(d && SetThreadDesktop(d));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,480,480,nullptr,nullptr,nullptr,nullptr);
    assert(root && SetWindowSubclass(root,owner,1,0));
    auto control=[&](LPCWSTR type,int id,DWORD style=0){
        auto h=CreateWindowW(type,L"",WS_CHILD|style,0,0,320,320,root,HMENU(INT_PTR(id)),nullptr,nullptr);
        assert(h);return h;
    };
    auto tree=control(WC_TREEVIEW,25,WS_VISIBLE|TVS_HASBUTTONS);
    control(WC_LISTVIEW,26,LVS_REPORT);control(L"EDIT",40);control(L"BUTTON",38);
    assert(SetWindowSubclass(tree,below,20,0));
    catalog::observe({0,0,TVM_INSERTITEMW,tree});
    DWORD_PTR data=0;assert(GetWindowSubclass(tree,catalog::treeProc,1,&data));
    auto s=reinterpret_cast<catalog::Tree*>(data)->scene;
    assert(s);
#ifdef SC2_V17
    s->recycle=true;
#endif
    auto add=[&](HTREEITEM p,int id){
        auto name=L"Имя "+std::to_wstring(id);
        TVINSERTSTRUCTW x{};x.hParent=p;x.hInsertAfter=TVI_LAST;x.item.mask=TVIF_TEXT;x.item.pszText=name.data();
        auto a=TreeView_InsertItem(tree,&x);assert(a);
        x.item.hItem=a;x.item.mask=TVIF_PARAM;x.item.lParam=id;
        assert(TreeView_SetItem(tree,&x.item));return a;
    };
    for(int round=0;round<5;++round){
        auto top=add(TVI_ROOT,1);
        auto folder=add(top,2);
        auto leaf=add(folder,3);
        auto other=add(top,4);
        for(int i=5;i<=1004;++i)add(other,i);
        assert(TreeView_GetCount(tree)==1004 && s->created==1);
        assert(TreeView_GetRoot(tree)==top && TreeView_GetChild(tree,top)==folder);
        assert(TreeView_GetNextSibling(tree,folder)==other && TreeView_GetParent(tree,leaf)==folder);
        assert(SendMessageW(tree,WM_APP+10,0,0)==1);
        assert(s->shared==(round?1004u:0u));
#ifdef SC2_V17
        assert(s->moved==(round?1004u:0u));
#endif
        if(round%2)assert(SendMessageW(tree,WM_APP+11,0,LPARAM(s->native(top))));
        else assert(TreeView_Expand(tree,top,TVE_EXPAND));
        assert(s->created==3);
        assert(TreeView_Expand(tree,folder,TVE_EXPAND));
        assert(s->created==4 && SendMessageW(tree,WM_APP+10,0,0)==4);
        assert(SendMessageW(tree,WM_APP+12,0,LPARAM(s->native(other))));
        assert(selected==other && TreeView_GetSelection(tree)==other);
        assert(TreeView_SelectItem(tree,leaf) && selected==leaf && TreeView_GetSelection(tree)==leaf);
        TVITEMW x{};wchar_t text[64]{};
        x.mask=TVIF_TEXT;x.pszText=text;x.cchTextMax=64;x.hItem=leaf;
        assert(TreeView_GetItem(tree,&x) && !wcscmp(text,L"Имя 3"));
        if(round==4){
            assert(TreeView_SortChildren(tree,other,FALSE));
            assert(TreeView_DeleteItem(tree,folder));
            assert(TreeView_GetCount(tree)==1002);
        }
        assert(TreeView_DeleteAllItems(tree) && TreeView_GetCount(tree)==0);
        assert(deleted==1004*(round+1));
        assert(!TreeView_SelectItem(tree,leaf));
        assert(SendMessageW(tree,WM_APP+10,0,0)==0);
    }
    auto p=add(TVI_ROOT,1);
    auto q=add(p,2);
    auto z=add(q,3);
    add(q,4);
    assert(TreeView_SelectItem(tree,z) && TreeView_GetSelection(tree)==z);
    assert(TreeView_Expand(tree,q,TVE_COLLAPSE));
    auto another=add(p,5);
    add(another,6);
    assert(TreeView_GetCount(tree)==6);
    assert(s->shared==3);
    assert(TreeView_DeleteAllItems(tree) && deleted==5026);
    // A parent moved deeper, while its child kept the same label and parent ordinal.
    auto r=add(TVI_ROOT,1);
    auto deeper=add(r,2);
    auto moved=add(deeper,3);
    add(moved,4);
    assert(s->model->depth.back()==3);
    assert(TreeView_DeleteAllItems(tree));
    r=add(TVI_ROOT,1);
    add(r,2);
    moved=add(r,3);
    add(moved,4);
    assert(s->model->depth.back()==2);
#ifdef SC2_V17
    assert(TreeView_DeleteAllItems(tree) && deleted==5034);
    auto priorDeleted=deleted;
    for(int pass=0;pass<3;++pass){
        if(pass==1)assert(TreeView_DeleteAllItems(tree) && s->recycled.size()==2);
        auto top=add(TVI_ROOT,1);
        auto model=add(top,2000);
        TVITEMW change{};change.hItem=model;change.mask=TVIF_TEXT;
        wchar_t title[32]{};change.pszText=title;change.cchTextMax=32;
        assert(TreeView_GetItem(tree,&change) && !wcscmp(title,L"Имя 2000"));
        wcscpy_s(title,pass==2?L"Updated":L"Model");
        assert(TreeView_SetItem(tree,&change));
        assert(s->renamed==(pass==1?1u:0u));
        assert(TreeView_GetItem(tree,&change) && !wcscmp(title,pass==2?L"Updated":L"Model"));
        assert(TreeView_DeleteAllItems(tree));
    }
    assert(deleted==priorDeleted+6);deleted=priorDeleted;
    {
        // Compare order and every path after renaming a parent, including duplicate labels.
        using namespace catalog::assets14;
        Index original,fast;
        for(unsigned i=0;i<4096;++i){
            unsigned parent=i?((i-1)/5+1):0;
            original.rows.push_back({parent,std::make_shared<const std::wstring>(std::to_wstring(i%3))});
        }
        fast.rows=original.rows;
        auto compare=[&](Index& model,Index& candidate,const Index* previous){
            assert(SetEnvironmentVariableW(L"SC2_V17_ASSETS",L"0"));
            model.build(previous);
            assert(SetEnvironmentVariableW(L"SC2_V17_ASSETS",L"1"));
            candidate.build(previous);
            assert(model.order==candidate.order && model.changed==candidate.changed);
            for(unsigned i=0;i<4096;++i)assert(*model.paths[i]==*candidate.paths[i]);
        };
        compare(original,fast,nullptr);
        Index update,other;
        update.rows=original.rows;
        update.rows[1].text=std::make_shared<const std::wstring>(L"Renamed");
        other.rows=update.rows;
        compare(update,other,&original);
    }
    // Validate the default (null) insertion position against native comctl32.
    auto reference=control(WC_TREEVIEW,80);
    auto lazy=control(WC_TREEVIEW,18);
    assert(SetEnvironmentVariableW(L"SC2_V17_LAYOUT_TREE",L"1"));
#ifdef SC2_V18
    assert(SetEnvironmentVariableW(L"SC2_V18_TREE_PARAMS",L"1"));
    assert(SetEnvironmentVariableW(L"SC2_V18_TREE_PAGES",L"1"));
#endif
    tree17::attach(lazy,true);
    DWORD_PTR shadowData=0;
    assert(GetWindowSubclass(lazy,catalog::treeProc,1,&shadowData));
    auto module=reinterpret_cast<catalog::Tree*>(shadowData)->scene;
    assert(module && module->module==1);
#ifdef SC2_V18
    assert(opening18::current.h==lazy);
#endif
    auto append=[](HWND t,HTREEITEM parent,int i,HTREEITEM after=nullptr){
        TVINSERTSTRUCTW arg{};
        arg.hParent=parent;arg.hInsertAfter=after;
        std::wstring name=std::to_wstring(i);
        arg.item.mask=TVIF_TEXT;
        arg.item.pszText=name.data();
        auto id=TreeView_InsertItem(t,&arg);
        assert(id);
        return id;
    };
    auto label=[](HWND t,HTREEITEM entry){
        TVITEMW info{};wchar_t text[32]{};
        info.mask=TVIF_TEXT;info.hItem=entry;info.pszText=text;info.cchTextMax=32;
        assert(TreeView_GetItem(t,&info));return std::wstring(text);
    };
    for(int round=0;round<2;++round){
        auto left=append(reference,TVI_ROOT,10);
        auto right=append(lazy,TVI_ROOT,10);
        for(int i=0;i<800;++i){append(reference,left,i%23);append(lazy,right,i%23);}
        append(reference,left,1234,TVI_FIRST);append(lazy,right,1234,TVI_FIRST);
        append(reference,left,3456,TreeView_GetChild(reference,left));
        append(lazy,right,3456,TreeView_GetChild(lazy,right));
        append(reference,left,9999,left);
        append(lazy,right,9999,right);
        assert(TreeView_GetCount(lazy)==804 && module->created==1);
        auto a=TreeView_GetChild(reference,left),b=TreeView_GetChild(lazy,right);
#ifdef SC2_V18
        auto parameter=[](HWND t,HTREEITEM id,bool write){
            TVITEMW info{};info.hItem=id;info.mask=TVIF_PARAM;
            info.lParam=write?LPARAM(0x100000123LL):-1;
            if(write)assert(TreeView_SetItem(t,&info));
            assert(TreeView_GetItem(t,&info));
            return info.lParam;
        };
        auto first=b;
        assert(parameter(reference,a,false)==parameter(lazy,b,false));
        assert(parameter(reference,a,true)==parameter(lazy,b,true));
        if(!round)assert(opening18::current.firstReads && opening18::current.writes && module->pageLabels);
#endif
        for(int i=0;i<803;++i){
            assert(a && b && label(reference,a)==label(lazy,b));
            assert(TreeView_GetParent(lazy,b)==right);
            a=TreeView_GetNextSibling(reference,a);b=TreeView_GetNextSibling(lazy,b);
        }
        assert(!a && !b);
#ifdef SC2_V18
        if(!round){
            assert(opening18::current.navigation>=1600 && opening18::current.captions==803);
            SendMessageW(lazy,WM_PAINT,0,0);
            assert(!opening18::current.h);
        }
#endif
        assert(TreeView_Expand(lazy,right,TVE_EXPAND));
        assert(module->created==804);
#ifdef SC2_V18
        assert(parameter(lazy,module->native(first),false)==LPARAM(0x100000123LL));
#endif
        assert(TreeView_DeleteAllItems(reference) && TreeView_DeleteAllItems(lazy));
    }
    module->module=2;
    auto changeCaption=[](HWND t,HTREEITEM id){
        wchar_t title[]=L"Событие";
        TVITEMEXW change{};
        change.hItem=id;change.mask=TVIF_INTEGRAL|TVIF_TEXT;change.pszText=title;change.iIntegral=2;
        assert(change.mask==129);
        assert(TreeView_SetItem(t,&change));
        assert(change.hItem==id && change.mask==129);
    };
    auto group=append(lazy,TVI_ROOT,10);
    auto stockGroup=append(reference,TVI_ROOT,10);
    auto leaf=append(lazy,group,20);
    auto stockLeaf=append(reference,stockGroup,20);
    auto untouched=append(lazy,TVI_ROOT,11);
    append(lazy,untouched,21);
    changeCaption(lazy,leaf);changeCaption(reference,stockLeaf);
    changeCaption(lazy,group);changeCaption(reference,stockGroup);
    assert(label(lazy,leaf)==label(reference,stockLeaf) && label(lazy,group)==label(reference,stockGroup));
    assert(!module->flat && module->created==3);
    assert(TreeView_Expand(lazy,group,TVE_EXPAND));
    assert(TreeView_Expand(reference,stockGroup,TVE_EXPAND));
    assert(!module->flat && module->created==3 && label(lazy,leaf)==label(reference,stockLeaf));
    RECT lr{},rr{};
    assert(TreeView_GetItemRect(lazy,leaf,&lr,FALSE) && TreeView_GetItemRect(reference,stockLeaf,&rr,FALSE));
    assert(lr.bottom-lr.top==rr.bottom-rr.top);
    TVITEMW state{};state.mask=TVIF_STATE;state.stateMask=TVIS_SELECTED;
    for(UINT value:{UINT(TVIS_SELECTED),0u}){
        state.state=value;state.hItem=stockLeaf;
        auto expected=TreeView_SetItem(reference,&state);
        state.hItem=leaf;
        assert(TreeView_SetItem(lazy,&state)==expected && state.hItem==leaf && !module->flat);
        assert(TreeView_GetItemState(lazy,leaf,TVIS_SELECTED)==TreeView_GetItemState(reference,stockLeaf,TVIS_SELECTED));
        assert(module->created==3);
    }
    assert(TreeView_DeleteAllItems(reference) && TreeView_DeleteAllItems(lazy));
    DestroyWindow(reference);DestroyWindow(lazy);
    s->archive=true;
    auto archive=add(TVI_ROOT,1);
    HTREEITEM last=nullptr;
    for(int dir=0;dir<100;++dir){
        auto path=add(archive,dir+1);
        for(int file=0;file<1100;++file)last=add(path,file+1);
    }
    assert(TreeView_GetCount(tree)==110101 && s->created==1 && !s->flat);
    assert(TreeView_SelectItem(tree,last) && TreeView_GetSelection(tree)==last);
    assert(s->created==1201);
    assert(TreeView_DeleteAllItems(tree) && deleted==115135);
    DestroyWindow(root);
#else
    DestroyWindow(root);
    assert(deleted==5034);
#endif
    assert(SetThreadDesktop(previous));CloseDesktop(d);
}
int main(){std::thread t(check); t.join();puts("Scene tests passed");}
