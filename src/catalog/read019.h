#pragma once
#include <cstdint>
#include <commctrl.h>

namespace opening019 {
// The owner thread alone may read the count of an ordinary report.
// Don't learn a value in a nested callback or across structural changes.
struct ReportCount19 {
    std::uint64_t epoch=0;
    int rows=-1;
    unsigned confirmations=0,probes=0,served=0,checks=0;
    bool disabled=false;
    void invalidate()noexcept{++epoch;rows=-1;confirmations=probes=0;}
    int lookup()noexcept{
        if(disabled || confirmations<2 || !(++probes%64))return -1;
        ++served;return rows;
    }
    bool observe(std::uint64_t before,std::int64_t result)noexcept{
        if(disabled || before!=epoch)return true;
        if(result<0 || result>500000){invalidate();return true;}
        if(confirmations){
            ++checks;
            if(rows!=result){disabled=true;invalidate();return false;}
        }
        rows=int(result);
        if(confirmations<2)++confirmations;
        return true;
    }
};

// A pure read of validated ordinal links. The caller retains the full
// message dispatch for physical state, expansion, callbacks and edits.
template<class Model,class Handle,class Make>
bool readLink19(const Model& m,size_t i,WPARAM mode,Handle& out,Make make)noexcept{
    if(i>=m.links.size() || i>=m.rows.size())return false;
    if(mode==TVGN_CHILD)out=m.links[i].first;
    else if(mode==TVGN_NEXT)out=m.links[i].next;
    else if(mode==TVGN_PARENT){
        const auto parent=m.rows[i].parent;
        if(parent>m.rows.size())return false;
        out=parent?make(parent-1):Handle{};
    }else return false;
    return true;
}
}
