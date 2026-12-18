#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string_view>
#include <stdexcept>

namespace opening018 {
// Index positions in one immutable batch. Empty = 0. Workers publish an
// ordinal only. Each referenced string exists before dispatch, and slots never change
// once filled. Equal hashes must still pass an exact UTF-16 comparison.
class TextSlots {
    using Slot=std::atomic<unsigned>;
    unsigned mask=0;
    std::unique_ptr<Slot[]> slots;
    unsigned bucket(std::wstring_view s)const noexcept{
        return unsigned(std::hash<std::wstring_view>{}(s))&mask;
    }
public:
    explicit TextSlots(size_t count){
        if(!count || count>50000)throw std::invalid_argument("text batch");
        unsigned n=2;
        while(n<2*count)n*=2;
        mask=n-1;
        slots=std::make_unique<Slot[]>(n);
        for(unsigned k=0;k<n;++k)slots[k].store(0,std::memory_order_relaxed);
    }
    template<class Read> unsigned intern(unsigned i,const Read& read){
        std::wstring_view key=read(i);
        auto at=bucket(key);
        for(unsigned k=0;k<256;++k,at=(at+1)&mask){
            auto& cell=slots[at];
            auto v=cell.load(std::memory_order_acquire);
            if(!v && cell.compare_exchange_strong(v,i+1,std::memory_order_acq_rel,std::memory_order_acquire))return i;
            if(key==read(v-1))return v-1;
        }
        throw std::runtime_error("text collision limit");
    }
    template<class Read> unsigned find(std::wstring_view key,const Read& read)const{
        auto at=bucket(key);
        for(unsigned k=0;k<256;++k,at=(at+1)&mask){
            auto v=slots[at].load(std::memory_order_acquire);
            if(!v)break;
            if(key==read(v-1))return v;
        }
        return 0;
    }
};
}
