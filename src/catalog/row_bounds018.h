#pragma once
#include <array>
#include <cstdint>
#include <windows.h>

namespace opening018 {
// Lossless storage of already returned LVIR_BOUNDS rectangles. A sparse
// interval is never filled in. Every member has its own native observation.
class RowBounds {
    struct Run {
        unsigned lo=0,hi=0;
        RECT first{};
        // i is in [lo-1, hi+1]. The input bound and 64-bit intermediates
        // cover even LONG_MIN to LONG_MAX on the native coordinate axes.
        int64_t top(unsigned i)const noexcept{
            return first.top+(int64_t(i)-lo)*(int64_t(first.bottom)-first.top);
        }
        bool adjacent(unsigned i,const RECT& value)const noexcept{
            return (i+1==lo || i==hi+1) && value.left==first.left && value.right==first.right &&
                   top(i)==value.top && top(i+1)==value.bottom;
        }
    };
    static constexpr unsigned capacity=4,limit=500000;
    std::array<Run,capacity> runs{};
    unsigned count=0,current=0;
    uint64_t generation=0;
public:
    bool find(uint64_t epoch,WPARAM row,RECT& result)const noexcept{
        if(epoch!=generation || row>=limit)return false;
        for(unsigned n=0;n<count;++n){
            const auto& r=runs[(current+capacity-n)%capacity];
            if(row>=r.lo && row<=r.hi){
                result={r.first.left,LONG(r.top(unsigned(row))),r.first.right,LONG(r.top(unsigned(row)+1))};
                return true;
            }
        }
        return false;
    }
    void record(uint64_t epoch,WPARAM row,const RECT& value)noexcept{
        if(epoch!=generation){generation=epoch;count=0;current=0;}
        if(row>=limit || value.bottom<=value.top || value.right<value.left)return;
        auto i=unsigned(row);
        if(count){
            auto& tail=runs[current];
            if(tail.adjacent(i,value)){
                if(i<tail.lo){tail.lo=i;tail.first=value;}
                else tail.hi=i;
                return;
            }
            current=(current+1)%capacity;
        }
        runs[current]={i,i,value};
        if(count<capacity)++count;
    }
};
}
