#pragma once
// Learn navigation from the control after insertion. A host may insert after
// arbitrary native handles. Do not infer the order or change its insertion.
namespace links16 {
constexpr UINT_PTR token=0x1617;
struct Entry {
    HTREEITEM item{};
    HTREEITEM next{},child{},parent{};
    unsigned generation{},known{};
};
struct Pass {
    unsigned generation=1,requests=0,hits=0,misses=0;
    bool stopped=false,busy=false,destroyed=false;
    static constexpr unsigned bits=15,size=1u<<bits;
    std::unique_ptr<Entry[]> slots;
    static unsigned index(HTREEITEM item) noexcept {
        auto n=static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(item));
        return unsigned((n*0x9E3779B97F4A7C15ull)>>(64-bits));
    }
#ifdef SC2_V17
    unsigned recovered=0,evicted=0;
    Entry& locate(HTREEITEM item) noexcept {
        const auto start=index(item);
        // All slots start empty and are never erased in this generation.
        // Overwrite the home slot only after four occupied probes.
        for(unsigned n=0;n<4;++n){
            auto& e=slots[(start+n)&(size-1)];
            if(e.generation!=generation)return e;
            if(e.item==item){if(n)++recovered;return e;}
        }
        ++evicted;
        return slots[start];
    }
#endif
    void changed() noexcept {
        if(++generation==0)stopped=true;
        requests=0;
    }
    static bool end(UINT m,WPARAM wp) noexcept {
        return m==WM_PAINT || m==WM_SHOWWINDOW || m==WM_NCDESTROY ||
            m==TVM_EDITLABELA || m==TVM_EDITLABELW || m==TVM_DELETEITEM ||
            m==TVM_SORTCHILDREN || m==TVM_SORTCHILDRENCB ||
            (m==TVM_EXPAND && (wp&TVE_COLLAPSERESET)) ||
            (m==TVM_GETCOUNT && InSendMessage()) ||
            (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST);
    }
};
static LRESULT CALLBACK observe(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR tag,DWORD_PTR context){
    auto p=reinterpret_cast<Pass*>(context);
    if(m==WM_NCDESTROY)p->destroyed=true;
    if(Pass::end(m,wp))p->stopped=true;
    const bool insert=m==TVM_INSERTITEMW || m==TVM_INSERTITEMA;
    if(insert)p->changed();
    // Only the outermost call may release state. A nested destruction,
    // reordering or insertion must prevent publication of the pending read.
    if(p->busy)return DefSubclassProc(h,m,wp,lp);
    if(p->stopped){
        if(RemoveWindowSubclass(h,observe,tag)){
            catalog::sessionMark("links16-reads",int(p->hits),p->misses);
#ifdef SC2_V17
            catalog::sessionMark("links17-probes",int(p->recovered),p->evicted);
#endif
            delete p;
        }
        return DefSubclassProc(h,m,wp,lp);
    }
    if(insert){
        p->busy=true;
        auto r=DefSubclassProc(h,m,wp,lp);
        p->busy=false;
        if(p->destroyed)delete p;
        return r;
    }
    if(m!=TVM_GETNEXTITEM || !lp ||
       (wp!=TVGN_CHILD && wp!=TVGN_NEXT && wp!=TVGN_PARENT) || InSendMessage())
        return DefSubclassProc(h,m,wp,lp);
    if(!p->slots){
        if(++p->requests<128)return DefSubclassProc(h,m,wp,lp);
        p->slots.reset(new(std::nothrow) Entry[Pass::size]);
        if(!p->slots){p->stopped=true;return DefSubclassProc(h,m,wp,lp);}
    }
    auto item=HTREEITEM(lp);
#ifdef SC2_V17
    Entry& e=p->locate(item);
#else
    Entry& e=p->slots[Pass::index(item)];
#endif
    if(e.item!=item || e.generation!=p->generation){
        e.item=item;e.generation=p->generation;e.known=0;
    }
    unsigned bit=1u<<wp;
    auto& answer=wp==TVGN_NEXT?e.next:wp==TVGN_CHILD?e.child:e.parent;
    if(e.known&bit){++p->hits;return LRESULT(answer);}
    ++p->misses;
    p->busy=true;
    auto r=DefSubclassProc(h,m,wp,lp);
    p->busy=false;
    if(!p->stopped && p->generation==e.generation){
        answer=HTREEITEM(r);
        e.known|=bit;
    }else if(p->destroyed)delete p;
    return r;
}
static bool attach(HWND h){
    DWORD_PTR context=0;
    if(!h || GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       !IsWindowUnicode(h) || GetWindowSubclass(h,observe,token,&context) ||
       GetPropW(h,opening16::prop) || TreeView_GetCount(h))return false;
    auto p=std::unique_ptr<Pass>(new(std::nothrow) Pass);
    if(!p || !SetWindowSubclass(h,observe,token,reinterpret_cast<DWORD_PTR>(p.get())))return false;
    p.release();
    return true;
}
}
