#pragma once
// Only the primary, non-owner-data report in the Data dialog is eligible.
// No deferred writes. During redraw suppression, remember successful literal
// writes to subitems. Column zero can trigger LVN_ITEMCHANGING even on repeats.
namespace grid16 {
struct Grid {
    WNDPROC original=nullptr;
    struct Cell { unsigned long long generation=0; std::wstring text; };
    struct Page { Cell cells[128][6]; };
    std::unique_ptr<Page> pages[128];
    unsigned long long generation=1,version=0;
    bool cells=catalog::feature(L"SC2_V16_CELLS");
    bool initial=false;
    bool empty=false,rectValid=false,blocked=false;
    unsigned checked=0;
    unsigned skipped=0,states=0,rects=0;
    WPARAM row=0;
    RECT rect{};
    void invalidate(){
        ++generation;
        ++version;
        empty=rectValid=false;
    }
    void report(){
        if(skipped || states || rects){
            catalog::sessionMark(initial?"grid16-first":"grid16-repeat",int(skipped),states);
            catalog::sessionMark(initial?"grid16-first-rect":"grid16-rect",int(rects),checked);
            skipped=states=rects=checked=0;
        }
    }
    void endInitial(){
        report();
        initial=false;
        invalidate();
        for(auto& page:pages)page.reset();
    }
    Cell* slot(const LVITEMW& i){
        if(unsigned(i.iItem)>=16384 || i.iSubItem<=0 || i.iSubItem>6)return nullptr;
        auto& page=pages[i.iItem/128];
        if(!page)page=std::make_unique<Page>();
        return &page->cells[i.iItem%128][i.iSubItem-1];
    }
};
static constexpr wchar_t prop[]=L"SC2AcceleratorData16";
static thread_local HWND recent=nullptr;
static thread_local Grid* value=nullptr;
static LRESULT CALLBACK grid(HWND h,UINT m,WPARAM wp,LPARAM lp){
    auto* p=h==recent?value:reinterpret_cast<Grid*>(GetPropW(h,prop));
    if(!p)return DefWindowProcW(h,m,wp,lp);
    recent=h;value=p;
    auto original=p->original;
    auto pass=[=](){return CallWindowProcW(original,h,m,wp,lp);};
    if(m==WM_NCDESTROY){
        p->report();
        if(GetWindowLongPtrW(h,GWLP_WNDPROC)==LONG_PTR(grid))
            SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(original));
        RemovePropW(h,prop);
        recent=nullptr;value=nullptr;
        delete p;
        return pass();
    }
    if(p->initial && (m==WM_PAINT || m==WM_SETFOCUS || (m==WM_SHOWWINDOW && wp) ||
       (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))){
        p->endInitial();
    }
    if(m==WM_SETREDRAW){
        p->report();
        p->blocked=!wp;
        p->invalidate();
        if(wp && p->initial)p->endInitial();
        else if(wp && p->cells)for(auto& page:p->pages)page.reset();
        return pass();
    }
    if(!p->blocked)return pass();
    if(m==LVM_GETITEMSTATE && lp==LVIS_SELECTED){
        if(!p->empty){
            auto version=p->version;
            auto n=CallWindowProcW(original,h,LVM_GETSELECTEDCOUNT,0,0);
            if(recent!=h || value!=p || n || p->version!=version)return pass();
            p->empty=true;
        }
        ++p->states;
        return 0;
    }
    if(m==LVM_GETITEMRECT && lp){
        auto r=reinterpret_cast<RECT*>(lp);
        if(r->left==LVIR_BOUNDS){
            if(p->rectValid && p->row==wp){
                *r=p->rect;++p->rects;return TRUE;
            }
            auto version=p->version;
            auto result=pass();
            if(result && recent==h && value==p && p->version==version){
                p->rectValid=true;p->rect=*r;p->row=wp;
            }
            return result;
        }
    }
    if(m==LVM_SETITEMW && lp){
        const auto& item=*reinterpret_cast<const LVITEMW*>(lp);
        if(item.mask==LVIF_TEXT && catalog::validText(item.pszText)){
            p->empty=false;
            auto version=++p->version;
            if((!p->cells && !p->initial) || !item.iSubItem)return pass();
            Grid::Cell* cell=nullptr;
            try{
                cell=p->slot(item);
                if(cell){
                    auto n=wcsnlen_s(item.pszText,129);
                    if(n<=128 && cell->generation && cell->text==item.pszText){
                        if(cell->generation==p->generation){
                            ++p->skipped;
                            return TRUE;
                        }
                        // A structural message makes old positions advisory.
                        // Confirm the current native value before using a hint.
                        // The first fill never pays for a second control read.
                        // A hint from before a mutation simply misses.
                        if(n && p->cells && !p->initial){
                            LVITEMW query{};
                            wchar_t current[130]{};
                            query.iSubItem=item.iSubItem;
                            query.pszText=current;query.cchTextMax=130;
                            auto got=CallWindowProcW(original,h,LVM_GETITEMTEXTW,WPARAM(item.iItem),LPARAM(&query));
                            if(recent!=h || value!=p)return pass();
                            if(version!=p->version)return pass();
                            ++p->checked;
                            if(got==LRESULT(n) && !wmemcmp(current,item.pszText,n)){
                                cell->generation=p->generation;
                                ++p->skipped;
                                return TRUE;
                            }
                        }
                    }
                    cell->generation=0;
                    if(n<=128)cell->text.assign(item.pszText,n);
                    else cell=nullptr;
                }
            }catch(const std::bad_alloc&){p->invalidate();cell=nullptr;}
            auto r=pass();
            if(r && cell && recent==h && value==p && version==p->version)
                cell->generation=p->generation;
            return r;
        }
    }
    if(m!=WM_GETFONT && m!=LVM_GETITEMCOUNT && m!=LVM_GETSELECTEDCOUNT && m!=LVM_GETITEMW &&
       m!=LVM_GETITEMRECT && m!=LVM_GETCOLUMNW && m!=LVM_GETCOLUMNWIDTH &&
       m!=LVM_GETITEMTEXTW && m!=LVM_GETHEADER && m!=LVM_GETTOPINDEX){
        p->invalidate();
    }
    return pass();
}
static bool attach(HWND h,bool initial=false){
    if(GetPropW(h,prop))return false;
    auto style=GetWindowLongW(h,GWL_STYLE);
    if((style&LVS_TYPEMASK)!=LVS_REPORT ||
       (style&(LVS_OWNERDATA|LVS_SORTASCENDING|LVS_SORTDESCENDING)))return false;
    auto* p=new(std::nothrow) Grid;
    if(!p)return false;
    p->initial=initial;
    if(!SetPropW(h,prop,p)){delete p;return false;}
    p->original=WNDPROC(SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(grid)));
    if(!p->original){RemovePropW(h,prop);delete p;return false;}
    return true;
}
}
