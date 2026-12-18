// Standalone Win32 replay, never presented as Editor wall time.
#include <cstdint>
static void replay(HWND root,bool fast,bool layout){
    const int count=layout?21896:4263;
    auto h=CreateWindowW(WC_TREEVIEW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS|TVS_HASLINES|TVS_LINESATROOT,
        0,0,320,320,root,HMENU(18),nullptr,nullptr);
    assert(h);
    SendMessage(h,WM_SETREDRAW,FALSE,0);
    ULONG64 begin=0,end=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&begin));
    LARGE_INTEGER start,finish,freq;
    QueryPerformanceCounter(&start);
    if(fast)assert(opening16::attach(h));
    HTREEITEM parent=nullptr;
    unsigned long long sum=0;
    for(int i=1;i<=count;++i){
        auto name=L"Element "+std::to_wstring(i);
        TVINSERTSTRUCTW x{};x.hParent=i%50==1?TVI_ROOT:parent;
        x.hInsertAfter=layout?nullptr:TVI_LAST;x.item.mask=TVIF_TEXT;x.item.pszText=name.data();
        auto id=TreeView_InsertItem(h,&x);assert(id);
        if(i%50==1)parent=id;
        TVITEMW it{};it.mask=TVIF_PARAM;it.hItem=id;it.lParam=i;
        assert(TreeView_SetItem(h,&it));
        for(int j=0;j<(layout?4:5);++j){
            it.lParam=0;assert(TreeView_GetItem(h,&it) && it.lParam==i);
            if(j<2){RECT r{};TreeView_GetItemRect(h,id,&r,FALSE);}
        }
        it.mask=TVIF_IMAGE|TVIF_SELECTEDIMAGE;it.iImage=it.iSelectedImage=i%9;assert(TreeView_SetItem(h,&it));
        if(!layout){it.mask=TVIF_TEXT;it.pszText=name.data();assert(TreeView_SetItem(h,&it));}
    }
    wchar_t result[256]{};
    for(int j=0;j<6;++j){
        int seen=0;
        auto visit=[&](auto& self,HTREEITEM id,HTREEITEM prev)->void{
            for(;id;id=TreeView_GetNextSibling(h,id)){
                ++seen;
                if(j<(layout?3:1)){
                    TVITEMW it{};it.hItem=id;it.mask=TVIF_PARAM;
                    assert(TreeView_GetItem(h,&it) && it.lParam==seen);
                    if(layout){
                        assert(TreeView_GetParent(h,id)==prev);
                        it.mask=TVIF_TEXT;it.pszText=result;it.cchTextMax=256;
                        assert(TreeView_GetItem(h,&it));
                        sum+=wcslen(result);
                    }
                }
                if(auto child=TreeView_GetChild(h,id))self(self,child,id);
            }
        };
        visit(visit,TreeView_GetRoot(h),nullptr);
        assert(seen==count);
    }
    SendMessage(h,WM_SETREDRAW,TRUE,0);
    QueryPerformanceCounter(&finish);
    assert(QueryThreadCycleTime(GetCurrentThread(),&end));
    QueryPerformanceFrequency(&freq);
    printf("%s %s %.2f %llu %llu\n",layout?"layout":"trigger",fast?"fast":"native",
           1000.0*(finish.QuadPart-start.QuadPart)/freq.QuadPart,end-begin,sum);
    fflush(stdout);
    DestroyWindow(h);
}
static void dataReplay(HWND root,bool fast){
    auto h=CreateWindowW(WC_LISTVIEW,L"",WS_CHILD|WS_VISIBLE|LVS_REPORT|LVS_SHAREIMAGELISTS,
        0,0,320,320,root,HMENU(1025),nullptr,nullptr);
    assert(h);
    LVCOLUMNW col{};col.mask=LVCF_WIDTH;col.cx=90;
    for(int j=0;j<6;++j)assert(ListView_InsertColumn(h,j,&col)==j);
    if(fast)assert(grid16::attach(h));
    ULONG64 begin=0,end=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&begin));
    LARGE_INTEGER start,finish,freq;
    QueryPerformanceCounter(&start);
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    constexpr int n=6720;
    ListView_SetItemCount(h,n);
    for(int i=0;i<n;++i){
        LVITEMW it{};it.mask=LVIF_PARAM;it.iItem=i;it.lParam=i+1;
        assert(ListView_InsertItem(h,&it)==i);
    }
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<n;++i){
            for(int j=0;j<6;++j){
                auto text=L"Actor - "+std::to_wstring(i+10*j);
                LVITEMW it{};it.mask=LVIF_TEXT;it.iItem=i;it.iSubItem=j;it.pszText=text.data();
                assert(ListView_SetItem(h,&it));
                if(pass==0){
                    RECT r{};assert(ListView_GetItemRect(h,i,&r,LVIR_BOUNDS));
                }
            }
        }
    }
    for(int pass=0;pass<3;++pass)for(int i=0;i<n;++i)assert(!ListView_GetItemState(h,i,LVIS_SELECTED));
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    QueryPerformanceCounter(&finish);
    assert(QueryThreadCycleTime(GetCurrentThread(),&end));
    QueryPerformanceFrequency(&freq);
    printf("data %s %.2f %llu %d\n",fast?"fast":"native",
           1000.0*(finish.QuadPart-start.QuadPart)/freq.QuadPart,end-begin,n);
    fflush(stdout);
    wchar_t result[256]{};
    for(int i=0;i<n;++i)for(int j=0;j<6;++j){
        ListView_GetItemText(h,i,j,result,256);
        assert(result==L"Actor - "+std::to_wstring(i+10*j));
    }
    DestroyWindow(h);
}
