#pragma once
#include <array>
#include <algorithm>

namespace opening022 {
// 98745 0x925320 -> 0x51B1D0 -> 0x1F2E790. The logical index is mapped
// to the sorted report ordinal, so consecutive queries need not be adjacent.
// Scope is a run of LVIS_SELECTED reads during the opening only. Every other
// control message (including nested messages) breaks that run.
class Selection {
    std::array<int,16> selected{};
    unsigned count=0,total=0,length=0;
    uint64_t generation=0;
    DWORD began=0,prepared=0;
    bool armed=false,ready=false,disabled=false;
    void reset()noexcept{++generation;length=0;ready=false;}
    void report()noexcept{
        if(served || checked)catalog::sessionMark("grid22-selection",int(served),checked);
        served=checked=0;
    }
public:
    unsigned served=0,checked=0;
    void close()noexcept{armed=false;reset();report();}
    bool observe(UINT m,WPARAM wp,LPARAM lp,bool blocked,bool nested)noexcept{
        if(disabled)return false;
        if(m==WM_SETREDRAW){
            close();armed=!nested;began=GetTickCount();
            return false;
        }
        if(!armed)return false;
        if(!blocked && (m==WM_PAINT || m==WM_KILLFOCUS || m==WM_SHOWWINDOW ||
           (m>=WM_KEYFIRST && m<=WM_KEYLAST) || (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST))){
            close();return false;
        }
        if(m!=LVM_GETITEMSTATE || lp!=LVIS_SELECTED || wp>=16384 || nested || InSendMessage()){
            reset();return false;
        }
        const auto now=GetTickCount();
        if(!blocked && now-began>1500){close();return false;}
        if(ready && now-prepared>32)reset();
        return true;
    }
    template<class Next>
    LRESULT read(HWND h,WNDPROC original,WPARAM row,Next& next)noexcept{
        // Leave isolated queries entirely native. Only a stable, sparse
        // selection may be represented as a short list of native row indices.
        if(++length<8)return next();
        const auto before=generation;
        if(length==8){
            auto query=[&](UINT msg,WPARAM wp=0,LPARAM lp=0)->LRESULT{
                return before==generation?CallWindowProcW(original,h,msg,wp,lp):0;
            };
            const auto size=query(LVM_GETITEMCOUNT);
            if(size<128 || size>16384 || query(LVM_GETCALLBACKMASK)&LVIS_SELECTED ||
               query(LVM_ISGROUPVIEWENABLED) || before!=generation)return next();
            const auto n=query(LVM_GETSELECTEDCOUNT);
            if(n<0 || size_t(n)>selected.size() || before!=generation)return next();
            int previous=-1;
            for(unsigned i=0;i<unsigned(n);++i){
                const auto ordinal=query(LVM_GETNEXTITEM,WPARAM(previous),LVNI_SELECTED);
                if(ordinal<=previous || ordinal>=size || before!=generation)return next();
                selected[i]=previous=int(ordinal);
            }
            if(query(LVM_GETNEXTITEM,WPARAM(previous),LVNI_SELECTED)!=-1 || before!=generation)return next();
            total=unsigned(size);count=unsigned(n);
            ready=true;prepared=GetTickCount();
        }
        if(!ready || row>=total)return next();
        const LRESULT expected=std::binary_search(selected.begin(),selected.begin()+count,int(row))?LVIS_SELECTED:0;
        if(length<16 || !(length%64)){
            auto actual=next();
            if(before==generation){
                ++checked;
                if(actual!=expected){
                    disabled=true;
                    catalog::sessionMark("grid22-mismatch",int(row),length);
                    close();
                }
            }
            return actual;
        }
        ++served;
        return expected;
    }
};
}
