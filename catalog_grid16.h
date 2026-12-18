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
#ifdef SC2_V17
    static bool enabled(const wchar_t* name){
        wchar_t value[2]{};
        return GetEnvironmentVariableW(name,value,2)==1 && *value==L'1';
    }
    bool geometry=enabled(L"SC2_V17_DATA_VISIBLE"),audit=enabled(L"SC2_V17_DATA_AUDIT");
    struct Bounds { unsigned long long epoch{}; WPARAM index{}; RECT area{}; };
    struct Width { unsigned long long epoch{}; LRESULT pixels{}; };
    Bounds outside[64]{};
    Width widths[32]{};
    RECT viewport{};
    unsigned repeated=0,widthHits=0,mismatches=0;
#ifdef SC2_GRID_AUDIT17
    struct Timer {
        unsigned count=0;
        LONGLONG ticks=0;
        static LONGLONG now(){
            LARGE_INTEGER value{};QueryPerformanceCounter(&value);return value.QuadPart;
        }
        void finish(LONGLONG start){
            ticks+=now()-start;
            ++count;
        }
        void report(const char* label){
            if(!count)return;
            LARGE_INTEGER frequency{};QueryPerformanceFrequency(&frequency);
            if(frequency.QuadPart)catalog::sessionMark(label,int(count),size_t(double(ticks)*1000000.0/double(frequency.QuadPart)));
            count=0;ticks=0;
        }
    };
    Timer confirm,repeatWrite,primaryWrite;
#endif
#endif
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
#ifdef SC2_V17
#ifdef SC2_GRID_AUDIT17
        if(audit){
            confirm.report("grid17-confirm-us");
            repeatWrite.report("grid17-repeat-us");
            primaryWrite.report("grid17-primary-us");
        }
#endif
        if(repeated || widthHits || mismatches){
            catalog::sessionMark("visible17-hits",int(widthHits),repeated);
            if(mismatches)catalog::sessionMark("visible17-mismatch",int(mismatches),0);
            repeated=widthHits=mismatches=0;
        }
#endif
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
#ifdef SC2_V17
        if(!wp && p->geometry && !GetClientRect(h,&p->viewport))p->geometry=false;
#endif
        p->invalidate();
        if(wp && p->initial)p->endInitial();
        else if(wp && p->cells)for(auto& page:p->pages)page.reset();
        return pass();
    }
    if(!p->blocked)return pass();
#ifdef SC2_V17
    // Native values only, valid within the current suppressed layout epoch.
    // Header notifications and all structural/scroll messages invalidate it.
    if(p->geometry && m==LVM_GETCOLUMNWIDTH && wp<32 && !lp){
        auto& width=p->widths[wp];
        auto epoch=p->generation;
        auto hit=width.epoch==epoch;
        if(hit && !p->audit){++p->widthHits;return width.pixels;}
        auto native=pass();
        if(recent==h && value==p && epoch==p->generation){
            if(hit){
                ++p->widthHits;
                if(native!=width.pixels){++p->mismatches;p->geometry=false;}
            }
            if(native>0)width={epoch,native};
        }
        return native;
    }
#endif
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
#ifdef SC2_V17
            auto& past=p->outside[wp%64];
            bool known=p->geometry && past.epoch==p->generation && past.index==wp;
            if(known && !p->audit){
                *r=past.area;++p->repeated;return TRUE;
            }
            if(!known)
#endif
            if(p->rectValid && p->row==wp){
                *r=p->rect;++p->rects;return TRUE;
            }
            auto version=p->version;
            auto result=pass();
            if(result && recent==h && value==p && p->version==version){
#ifdef SC2_V17
                if(known){
                    ++p->repeated;
                    if(!EqualRect(&past.area,r)){++p->mismatches;p->geometry=false;}
                }
                if(p->geometry && (r->bottom<=p->viewport.top || r->top>=p->viewport.bottom))
                    past={p->generation,wp,*r};
#endif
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
#ifdef SC2_GRID_AUDIT17
            if(!item.iSubItem && p->audit){
                auto stamp=Grid::Timer::now();
                auto result=pass();
                if(recent==h && value==p)p->primaryWrite.finish(stamp);
                return result;
            }
#endif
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
#ifdef SC2_GRID_AUDIT17
                            auto stamp=p->audit?Grid::Timer::now():0;
#endif
                            auto got=CallWindowProcW(original,h,LVM_GETITEMTEXTW,WPARAM(item.iItem),LPARAM(&query));
                            if(recent!=h || value!=p)return pass();
                            if(version!=p->version)return pass();
#ifdef SC2_GRID_AUDIT17
                            if(p->audit)p->confirm.finish(stamp);
#endif
                            ++p->checked;
                            if(got==LRESULT(n) && !wmemcmp(current,item.pszText,n)){
                                cell->generation=p->generation;
#ifdef SC2_GRID_AUDIT17
                                // In the diagnostic arm still execute the write.
                                // Pair each read with the very same native cell.
                                if(p->audit){
                                    stamp=Grid::Timer::now();
                                    auto result=pass();
                                    if(recent==h && value==p){
                                        p->repeatWrite.finish(stamp);
                                        if(!result)p->invalidate();
                                    }
                                    return result;
                                }
#endif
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
