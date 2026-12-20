#pragma once
// Only the primary, non-owner-data report in the Data dialog is eligible.
// No deferred writes. During redraw suppression, remember successful literal
// writes to subitems. Column zero can trigger LVN_ITEMCHANGING even on repeats.
#ifdef SC2_V18
#include "grid_meter018.h"
#include "band_recycle018.h"
#include "row_bounds018.h"
#endif
#ifdef SC2_V22
#include "report022.h"
#endif
namespace grid16 {
#ifdef SC2_GRID_AUDIT17
// Observe the parent path without changing its result. Only the private lab
// arm below can replace an already confirmed duplicate.
struct PrimaryProbe {
    HWND table;
    int row;
    unsigned changing=0,changed=0,other=0;
    LPARAM expected=0;
    unsigned different=0,order=0,reentrant=0;
    LONGLONG parentTicks=0,nestedTicks=0;
    UINT nested=0,ownerNested=0;
    bool owner=false;
};
inline thread_local PrimaryProbe* running=nullptr;
static LRESULT CALLBACK observePrimary(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR){
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,observePrimary,key);
    if(m==WM_NOTIFY && lp && running){
        const auto& hdr=*reinterpret_cast<const NMHDR*>(lp);
        if(hdr.hwndFrom==running->table){
            if((hdr.code==LVN_ITEMCHANGING || hdr.code==LVN_ITEMCHANGED) &&
               reinterpret_cast<const NMLISTVIEW*>(lp)->iItem==running->row){
                auto* trace=running;
                auto& n=*reinterpret_cast<const NMLISTVIEW*>(lp);
                unsigned diff=0;
                if(n.iSubItem!=0)diff|=1;
                if(n.uChanged!=LVIF_TEXT)diff|=2;
                if(n.uOldState || n.uNewState)diff|=4;
                if(n.ptAction.x || n.ptAction.y)diff|=8;
                if(n.lParam!=trace->expected)diff|=16;
                if(hdr.idFrom!=1025 || wp!=1025)diff|=32;
                if((hdr.code==LVN_ITEMCHANGING)!=(trace->order++==0))diff|=64;
                if(hdr.code==LVN_ITEMCHANGING)++trace->changing;else ++trace->changed;
                LARGE_INTEGER start{},end{};QueryPerformanceCounter(&start);
                trace->owner=true;
                auto result=DefSubclassProc(h,m,wp,lp);
                trace->owner=false;
                QueryPerformanceCounter(&end);trace->parentTicks+=end.QuadPart-start.QuadPart;
                if(result)diff|=128;
                trace->different|=diff;
                return result;
            }else ++running->other;
        }
    }
    return DefSubclassProc(h,m,wp,lp);
}
#endif
struct Grid {
#ifdef SC2_V22
    std::shared_ptr<opening022::Report> report22;
#endif
#ifdef SC2_V19
    opening019::ReportCount19 count19;
    std::unique_ptr<opening019::TextMetrics19> metrics19;
    std::unique_ptr<opening019::LiteralCheck19> literals19;
#endif
    WNDPROC original=nullptr;
#ifdef SC2_V18
    using Cell=opening018::RowCell;
    using Page=opening018::RowBand;
#else
    struct Cell {
        unsigned long long generation=0;
        std::wstring text;
        bool matches(std::wstring_view key)const{return key==text;}
    };
    struct Page { Cell cells[128][6]; };
#endif
#ifdef SC2_V18
    opening018::BandRecycle::Pages pages{};
    std::unique_ptr<opening018::BandRecycle> recycler;
    std::unique_ptr<opening018::FirstBands> fresh;
    void finishBands(){
        if(!fresh)return;
        if(fresh->offered())catalog::sessionMark("data18-stage",int(fresh->taken()),fresh->offered());
        fresh->reset();
    }
    std::unique_ptr<opening018::RowBounds> bounds;
    unsigned boundsHits=0,boundsChecks=0;
#else
    std::unique_ptr<Page> pages[128];
#endif
    unsigned long long generation=1,version=0;
    bool cells=catalog::feature(L"SC2_V16_CELLS");
#ifdef SC2_V17
    static bool enabled(const wchar_t* name){
        wchar_t value[2]{};
        return GetEnvironmentVariableW(name,value,2)==1 && *value==L'1';
    }
#ifdef SC2_V18
    opening018::Phase phase;
    std::shared_ptr<GridMeter> meter;
    opening018::Display display;
    bool capture=enabled(L"SC2_V18_SNAPSHOT");
    bool reuseDisplay=capture && enabled(L"SC2_V18_DATA_REUSE");
    #ifdef SC2_GRID_BENCH18
    // Seen bits are hints only. Never reuse a value without checking the current
    // literal in the control. No row pointers or text survive the operation.
    struct LiteralHints {
        unsigned char seen[16384]{};
        unsigned probes=0,hits=0;
    };
    std::unique_ptr<LiteralHints> hints;
    #endif
    struct FillLabels {
        opening018::Captions bank;
        opening018::CaptionPages pages;
        accel17::Pool* pool=nullptr;
        unsigned reads=0;
#ifdef SC2_V19
        std::unique_ptr<opening019::FillLabels19> fast;
#endif
        FillLabels(){
            bank.streaming();
#ifdef SC2_V19
            if(Grid::enabled(L"SC2_V19_DATA_FLOW"))
                fast.reset(new(std::nothrow) opening019::FillLabels19);
            if(fast)bank.earlyPages();
#endif
        }
        void begin(){
            pages.reset();reads=0;
            pool=accel17::available();
            if(pool)accel17::samplePressure(*pool);
        }
        opening018::Captions::Label get(std::wstring_view text,[[maybe_unused]] unsigned channel){
            // Tiny fills and repeated captions should not start a pool.
            if(!(reads++%64) && !pool && bank.staged()>=256){
                pool=accel17::requestRuntime();
                if(pool)accel17::samplePressure(*pool);
            }
#ifdef SC2_V19
            if(fast){
                if(auto hit=fast->intern(bank,pool,channel,text))return hit;
                return pages.make(text);
            }
#endif
            if(auto found=bank.find(text))return found;
            auto next=pages.make(text);
            bank.add(pool,next);
            return next;
        }
        void finish(){
            if(reads){
#ifdef SC2_V21
                bank.report21(0,catalog::sessionMark);
#endif
                catalog::sessionMark("data18-pool",int(bank.hits-bank.nearby-bank.carried),bank.submitted);
                if(bank.carried)catalog::sessionMark("data18-carried",int(bank.carried),reads);
                catalog::sessionMark("data18-nearby",int(bank.nearby),reads);
                catalog::sessionMark("data18-queued",int(bank.queued()),bank.staged());
                if(pool)catalog::sessionMark("data18-lanes",int(bank.peak()),pool->metrics().lanes);
            }
#ifdef SC2_V19
            if(fast){
                if(reads)catalog::sessionMark("data19-labels",int(fast->reused),fast->stored);
                fast->reset();
            }
#endif
            bank.closeFill();pages.reset();reads=0;
        }
    };
    std::unique_ptr<FillLabels> labels;
    void startFontPass(){
        categoryFill=opening=true;
        phase.begin(nullptr,4);
        fontHits=queries=changes=writes=0;
        font=0;++fontEpoch;
    }
    bool opening=false;
    bool fillEnabled=enabled(L"SC2_V18_DATA_FILL"),categoryFill=false;
    LRESULT font=0;
    unsigned fontHits=0,queries=0,writes=0,changes=0;
    unsigned fontEpoch=0;
    void finishOpening(){
        if(!opening)return;
        opening=false;font=0;++fontEpoch;
        if(categoryFill){
            phase.end(catalog::sessionMark);
            if(queries)catalog::sessionMark("data18-category-font",int(fontHits),queries);
            categoryFill=false;
            return;
        }
        phase.end(catalog::sessionMark);
        catalog::sessionMark("data18-font",int(fontHits),queries);
        catalog::sessionMark("data18-fill",int(writes),changes);
    }
#endif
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
    Timer confirm,repeatWrite,primaryWrite,duplicatePrimary;
    unsigned exactChanging=0,exactChanged=0,unexpected=0,other=0,requests=0;
    bool observing=false;
    Timer parentCalls,nestedCalls;
    UINT nestedCode=0,ownerNested=0;
    bool trial=enabled(L"SC2_V17_PRIMARY_TRIAL");
    unsigned qualified=0,reusedPrimary=0;
    Timer reuseTime,controlTime,probeTime;
    unsigned diff=0,reentry=0;
#endif
#endif
    bool initial=false;
    bool empty=false,rectValid=false,blocked=false;
    unsigned checked=0;
    unsigned skipped=0,states=0,rects=0;
    WPARAM row=0;
    RECT rect{};
    void invalidate(){
#ifdef SC2_V19
        count19.invalidate();
#endif
        ++generation;
        ++version;
        empty=rectValid=false;
    }
    void report(){
#ifdef SC2_V19
        if(count19.checks || count19.served){
            catalog::sessionMark("data19-count",int(count19.served),count19.checks);
            count19.served=count19.checks=0;
        }
#endif
#ifdef SC2_V18
        if(boundsHits || boundsChecks){
            catalog::sessionMark("data18-ranges",int(boundsHits),boundsChecks);
            boundsHits=boundsChecks=0;
        }
#endif
#ifdef SC2_GRID_BENCH18
        if(hints && hints->probes){
            catalog::sessionMark("grid18-literals",int(hints->hits),hints->probes);
            hints->probes=hints->hits=0;
        }
#endif
#ifdef SC2_V17
#ifdef SC2_GRID_AUDIT17
        if(audit){
            confirm.report("grid17-confirm-us");
            repeatWrite.report("grid17-repeat-us");
            if(primaryWrite.count){
                catalog::sessionMark("grid17-observed",int(observing),requests);
                catalog::sessionMark("grid17-notices",int(exactChanging),exactChanged);
                catalog::sessionMark("grid17-notice-other",int(unexpected),other);
                catalog::sessionMark("grid17-shape",int(diff),reentry);
                parentCalls.report("grid17-parent-us");
                catalog::sessionMark("grid17-nested",int(nestedCode),ownerNested);
                nestedCalls.report("grid17-nested-us");
                if(trial || reusedPrimary){
                    catalog::sessionMark("grid17-primary-trial",int(reusedPrimary),qualified);
                    reuseTime.report("grid17-reused-us");
                    controlTime.report("grid17-control-us");
                    probeTime.report("grid17-probe-us");
                }
                qualified=reusedPrimary=0;
                nestedCode=ownerNested=0;
                diff=reentry=0;
                exactChanging=exactChanged=unexpected=other=requests=0;
            }
            duplicatePrimary.report("grid17-equal-primary-us");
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
    void releasePages(){
#ifdef SC2_V18
        if(recycler){
            auto reused=recycler->recycled;
            recycler->recycled=0;
            auto queued=recycler->retire(pages,accel17::available());
            if(queued || reused)catalog::sessionMark("data18-bands",int(queued),reused);
            if(queued)return;
        }
#endif
        for(auto& page:pages)page.reset();
    }
    void endInitial(){
        report();
        initial=false;
        invalidate();
        releasePages();
    }
    Cell* slot(const LVITEMW& i,bool create=true){
        if(unsigned(i.iItem)>=16384 || i.iSubItem<=0 || i.iSubItem>6)return nullptr;
        auto& page=pages[i.iItem/128];
        if(!page && !create)return nullptr;
#ifdef SC2_V18
        if(fresh && create && fresh->observe(unsigned(i.iSubItem)))
            fresh->start(accel17::available());
        if(!page && recycler){
            if(i.iItem>=384 && !accel17::available())accel17::requestRuntime();
            page=recycler->take();
        }
        if(!page && fresh)page=fresh->take(unsigned(i.iSubItem));
#endif
        if(!page)page=std::make_unique<Page>();
#ifdef SC2_V18
        return page->slot(i.iItem%128,i.iSubItem,create);
#else
        return &page->cells[i.iItem%128][i.iSubItem-1];
#endif
    }
};
static constexpr wchar_t prop[]=L"SC2AcceleratorData16";
static thread_local HWND recent=nullptr;
static thread_local Grid* value=nullptr;
#ifdef SC2_GRID_AUDIT17
// Isolated lab only. No replacement in the distribution DLL. Preserve the
// veto, both notices and the name-change event for a confirmed unchanged
// literal. Do not model undocumented internal messages of the control.
static LRESULT repeatLiteral(HWND h,HWND parent,Grid* p,int row,LPARAM param){
    NMLISTVIEW n{};
    n.hdr={h,1025,LVN_ITEMCHANGING};
    n.iItem=row;n.uChanged=LVIF_TEXT;n.lParam=param;
    auto version=p->version;
    auto veto=SendMessageW(parent,WM_NOTIFY,1025,LPARAM(&n));
    if(recent!=h || value!=p)return FALSE;
    if(veto || p->version!=version || GetParent(h)!=parent){
        p->trial=false;
        return FALSE;
    }
    n={};n.hdr={h,1025,LVN_ITEMCHANGED};
    n.iItem=row;n.uChanged=LVIF_TEXT;n.lParam=param;
    SendMessageW(parent,WM_NOTIFY,1025,LPARAM(&n));
    if(recent==h && value==p){
        if(p->version!=version)p->trial=false;
        NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,h,OBJID_CLIENT,row+1);
    }
    return TRUE;
}
#endif
static LRESULT CALLBACK grid(HWND h,UINT m,WPARAM wp,LPARAM lp){
#ifdef SC2_GRID_AUDIT17
    auto* nested=(running && running->table==h)?running:nullptr;
    struct NestedTimer {
        PrimaryProbe* trace;
        LONGLONG start;
        ~NestedTimer(){if(trace)trace->nestedTicks+=Grid::Timer::now()-start;}
    } timer{nested,nested?Grid::Timer::now():0};
    if(nested){
        if(!nested->reentrant)nested->nested=m;
        else if(nested->nested!=m)nested->nested=UINT_MAX;
        ++nested->reentrant;
        if(nested->owner)++nested->ownerNested;
    }
#endif
    auto* p=h==recent?value:reinterpret_cast<Grid*>(GetPropW(h,prop));
    if(!p)return DefWindowProcW(h,m,wp,lp);
    recent=h;value=p;
    auto original=p->original;
    auto direct=[=](){return CallWindowProcW(original,h,m,wp,lp);};
    auto pass=[=]()->LRESULT{
#ifdef SC2_V18
        // A parent notification may destroy the Grid synchronously.
        if(m!=WM_NCDESTROY && recent==h && value==p && p->meter && p->blocked){
            auto lifetime=p->meter;
            return lifetime->forward(m,lp,direct);
        }
#endif
        return direct();
    };
    if(m==WM_NCDESTROY){
#ifdef SC2_V22
        if(p->report22){p->report22->closed=true;p->report22->selection.close();p->report22->stop();}
#endif
        p->report();
        if(GetWindowLongPtrW(h,GWLP_WNDPROC)==LONG_PTR(grid))
            SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(original));
        RemovePropW(h,prop);
        recent=nullptr;value=nullptr;
        delete p;
        return pass();
    }
#ifdef SC2_V19
    // Reentrant messages still take the original route. In particular an
    // insertion can ask for the old count before the control commits it.
    static thread_local unsigned nesting=0;
    struct Depth {
        unsigned& level;
        explicit Depth(unsigned& v):level(v){++level;}
        ~Depth(){--level;}
    } depth(nesting);
#ifdef SC2_V22
    if(p->report22 && !p->report22->disabled &&
       p->report22->selection.observe(m,wp,lp,p->blocked,nesting!=1)){
        auto session=p->report22;
        auto native=[&]()->LRESULT{return session->closed?0:pass();};
        return session->selection.read(h,original,wp,native);
    }
    if(p->report22 && p->report22->observe(h,m,wp,lp,p->blocked,nesting!=1)){
        auto session=p->report22;
        bool sent=false;
        LRESULT reply=0;
        auto native=[&]()->LRESULT{
            if(!sent && !session->closed){
                sent=true;
                reply=pass();
            }
            return reply;
        };
        try{
            if(m==LVM_SETITEMW){
                ++p->version;p->empty=false;
                return session->write(*reinterpret_cast<const LVITEMW*>(lp),h,original,native);
            }
            if(m==WM_GETFONT)return session->getFont(native);
            return session->get(*reinterpret_cast<LVITEMW*>(lp),native);
        }catch(...){
            session->disable(false);
            return native();
        }
    }
#endif
    if(p->blocked && m==LVM_GETITEMCOUNT && !wp && !lp && nesting==1 &&
       ((p->labels && p->labels->fast)
#ifdef SC2_V23
        || (p->report22 && p->report22->grid23 && !p->report22->disabled)
#endif
       ) && !p->audit && !p->meter && !InSendMessage()){
        auto& counts=p->count19;
        auto hit=counts.lookup();
        if(hit>=0)return hit;
        const auto before=counts.epoch;
        const auto actual=pass();
        if(recent==h && value==p && !p->count19.observe(before,actual))
            catalog::sessionMark("data19-count-mismatch",0);
        return actual;
    }
    // Run before the early font handler, which forwards WM_SETFONT directly.
    if(p->metrics19){
        auto& measurements=*p->metrics19;
        if(m==WM_SETREDRAW || m==WM_CREATE || m==WM_SETFONT || m==WM_THEMECHANGED || m==WM_SETTINGCHANGE ||
           m==WM_STYLECHANGED || m==WM_DPICHANGED || m==WM_DPICHANGED_BEFOREPARENT ||
           m==WM_DPICHANGED_AFTERPARENT || m==WM_FONTCHANGE || m==WM_SYSCOLORCHANGE ||
           m==LVM_SETEXTENDEDLISTVIEWSTYLE || m==WM_DISPLAYCHANGE || m==LVM_SETVIEW){
            measurements.invalidate(m==WM_SETREDRAW && !wp);
            if(m==WM_SETREDRAW && wp && measurements.requests){
                catalog::sessionMark(measurements.use?"width19-hits":"width19-shadow",int(measurements.hits),measurements.requests);
                if(measurements.use)catalog::sessionMark("width19-served",int(measurements.served),measurements.requests);
                measurements.hits=measurements.requests=measurements.served=0;
            }
        }
        if(p->blocked && m==LVM_GETSTRINGWIDTHW && !wp && lp){
            auto text=reinterpret_cast<LPCWSTR>(lp);
            if(!catalog::validText(text))return pass();
            const auto length=wcsnlen_s(text,257);
            if(!length || length>256)return pass();
            auto epoch=measurements.generation();
            auto expected=measurements.lookup({text,length});
            if(measurements.reusable(expected) && p->geometry && !p->audit && !p->meter){
                ++measurements.served;return expected;
            }
            // Take ownership on a miss only. Native callbacks can invalidate
            // the source, change the font or even destroy the grid.
            wchar_t copy[256];
            if(!expected)std::copy_n(text,length,copy);
            auto actual=pass();
            if(recent==h && value==p && p->metrics19 && epoch==p->metrics19->generation()){
                if(expected && actual!=expected){
                    catalog::sessionMark("width19-mismatch",expected,size_t(actual));
                    p->metrics19.reset();
                }else if(expected)p->metrics19->confirm();
                else if(actual>0 && actual<=INT32_MAX){
                    try{p->metrics19->remember({copy,length},int(actual),epoch);}catch(...){p->metrics19.reset();}
                }
            }
            return actual;
        }
    }
#endif
#ifdef SC2_V18
    if(p->capture && !p->blocked && (m==WM_PAINT || m==LVM_GETITEMCOUNT || m==WM_SETFOCUS) &&
       p->display.ready()){
        if(auto rows=p->display.prepared())catalog::sessionMark("display18-ready",int(rows));
    }
    if((p->labels || p->reuseDisplay || p->recycler || p->fresh) && (m==WM_PAINT || m==WM_SETFOCUS || m==WM_SHOWWINDOW || m==WM_DESTROY ||
       (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))){
        if(p->labels)p->labels->bank.discardPrevious();
        if(p->reuseDisplay)p->display.boundary();
        if(p->recycler)p->recycler->boundary();
        p->finishBands();
    }
    // A paint can end the initial query burst before any items arrive.
    // Only resume on a new native write while redraw remains suppressed.
    if(p->labels && p->fillEnabled && !p->opening && p->blocked && m==LVM_SETITEMW && lp)
        p->startFontPass();
    if(p->opening){
        if(m==WM_GETFONT && !wp && !lp){
            ++p->queries;
            if(p->font){++p->fontHits;return p->font;}
            auto epoch=p->fontEpoch;
            auto actual=pass();
            if(recent==h && value==p && p->opening && epoch==p->fontEpoch)p->font=actual;
            return actual;
        }
        if(m==WM_SETFONT || m==WM_THEMECHANGED || m==WM_SETTINGCHANGE || m==WM_STYLECHANGED ||
           m==WM_DPICHANGED || m==WM_DPICHANGED_BEFOREPARENT || m==WM_DPICHANGED_AFTERPARENT ||
           m==WM_FONTCHANGE || m==WM_CREATE){
            p->font=0;++p->changes;++p->fontEpoch;
            auto result=pass();
            if(recent==h && value==p){p->font=0;++p->fontEpoch;}
            return result;
        }
        if(m==LVM_SETITEMW || m==LVM_INSERTITEMW)++p->writes;
        if(m==WM_DESTROY || m==WM_PAINT || m==WM_SETFOCUS ||
           (m==LVM_GETITEMCOUNT && InSendMessage()) || (m>=WM_KEYFIRST && m<=WM_KEYLAST) ||
           (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))p->finishOpening();
    }
#endif
#ifdef SC2_V19
    if(p->literals19){
        try{
            auto& trace=*p->literals19;
            if(m==WM_SETREDRAW && !wp)trace.begin();
            else if(m==WM_SETREDRAW && wp){
                if(trace.matched || trace.different || trace.queued){
                    catalog::sessionMark("literal19-check",int(trace.matched),trace.different);
                    catalog::sessionMark("literal19-ready",int(trace.queued),trace.late);
                    catalog::sessionMark("literal19-verified",int(trace.verified));
                }
                trace.end();
            }else if(p->blocked && m==LVM_SETITEMW && lp){
                auto& item=*reinterpret_cast<const LVITEMW*>(lp);
                if(!item.iSubItem && item.mask==LVIF_TEXT && catalog::validText(item.pszText))
                    trace.observe(item.iItem,item.pszText,accel17::available());
            }else if(m==LVM_DELETEITEM || m==LVM_DELETEALLITEMS || m==LVM_SORTITEMS ||
                     m==LVM_SORTITEMSEX || m==WM_SETTINGCHANGE)trace.end();
        }catch(...){p->literals19.reset();catalog::sessionMark("literal19-fallback",0);}
    }

#endif
    if(p->initial && (m==WM_PAINT || m==WM_SETFOCUS || (m==WM_SHOWWINDOW && wp) ||
       (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))){
        p->endInitial();
    }
    if(m==WM_SETREDRAW){
        p->report();
#ifdef SC2_V18
        p->finishBands();
        if(p->fillEnabled){
            if(wp && p->categoryFill)p->finishOpening();
            if(!wp && !p->opening)p->startFontPass();
        }
        if(p->labels){
            if(p->blocked)p->labels->finish();
            if(!wp)p->labels->begin();
        }
        if(p->meter){
            p->meter->end(catalog::sessionMark);
            if(!wp)p->meter->begin();
        }
        if(p->capture){
            if(!wp)p->display.begin(p->reuseDisplay);
            else if(p->blocked){
                auto pool=p->display.eligible()?accel17::available():nullptr;
                if(p->display.eligible() && !pool)catalog::sessionMark("display18-cold",0);
                if(pool)accel17::samplePressure(*pool);
                auto queued=p->display.finish(pool);
                if(p->display.usedRows || p->display.usedTables)
                    catalog::sessionMark("display18-capacity",int(p->display.usedRows),p->display.usedTables);
                if(p->display.reused)
                    catalog::sessionMark("display18-reused",int(p->display.retained),p->display.indexed);
                else if(queued && p->display.retained)
                    catalog::sessionMark("display18-partial",int(p->display.retained));
                if(queued)catalog::sessionMark("display18-queued",int(queued),p->display.repeats);
            }
        }
#endif
        p->blocked=!wp;
#ifdef SC2_V17
        if(!wp && p->geometry && !GetClientRect(h,&p->viewport))p->geometry=false;
#endif
        p->invalidate();
        if(wp && p->initial)p->endInitial();
        else if(wp && p->cells)p->releasePages();
        return pass();
    }
#ifdef SC2_GRID_BENCH18
    if(p->hints && (m==LVM_DELETEALLITEMS || m==LVM_DELETECOLUMN || m==LVM_SORTITEMS ||
                    m==LVM_SORTITEMSEX || m==LVM_INSERTCOLUMNW || m==LVM_INSERTCOLUMNA))
        memset(p->hints->seen,0,sizeof(p->hints->seen));
#endif
    if(!p->blocked)return pass();
#ifdef SC2_V18
    if(p->fresh && m==LVM_SETITEMCOUNT && !lp && wp>=1024 && wp<=50000){
        p->fresh->announce(wp);
        accel17::requestRuntime();
    }
    if(p->capture && m==LVM_SETITEMCOUNT && !lp){
        p->display.announce(wp);
        if(p->display.needsPool())p->display.stage(accel17::requestRuntime());
    }
    // A cold pool can become ready while native rows are being inserted.
    if(p->capture && m==LVM_INSERTITEMW && p->display.needsPool())
        p->display.stage(accel17::available());
#endif
#ifdef SC2_GRID_AUDIT17
    if(p->audit && lp && (m==LVM_GETITEMTEXTW || m==LVM_GETITEMW) &&
       !reinterpret_cast<const LVITEMW*>(lp)->iSubItem)++p->requests;
#endif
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
#ifdef SC2_V18
            // Only count incremental hits after the two existing fast paths.
            // Metrics trials still execute the original control call.
            RECT saved{};
            const bool hit=p->bounds && p->geometry && !known &&
                p->bounds->find(p->generation,wp,saved);
            if(hit && !p->audit && !p->meter){
                *r=saved;++p->boundsHits;
                return TRUE;
            }
#endif
            auto version=p->version;
            auto result=pass();
#ifdef SC2_V18
            if(hit && recent==h && value==p && p->version==version){
                ++p->boundsChecks;
                if(!result || !EqualRect(&saved,r)){++p->mismatches;p->geometry=false;}
            }
#endif
            if(result && recent==h && value==p && p->version==version){
#ifdef SC2_V17
                if(known){
                    ++p->repeated;
                    if(!EqualRect(&past.area,r)){++p->mismatches;p->geometry=false;}
                }
                if(p->geometry && (r->bottom<=p->viewport.top || r->top>=p->viewport.bottom)){
                    past={p->generation,wp,*r};
#ifdef SC2_V18
                    if(p->bounds && !known && !hit)p->bounds->record(p->generation,wp,*r);
#endif
                }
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
#ifdef SC2_V18
            if(!item.iSubItem && p->capture){
                p->display.capture(item.iItem,item.pszText);
                if(p->display.startWorkers())accel17::requestRuntime();
            }
#endif
#ifdef SC2_GRID_AUDIT17
            if(!item.iSubItem && p->audit){
                auto begin=Grid::Timer::now();
                auto n=wcsnlen_s(item.pszText,512);
                bool same=false;
                if(n && n<512 && item.iItem>=0){
                    wchar_t text[514]{};
                    LVITEMW q{};q.pszText=text;q.cchTextMax=514;
                    auto got=CallWindowProcW(original,h,LVM_GETITEMTEXTW,WPARAM(item.iItem),LPARAM(&q));
                    if(recent!=h || value!=p || p->version!=version)return pass();
                    same=got==LRESULT(n) && !wmemcmp(text,item.pszText,n);
                }
                PrimaryProbe trace{h,item.iItem};
                if(same){
                    LVITEMW data{};data.mask=LVIF_PARAM;data.iItem=item.iItem;
                    auto ok=CallWindowProcW(original,h,LVM_GETITEMW,0,LPARAM(&data));
                    if(recent!=h || value!=p || p->version!=version)return pass();
                    if(!ok)trace.different|=256;
                    trace.expected=data.lParam;
                }
                auto parent=GetParent(h);
                bool eligible=same && p->trial && p->qualified>=64 && !running && !trace.different &&
                    p->observing && parent && GetWindowThreadProcessId(parent,nullptr)==GetCurrentThreadId();
                // Alternate native and experimental rows after the 64 native sentinels.
                bool reuse=eligible && !((p->qualified+p->reusedPrimary)%2) &&
                    parent && GetDlgCtrlID(h)==1025 && IsWindowUnicode(h) &&
                    !(GetWindowLongW(h,GWL_STYLE)&(LVS_OWNERDATA|LVS_SORTASCENDING|LVS_SORTDESCENDING));
                if(reuse){
                    // Reject callback text, mutable row identities and stale positions.
                    wchar_t literal[514]{};
                    LVITEMW q{};q.iItem=item.iItem;q.mask=LVIF_TEXT|LVIF_PARAM|LVIF_NORECOMPUTE;
                    q.pszText=literal;q.cchTextMax=514;
                    auto ok=CallWindowProcW(original,h,LVM_GETITEMW,0,LPARAM(&q));
                    if(recent!=h || value!=p || p->version!=version)return pass();
                    reuse=ok && q.pszText==literal && q.lParam==trace.expected &&
                        !wmemcmp(literal,item.pszText,n+1);
                }
                if(p->trial && !same)p->probeTime.finish(begin);
                auto previous=running;running=&trace;
                auto stamp=Grid::Timer::now();
                auto result=reuse?repeatLiteral(h,parent,p,item.iItem,trace.expected):pass();
                running=previous;
                if(recent==h && value==p){
                    p->primaryWrite.finish(stamp);
                    if(same){
                        p->duplicatePrimary.finish(stamp);
                        if(reuse){++p->reusedPrimary;p->reuseTime.finish(begin);}
                        else if(eligible)p->controlTime.finish(stamp);
                        if(p->trial){
                            if(!p->observing || !result || trace.different || trace.other ||
                               trace.changing!=1 || trace.changed!=1 || trace.ownerNested ||
                               (trace.reentrant && (reuse || trace.reentrant!=1 || trace.nested!=4289)))
                                p->trial=false;
                            else if(!reuse)++p->qualified;
                        }
                        if(trace.reentrant){
                            if(!p->reentry)p->nestedCode=trace.nested;
                            else if(p->nestedCode!=trace.nested)p->nestedCode=UINT_MAX;
                            p->ownerNested+=trace.ownerNested;
                            p->nestedCalls.count+=trace.reentrant;
                            p->nestedCalls.ticks+=trace.nestedTicks;
                        }
                        p->diff|=trace.different;p->reentry+=trace.reentrant;
                        ++p->parentCalls.count;p->parentCalls.ticks+=trace.parentTicks;
                        p->exactChanging+=trace.changing;p->exactChanged+=trace.changed;
                        p->other+=trace.other;
                        if(trace.changing!=1 || trace.changed!=1 || !result)++p->unexpected;
                    }
                }
                return result;
            }
#endif
#ifdef SC2_GRID_BENCH18
            if(p->hints && !wp && item.iSubItem>0 && item.iSubItem<=6 && unsigned(item.iItem)<16384){
                // First column always goes through the native control, including
                // its veto, accessibility events and both parent notifications.
                const int row=item.iItem;
                const auto bit=static_cast<unsigned char>(1u<<(item.iSubItem-1));
                auto& history=*p->hints;
                if(history.seen[row]&bit){
                    auto n=wcsnlen_s(item.pszText,129);
                    if(n && n<=128){
                        wchar_t actual[130]{};
                        LVITEMW q{};
                        q.mask=LVIF_TEXT|LVIF_NORECOMPUTE;
                        q.iItem=row;q.iSubItem=item.iSubItem;
                        q.pszText=actual;q.cchTextMax=130;
                        ++history.probes;
                        const auto ok=CallWindowProcW(original,h,LVM_GETITEMW,0,LPARAM(&q));
                        if(recent!=h || value!=p || p->version!=version)return pass();
                        if(ok && q.pszText==actual && !wmemcmp(actual,item.pszText,n+1)){
                            ++history.hits;
                            return TRUE;
                        }
                    }
                }
                auto result=pass();
                if(result && recent==h && value==p && p->version==version)history.seen[row]|=bit;
                return result;
            }
#endif
#ifdef SC2_V22
            if(p->report22)return pass();
#endif
            if((!p->cells && !p->initial) || !item.iSubItem)return pass();
            Grid::Cell* cell=nullptr;
            try{
                if(unsigned(item.iItem)>=16384 || unsigned(item.iSubItem)>6)return pass();
                auto n=wcsnlen_s(item.pszText,129);
                cell=p->slot(item,n<=128);
                if(cell){
                    const bool same=n<=128 && cell->generation && cell->matches(std::wstring_view(item.pszText,n));
                    if(same){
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
                    if(n<=128){
#ifdef SC2_V18
                        // A stale position cannot suppress a write. Its exact
                        // text can still be retained across the native call.
                        if(!same){
                            Grid::Cell::Label shared;
                            if(p->labels && n){
                                try{shared=p->labels->get({item.pszText,n},unsigned(item.iSubItem));}
                                catch(...){p->labels.reset();catalog::sessionMark("data18-pool-fallback",0);}
                            }
                            cell->assign({item.pszText,n},std::move(shared));
                        }
#else
                        cell->text.assign(item.pszText,n);
#endif
                    }else cell=nullptr;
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
#ifdef SC2_V22
    if(Grid::enabled(L"SC2_V22_OPEN") && !p->cells && !p->geometry &&
       opening020::Column::supported(h) && GetWindowThreadProcessId(h,nullptr)==GetCurrentThreadId()){
        try{
            p->report22=std::make_shared<opening022::Report>(Grid::enabled(L"SC2_V22_PACK"));
#ifdef SC2_V23
            // Reuse only owner-thread geometry while redraw is suppressed.
            // Header/scroll/style events advance the generation in invalidate().
            if(p->report22->grid23 && Grid::enabled(L"SC2_V23_FAST"))p->geometry=true;
#endif
        }
        catch(...){delete p;return false;}
    }
#endif
#ifdef SC2_V19
    if(p->geometry && Grid::enabled(L"SC2_V19_WIDTH")){
        p->metrics19.reset(new(std::nothrow) opening019::TextMetrics19);
        if(p->metrics19)p->metrics19->use=true;
    }
    if(p->geometry && Grid::enabled(L"SC2_V19_OPENING")){
        try{
            p->audit=true;
            p->metrics19=std::make_unique<opening019::TextMetrics19>();
            p->literals19=std::make_unique<opening019::LiteralCheck19>();
        }catch(...){}
    }
#endif
#ifdef SC2_V18
#ifdef SC2_GRID_BENCH18
    if(Grid::enabled(L"SC2_V18_LITERALS"))p->hints.reset(new(std::nothrow) Grid::LiteralHints);
#endif
    if(Grid::enabled(L"SC2_V18_METRICS")){
        try{p->meter=std::make_shared<GridMeter>();}catch(...){delete p;return false;}
    }
    if(p->geometry && Grid::enabled(L"SC2_V18_DATA_RUNS"))
        p->bounds.reset(new(std::nothrow) opening018::RowBounds);
    if(p->cells && Grid::enabled(L"SC2_V18_DATA_STAGE"))
        p->fresh.reset(new(std::nothrow) opening018::FirstBands);
    if(p->cells && Grid::enabled(L"SC2_V18_DATA_BANDS"))
        p->recycler.reset(new(std::nothrow) opening018::BandRecycle);
    if(p->cells && Grid::enabled(L"SC2_V18_OPENING_POOL"))
        p->labels.reset(new(std::nothrow) Grid::FillLabels);
    p->opening=initial && Grid::enabled(L"SC2_V18_FONT");
    if(p->opening)p->phase.begin(nullptr,3);
#endif
#ifdef SC2_GRID_AUDIT17
    if(p->audit)p->observing=SetWindowSubclass(GetParent(h),observePrimary,17025,0)!=FALSE;
#endif
    if(!SetPropW(h,prop,p)){delete p;return false;}
    p->original=WNDPROC(SetWindowLongPtrW(h,GWLP_WNDPROC,LONG_PTR(grid)));
    if(!p->original){RemovePropW(h,prop);delete p;return false;}
    return true;
}
}
