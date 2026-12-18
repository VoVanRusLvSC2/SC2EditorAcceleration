// Compare the native tree and two acceleration paths on an invisible parent.
// Use only our thread's own common controls, with no editor or desktop changes.
#include "config.hpp"
#include "catalog/catalog_controls.h"
#include "catalog/catalog_tree17.h"
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace {
using namespace app;
struct Tree {
    HWND root=nullptr,h=nullptr;
    unsigned removed=0;
    uint64_t released=0;
    static LRESULT CALLBACK owner(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR context){
        if(m==WM_NOTIFY && lp){
            auto& hdr=*reinterpret_cast<const NMHDR*>(lp);
            if(hdr.code==TVN_DELETEITEMW || hdr.code==TVN_DELETEITEMA){
                auto& t=*reinterpret_cast<Tree*>(context);
                auto& n=*reinterpret_cast<const NMTREEVIEWW*>(lp);
                ++t.removed;t.released+=n.itemOld.lParam;
            }
        }
        return DefSubclassProc(w,m,wp,lp);
    }
    Tree(unsigned arm,bool layout){
        root=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,640,480,nullptr,nullptr,nullptr,nullptr);
        require(root && SetWindowSubclass(root,owner,1,DWORD_PTR(this)),"Parent");
        h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|TVS_HASBUTTONS|TVS_HASLINES|TVS_LINESATROOT,
            0,0,580,420,root,HMENU(18),nullptr,nullptr);
        require(h && !IsWindowVisible(h),"Hidden tree");
        if(arm){
            SetEnvironmentVariableW(L"SC2_V18_TREE_INSERTS",arm==2?L"1":L"0");
            tree17::attach(h,layout);
            require(opening18::current.tree && opening18::current.insert==(arm==2),"Tree attachment");
        }
    }
    ~Tree(){DestroyWindow(root);}
    HTREEITEM add(HTREEITEM p,const W& label,HTREEITEM after=TVI_LAST)const{
        TVINSERTSTRUCTW x{};x.hParent=p;x.hInsertAfter=after;
        x.item.mask=TVIF_TEXT;x.item.pszText=const_cast<wchar_t*>(label.c_str());
        auto id=TreeView_InsertItem(h,&x);
        require(id && x.hParent==p && x.hInsertAfter==after,"Insert");
        return id;
    }
    W text(HTREEITEM id)const{
        wchar_t value[512]{};
        TVITEMW item{};item.mask=TVIF_TEXT;item.hItem=id;item.pszText=value;item.cchTextMax=512;
        require(TreeView_GetItem(h,&item)!=FALSE,"Caption");
        return value;
    }
};
// Compare the native tie order, navigation after sorting, selection,
// later expansion, mutations and deletion on full-size logical trees.
std::vector<LPARAM> sortCase(unsigned n,int arm,int rep){
    bool layout=n>5000;
    SetEnvironmentVariableW(L"SC2_V18_TREE_LEVEL",arm==2?L"1":L"0");
    Tree t(arm?2:0,layout);
    auto h=t.h;
    const unsigned groups=layout?354:133;
    std::vector<HTREEITEM> nodes(n);
    auto start=Clock::now();
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    uint64_t sum=0;
    for(unsigned i=0;i<n;++i){
        auto parent=i==0?nullptr:i<=groups?nodes.front():nodes[1+i%groups];
        nodes[i]=t.add(parent,L"Узел "+std::to_wstring((n-i)%47));
        TVITEMW q{};q.hItem=nodes[i];q.mask=TVIF_PARAM;q.lParam=i+10;sum+=q.lParam;
        require(TreeView_SetItem(h,&q)!=FALSE,"Set ID");
    }
    auto scene=opening18::current.tree;
    auto sortAt=Clock::now();
    require(TreeView_SortChildren(h,nodes[0],FALSE)!=FALSE,"Sort level");
    auto sortMs=ms(sortAt);
    auto physical=arm?scene->created:n;
    if(arm==2)require(!scene->flat && scene->sortedLevels==1 && physical==groups+1,"Unrelated levels realized");
    if(arm==1)require(scene->flat && physical==n,"Eager reference");
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    auto lastParent=nodes[1+(n-1)%groups];
    require(TreeView_Expand(h,nodes.front(),TVE_EXPAND) &&
            TreeView_Expand(h,lastParent,TVE_EXPAND) && TreeView_SelectItem(h,nodes.back()) &&
            TreeView_GetSelection(h)==nodes.back(),"Reveal sorted child");
    require(t.text(nodes.back())==L"Узел 1","Selection text");
    auto total=ms(start);
    std::vector<LPARAM> order;
    auto visit=[&](HTREEITEM parent){
        HTREEITEM previous=nullptr;
        for(auto c=TreeView_GetChild(h,parent);c;c=TreeView_GetNextSibling(h,c)){
            require(order.size()<size_t(n)*5 && TreeView_GetParent(h,c)==parent &&
                    TreeView_GetPrevSibling(h,c)==previous,"Sibling mismatch");
            TVITEMW q{};q.hItem=c;q.mask=TVIF_PARAM;
            require(TreeView_GetItem(h,&q)!=FALSE,"Read ID");order.push_back(q.lParam);
            previous=c;
        }
    };
    visit(nodes.front());
    require(order.size()==groups,"Incomplete sort");
    require(TreeView_SortChildren(h,lastParent,FALSE)!=FALSE,"Second sort");
    visit(lastParent);
    auto extra=t.add(nodes[0],L"A",TVI_FIRST);
    require(TreeView_GetChild(h,nodes[0])==extra,"First insertion after sort");
    require(TreeView_SortChildren(h,nodes[0],FALSE)!=FALSE,"Re-sort");visit(nodes[0]);
    auto cleanup=Clock::now();
    require(TreeView_GetCount(h)==n+1 && TreeView_DeleteAllItems(h) && t.removed==n+1 && t.released==sum,
            "Sorted tree delete notifications");
    std::cout<<n<<","<<rep<<","<<arm<<","<<physical<<","<<sortMs<<","<<total<<","<<t.removed<<","<<ms(cleanup)<<"\n"<<std::flush;
    return order;
}
void verify(unsigned arm){
    Tree t(arm,true);
    auto h=t.h;
    for(int reset=0;reset<2;++reset){
        auto root=t.add(nullptr,L"root");
        auto parent=t.add(root,L"parent");
        auto a=t.add(parent,L"one");
        auto b=t.add(parent,L"two",TVI_FIRST);
        auto c=t.add(parent,L"three",b);
        auto d=t.add(parent,L"four",a);
        require(TreeView_GetChild(h,parent)==b && TreeView_GetNextSibling(h,b)==c &&
                TreeView_GetNextSibling(h,c)==a && TreeView_GetNextSibling(h,a)==d &&
                !TreeView_GetNextSibling(h,d),"Sibling order");
        require(TreeView_Expand(h,root,TVE_EXPAND) && TreeView_Expand(h,parent,TVE_EXPAND),"Expansion");
        auto e=t.add(parent,L"five");
        require(TreeView_GetPrevSibling(h,e)==d && TreeView_SelectItem(h,e) && TreeView_GetSelection(h)==e,"Selection");
        require(TreeView_DeleteAllItems(h) && !TreeView_GetCount(h),"Reset");
    }
}
void bench(unsigned count,unsigned arm,int rep,const Words& labels){
    const bool layout=count>5000;
    Tree t(arm,layout);
    HWND h=t.h;
    const unsigned groups=layout?354:133;
    std::vector<HTREEITEM> nodes(count);
    ULONG64 cycles0=0,cycles1=0;
    require(QueryThreadCycleTime(GetCurrentThread(),&cycles0)!=FALSE,"Cycles before");
    auto start=Clock::now();
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    uint64_t sum=0;
    for(unsigned i=0;i<count;++i){
        auto parent=i==0?nullptr:i<=groups?nodes[0]:nodes[1+(i%groups)];
        auto id=t.add(parent,labels[i]);nodes[i]=id;
        TVITEMW q{};q.hItem=id;q.mask=TVIF_PARAM;q.lParam=i+10;
        sum+=q.lParam;
        require(TreeView_SetItem(h,&q)!=FALSE,"Parameter");
        q.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;q.iImage=i%9;q.iSelectedImage=i%7;
        require(TreeView_SetItem(h,&q)!=FALSE,"Images");
        if(i>groups && i%5==0){
            q.mask=TVIF_TEXT;q.pszText=const_cast<wchar_t*>(labels[i].c_str());
            require(TreeView_SetItem(h,&q)!=FALSE,"Second caption");
        }
    }
    auto build=ms(start);
    auto second=Clock::now();
    unsigned visited=0;
    for(unsigned p=1;p<=groups;++p){
        auto child=TreeView_GetChild(h,nodes[p]);
        unsigned first=groups+p-1;if(first<=groups)first+=groups;
        for(unsigned i=first;i<count;i+=groups){
            require(child==nodes[i] && TreeView_GetParent(h,child)==nodes[p],"Navigation");
            TVITEMW q{};q.hItem=child;q.mask=TVIF_PARAM;
            require(TreeView_GetItem(h,&q) && q.lParam==i+10,"Parameter changed");
            q.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            require(TreeView_GetItem(h,&q) && unsigned(q.iImage)==i%9 && unsigned(q.iSelectedImage)==i%7,"Images changed");
            require(t.text(child)==labels[i],"Text mismatch");
            child=TreeView_GetNextSibling(h,child);++visited;
        }
        require(!child,"Extra child");
    }
    require(visited+groups+1==count && TreeView_GetCount(h)==count,"Count");
    const unsigned hits=opening18::current.virtualRows;
    if(arm==2)require(hits>count/2,"Inactive insertion test");
    auto navigate=ms(second);
    auto redrawStart=Clock::now();
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    auto redraw=ms(redrawStart);
    auto rootStart=Clock::now();
    require(TreeView_Expand(h,nodes[0],TVE_EXPAND)!=FALSE,"Expand root");
    auto rootExpand=ms(rootStart);
    auto groupStart=Clock::now();
    auto parent=nodes[1+((count-1)%groups)];
    require(TreeView_Expand(h,parent,TVE_EXPAND)!=FALSE,"Expand group");
    auto groupExpand=ms(groupStart);
    auto selectStart=Clock::now();
    require(TreeView_SelectItem(h,nodes.back()) && TreeView_GetSelection(h)==nodes.back() &&
            t.text(nodes.back())==labels.back(),"Select");
    auto selectTime=ms(selectStart);
    auto use=ms(second);auto total=ms(start);
    require(QueryThreadCycleTime(GetCurrentThread(),&cycles1)!=FALSE,"Cycles after");
    auto removeStart=Clock::now();
    require(!IsWindowVisible(h) && TreeView_DeleteAllItems(h) && t.removed==count && sum==t.released,"Delete notifications");
    std::cout<<count<<","<<rep<<","<<arm<<","<<build<<","<<use<<","<<total<<","<<hits<<","<<t.removed
             <<","<<navigate<<","<<redraw<<","<<rootExpand<<","<<groupExpand<<","<<selectTime
             <<","<<double(cycles1-cycles0)/1e6<<","<<ms(removeStart)<<"\n"<<std::flush;
}
}
int main(int argc,char** argv){
    try{
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
        require(InitCommonControlsEx(&init)!=FALSE,"Tree controls");
        for(auto name:{L"SC2_V17_LAYOUT_TREE",L"SC2_V17_TRIGGER_TREE",L"SC2_V18_READS",
                       L"SC2_V18_RESERVE",L"SC2_V18_TREE_PAGES",L"SC2_V18_TREE_PARAMS"})
            SetEnvironmentVariableW(name,L"1");
        SetEnvironmentVariableW(L"SC2_V18_CAPTIONS",L"0");
        for(unsigned arm:{0u,1u,2u})verify(arm);
        if(argc==3 && std::string(argv[2])=="--sort"){
            int reps=std::stoi(argv[1]);
            require(reps>0 && reps<=20,"Sort pairs");
            std::cout<<"nodes,rep,arm,physical,sort_ms,through_selection_ms,deleted,delete_ms\n";
            for(unsigned n:{4263u,21896u}){
                for(int rep=0;rep<reps;++rep){
                    std::vector<LPARAM> orders[3];
                    for(int k=0;k<3;++k){
                        int arm=(rep+k*(1+rep%2))%3;
                        orders[arm]=sortCase(n,arm,rep+1);
                    }
                    require(orders[0]==orders[1] && orders[0]==orders[2],"Sorted order differs");
                }
            }
            return 0;
        }
        const bool paired=argc==3 && std::string(argv[2])=="--paired";
        require(argc<=2 || paired,"Usage: treetest018 [repetitions [--paired]]");
        int pairs=argc>=2?std::stoi(argv[1]):1;
        require(pairs>=0 && pairs<=30,"Expected 0 to 30 repetitions");
        std::cout<<"rows,series,arm,first_ms,second_ms,total_ms,hits,removed,navigate_ms,redraw_ms,root_ms,group_ms,select_ms,thread_mcycles,delete_ms\n";
        for(unsigned n:{4263u,21896u}){
            Words labels;
            for(unsigned i=0;i<n;++i)labels.push_back(L"Ветка / "+std::to_wstring(i));
            for(int i=0;i<pairs;++i)for(int k=0;k<(paired?2:3);++k){
                // Keep heavy native control teardown out of the paired comparison.
                auto arm=paired?1+(i+k)%2:(i+(i%2?2:1)*k)%3;
                bench(n,unsigned(arm),i+1,labels);
            }
        }
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
