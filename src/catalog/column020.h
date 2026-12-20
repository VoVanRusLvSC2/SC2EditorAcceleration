#pragma once
#include "binding020.h"
#include "literals020.h"
#include "page_supply018.h"
#include <array>
#include <cstdint>
#include <string>

// P1030, editor 98745. The loop at 0x2C2960 reads the final row text
// through 0x1F2E280 (LVM_GETITEMW, LVIF_TEXT), then calls a virtual text
// measurement method. Cache the literal read and its repeated WM_GETFONT.
// Leave font realization, padding, minimum width and all writes to Blizzard.
namespace opening020 {
struct Column {
    static constexpr unsigned columns=8, rows=16384, band=128, maxChars=510;
    static constexpr size_t budget=4*1024*1024; // UTF-16 code units per report
    struct Cell { std::wstring text; unsigned id=UINT_MAX; bool known=false; };
    std::unique_ptr<LiteralPages> bank;
    Column(){
        Burst::begin();
        if(accel17::option(L"SC2_V20_DATA_PAGES"))bank=std::make_unique<LiteralPages>();
    }
    std::wstring_view literal(const Cell& c){
        return c.id==UINT_MAX?std::wstring_view(c.text):bank->get(c.id);
    }
    using Page=std::array<Cell,band>;
    std::array<std::unique_ptr<Page>,columns*(rows/band)> pages{};
    // Empty bands are interchangeable across columns. Schedule only after
    // observing a large native fill. Never wait for a worker or pass a cell.
    opening018::PageSupply<std::unique_ptr<Page>,128> supply;
    unsigned staged=0,offered=0,announced=0;
    void finishSupply()noexcept{
        staged+=supply.taken;offered+=supply.offered;
        supply.reset();announced=0;
    }
    std::array<unsigned,columns> verified{},probes{};
    size_t units=0;
    int high=-1;
    unsigned writes=0,reads=0,checks=0,served=0,duplicates=0;
    uint64_t generation=0;
    DWORD last=0;
    LRESULT font=0;
    unsigned fontConfirmed=0,fontReads=0,fontServed=0;
    bool disabled=false, active=false, blocked=false;
    bool seen=false,seenWrite=false,seenRead=false;
    const bool apply=accel17::option(L"SC2_V20_APPLY");
    static bool supported(HWND h){
        const auto style=GetWindowLongW(h,GWL_STYLE);
        return (style&LVS_TYPEMASK)==LVS_REPORT &&
            !(style&(LVS_OWNERDATA|LVS_OWNERDRAWFIXED|LVS_SORTASCENDING|LVS_SORTDESCENDING)) &&
            IsWindowUnicode(h);
    }
    void cancel()noexcept{
        ++generation;
        verified.fill(0);probes.fill(0);
        font=0;fontConfirmed=0;
        finishSupply();
        if(bank)bank->reset();
        active=false;
        if(high>=0)for(auto& page:pages)page.reset();
        high=-1;units=0;
    }
    void report()noexcept{
        if(bank)bank->report();
        finishSupply();
        if(offered)catalog::sessionMark("column20-stage",int(staged),offered);
        staged=offered=0;
        if(fontReads)catalog::sessionMark("column20-font",int(fontServed),fontReads);
        fontServed=fontReads=0;
        if(writes || reads){
            catalog::sessionMark("column20-written",int(writes),duplicates);
            catalog::sessionMark("column20-checked",int(checks),reads);
            if(apply)catalog::sessionMark("column20-served",int(served),reads);
        }
        writes=reads=checks=served=duplicates=0;
    }
    void close()noexcept{disabled=true;report();cancel();}
    void mismatch()noexcept{
        catalog::sessionMark("column20-mismatch",int(checks),reads);
        close();
    }
    Cell* cell(int row,int col,bool create){
        if(unsigned(row)>=rows || unsigned(col)>=columns)return nullptr;
        auto& page=pages[unsigned(col)*(rows/band)+unsigned(row)/band];
        if(!page && create){
            if(bank && !supply.offered && row>=32 && announced>=1024){
                // No more than one extra page per announced 128 rows.
                auto n=(std::min)(128u,(announced+band-1)/band);
                announced=0;
                supply.start(accel17::requestRuntime(),n,[]{return std::make_unique<Page>();});
            }
            if(bank)page=supply.take();
            if(!page)page=std::make_unique<Page>();
        }
        return page?&(*page)[unsigned(row)%band]:nullptr;
    }
    void save(int row,int col,std::wstring&& text){
        auto* c=cell(row,col,true);
        if(!c)return;
        high=(std::max)(high,row);
        ++writes;
        if(!bank)units-=c->text.size();
        if(units+text.size()>budget){cancel();return;}
        units+=text.size();
        if(bank){
            c->id=bank->add(std::move(text));
            if(c->id==UINT_MAX){cancel();return;}
        }else c->text=std::move(text);
        c->known=true;
    }
    // An unsupported literal (long, callback or compound mask) is local to
    // this cell. It must not repeatedly discard the other 10,000 rows.
    void forget(int row,int col)noexcept{
        if(auto* c=cell(row,col,false)){
            ++generation;
            if(!bank)units-=c->text.size();
            *c=Cell{};
        }
    }
    static bool structural(UINT m)noexcept{
        switch(m){
        case LVM_DELETEITEM:case LVM_DELETEALLITEMS:case LVM_SETITEMCOUNT:
        case LVM_SORTITEMS:case LVM_SORTITEMSEX:case LVM_INSERTCOLUMNA:case LVM_INSERTCOLUMNW:
        case LVM_DELETECOLUMN:case LVM_SETCOLUMNA:case LVM_SETCOLUMNW:case LVM_SETCOLUMNORDERARRAY:
        case LVM_EDITLABELA:case LVM_EDITLABELW:case LVM_SETUNICODEFORMAT:case LVM_SETVIEW:
        case LVM_SETITEMA:case LVM_SETITEMTEXTA:case LVM_INSERTITEMA:case LVM_SETEXTENDEDLISTVIEWSTYLE:
        case WM_STYLECHANGED:case WM_SETFONT:case WM_THEMECHANGED:case WM_FONTCHANGE:
        case WM_DPICHANGED:case WM_DPICHANGED_BEFOREPARENT:case WM_DPICHANGED_AFTERPARENT:
        case WM_SETTINGCHANGE:case WM_INPUTLANGCHANGE:case WM_DESTROY:
            return true;
        default:return false;
        }
    }
    template<class Next>
    LRESULT message(HWND h,UINT m,WPARAM wp,LPARAM lp,bool nested,Next& next){
        if(!seen){seen=true;catalog::sessionMark("column20-dispatch",int(m));}
        if(m==WM_SETREDRAW){
            blocked=!wp;
            if(blocked)Burst::begin();
            // Keep the final committed literals through the immediately
            // following native autosize pass, until paint, user input or edit.
            if(blocked || nested){report();cancel();}
            else{last=GetTickCount();report();}
            return next();
        }
        if(structural(m)){
            cancel();
            if(bank && blocked && !nested && m==LVM_SETITEMCOUNT && !lp && wp>=1024 && wp<=50000)
                announced=unsigned(wp);
            return next();
        }
        if((m==WM_PAINT && !blocked) || m==WM_KILLFOCUS || m==WM_SHOWWINDOW ||
           m==WM_SETFOCUS || (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST)){
            report();cancel();return next();
        }
        const bool insert=m==LVM_INSERTITEMW;
        if(insert || m==LVM_SETITEMW || m==LVM_SETITEMTEXTW){
            if(!seenWrite){
                seenWrite=true;
                catalog::sessionMark("column20-first-write",int(m),
                    unsigned(!blocked)+2u*unsigned(nested)+4u*unsigned(InSendMessage()!=FALSE));
            }
            if(!lp || nested || !blocked || InSendMessage()){cancel();return next();}
            const auto& src=*reinterpret_cast<const LVITEMW*>(lp);
            const int row=m==LVM_SETITEMTEXTW?int(wp):src.iItem;
            const int col=src.iSubItem;
            if(insert && row<=high)cancel();
            const bool textField=m==LVM_SETITEMTEXTW || (src.mask&LVIF_TEXT);
            if(!textField || unsigned(row)>=rows || unsigned(col)>=columns || (insert && col!=0) ||
               (m==LVM_SETITEMW && src.mask!=LVIF_TEXT) || !catalog::validText(src.pszText)){
                if(insert){
                    const auto before=++generation;
                    const auto result=next();
                    if(before==generation && result>=0 && result<=high)cancel();
                    return result;
                }
                if(textField)forget(row,col);
                return next();
            }
            const auto len=wcsnlen_s(src.pszText,maxChars+1);
            if(len>maxChars){
                if(insert)cancel();
                else forget(row,col);
                return next();
            }
            if(!active){
                if(!supported(h))return next();
                active=true;
            }
            // Copy before notifications. Never read the caller's buffer on return.
            auto* prior=cell(row,col,false);
            const bool repeated=prior && prior->known && literal(*prior)==std::wstring_view(src.pszText,len);
            std::wstring copy;
            if(!repeated)copy.assign(src.pszText,len);
            const auto before=++generation;
            const auto ok=next();
            if(before==generation && active){
                if(insert?ok!=row:!ok)cancel();
                else if(repeated){++writes;++duplicates;}
                else save(row,col,std::move(copy));
            }
            return ok;
        }
        if(!seenRead && m==LVM_GETITEMW && lp){
            seenRead=true;
            catalog::sessionMark("column20-first-read",int(reinterpret_cast<const LVITEMW*>(lp)->mask),
                unsigned(!active)+2u*unsigned(nested)+4u*unsigned(InSendMessage()!=FALSE));
        }
        if(!active || nested || wp || (m!=WM_GETFONT && m!=LVM_GETITEMW) || InSendMessage())return next();
        if(!blocked && GetTickCount()-last>1500){report();cancel();return next();}
        // The native measurement routine asks its own report for WM_GETFONT
        // once per row. Retain the handle only for this paint-free burst.
        if(m==WM_GETFONT && !lp){
            ++fontReads;
            if(apply && font && fontConfirmed>=2 && fontReads%64){
                ++fontServed;return font;
            }
            const auto before=generation;
            const auto actual=next();
            if(before==generation && active){
                if(fontConfirmed && actual!=font)mismatch();
                else if(actual){font=actual;++fontConfirmed;}
            }
            return actual;
        }
        if(m!=LVM_GETITEMW || !lp)return next();
        auto& item=*reinterpret_cast<LVITEMW*>(lp);
        if(item.mask!=LVIF_TEXT || !catalog::validText(item.pszText) || item.cchTextMax<=0)return next();
        ++reads;
        const auto row=item.iItem,col=item.iSubItem;
        auto* c=cell(row,col,false);
        if(!c || !c->known)return next();
        const auto text=literal(*c);
        if(size_t(item.cchTextMax)<=text.size())return next();
        auto& good=verified[unsigned(col)];
        // Shadow is the default. Applied reads require successful native
        // samples on this column in this generation and periodic rechecks.
        if(apply && good>=32 && (++probes[unsigned(col)]%64)!=0){
            std::wmemcpy(item.pszText,text.data(),text.size());
            item.pszText[text.size()]=0;
            if(bank)bank->served(c->id);
            ++served;return TRUE;
        }
        const auto before=generation;
        const auto dst=item.pszText;
        const auto capacity=item.cchTextMax;
        const auto result=next();
        if(before==generation && active){
            ++checks;
            if(!result || item.pszText!=dst || item.cchTextMax!=capacity ||
               item.iItem!=row || item.iSubItem!=col || item.mask!=LVIF_TEXT ||
               wcsnlen_s(dst,size_t(capacity))!=text.size() ||
               std::wmemcmp(dst,text.data(),text.size())!=0)mismatch();
            else ++good;
        }
        return result;
    }
};
using ColumnBinding=Binding<Column,2001>;
}
