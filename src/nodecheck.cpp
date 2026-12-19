// Four nodes under a message-only parent, without paint or timing loops.
// Use only our thread's own common controls, with no editor or desktop changes.
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/catalog_tree17.h"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
struct TestTree {
    HWND owner=nullptr,h=nullptr;
    TestTree(bool layout,bool enabled){
        owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
        require(owner && !IsWindowVisible(owner),"message-only parent");
        h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|TVS_HASBUTTONS,
                        0,0,100,100,owner,HMENU(18),nullptr,nullptr);
        require(h && !IsWindowVisible(h),"nonvisible control");
        if(enabled){
            tree17::attach(h,layout);
            auto& view=opening18::current.tree;
            require(view && view->logicalPrevious && view->deferHeight==!layout,"experiment missing");
        }
    }
    ~TestTree(){DestroyWindow(owner);}
    HTREEITEM add(HTREEITEM parent,const wchar_t* name,HTREEITEM after=TVI_LAST){
        TVINSERTSTRUCTW in{};
        in.hParent=parent;in.hInsertAfter=after;
        in.item.mask=TVIF_TEXT;
        in.item.pszText=const_cast<wchar_t*>(name);
        auto id=TreeView_InsertItem(h,&in);
        require(id!=nullptr,"insert failed");
        return id;
    }
    void set(HTREEITEM id,const wchar_t* name,int height){
        TVITEMEXW item{};
        item.hItem=id;item.mask=TVIF_TEXT|(height?TVIF_INTEGRAL:0);
        item.pszText=const_cast<wchar_t*>(name);item.iIntegral=height;
        require(SendMessageW(h,TVM_SETITEMW,0,LPARAM(&item)) && item.hItem==id,"height write");
    }
    void expect(HTREEITEM id,const wchar_t* name,int height){
        TVITEMEXW item{};
        wchar_t value[32]{};
        item.hItem=id;item.mask=TVIF_TEXT|TVIF_INTEGRAL;
        item.pszText=value;item.cchTextMax=32;
        require(SendMessageW(h,TVM_GETITEMW,0,LPARAM(&item)) && item.hItem==id,"height read");
        require(value==std::wstring_view(name) && item.iIntegral==height,"different text or height");
    }
};
void verify(bool layout,bool enabled){
    TestTree t(layout,enabled);
    auto root=t.add(TVI_ROOT,L"folder");
    auto first=t.add(root,L"first");
    auto last=t.add(root,L"last");
    auto middle=t.add(root,L"middle",first);
    auto view=opening18::current.tree;
    require(TreeView_GetPrevSibling(t.h,last)==middle &&
            TreeView_GetPrevSibling(t.h,middle)==first &&
            !TreeView_GetPrevSibling(t.h,first),"sibling order");
    if(enabled)require(view->created==1 && view->previousHits==3,"unnecessary siblings");
    if(!layout){
        t.set(last,L"temp",2);
        t.set(last,L"final",3);
        t.set(last,L"renamed",0);
        t.set(first,L"",1);
        if(enabled)require(view->created==1 && view->hiddenHeights==2 && view->heightWrites==3,
                           "height forced early creation");
    }
    require(TreeView_GetCount(t.h)==4,"logical count");
    // Querying an extended item requires the native group even before expansion.
    t.expect(last,layout?L"last":L"renamed",layout?1:3);
    t.expect(first,layout?L"first":L"",1);
    t.expect(middle,L"middle",1);
    if(enabled)require(view->created==4 && !view->hiddenHeights,"unapplied height");
    require(TreeView_GetPrevSibling(t.h,last)==middle,"native sibling order");
    if(!layout){
        t.set(last,L"real",2);
        t.expect(last,L"real",2);
    }
    require(TreeView_DeleteAllItems(t.h)!=FALSE,"reset");
    if(enabled)require(view->slots.empty() && !view->hiddenHeights && !view->previousHits,"generation");
}
}
int main(){
    try{
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"common controls");
        for(auto name:{L"SC2_V17_LAYOUT_TREE",L"SC2_V17_TRIGGER_TREE",L"SC2_V18_READS",
                       L"SC2_V18_TREE_PREV",L"SC2_V18_TRIGGER_HEIGHT"})
            SetEnvironmentVariableW(name,L"1");
        for(auto name:{L"SC2_V18_CAPTIONS",L"SC2_V18_METRICS",L"SC2_V18_TREE_INSERTS",L"SC2_V18_TREE_PARAMS"})
            SetEnvironmentVariableW(name,L"0");
        SetEnvironmentVariableW(L"SC2_V13_MARKS",nullptr);
        verify(false,false);
        verify(false,true);
        verify(true,true);
        std::cout<<"OK message-only tree checks\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
