#pragma once
// One opening on the current GUI thread. All operations that can call the
// owner, allocate, change topology or paint continue down the normal chain.
namespace opening18 {
struct Reads {
    HWND h=nullptr;
    WNDPROC previous=nullptr;
    std::shared_ptr<catalog::Scene15> tree;
    unsigned navigation=0,params=0,captions=0;
    bool direct=false;
    unsigned firstReads=0,writes=0,images=0,texts=0;
};
inline thread_local Reads current;
static LRESULT CALLBACK route(HWND h,UINT m,WPARAM wp,LPARAM lp);

static void finish(bool destroy){
    auto& r=current;
    if(!r.h)return;
    const bool top=GetWindowLongPtrW(r.h,GWLP_WNDPROC)==LONG_PTR(route);
    const bool restored=top && SetWindowLongPtrW(r.h,GWLP_WNDPROC,LONG_PTR(r.previous));
    if(r.tree){
        catalog::sessionMark(r.tree->module==1?"layout18-read":"trigger18-read",int(r.navigation),r.params);
        if(r.direct)catalog::sessionMark(r.tree->module==1?"layout18-param":"trigger18-param",
                                        int(r.firstReads),r.writes);
        if(r.images || r.texts)catalog::sessionMark(r.tree->module==1?"layout18-content":"trigger18-content",
                                                int(r.images),r.texts);
        catalog::sessionMark("tree18-label",int(r.captions),restored);
    }
    // Never unlink a later subclass. Remain a transparent forwarder until destruction.
    if(destroy || restored)r={};
    else r.tree.reset();
}
static LRESULT CALLBACK route(HWND h,UINT m,WPARAM wp,LPARAM lp){
    auto& r=current;
    if(h!=r.h || !r.previous)return DefWindowProcW(h,m,wp,lp);
    auto previous=r.previous;
    auto* s=r.tree.get();
    if(m==WM_NCDESTROY || (s && (m==WM_DESTROY || m==WM_SETFOCUS ||
       (m==WM_PAINT && !s->slots.empty()) || (m==TVM_GETCOUNT && InSendMessage()) ||
       (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST)))){
        finish(m==WM_NCDESTROY);
    }else if(s && lp && !s->flat && !s->clearing && s->model->valid){
        if(m==TVM_GETNEXTITEM && s->owns(HTREEITEM(lp))){
            auto i=s->index(HTREEITEM(lp));
            if(wp==TVGN_CHILD || wp==TVGN_NEXT){
                ++r.navigation;
                const auto& link=s->model->links[i];
                return LRESULT(wp==TVGN_CHILD?link.first:link.next);
            }
            if(wp==TVGN_PARENT){
                ++r.navigation;
                auto parent=s->model->rows[i].parent;
                return parent?LRESULT(s->key(parent-1)):0;
            }
        }else if(m==TVM_GETITEMW || (r.direct && m==TVM_SETITEMW && LPARAM(s->internal)!=lp)){
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            if(s->owns(item.hItem)){
                auto i=s->index(item.hItem);
                auto& link=s->model->links[i];
                if(r.direct && !s->slots[i].actual){
                    if(item.mask==(TVIF_IMAGE|TVIF_SELECTEDIMAGE)){
                        opening018::virtualIcons(s->slots[i],item,m==TVM_SETITEMW);
                        ++r.images;
                        return TRUE;
                    }
                    if(m==TVM_SETITEMW && item.mask==TVIF_TEXT && catalog::validText(item.pszText)){
                        // No native messages, state or height changes are handled here.
                        try{
                            if(s->writeVirtual(unsigned(i),item.pszText)){
                                ++r.texts;
                                return TRUE;
                            }
                        }catch(...){ /* let the normal tree path try */ }
                    }
                }
                if(r.direct && item.mask==TVIF_PARAM && !s->slots[i].actual &&
                   (m==TVM_SETITEMW || !link.known)){
                    const bool write=m==TVM_SETITEMW;
                    if(write)++r.writes;
                    else ++r.firstReads;
                    opening018::virtualParam(link,item.lParam,write);
                    return TRUE;
                }
                if(m==TVM_GETITEMW && item.mask==TVIF_PARAM && link.known){
                    ++r.params;item.lParam=link.param;return TRUE;
                }
                if(m==TVM_GETITEMW && item.mask==TVIF_TEXT && !s->slots[i].actual && item.cchTextMax>0 &&
                   catalog::validText(item.pszText)){
                    ++r.captions;
                    wcsncpy_s(item.pszText,item.cchTextMax,s->model->rows[i].text->c_str(),_TRUNCATE);
                    return TRUE;
                }
            }
        }
    }
    return CallWindowProcW(previous,h,m,wp,lp);
}
static void attach(HWND h,const std::shared_ptr<catalog::Scene15>& tree){
    if(current.h || !tree || !tree->module || !IsWindowUnicode(h) ||
       GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       !accel17::option(L"SC2_V18_READS"))return;
    auto previous=WNDPROC(SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(route)));
    if(previous){
        current={h,previous,tree};
        current.direct=accel17::option(L"SC2_V18_TREE_PARAMS");
    }
}
}
