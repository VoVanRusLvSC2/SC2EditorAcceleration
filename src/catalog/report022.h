#pragma once
#include "packed022.h"
#include "selection022.h"
#include "column020.h"

namespace opening022 {
// Called on the grid owner only. The existing grid still owns geometry and
// selection. A text snapshot is scoped to one redraw-suppressed population.
struct Report {
    Snapshot cache;
#ifdef SC2_V23
    const bool grid23=accel17::option(L"SC2_V23_GRID");
    const unsigned minCapture23=accel17::option(L"SC2_V23_FAST")?2048u:1280u;
    unsigned expected23=0;

#endif
    Selection selection;
    bool active=false,disabled=false,closed=false;
    int high=-1;
    uint64_t version=0;
    unsigned stamp=0;
    bool hintsOnly=false,headerSeen=false;
    void boundary(UINT msg)noexcept{
        if(high>=0)catalog::sessionMark("grid22-stop",int(msg),unsigned(high+1));
        stop();
    }
    LRESULT font=0;
    unsigned fontChecks=0;
    struct Probe {
        unsigned good=0,attempts=0;
        bool check(){return good<32 || (++attempts%64)==0;}
    };
    std::array<Probe,columns> compare{},read{};
    explicit Report(bool parallel){cache.parallel=parallel;}
    void emit()noexcept{
        auto& s=cache.stats;
        if(s.submitted || s.serial || s.misses || s.skipped || s.confirmed || s.reads || s.checked || s.fonts){
            catalog::sessionMark("grid22-workers",int(s.consumed),s.submitted);
            if(s.advisory)catalog::sessionMark("grid22-validated",int(s.advisory));
            if(cache.activity)catalog::sessionMark("grid22-cycles",int(cache.activity->peak.load()),s.cycles);
            catalog::sessionMark("grid22-pages",int(s.serial),s.misses);
            catalog::sessionMark("grid22-same",int(s.skipped),s.confirmed);
            catalog::sessionMark("grid22-reads",int(s.reads),s.checked);
            catalog::sessionMark("grid22-used",int(s.packed),s.fonts);
            s={};
        }
    }
    void stop()noexcept{
        ++version;
        if(active){
            emit();
            cache.clear();
        }
        active=false;hintsOnly=headerSeen=false;high=-1;font=0;fontChecks=0;
        compare.fill({});read.fill({});
    }
    void disable(bool mismatch)noexcept{
        disabled=true;
        selection.close();
        catalog::sessionMark(mismatch?"grid22-mismatch":"grid22-fallback",high);
        stop();
    }
    bool observe(HWND h,UINT m,WPARAM wp,LPARAM lp,bool blocked,bool nested)noexcept{
        if(disabled)return false;
        if(m==WM_SETREDRAW){
            if(!wp || nested)boundary(m);
            else if(active){emit();stamp=GetTickCount();}
            return false;
        }
        if(m==LVM_SETITEMCOUNT){
            // In a non-owner-data ListView this is a capacity hint, not a row
            // count. Units can participate, but still needs proven reuse.
            if(!active && blocked && !nested && !lp && wp>=(cache.parallel?1024u:4096u) && wp<=rows && !InSendMessage() &&
               opening020::Column::supported(h)){
#ifdef SC2_V23
                // Units does not have a second pass in a cold open. Leave
                // selection and item-count caching enabled for this small fill.
                // Nightfall's 1599-row Units fill closed on paint without
                // consuming any snapshot. Keep the old grid23 policy separate.
                if(grid23 && wp<minCapture23)return false;
                expected23=unsigned(wp);
#endif
                active=true;
                catalog::sessionMark("grid22-start",int(wp),cache.parallel);
            }
            return false;
        }
        if(!active)return false;
        // 98745 0x51BB00 -> 0x1F2F8F0 sends LVCF_TEXT alone. This
        // changes the header title, not the subitem ordinal or its value.
        // Any nested mutation still goes through this handler independently.
        if(blocked && !nested && m==LVM_SETCOLUMNW && lp &&
           reinterpret_cast<const LVCOLUMNW*>(lp)->mask==LVCF_TEXT){
            if(high>=0 && !headerSeen){
                headerSeen=true;
#ifdef SC2_V23
                // In 98745 the title update separates a completed category
                // from the second pass. Keep strip zero local. Pre-index only
                // the next batch on a matching complete, large snapshot.
                if(grid23 && cache.parallel && expected23>=4096 && unsigned(high+1)==expected23 &&
                   !cache.next && cache.extent>1 && !hintsOnly){
                    try{
                        if(auto pool=accel17::requestRuntime()){
                            cache.advance(1);
                            cache.seal((std::min)(cache.extent,1u+batch),pool);
                            catalog::sessionMark("grid23-prefetch",int(cache.stats.submitted),expected23);
                        }
                    }catch(...){disable(false);}
                }
#endif
                catalog::sessionMark("grid22-title",int(wp),unsigned(high+1));
            }
            return false;
        }
        // Column ordinals may move. Discard the whole generation before
        // forwarding the edit, including any unpublished worker results.
        // Capture the next native writes even without another count hint.
        if(blocked && !nested && (m==LVM_DELETECOLUMN || m==LVM_INSERTCOLUMNW)){
            if(high>=0){
                catalog::sessionMark("grid22-rebuild",int(m),unsigned(wp));
                stop();
                active=true;
            }
            return false;
        }
        // Formatting can occur between population and autosize without a
        // second count hint. Never trust a position across such a boundary.
        // Retain only advisory literals and validate each against Windows.
        if(blocked && !nested && high>=0 &&
           (m==LVM_SETCOLUMNW || m==LVM_SETCOLUMNORDERARRAY ||
            m==LVM_SETEXTENDEDLISTVIEWSTYLE || m==WM_SETFONT ||
            m==WM_SHOWWINDOW || m==WM_SETFOCUS || m==WM_KILLFOCUS)){
            if(!hintsOnly)catalog::sessionMark("grid22-advisory",int(m),unsigned(high+1));
            hintsOnly=true;++version;font=0;fontChecks=0;
            return false;
        }
        if(opening020::Column::structural(m) || m==WM_NCDESTROY || m==WM_DISPLAYCHANGE ||
           m==WM_SYSCOLORCHANGE || m==WM_SHOWWINDOW || m==WM_KILLFOCUS || m==WM_SETFOCUS ||
           m==LVM_SETITEMTEXTW || m==LVM_CANCELEDITLABEL ||
           (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST) ||
           (!blocked && (m==WM_PAINT || GetTickCount()-stamp>1500))){
            boundary(m);return false;
        }
        if(m==LVM_INSERTITEMW){
            // Appends during initial creation have no prior position to move.
            // Any insert after capture starts makes the old offsets unusable.
            if(high>=0 || nested)boundary(m);
            return false;
        }
        if(m==LVM_SETITEMW){
            if(!blocked || !lp || nested || wp || InSendMessage()){boundary(m);return false;}
            const auto& item=*reinterpret_cast<const LVITEMW*>(lp);
            if(!(item.mask&LVIF_TEXT))return false;
            if(unsigned(item.iItem)>=rows || unsigned(item.iSubItem)>=columns)return false;
            if(item.mask!=LVIF_TEXT || !catalog::validText(item.pszText)){
                cache.forget(item.iItem,item.iSubItem);return false;
            }
            return true;
        }
        return !hintsOnly && !nested && !wp && ((m==LVM_GETITEMW && lp) || (m==WM_GETFONT && !lp)) && !InSendMessage();
    }
    template<class Next>
    LRESULT write(const LVITEMW& item,HWND h,WNDPROC original,Next& next){
        const unsigned row=item.iItem,col=item.iSubItem;
        const auto before=++version;
        bool worker=false;
        const auto saved=cache.lookup(row,col,worker);
        // The immutable key already carries its length. Stop at an earlier
        // terminator on short inputs and check the suffix only on equality.
        const bool same=saved.data() && !std::wcsncmp(item.pszText,saved.data(),saved.size())
                        && !item.pszText[saved.size()];
        const auto n=same?saved.size():wcsnlen_s(item.pszText,maxChars+1);
        if(n>maxChars){cache.forget(row,col);return next();}
        // Keep every column-zero write, including equal values. Its parent
        // notifications can veto the change and affect other controls.
        if(same && col && n && n<=128){
            auto& probe=compare[col];
            if(hintsOnly || probe.check()){
                wchar_t actual[130]{};
                LVITEMW query{};
                query.iItem=int(row);query.iSubItem=int(col);query.pszText=actual;query.cchTextMax=130;
                query.mask=LVIF_TEXT|LVIF_NORECOMPUTE;
                auto got=CallWindowProcW(original,h,LVM_GETITEMW,0,LPARAM(&query));
                if(before!=version)return next();
                ++cache.stats.confirmed;
                if(!got || query.pszText!=actual || wcsnlen_s(actual,130)!=n || std::wmemcmp(actual,saved.data(),n)){
                    if(hintsOnly)cache.forget(row,col);
                    else disable(true);
                    return next();
                }
                if(++probe.good==32)cache.confirm(row);
                if(hintsOnly){++cache.stats.advisory;cache.used(row,worker);}
            }else{
                ++cache.stats.skipped;
                cache.used(row,worker);
            }
            return TRUE;
        }
        // Copy once before notifications can overwrite the editor buffer.
        // This strip stays private until a later outer message. Nested reads
        // always go native. Vetoes tombstone the slot before it can be used.
        if(!same){
            if(row/band>=cache.next && cache.units+2+n<=limit)cache.append(row,col,{item.pszText,n});
            else cache.forget(row,col);
        }
        const auto result=next();
        if(version!=before)return result;
        if(!result){cache.forget(row,col);return result;}
        high=(std::max)(high,int(row));
        return result;
    }
    template<class Next>
    LRESULT get(LVITEMW& item,Next& next){
        const unsigned row=item.iItem,col=item.iSubItem;
        if(row>=rows || col>=columns || item.mask!=LVIF_TEXT ||
           !catalog::validText(item.pszText) || item.cchTextMax<=0)return next();
        bool worker=false;
        const auto text=cache.lookup(row,col,worker);
        const auto dest=item.pszText;
        const auto capacity=item.cchTextMax;
        if(!text.data() || size_t(capacity)<=text.size())return next();
        auto& probe=read[col];
        if(!probe.check()){
            std::wmemcpy(dest,text.data(),text.size());
            dest[text.size()]=0;
            ++cache.stats.reads;
            cache.used(row,worker);
            return TRUE;
        }
        const auto before=version;
        const auto actual=next();
        if(before==version){
            ++cache.stats.checked;
            if(!actual || item.pszText!=dest || item.cchTextMax!=capacity ||
               item.iItem!=int(row) || item.iSubItem!=int(col) || item.mask!=LVIF_TEXT ||
               wcsnlen_s(dest,size_t(capacity))!=text.size() || std::wmemcmp(dest,text.data(),text.size()))
                disable(true);
            else if(++probe.good==32)cache.confirm(row);
        }
        return actual;
    }
    template<class Next>
    LRESULT getFont(Next& next){
        if(font && fontChecks>=2 && (cache.stats.fonts+fontChecks)%64){
            ++cache.stats.fonts;return font;
        }
        auto before=version;
        auto actual=next();
        if(before==version){
            if(font && actual!=font)disable(true);
            else if(actual){font=actual;++fontChecks;}
        }
        return actual;
    }
};
}
