// Private CPU-only control replay for the hidden Cutscenes list.
#include "catalog_controls.h"
#include <cassert>
#include <thread>

static double nowMs(){
    return std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
static void run(bool stock,bool gridTest){
    wchar_t name[80]{};
    swprintf_s(name,L"SC2Assets-%lu",GetCurrentProcessId());
    auto old=GetThreadDesktop(GetCurrentThreadId());
    HDESK desk=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desk && SetThreadDesktop(desk));
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,480,480,nullptr,nullptr,nullptr,nullptr);
    assert(root);
    auto make=[&](LPCWSTR type,INT_PTR id,DWORD style=0){
        auto h=CreateWindowW(type,L"",WS_CHILD|style,0,0,360,360,root,reinterpret_cast<HMENU>(id),nullptr,nullptr);
        assert(h);return h;
    };
    if(gridTest) {
        SetWindowTextW(root,L"Data - [Test.SC2Map]");
        for(int unique:{256,8192}) {
            auto grid=make(WC_LISTVIEW,2025,LVS_REPORT|WS_VISIBLE);
            auto plain=make(WC_LISTVIEW,2026,LVS_REPORT|WS_VISIBLE);
            std::vector<std::wstring> labels;
            std::vector<int> reference;
            for(int i=0;i<unique;++i) {
                labels.push_back(L"Объект "+std::to_wstring(i));
                reference.push_back(ListView_GetStringWidth(plain,labels.back().c_str()));
                assert(reference.back()>0);
            }
            double start=nowMs();
            if(!stock) {
                catalog::observe({0,0,LVM_GETSTRINGWIDTHW,grid});
                DWORD_PTR data=0;
                assert(GetWindowSubclass(grid,catalog::widthsProc,5,&data));
            }
            for(int i=0;i<8192;++i) {
                auto k=i%unique;
                assert(ListView_GetStringWidth(grid,labels[k].c_str())==reference[k]);
            }
            double elapsed=nowMs()-start;
            printf("grid%d %.4f %.4f\n",unique,elapsed,elapsed);
            DestroyWindow(grid);DestroyWindow(plain);
        }
        SetWindowTextW(root,L"");
    }
    make(L"Edit",40);make(L"Button",38);make(WC_TREEVIEW,25,WS_VISIBLE);
    for(int keep:{169,8192}) {
        auto list=make(WC_LISTVIEW,26,LVS_REPORT);
        LVCOLUMN column{};column.mask=LVCF_WIDTH;column.cx=80;
        for(int i=0;i<2;++i) assert(ListView_InsertColumn(list,i,&column)==i);
        if(!stock) catalog::observe({0,0,LVM_SETITEMCOUNT,list});
        assert(stock || GetPropW(list,L"SC2AccelCatalogTable"));
        const double start=nowMs();
        ListView_SetItemCount(list,8192);
        for(int i=0;i<8192;++i) {
            LVITEMW row{};row.iItem=i;row.lParam=i+1;row.mask=LVIF_PARAM;
            assert(ListView_InsertItem(list,&row)==i);
            for(int j=0;j<2;++j) {
                auto label=L"Модель "+std::to_wstring(i*2+j);
                row.iSubItem=j;row.pszText=label.data();
                assert(SendMessageW(list,LVM_SETITEMTEXTW,i,reinterpret_cast<LPARAM>(&row)));
            }
        }
        const double fill=nowMs();
        for(int i=8191;i>=keep;--i) assert(ListView_DeleteItem(list,i));
        ShowWindow(list,SW_SHOWNA);
        assert(ListView_GetItemCount(list)==keep);
        const double end=nowMs();
        for(int i=0;i<keep;++i){
            LVITEMW row{};row.mask=LVIF_PARAM;row.iItem=i;
            assert(ListView_GetItem(list,&row) && row.lParam==i+1);
            for(int j=0;j<2;++j) {
                wchar_t text[64]{};
                ListView_GetItemText(list,i,j,text,64);
                assert(L"Модель "+std::to_wstring(i*2+j)==text);
            }
        }
        printf("%d %.4f %.4f\n",keep,fill-start,end-start);
        DestroyWindow(list);
    }
    DestroyWindow(root);assert(SetThreadDesktop(old));CloseDesktop(desk);
}
int main(int argc,char** argv){_set_error_mode(_OUT_TO_STDERR);std::thread t(run,argc>1 && strcmp(argv[1],"stock")==0,argc>1);t.join();}
