// Real CBT delivery to hidden controls created only in this test thread.
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/catalog_command16.h"
#include "catalog/catalog_first16.h"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
int openingWidth=-1;
Words titles;
LRESULT CALLBACK created(int code,WPARAM wp,LPARAM lp){
    if(code==HCBT_CREATEWND && wp && lp){
        auto info=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(info->lpcs && (info->lpcs->style&WS_CHILD))first16::control(HWND(wp),*info->lpcs);
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
struct Frame {
    HWND h=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,700,400,nullptr,nullptr,nullptr,nullptr);
    HWND child(unsigned id,const wchar_t* name)const{
        auto w=CreateWindowW(name,L"",WS_CHILD,0,0,600,300,h,HMENU(UINT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        require(w && !IsWindowVisible(w),"Child creation");
        return w;
    }
    ~Frame(){DestroyWindow(h);}
};
HTREEITEM put(HWND h,HTREEITEM parent,const wchar_t* text){
    TVINSERTSTRUCTW x{};x.hParent=parent;x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT;x.item.pszText=const_cast<wchar_t*>(text);
    auto result=TreeView_InsertItem(h,&x);
    require(result!=nullptr,"Insertion failed");
    return result;
}
void shape(Frame& frame,bool layout){
    if(layout){
        frame.child(15,L"Edit");frame.child(16,L"ComboBox");frame.child(19,L"Scintilla");
    }else{
        frame.child(28,WC_TREEVIEWW);frame.child(38,WC_TREEVIEWW);
    }
}
struct Scale {
    unsigned groups,total,reads;
};
void large(HWND h,HTREEITEM root,bool layout){
    // Sizes and number of successful navigation queries are from archived
    // controls. Shape, captions and request order are synthetic.
    auto [groups,total,reads]=layout?Scale{354,21896,323446}:Scale{133,4263,35724};
    std::vector<HTREEITEM> nodes(total);
    nodes[0]=root;
    for(unsigned i=1;i<total;++i){
        auto parent=i<=groups?root:nodes[1+i%groups];
        nodes[i]=put(h,parent,titles.empty()?L"Элемент":titles[i].c_str());
        TVITEMW change{};change.hItem=nodes[i];change.mask=TVIF_PARAM;change.lParam=i+10;
        require(TreeView_SetItem(h,&change),"Parameter");
        change.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;change.iImage=i%9;change.iSelectedImage=i%6;
        require(TreeView_SetItem(h,&change),"Icon");
    }
    for(unsigned k=0;k<reads;++k){
        unsigned i=groups+1+(k%(total-groups-1)),p=1+i%groups;
        if(k%2){
            auto next=i+groups<total?nodes[i+groups]:nullptr;
            require(TreeView_GetNextSibling(h,nodes[i])==next,"Sibling");
        }else{
            unsigned first=groups+p-1;
            if(first<=groups)first+=groups;
            require(TreeView_GetChild(h,nodes[p])==nodes[first],"Child");
        }
    }
    require(TreeView_GetCount(h)==total && TreeView_GetRoot(h)==root,"Total");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    require(TreeView_Expand(h,root,TVE_EXPAND) && TreeView_Expand(h,nodes[1+(total-1)%groups],TVE_EXPAND),"Open path");
    require(TreeView_SelectItem(h,nodes.back()) && TreeView_GetSelection(h)==nodes.back(),"Last node");
    TVITEMW q{};q.hItem=nodes.back();q.mask=TVIF_PARAM;
    require(TreeView_GetItem(h,&q) && q.lParam==total+9,"Selected data");
}
void run(int rep,int arm,bool layout,bool collision,bool scale,bool isolated=false){
    SetEnvironmentVariableW(L"SC2_V18_TREE_LOCAL",arm==2?L"1":L"0");
    ULONG64 before=0;
    require(QueryThreadCycleTime(GetCurrentThread(),&before)!=FALSE,"Cycles before");
    auto started=Clock::now();
    Frame other,frame;
    auto hook=arm?SetWindowsHookExW(WH_CBT,created,nullptr,GetCurrentThreadId()):nullptr;
    require(!arm || hook,"CBT");
    auto idle=collision?other.child(18,WC_TREEVIEWW):nullptr;
    auto h=frame.child(18,WC_TREEVIEWW);
    auto watching=first16::hook!=nullptr;
    if(arm==2)require(!watching,"Thread-wide observer");
    shape(frame,layout);
    require(!hook || UnhookWindowsHookEx(hook),"CBT removal");
    auto begin=Clock::now();
    if(!isolated)for(unsigned i=0;i<4096;++i)SendMessageW(other.h,WM_NULL,0,0);
    auto neighbors=isolated?0.0:ms(begin);
    begin=Clock::now();
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    auto root=put(h,nullptr,L"root");
    auto state=opening18::current.tree;
    bool active=state && state->h==h && state->owns(root);
    if(arm==2 || (arm==1 && !collision))require(active,"Missing logical first item");
    if(active)require(state->module==(layout?1u:2u),"Wrong module");
    if(scale)large(h,root,layout);
    else{
    auto branch=put(h,root,L"branch");
    auto item=put(h,branch,L"first");
    auto last=item;
    for(unsigned i=0;i<48;++i)last=put(h,branch,L"node");
    for(unsigned i=0;i<4096;++i){
        require(TreeView_GetChild(h,branch)==item && TreeView_GetParent(h,last)==branch,"Navigation");
    }
    require(TreeView_GetCount(h)==51 && TreeView_GetRoot(h)==root,"Count or root");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    require(TreeView_Expand(h,root,TVE_EXPAND) && TreeView_Expand(h,branch,TVE_EXPAND),"Open");
    require(TreeView_SelectItem(h,last) && TreeView_GetSelection(h)==last,"Selection");
    }
    auto elapsed=ms(begin);
    auto total=ms(started);
    ULONG64 after=0;
    require(QueryThreadCycleTime(GetCurrentThread(),&after)!=FALSE,"Cycles after");
    unsigned submitted=0,hits=0,local=0,peak=0;
    if(openingWidth>=0){
        require(active && state->slots.size()==(layout?21896u:4263u),"Missing tree data");
        submitted=state->captions.submitted;hits=state->captions.hits;local=state->captions.nearby;
        if(openingWidth){
            if(state->lanes){
                require(state->lanes->metrics().lanes<=unsigned(openingWidth),"Worker limit");
                peak=state->lanes->metrics().high;
            }
        }
        for(unsigned i=1;i<state->slots.size();++i)
            require(*state->model->rows[i].text==titles[i],"Caption changed");
    }
    if(idle){
        auto ignored=put(idle,nullptr,L"unrelated");
        require(TreeView_GetRoot(idle)==ignored && TreeView_GetCount(idle)==1,"Neighbor changed");
        DWORD_PTR ref=0;
        require(!GetWindowSubclass(idle,catalog::treeProc,1,&ref),"Wrong target");
    }
    require(TreeView_DeleteAllItems(h) && !TreeView_GetCount(h),"Delete");
    require(!first16::hook,"Stale thread observer");
    std::cout<<rep<<","<<arm<<","<<layout<<","<<collision<<","<<watching<<","<<active<<","
             <<neighbors<<","<<elapsed;
    if(isolated)std::cout<<","<<total<<","<<double(after-before)/1.e6;
    if(openingWidth>=0)std::cout<<","<<openingWidth<<","<<submitted<<","<<hits<<","<<local<<","<<peak;
    std::cout<<"\n"<<std::flush;
}
}
int main(int argc,char** argv){
    try{
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"Common controls");
        WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=DefWindowProcW;cls.lpszClassName=L"Scintilla";
        require(RegisterClassW(&cls)!=0,"Test sibling");
        for(auto name:{L"SC2_V17_LAYOUT_TREE",L"SC2_V17_TRIGGER_TREE",L"SC2_V18_READS",
                       L"SC2_V18_TREE_INSERTS",L"SC2_V18_RESERVE",L"SC2_V18_TREE_PAGES",L"SC2_V18_TREE_PARAMS"})
            SetEnvironmentVariableW(name,L"1");
        SetEnvironmentVariableW(L"SC2_V18_CAPTIONS",L"0");
        if(argc==5 && std::string(argv[1])=="--opening"){
            auto rep=std::stoi(argv[2]),layout=std::stoi(argv[3]);
            openingWidth=std::stoi(argv[4]);
            require(rep>0 && (layout==0 || layout==1) &&
                    (openingWidth==0 || openingWidth==8 || openingWidth==16),"Invalid opening case");
            if(openingWidth){
                // Local CPU lab only. No Blizzard code and no inherited setting changes.
                SetEnvironmentVariableW(L"SC2_V18_STABLE_HOST",L"1");
                SetEnvironmentVariableW(L"SC2_V17_WORKERS",std::to_wstring(openingWidth).c_str());
                SetEnvironmentVariableW(L"SC2_V18_CAPTIONS",L"1");
                require(accel17::workers()==unsigned(openingWidth),"Worker setting");
            }
            for(unsigned i=0;i<(layout?21896u:4263u);++i){
                auto key=i%4==3?i-1:i;
                titles.push_back(L"Ветка / Элемент "+std::to_wstring(key%3072));
            }
            run(rep,2,layout!=0,false,true,true);
            return 0;
        }
        if(argc==5 && std::string(argv[1])=="--single"){
            auto rep=std::stoi(argv[2]),layout=std::stoi(argv[3]),arm=std::stoi(argv[4]);
            require(rep>0 && (layout==0 || layout==1) && arm>=0 && arm<=2,"Invalid case");
            run(rep,arm,layout!=0,false,true,true);
            return 0;
        }
        bool scale=argc==3 && std::string(argv[2])=="--scale";
        require(argc<=2 || scale,"Usage: observer018 [REPS [--scale]]");
        int reps=argc>=2?std::stoi(argv[1]):1;
        require(reps>=1 && reps<=24,"Repetition count");
        std::cout<<"rep,arm,layout,collision,watching,active,neighbor_ms,tree_ms\n";
        for(int i=0;i<reps;++i)for(bool collision:{false,true})for(bool layout:{true,false})
            for(int j=0;j<3;++j)run(i+1,(i+(i%2?2:1)*j)%3,layout,collision,scale);
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
