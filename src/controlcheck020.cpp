// Small correctness checks on our own hidden controls. No editor or test map.
#include "config.hpp"
#ifdef SC2_V21
#include "sample021.hpp"
#endif
#include "catalog/catalog_controls.h"
#include "catalog/column020.h"
#include "catalog/tree020.h"
#ifdef SC2_V21
#include "catalog/catalog_grid16.h"
#ifdef SC2_V22
#include "catalog/catalog_tree17.h"
#include "sample022.hpp"
#endif
#endif
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
using namespace opening020;
struct Fixture {
    HWND root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,300,300,nullptr,nullptr,nullptr,nullptr);
    HWND child(LPCWSTR cls,int id,DWORD style=0){
        auto h=CreateWindowW(cls,L"",WS_CHILD|style,0,0,280,280,root,HMENU(INT_PTR(id)),nullptr,nullptr);
        require(root && h && !IsWindowVisible(h),"Hidden child");
        return h;
    }
    ~Fixture(){DestroyWindow(root);}
};
template<class B> auto& policy(HWND h,UINT_PTR key){
    DWORD_PTR p=0;
    require(B::install(h) && GetWindowSubclass(h,B::receive,key,&p) && p,"No binding");
    return reinterpret_cast<B*>(p)->policy;
}
#ifdef SC2_V21
struct TwoLanes {
    static unsigned available(accel17::Pool*){return 2;}
};
struct MemoryPage {std::array<std::wstring,256> strings;};
void cpuCheck(accel17::Pool& pool){
    using opening021::Budget;
    require(Budget::spare(30,16,8,0)==5 && !Budget::spare(60,16,8,0) &&
            Budget::spare(0,16,8,6)==2 && !Budget::spare(5,16,2,2),"Bad 0.21 budget");
    auto plan=app::parse({L"--mode",L"Experimental",L"--enable",L"cpu21"});
    require(plan.workers==8 && plan.has(L"data-flow19") && plan.has(L"tree-flow19") &&
        plan.has(L"data-local") && plan.has(L"data-stage") && plan.has(L"data-bands") &&
        plan.has(L"layout-tree") && plan.has(L"trigger-tree") && plan.has(L"opening-pool") &&
        plan.flags().at(L"SC2_V19_POOL")==L"1" && !plan.has(L"column20"),"CPU preset");
    require(!app::parse({L"--mode",L"Experimental",L"--enable",L"cpu21",L"tree-flow19"}).has(L"data-stage")
         && !app::parse({L"--mode",L"Experimental",L"--enable",L"cpu21",L"data-flow19"}).has(L"layout-tree")
         && !app::parse({L"--mode",L"Original"}).extension()
         && !app::parse({L"--mode",L"Auto"}).extension(),"Control isolation");
    bool refused=false;
    try{(void)app::parse({L"--mode",L"Experimental",L"--enable",L"cpu21",L"column20"});}
    catch(const std::invalid_argument&){refused=true;}
    require(refused,"Two handlers on one control");
    trial::Sample21 proof(L"Actors");
    proof.observe("layout21-pages","2,2");
    proof.observe("data21-storage","512,2");
    proof.observe("data21-peak","2,2");
    proof.observe("data21-cycles","0,100");
    require(!proof.consumed(2),"Cross-window evidence");
    proof.observe("data21-pages","2,2");
    require(proof.consumed(2) && !proof.consumed(1),"Worker limits");
    // Deterministic two-part dispatch. This timeout exists only in the test.
    opening021::CaptionSupply<MemoryPage,TwoLanes> supply;
    for(unsigned i=1;i<=128;++i)supply.observe(&pool,i,32,8);
    for(int p=0;p<2;++p){
        std::shared_ptr<MemoryPage> page;
        for(int tries=0;!page && tries<500;++tries){
            page=supply.take();
            if(!page)Sleep(1);
        }
        require(page && page->strings[0].capacity()>=47,"Unprepared literal storage");
        for(auto& text:page->strings){
            auto initial=text.data();
            supply.consume(text,32);
            text.assign(32,L'Ф');
            require(text.data()==initial && text.size()==32,"Unexpected growth");
        }
    }
    unsigned seen=0;
    supply.report(0,[&](std::string event,int used,size_t built){
        if(event=="data21-storage"){require(used==512 && built==2,"Storage not consumed");++seen;}
    });
    require(seen==1 && !supply.take(),"Page delivered twice");
    for(unsigned i=1;i<=128;++i)supply.observe(&pool,i,12,8);
    supply.stop();
    require(!supply.take(),"Retired pages still accessible");

    // Exercise the real load sampler, owner-thread writes and parallel index.
    opening018::Captions bank;
    bank.streaming();bank.earlyPages();
    opening019::FillLabels19 labels;
    std::vector<opening018::Captions::Label> retained;
    for(unsigned i=0;i<2048;++i){
        auto name=L"Модель / Unit / immutable caption "+std::to_wstring(i);
        auto label=labels.intern(bank,&pool,i%6,name);
        require(label && *label==name,"Wrong label");
        retained.push_back(std::move(label));
        if((i%256)==255)Sleep(1);
    }
    auto deadline=Clock::now()+500ms;
    while(!bank.find(*retained.front()) && Clock::now()<deadline)Sleep(1);
    require(bank.queued()>=256 && bank.peak() && bank.find(*retained.front()) &&
        !bank.find(L"Модель / Unit / immutable caption 0 "),"Directory publication");
    bank.report21(0,[](const char* key,int a,size_t b){
        std::cout<<key<<" "<<a<<" "<<b<<"\n";
    });
    bank.clear();
    require(!bank.find(*retained.front()) && *retained.back()==L"Модель / Unit / immutable caption 2047",
        "Retired directory or invalid immutable alias");
    std::cout<<"cpu21: 512 reserved writes, 2048 labels, cancellation and ownership OK\n";
}
// Route the actual preset through the DLL's grid and caption entry points.
// Only control messages on this process's own hidden window are used.
void integration21(){
    const auto plan=app::parse({L"--mode",L"Experimental",L"--workers",L"2",L"--enable",L"cpu21"});
    for(const auto& [key,value]:plan.flags())SetEnvironmentVariableW(key.c_str(),value.c_str());
    Fixture fx;
    auto h=fx.child(WC_LISTVIEWW,1025,LVS_REPORT);
    LVCOLUMNW column{};column.mask=LVCF_WIDTH;column.cx=90;
    for(int col=0;col<2;++col)require(ListView_InsertColumn(h,col,&column)==col,"Native column");
    require(grid16::attach(h,true),"0.21 Data attachment");
    auto* state=reinterpret_cast<grid16::Grid*>(GetPropW(h,grid16::prop));
    require(state && state->labels && state->labels->fast && state->fresh && state->recycler,
        "0.21 Data policy");
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    ListView_SetItemCount(h,1024);
    for(int i=0;i<1024;++i){
        LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i;
        require(ListView_InsertItem(h,&row)==i,"Native row");
    }
    const auto title=[](int i){return L"Model / Actor / Данные "+std::to_wstring(i);};
    for(int i=0;i<1024;++i){
        auto value=title(i);
        LVITEMW q{};q.iItem=i;q.iSubItem=1;q.mask=LVIF_TEXT;q.pszText=value.data();
        require(ListView_SetItem(h,&q)!=0,"Native field");
    }
    require(state->labels->bank.queued()>=256 && state->labels->fast->stored==1024,
        "Data fill did not reach the CPU path");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    for(int i=0;i<1024;++i){
        wchar_t value[80]{};
        ListView_GetItemText(h,i,1,value,80);
        require(value==title(i),"Wrong table output");
    }
    for(unsigned module:{1u,2u}){
        auto tree=fx.child(WC_TREEVIEWW,module==1?18:28);
        catalog::Scene15 scene(tree,std::make_shared<catalog::assets14::Live>(false));
        scene.module=module;
        scene.beginModule();
        for(unsigned i=0;i<768;++i){
            auto text=title(int(i));
            auto label=scene.caption(i,i%3,text);
            require(label && *label==text,"Tree caption");
        }
        require(scene.fastLabels && scene.captions.queued()>=256,"Tree CPU dispatch");
        scene.captions.report21(module,[](const char* name,int a,size_t b){
            std::cout<<name<<" "<<a<<" "<<b<<"\n";
        });
    }
    std::cout<<"cpu21 preset: 1024 native Data fields and 768 captions per module OK\n";
}
#endif
#ifdef SC2_V22
#include "check022.inl"
#ifdef SC2_V23
#include "check023.inl"
#endif
#endif
void grid(){
    Fixture fixture;
    auto h=fixture.child(WC_LISTVIEWW,1025,LVS_REPORT);
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=96;
    require(ListView_InsertColumn(h,0,&col)==0,"Column");
    auto& p=policy<ColumnBinding>(h,2001);
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    ListView_SetItemCount(h,1024);
    for(int i=0;i<1024;++i){
        LVITEMW row{};row.iItem=i;row.mask=LVIF_PARAM;row.lParam=i;
        require(ListView_InsertItem(h,&row)==i,"Insert");
    }
    auto write=[&](int i,W value){
        LVITEMW row{};row.iItem=i;row.mask=LVIF_TEXT;row.pszText=value.data();
        require(ListView_SetItem(h,&row)!=0,"Write");
    };
    auto read=[&](int i,const W& expected){
        wchar_t result[600]{};
        LVITEMW q{};q.iItem=i;q.mask=LVIF_TEXT;q.pszText=result;q.cchTextMax=600;
        require(ListView_GetItem(h,&q)!=0 && q.pszText==result && expected==result,"Data content");
    };
    auto label=[](int i){return L"Юнит "+std::to_wstring(i%47);};
    for(int i=0;i<1024;++i)write(i,label(i));
    for(int i=0;i<1024;++i)read(i,label(i));
    std::cout<<"grid "<<p.writes<<" writes, "<<p.checks<<" checked, "<<p.served<<" served\n";
    require(p.served && !p.disabled && p.checks>=32,"No Data cache");
    // Let the OS provide a second load sample without spinning.
    Sleep(110);
    write(9,W(520,L'Z'));read(9,W(520,L'Z'));
    write(7,L"");read(7,L"");
    require(ListView_DeleteItem(h,7)!=0,"Delete");
    read(7,label(8));read(8,W(520,L'Z'));
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
}
void tree(){
    Fixture fixture;
    auto h=fixture.child(WC_TREEVIEWW,18);
    fixture.child(L"Scintilla",19);fixture.child(L"Edit",15);fixture.child(L"ComboBox",16);
    auto& p=policy<TreeBinding>(h,2002);
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    HTREEITEM first=nullptr;
    for(int i=0;i<520;++i){
        TVINSERTSTRUCTW entry{};entry.hParent=i?first:TVI_ROOT;entry.hInsertAfter=TVI_LAST;
        wchar_t caption[]=L"Node";entry.item.mask=TVIF_TEXT;entry.item.pszText=caption;
        auto node=TreeView_InsertItem(h,&entry);
        require(node!=nullptr,"Node");
        if(!i)first=node;
        TVITEMW q{};q.hItem=node;q.mask=TVIF_PARAM;q.lParam=i;
        require(TreeView_SetItem(h,&q)!=0,"Parameter");
        q.lParam=-1;
        require(TreeView_GetItem(h,&q)!=0 && q.lParam==i,"Wrong parameter");
        if(i)for(int j=0;j<2;++j)require(TreeView_GetParent(h,node)==first,"Parent");
    }
    std::cout<<"tree "<<p.inserts<<" inserted, "<<p.params.served<<" params, "<<p.links.served<<" links\n";
    require(!p.disabled && p.params.served && p.links.served,"No Layout cache");
    require(TreeView_DeleteAllItems(h)!=0 && !p.index,"Stale tree");
}
}
int wmain(){
    try{
        INITCOMMONCONTROLSEX c{sizeof(c),ICC_LISTVIEW_CLASSES|ICC_TREEVIEW_CLASSES};
        app::require(InitCommonControlsEx(&c)!=FALSE,"Common controls");
        WNDCLASSW cls{};cls.lpszClassName=L"Scintilla";cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=DefWindowProcW;
        app::require(RegisterClassW(&cls)!=0,"Local placeholder class");
        app::require(Burst::width(30,16,8)==5 && Burst::width(0,16,8)==8 &&
            !Burst::width(60,16,8) && !Burst::width(88,16,8) && Burst::width(30,16,2)==2,
            "CPU headroom");
        auto burst=app::parse({L"--mode",L"Experimental",L"--enable",L"burst20"});
        app::require(burst.has(L"data-pages20") && burst.has(L"column20") &&
            burst.flags().at(L"SC2_V19_POOL")==L"1" && !burst.has(L"apply20"),
            "Independent CPU and cache options");
        for(auto name:{L"SC2_V20_APPLY",L"SC2_V20_LAYOUT",L"SC2_V20_DATA_PAGES",L"SC2_V20_BURST"})
            SetEnvironmentVariableW(name,L"1");
        accel17::Pool pool(2,32);
        accel17::published.store(&pool);
#ifdef SC2_V21
        SetEnvironmentVariableW(L"SC2_V21_CPU",L"1");
        cpuCheck(pool);
#endif
        grid();tree();
#ifdef SC2_V21
        integration21();
#ifdef SC2_V22
        reports22(false);
        reports22(true);
        trees22();
        proof22();
        controlTiming22();
#ifdef SC2_V23
        checks23();
#endif
#endif
#endif
        accel17::published.store(nullptr);
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
