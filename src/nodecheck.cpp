// Four nodes under a message-only parent, without paint or timing loops.
// Use only our thread's own common controls, with no editor or desktop changes.
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/catalog_tree17.h"
#include "catalog/catalog_grid16.h"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
void accounting(){
    accel17::Pool pool(1);
    SetEnvironmentVariableW(L"SC2_V18_METRICS",L"1");
    opening018::Phase phase;
    for(bool cold:{true,false}){
        accel17::published.store(cold?nullptr:&pool);
        // No sleep or frame loop. Simulate an earlier tick in this test
        // because a one-item job can finish within the system clock tick.
        phase.begin(nullptr,4);
        require(phase.phase==4 && phase.start.total,"phase start");
        --phase.start.total;
        if(cold)accel17::published.store(&pool);
        pool.submit({},true,[]{return 1;}).get();
        // Wait until the first job's accounting is published. The marker
        // for the next job is posted on the same single-worker FIFO.
        std::promise<void> release;
        auto gate=release.get_future().share();
        std::promise<void> entered;
        auto ready=entered.get_future();
        auto fence=pool.submit({},true,[&entered,gate]{entered.set_value();gate.wait();return 1;});
        ready.wait();
        uint64_t completed=UINT64_MAX;
        phase.end([&](const char* key,int id,uint64_t n){
            if(id==4 && std::string_view(key)=="phase18-jobs")completed=n;
        });
        release.set_value();
        fence.get();
        require(completed==1,"wrong per-category worker count");
        // Use a fresh baseline only after the fence itself has retired.
        const auto limit=GetTickCount64()+2000;
        while(pool.metrics().running && GetTickCount64()<limit)Sleep(1);
        require(!pool.metrics().running,"fence retirement");
    }
    accel17::published.store(nullptr);
    SetEnvironmentVariableW(L"SC2_V18_METRICS",L"0");
}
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
// One real row. Seven additional sparse cache bands are seeded directly;
// no bulk insert, timer, redraw loop or interaction with other processes.
void grid(){
    accel17::Pool pool(1);
    accel17::published.store(&pool);
    SetEnvironmentVariableW(L"SC2_V16_CELLS",L"1");
    SetEnvironmentVariableW(L"SC2_V18_DATA_BANDS",L"1");
    SetEnvironmentVariableW(L"SC2_V18_DATA_STAGE",L"1");
    SetEnvironmentVariableW(L"SC2_V17_DATA_VISIBLE",L"1");
    SetEnvironmentVariableW(L"SC2_V17_DATA_AUDIT",L"0");
    SetEnvironmentVariableW(L"SC2_V18_DATA_RUNS",L"1");
    SetEnvironmentVariableW(L"SC2_V18_OPENING_POOL",L"0");
    auto parent=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    auto h=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,100,100,parent,HMENU(1025),nullptr,nullptr);
    require(parent && h && !IsWindowVisible(h),"message-only list");
    for(int col=0;col<2;++col){
        LVCOLUMNW column{};column.mask=LVCF_WIDTH;column.cx=40;
        require(ListView_InsertColumn(h,col,&column)==col,"column");
    }
    LVITEMW item{};
    item.mask=LVIF_TEXT;item.pszText=const_cast<wchar_t*>(L"initial");
    require(ListView_InsertItem(h,&item)==0 && grid16::attach(h,true),"grid attachment");
    auto* state=reinterpret_cast<grid16::Grid*>(GetPropW(h,grid16::prop));
    require(state && state->recycler,"missing grid recycler");
    auto read=[&](int column,std::wstring_view expected){
        wchar_t value[32]{};
        ListView_GetItemText(h,0,column,value,32);
        require(expected==value,"stale literal in native list");
    };
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    item.iSubItem=1;item.pszText=const_cast<wchar_t*>(L"before");
    require(state->fresh!=nullptr,"no stage flag");
    SendMessageW(h,LVM_SETITEMCOUNT,1024,0);
    require(ListView_SetItem(h,&item)!=0,"initial cell");
    for(int i=1;i<32;++i)require(state->slot(item)!=nullptr,"sample");
    pool.submit({},false,[]{return true;}).get();
    require(state->fresh->offered()==7,"count hint missed");
    for(int i=1;i<8;++i){
        item.iItem=i*128;
        auto slot=state->slot(item);
        slot->assign(L"after",{});slot->generation=state->generation;
    }
    require(state->fresh->taken()==7,"background pages unused");
    read(1,L"before");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    pool.submit({},false,[]{return true;}).get();
    require(!state->pages[0] && !state->fresh->offered(),"detachment");
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    item.iItem=0;item.pszText=const_cast<wchar_t*>(L"after");
    require(ListView_SetItem(h,&item) && state->recycler->recycled==1,"reuse of detached band");
    read(1,L"after");
    item.iSubItem=0;item.pszText=const_cast<wchar_t*>(L"primary");
    require(ListView_SetItem(h,&item)!=0,"primary write");
    read(0,L"primary");
    require(state->bounds && state->geometry,"bounds disabled");
    // Make the single real row eligible and evict both short-lived hints,
    // without allocating hundreds of dummy rows to force a slot collision.
    state->viewport={0,-5000,100,-4000};
    RECT native{},repeat{};
    require(ListView_GetItemRect(h,0,&native,LVIR_BOUNDS),"original rectangle");
    state->outside[0]={};state->rectValid=false;
    state->audit=true;
    require(ListView_GetItemRect(h,0,&repeat,LVIR_BOUNDS) && EqualRect(&native,&repeat) &&
            state->boundsChecks==1 && !state->mismatches,"shadow rectangle");
    state->audit=false;
    state->outside[0]={};state->rectValid=false;
    require(ListView_GetItemRect(h,0,&repeat,LVIR_BOUNDS) && EqualRect(&native,&repeat) &&
            state->boundsHits==1,"reused rectangle");
    auto epoch=state->generation;
    require(ListView_SetColumnWidth(h,1,65) && state->generation!=epoch &&
            !state->bounds->find(state->generation,0,repeat),"resize invalidation");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    DestroyWindow(parent);
    accel17::published.store(nullptr);
}
void verify(bool layout,bool enabled){
    accel17::Pool pool(1);
    accel17::published.store(&pool);
    TestTree t(layout,enabled);
    if(enabled){
        TreeView_DeleteAllItems(t.h);
        pool.submit({},false,[]{return true;}).get();
    }
    auto root=t.add(TVI_ROOT,L"folder");
    auto first=t.add(root,L"first");
    auto last=t.add(root,L"last");
    auto middle=t.add(root,L"middle",first);
    auto view=opening18::current.tree;
    require(TreeView_GetPrevSibling(t.h,last)==middle &&
            TreeView_GetPrevSibling(t.h,middle)==first &&
            !TreeView_GetPrevSibling(t.h,first),"sibling order");
    if(enabled){
        require(view->pages.taken()==1,"missing prebuilt page on first tree");
        require(view->created==1 && view->previousHits==3,"unnecessary siblings");
        auto& m=*view->model;
        require(m.handleAt(0)==root && m.handleAt(2)==last && m.handleAt(3)==middle && !m.handleAt(4),
                "ordinal handle lookup after insertion");
        require(!view->depthAt(0) && view->depthAt(3)==1,"incorrect level");
        if(view->compact)require(!m.handles.capacity() && !m.depth.capacity() && !view->skeleton.capacity(),
                                 "duplicate module storage");
    }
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
    if(enabled){
        require(view->slots.empty() && !view->hiddenHeights && !view->previousHits &&
                !view->model->handleAt(0) && !view->model->logicalBase,"generation");
        auto replacement=t.add(TVI_ROOT,L"new root");
        auto child=t.add(replacement,L"child");
        auto grandchild=t.add(child,L"grandchild");
        require(replacement!=root && !view->owns(last) && view->model->handleAt(2)==grandchild &&
                view->depthAt(2)==2,"recycled handle or parent");
    }
    accel17::published.store(nullptr);
}
}
int main(){
    try{
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"common controls");
        for(auto name:{L"SC2_V17_LAYOUT_TREE",L"SC2_V17_TRIGGER_TREE",L"SC2_V18_READS",
                       L"SC2_V18_TREE_PREV",L"SC2_V18_TRIGGER_HEIGHT",L"SC2_V18_TREE_PAGES",L"SC2_V18_TREE_STAGE"})
            SetEnvironmentVariableW(name,L"1");
        for(auto name:{L"SC2_V18_CAPTIONS",L"SC2_V18_METRICS",L"SC2_V18_TREE_INSERTS",L"SC2_V18_TREE_PARAMS"})
            SetEnvironmentVariableW(name,L"0");
        SetEnvironmentVariableW(L"SC2_V13_MARKS",nullptr);
        SetEnvironmentVariableW(L"SC2_V18_TREE_COMPACT",L"0");
        verify(false,false);
        verify(false,true);
        SetEnvironmentVariableW(L"SC2_V18_TREE_COMPACT",L"1");
        SetEnvironmentVariableW(L"SC2_V18_RESERVE",L"0");
        verify(false,true);
        verify(true,true);
        accounting();
        grid();
        std::cout<<"OK message-only tree and list checks\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
