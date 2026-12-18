// Standalone common-control measurements. No connection to an Editor process.
#include <catalog_controls.h>
#include <cassert>
#include <thread>
#include <psapi.h>
#include <chrono>
#include <algorithm>
#ifdef NDEBUG
#error Run the controls benchmark with assertions enabled
#endif

static unsigned visits;
static LRESULT CALLBACK observeChild(HWND h,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR) {
    if(m==TVM_GETNEXTITEM && (a==TVGN_CHILD || a==TVGN_NEXT)) ++visits;
    return DefSubclassProc(h,m,a,b);
}
static double ms(){
    using namespace std::chrono;
    return duration<double,std::milli>(steady_clock::now().time_since_epoch()).count();
}
static unsigned long long bytes(){
    PROCESS_MEMORY_COUNTERS_EX info{};
    GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info));
    return info.PrivateUsage;
}
static void check(){
    wchar_t name[64]{};
    swprintf_s(name,L"CatalogBench-%lu",GetCurrentProcessId());
    auto old=GetThreadDesktop(GetCurrentThreadId());
    HDESK desk=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desk && SetThreadDesktop(desk));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,400,400,nullptr,nullptr,nullptr,nullptr);
    auto control=[&](LPCWSTR type,INT_PTR id,DWORD style=0) {
        auto h=CreateWindowW(type,L"",WS_CHILD|style,0,0,320,320,root,reinterpret_cast<HMENU>(id),nullptr,nullptr);
        assert(h);return h;
    };
    control(L"EDIT",40);control(L"BUTTON",38);
    HWND list=control(WC_LISTVIEW,26,LVS_REPORT);
    for(int count:{1000,5000,20000}) for(int per:{count,100}) for(int mode:{0,1,2,3}) {
#ifdef SC2_V12_PAIRS
        if(mode!=2 || (count!=5000 && count!=1000)) continue;
#endif
        if(GetEnvironmentVariableW(L"SC2_SHORT_TEST",nullptr,0) && (mode!=2 || count!=5000 || per!=count)) continue;
        HWND tree=control(WC_TREEVIEW,25,WS_VISIBLE);
        if(mode==2) catalog::observe({0,0,TVM_INSERTITEMW,tree});
        assert(SetWindowSubclass(tree,observeChild,5,0));
        HTREEITEM previous=nullptr,lastParent=nullptr;
        auto insert=[&](HTREEITEM parent,int i,bool front){
            TVINSERTSTRUCTW data{};
            data.hParent=parent;
            // The benchmark owns the complete sequence. Use only a real,
            // just-inserted sibling for the optional forward append control.
            data.hInsertAfter=front?TVI_FIRST:
                ((mode==3 && parent==lastParent && previous)?previous:TVI_LAST);
            auto label=std::to_wstring(i);
            data.item.mask=TVIF_TEXT;
            data.item.pszText=label.data();
            HTREEITEM item=TreeView_InsertItem(tree,&data);
            assert(item);
            previous=item;lastParent=parent;
            TVITEMW update{};
            update.hItem=item;
            update.mask=TVIF_PARAM;
            update.lParam=i;
            assert(TreeView_SetItem(tree,&update));
            update.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            update.iImage=1;update.iSelectedImage=2;
            assert(TreeView_SetItem(tree,&update));
            return item;
        };
        auto other=insert(TVI_ROOT,-1,false);
        insert(other,-2,false);
        HTREEITEM first=nullptr;
        auto t=ms();
        for(int i=0;i<count;i+=per) {
            auto parent=insert(TVI_ROOT,i,false);
            if(!first) first=parent;
            for(int j=0;j<per;++j) insert(parent,i+(mode==1?per-1-j:j),mode==1);
        }
        auto build=ms()-t;
        auto mem=bytes();
        visits=0;t=ms();
        TreeView_Expand(tree,first,TVE_EXPAND);
#ifdef SC2_V12_PAIRS
        for(auto p=TreeView_GetNextSibling(tree,first);p;p=TreeView_GetNextSibling(tree,p))
            assert(TreeView_Expand(tree,p,TVE_EXPAND));
#endif
        auto expand=ms()-t;
        unsigned v=visits;
        TreeView_Expand(tree,first,TVE_COLLAPSE);
        visits=0;t=ms();
        TreeView_Expand(tree,first,TVE_EXPAND);
        auto again=ms()-t;
        printf("tree,%d,%d,%d,%.5f,%.5f,%.5f,%u,%u,%llu\n",mode,count,per,build,expand,again,v,visits,mem);
        int i=0;
        for(auto parent=first;parent;parent=TreeView_GetNextSibling(tree,parent)){
            for(auto item=TreeView_GetChild(tree,parent);item;item=TreeView_GetNextSibling(tree,item)){
                TVITEMW read{};wchar_t text[64]{};
                read.mask=TVIF_TEXT|TVIF_PARAM|TVIF_IMAGE|TVIF_SELECTEDIMAGE;
                read.pszText=text;read.cchTextMax=64;read.hItem=item;
                assert(TreeView_GetItem(tree,&read));
                assert(read.lParam==i && std::to_wstring(i)==text && read.iImage==1 && read.iSelectedImage==2);
                assert(TreeView_GetParent(tree,item)==parent);++i;
            }
        }
        assert(i==count);
        assert(TreeView_SelectItem(tree,first) && TreeView_GetSelection(tree)==first);
        TreeView_DeleteAllItems(tree);assert(!TreeView_GetCount(tree));
        DestroyWindow(tree);fflush(stdout);
    }
#ifdef SC2_V12_PAIRS
    DestroyWindow(root);assert(SetThreadDesktop(old));CloseDesktop(desk);
    return;
#endif
    HWND probe=control(WC_TREEVIEW,25);
    if(GetEnvironmentVariableW(L"SC2_OBSERVER_BENCH",nullptr,0)) {
        const auto start=ms();
        catalog::observe({0,0,TVM_INSERTITEMW,probe});
        const auto attached=ms();
        for(unsigned i=0;i<100000;++i) {
            catalog::observe({0,0,TVM_INSERTITEMW,probe});
            catalog::observe({0,0,TVM_SETITEMW,probe});
            catalog::observe({0,0,WM_PAINT,probe});
        }
        printf("observe,1,300000,100000,%.6f,%.6f,0,0,0,%llu\n",attached-start,ms()-attached,bytes());
    }
    for(int keep:{16291,169,0}){
        LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=80;
        for(int c=0;c<2;++c) assert(ListView_InsertColumn(list,c,&column)==c);
        catalog::observe({0,0,LVM_SETITEMCOUNT,list});
        auto t=ms();
        ListView_SetItemCount(list,16291);
        for(int i=0;i<16291;++i){
            LVITEMW row{};row.iItem=i;row.lParam=i;row.mask=LVIF_PARAM;
            assert(ListView_InsertItem(list,&row)==i);
            for(int c=0;c<2;++c){
                auto text=std::to_wstring(2*i+c);
                row.mask=LVIF_TEXT;row.iSubItem=c;row.pszText=text.data();
                assert(ListView_SetItem(list,&row));
            }
        }
        auto build=ms()-t;
        t=ms();
        for(int i=16290;i>=keep;--i) assert(ListView_DeleteItem(list,i));
        auto filter=ms()-t;
        t=ms();ShowWindow(list,SW_SHOWNA);auto show=ms()-t;
        assert(ListView_GetItemCount(list)==keep);
        printf("list,2,16291,%d,%.5f,%.5f,%.5f,0,0,%llu\n",keep,build,filter,show,bytes());
        for(int i=0;i<keep;++i)for(int c=0;c<2;++c){
            wchar_t text[64]{};
            ListView_GetItemText(list,i,c,text,64);
            assert(std::to_wstring(2*i+c)==text);
        }
        DestroyWindow(list);list=control(WC_LISTVIEW,26,LVS_REPORT);
    }
    DestroyWindow(root);assert(SetThreadDesktop(old));CloseDesktop(desk);
}
int main(){std::thread t(check);t.join();}
