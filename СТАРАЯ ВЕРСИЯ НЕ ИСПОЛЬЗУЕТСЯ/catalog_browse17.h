#pragma once
// Only the Archive Browser on this Editor GUI thread, only during initial fill.
// Store the last *successful native* append for each parent. A collision, sort,
// nested insertion or deletion forces a new authoritative insertion.
namespace browse17 {
constexpr UINT_PTR tag=0x1717;
struct Tail { HTREEITEM parent=nullptr,item=nullptr; unsigned epoch=0; };
struct Pass {
    static constexpr unsigned size=4096;
    Tail slots[size]{};
    unsigned epoch=1,insert=0,last=0,fast=0,reads=0,sorts=0,params=0;
    bool busy=false,dead=false,stop=false;
    void change(){if(++epoch==0)stop=true;}
    void report(){
        catalog::sessionMark("browse17-inserts",int(insert),last);
        catalog::sessionMark("browse17-tail",int(fast),sorts);
        catalog::sessionMark("browse17-reads",int(reads),params);
    }
};
static LRESULT CALLBACK observe(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    auto p=reinterpret_cast<Pass*>(data);
    if(m==WM_NCDESTROY)p->dead=true;
    if(m==WM_NCDESTROY || (m==WM_SHOWWINDOW && wp) || m==WM_PAINT ||
       (m==TVM_GETCOUNT && InSendMessage()) || (m>=WM_KEYFIRST && m<=WM_KEYLAST) ||
       (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))p->stop=true;
    if(p->busy){
        p->change();
        return DefSubclassProc(h,m,wp,lp);
    }
    if(p->stop){
        if(RemoveWindowSubclass(h,observe,id)){p->report();delete p;}
        return DefSubclassProc(h,m,wp,lp);
    }
    if(m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB)++p->sorts;
    if(m==TVM_GETNEXTITEM)++p->reads;
    if(m==TVM_GETITEMW)++p->params;
    if(m==TVM_DELETEITEM || m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB ||
        m==TVM_INSERTITEMA || m==TVM_EXPAND || m==TVM_SETITEMA ||
        (m==TVM_SETITEMW && lp && (reinterpret_cast<TVITEMW*>(lp)->mask&TVIF_CHILDREN)))p->change();
    if(m!=TVM_INSERTITEMW || !lp)return DefSubclassProc(h,m,wp,lp);
    ++p->insert;
    auto& x=*reinterpret_cast<const TVINSERTSTRUCTW*>(lp);
    if(x.hInsertAfter!=TVI_LAST || x.item.mask!=TVIF_TEXT || !catalog::validText(x.item.pszText)){
        p->change();
        return DefSubclassProc(h,m,wp,lp);
    }
    ++p->last;
    auto parent=x.hParent;
    auto& slot=p->slots[(UINT_PTR(parent)>>4)&(Pass::size-1)];
    auto version=p->epoch;
    TVINSERTSTRUCTW tmp{};
    if(slot.epoch==version && slot.parent==parent && slot.item){
        tmp.hParent=parent;
        tmp.hInsertAfter=slot.item;
        tmp.item.mask=TVIF_TEXT;
        tmp.item.pszText=x.item.pszText;
        lp=LPARAM(&tmp);
        ++p->fast;
    }
    p->busy=true;
    auto result=DefSubclassProc(h,m,wp,lp);
    p->busy=false;
    if(p->dead){delete p;return result;}
    if(version==p->epoch && result)slot={parent,HTREEITEM(result),version};
    return result;
}
#ifdef SC2_SCENE15
static bool archive(HWND h,HWND parent){
    wchar_t caption[128]{};
    GetWindowTextW(parent,caption,128);
    if(wcscmp(caption,L"Archive Browser") && wcscmp(caption,L"Браузер архивов"))return false;
    try{
        auto tree=std::make_unique<catalog::Tree>();
        tree->h=h;
        tree->boundOwner=parent;
        tree->assets=std::make_shared<catalog::assets14::Live>(false);
        tree->scene=std::make_shared<catalog::Scene15>(h,tree->assets);
        tree->scene->archive=true;
        const auto ref=DWORD_PTR(tree.get());
        if(!SetWindowSubclass(parent,catalog::treeOwner,UINT_PTR(h),ref))return false;
        if(!SetWindowSubclass(h,catalog::treeProc,1,ref)){
            catalog::removeOwner(*tree);return false;
        }
        tree.release();
        catalog::sessionMark("archive17-attached",17);
        return true;
    }catch(...){return false;}
}
#endif
static void sibling(HWND parent,UINT_PTR id){
    if((id!=19 && id!=20 && id!=11 && id!=12) || !parent ||
        !accel17::option(L"SC2_V17_BROWSE") || GetWindowThreadProcessId(parent,nullptr)!=GetCurrentThreadId() ||
        GetAncestor(parent,GA_ROOT)!=parent || !first16::is(parent,13,L"Static") ||
        !first16::is(parent,16,L"Edit") || !first16::is(parent,17,WC_TREEVIEWW) ||
        !first16::is(parent,18,WC_LISTVIEWW))return;
    HWND h=GetDlgItem(parent,17);
    DWORD_PTR context=0;
    if(GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() || IsWindowVisible(h) ||
       GetWindowSubclass(h,observe,tag,&context) || TreeView_GetCount(h))return;
#ifdef SC2_SCENE15
    if(accel17::option(L"SC2_V17_ARCHIVE")){
        if(!GetWindowSubclass(h,catalog::treeProc,1,&context))archive(h,parent);
        return;
    }
#endif
    auto p=std::unique_ptr<Pass>(new(std::nothrow) Pass);
    if(p && SetWindowSubclass(h,observe,tag,DWORD_PTR(p.get()))){
        p.release();
        catalog::sessionMark("browse17-attached",17,0);
    }
}
}
