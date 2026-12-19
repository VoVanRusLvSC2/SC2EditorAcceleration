#pragma once
// Build a parent/child/sibling index from successful native insertions. The
// validation pass always calls the real tree and reports divergent reads.
#if defined(SC2_V18) && defined(SC2_SCENE15)
#include "opening18.h"
#endif
namespace tree17 {
struct Shadow {
    struct Row { HTREEITEM parent=nullptr,first=nullptr,last=nullptr,next=nullptr; };
    std::unordered_map<HTREEITEM,Row> rows;
    Row root;
#ifdef SC2_V19
    int control=0;
    std::unique_ptr<opening019::TreeCheck19> check;
    std::unordered_map<HTREEITEM,uint32_t> ordinals;
    uint32_t ordinal(HTREEITEM h)const{return h && h!=TVI_ROOT?ordinals.at(h):0;}
    void shadowInsert(HTREEITEM item,const TVINSERTSTRUCTW& args,std::wstring caption){
        if(!check)return;
        if(!valid || check->sealed || (args.hInsertAfter && args.hInsertAfter!=TVI_LAST)){
            check.reset();return;
        }
        auto& snapshot=check->rows;
        auto parent=ordinal(args.hParent);
        if(!ordinals.emplace(item,uint32_t(snapshot.size()+1)).second){check.reset();return;}
        snapshot.push_back({parent,std::move(caption),{},0});
    }
    void shadowRead(HTREEITEM item,WPARAM mode,HTREEITEM result){
        if(!valid || !check || (mode!=TVGN_CHILD && mode!=TVGN_NEXT &&
            mode!=TVGN_PARENT && mode!=TVGN_PREVIOUS))return;
        if(!check->sealed && check->rows.size()>=256)check->seal(accel17::available());
        if(check->sealed)check->verify(ordinal(item),ordinal(result),
            mode==TVGN_CHILD?0:mode==TVGN_NEXT?1:mode==TVGN_PARENT?2:3);
    }
#endif
    unsigned count=0,misses=0,matched=0,changes=0,invalid=0,other=0;
    unsigned first=0,explicitAfter=0,foreign=0,unknown=0,modeError=0;
    bool valid=true,busy=false,dead=false;
    void append(HTREEITEM id,HTREEITEM parent,HTREEITEM after,UINT mask){
        ++count;
        if(!valid)return;
        if(rows.size()>=65536 || mask!=TVIF_TEXT || after==TVI_SORT){
            ++other;valid=false;return;
        }
        if(parent==TVI_ROOT)parent=nullptr;
        auto& row=rows[id];
        row.parent=parent;
        auto& p=parent?rows.at(parent):root;
        auto previous=p.last;
        if(after==TVI_FIRST){previous=nullptr;++first;}
        else if(after && after!=TVI_LAST){
            ++explicitAfter;
            auto it=rows.find(after);
            if(it==rows.end())++unknown;
            else if(it->second.parent!=parent)++foreign;
            else previous=after;
        }
        auto& next=previous?rows.at(previous).next:p.first;
        row.next=next;
        next=id;
        if(!row.next)p.last=id;
    }
    void verify(HTREEITEM item,WPARAM mode,HTREEITEM got){
        if(!valid)return;
        if(mode!=TVGN_CHILD && mode!=TVGN_NEXT && mode!=TVGN_PARENT)return;
        auto it=rows.find(item);
        if(it==rows.end()){++misses;return;}
        auto& r=it->second;
        if(got==(mode==TVGN_CHILD?r.first:mode==TVGN_NEXT?r.next:r.parent))++matched;
        else{++invalid;modeError=unsigned(mode);valid=false;}
    }
    void report(){
#ifdef SC2_V19
        if(check){
            const auto key=check->layout?"layout19-check":control==28?"trigger19-28":
                control==38?"trigger19-38":"trigger19-18";
            catalog::sessionMark(key,int(check->hits),check->errors);
        }
        else if(!ordinals.empty())catalog::sessionMark("tree19-incomplete",int(ordinals.size()));
#endif
        catalog::sessionMark("tree17-rows",count,other);
        catalog::sessionMark("tree17-reads",matched,invalid);
        catalog::sessionMark("tree17-stop",changes,misses);
        catalog::sessionMark("tree17-order",first,explicitAfter);
        catalog::sessionMark("tree17-other",foreign,unknown);
        catalog::sessionMark("tree17-mode",modeError,unsigned(rows.size()));
    }
};
static LRESULT CALLBACK observe(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR tag,DWORD_PTR data){
    auto s=reinterpret_cast<Shadow*>(data);
    if(m==WM_NCDESTROY)s->dead=true;
    if(s->busy){
        if(m==TVM_INSERTITEMW || m==TVM_DELETEITEM || m==TVM_SORTCHILDREN ||
           m==TVM_SORTCHILDRENCB || m==TVM_INSERTITEMA)s->valid=false;
        return DefSubclassProc(h,m,wp,lp);
    }
    if(s->dead || (m==TVM_GETCOUNT && InSendMessage()) || (m==WM_PAINT && s->count)){
        if(RemoveWindowSubclass(h,observe,tag)){s->report();delete s;}
        return DefSubclassProc(h,m,wp,lp);
    }
    if(m==TVM_DELETEITEM || m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB ||
       m==TVM_INSERTITEMA || (m==TVM_EXPAND && (wp&TVE_COLLAPSERESET))){
        if(s->valid)s->changes=m;
        s->valid=false;
    }
    if(m!=TVM_INSERTITEMW && m!=TVM_GETNEXTITEM)return DefSubclassProc(h,m,wp,lp);
    TVINSERTSTRUCTW args{};
    if(m==TVM_INSERTITEMW && lp){
        const auto src=reinterpret_cast<const TVINSERTSTRUCTW*>(lp);
        args.hParent=src->hParent;args.hInsertAfter=src->hInsertAfter;args.item.mask=src->item.mask;
    }
#ifdef SC2_V19
    std::wstring caption;
    if(s->check && m==TVM_INSERTITEMW){
        auto src=reinterpret_cast<const TVINSERTSTRUCTW*>(lp);
        if(!src || src->item.mask!=TVIF_TEXT || !catalog::validText(src->item.pszText))s->check.reset();
        else try{
            auto length=wcsnlen_s(src->item.pszText,1025);
            if(length>1024)s->check.reset();else caption.assign(src->item.pszText,length);
        }catch(...){s->check.reset();}
    }
#endif
    s->busy=true;
    auto r=DefSubclassProc(h,m,wp,lp);
    if(s->dead){delete s;return r;}
    s->busy=false;
    try{
        if(m==TVM_INSERTITEMW && r)s->append(HTREEITEM(r),args.hParent,args.hInsertAfter,args.item.mask);
        if(m==TVM_GETNEXTITEM && lp)s->verify(HTREEITEM(lp),wp,HTREEITEM(r));
#ifdef SC2_V19
        try{
            if(m==TVM_INSERTITEMW && r)s->shadowInsert(HTREEITEM(r),args,std::move(caption));
            if(m==TVM_GETNEXTITEM && lp)s->shadowRead(HTREEITEM(lp),wp,HTREEITEM(r));
        }catch(...){s->check.reset();}
#endif
    }catch(...){s->valid=false;++s->invalid;}
    return r;
}
inline bool enabled(bool layout){
    return accel17::option(layout?L"SC2_V17_LAYOUT_INDEX":L"SC2_V17_TRIGGER_INDEX") ||
           accel17::option(layout?L"SC2_V17_LAYOUT_TREE":L"SC2_V17_TRIGGER_TREE");
}
static void attach(HWND h,bool layout){
    if(GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() || TreeView_GetCount(h))return;
    DWORD_PTR context=0;
    if(GetWindowSubclass(h,observe,1718,&context))return;
#ifdef SC2_SCENE15
    if(accel17::option(layout?L"SC2_V17_LAYOUT_TREE":L"SC2_V17_TRIGGER_TREE")){
        if(GetWindowSubclass(h,catalog::treeProc,1,&context))return;
        try{
            auto tree=std::make_unique<catalog::Tree>();
            tree->h=h;
            tree->boundOwner=GetParent(h);
            tree->assets=std::make_shared<catalog::assets14::Live>(false);
            tree->scene=std::make_shared<catalog::Scene15>(h,tree->assets);
            tree->scene->module=layout?1u:2u;
#ifdef SC2_V18
            tree->scene->beginModule();
#endif
            auto ref=DWORD_PTR(tree.get());
            if(!SetWindowSubclass(tree->boundOwner,catalog::treeOwner,UINT_PTR(h),ref))return;
            if(!SetWindowSubclass(h,catalog::treeProc,1,ref)){
                catalog::removeOwner(*tree);return;
            }
#ifdef SC2_V18
            opening18::attach(h,tree->scene);
#endif
            tree.release();
            catalog::sessionMark("tree17-lazy",layout?1:2);
        }catch(...){}
        return;
    }
#else
    (void)layout;
#endif
    auto s=std::unique_ptr<Shadow>(new(std::nothrow) Shadow);
#ifdef SC2_V19
    if(s && accel17::option(L"SC2_V19_OPENING")){
        s->control=GetDlgCtrlID(h);
        try{s->check=std::make_unique<opening019::TreeCheck19>(layout);}catch(...){}
    }
#endif
    if(s && SetWindowSubclass(h,observe,1718,DWORD_PTR(s.get())))s.release();
}
}
