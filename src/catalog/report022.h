#pragma once
#include "packed022.h"
#include "selection022.h"
#include "column020.h"

namespace opening022 {
// Called on the grid owner only. The existing grid still owns geometry and
// selection. A text snapshot is scoped to one redraw-suppressed population.
struct Report {
    Snapshot cache;
    Selection selection;
    bool active=false,disabled=false,closed=false;
    int high=-1;
    uint64_t version=0;
    unsigned stamp=0;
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
        active=false;high=-1;font=0;fontChecks=0;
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
            if(!wp || nested)stop();
            else if(active){emit();stamp=GetTickCount();}
            return false;
        }
        if(m==LVM_SETITEMCOUNT){
            // In a non-owner-data ListView this is a capacity hint, not a row
            // count. Small Units fills do not pay for the column index.
            if(!active && blocked && !nested && !lp && wp>=4096 && wp<=rows && !InSendMessage() &&
               opening020::Column::supported(h)){
                active=true;
                catalog::sessionMark("grid22-start",int(wp),cache.parallel);
            }
            return false;
        }
        if(!active)return false;
        if(opening020::Column::structural(m) || m==WM_NCDESTROY || m==WM_DISPLAYCHANGE ||
           m==WM_SYSCOLORCHANGE || m==WM_SHOWWINDOW || m==WM_KILLFOCUS || m==WM_SETFOCUS ||
           m==LVM_SETITEMTEXTW || m==LVM_CANCELEDITLABEL ||
           (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST) ||
           (!blocked && (m==WM_PAINT || GetTickCount()-stamp>1500))){
            stop();return false;
        }
        if(m==LVM_INSERTITEMW){
            // Appends during initial creation have no prior position to move.
            // Any insert after capture starts makes the old offsets unusable.
            if(high>=0 || nested)stop();
            return false;
        }
        if(m==LVM_SETITEMW){
            if(!blocked || !lp || nested || wp || InSendMessage()){stop();return false;}
            const auto& item=*reinterpret_cast<const LVITEMW*>(lp);
            if(!(item.mask&LVIF_TEXT))return false;
            if(unsigned(item.iItem)>=rows || unsigned(item.iSubItem)>=columns)return false;
            if(item.mask!=LVIF_TEXT || !catalog::validText(item.pszText)){
                cache.forget(item.iItem,item.iSubItem);return false;
            }
            return true;
        }
        return !nested && !wp && ((m==LVM_GETITEMW && lp) || (m==WM_GETFONT && !lp)) && !InSendMessage();
    }
    template<class Next>
    LRESULT write(const LVITEMW& item,HWND h,WNDPROC original,Next& next){
        const unsigned row=item.iItem,col=item.iSubItem;
        const auto n=wcsnlen_s(item.pszText,maxChars+1);
        if(n>maxChars){cache.forget(row,col);return next();}
        const auto before=++version;
        // A restart from the first row is the earliest safe time to seal
        // the trailing partial group, even when width reads start later.
        if(!row && high>=int(band) && cache.next<=unsigned(high)/band)
            cache.advance(unsigned(high)/band+1);
        bool worker=false;
        const auto saved=cache.lookup(row,col,worker);
        const bool same=saved.data() && saved==std::wstring_view(item.pszText,n);
        // Keep every column-zero write, including equal values. Its parent
        // notifications can veto the change and affect other controls.
        if(same && col && n && n<=128){
            auto& probe=compare[col];
            if(probe.check()){
                wchar_t actual[130]{};
                LVITEMW query{};
                query.iSubItem=int(col);query.pszText=actual;query.cchTextMax=130;
                auto got=CallWindowProcW(original,h,LVM_GETITEMTEXTW,row,LPARAM(&query));
                if(before!=version)return next();
                ++cache.stats.confirmed;
                if(got!=LRESULT(n) || query.pszText!=actual || std::wmemcmp(actual,saved.data(),n)){
                    disable(true);return next();
                }
                ++probe.good;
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
            else ++probe.good;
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
