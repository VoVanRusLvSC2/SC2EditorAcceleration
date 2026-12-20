// Small correctness checks on our own hidden controls. No editor or test map.
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/column020.h"
#include "catalog/tree020.h"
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
        grid();tree();
        accel17::published.store(nullptr);
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
