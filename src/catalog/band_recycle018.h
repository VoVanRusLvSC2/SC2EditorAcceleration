#pragma once
#include "row_cells018.h"
#include "page_supply018.h"

namespace opening018 {
// The 98745 size announcement is a bound for speculative storage only.
// Observe the actual subitems of the first rows before choosing columns.
class FirstBands {
    unsigned count=0,columns=0,writes=0;
    bool started=false;
    using Page=std::unique_ptr<RowBand>;
    PageSupply<Page,128> supply;
public:
    void reset()noexcept{
        supply.reset();
        count=columns=writes=0;
        started=false;
    }
    void announce(size_t rows)noexcept{
        if(!count && rows>=1024 && rows<=50000)
            count=(std::min)(128u,(unsigned(rows)+127)/128);
    }
    bool observe(unsigned column)noexcept{
        if(started || !count || !column || column>6)return false;
        columns|=1u<<column;
        return ++writes%32==0;
    }
    void start(accel17::Pool* pool)noexcept{
        if(!pool || started || !columns || !count)return;
        started=true;
        supply.start(pool,count-1,[mask=columns]{
            auto page=std::make_unique<RowBand>();
            for(unsigned c=1;c<=6;++c)if(mask&(1u<<c))page->slot(0,c,true);
            return page;
        });
    }
    unsigned offered()const noexcept{return supply.offered;}
    unsigned taken()const noexcept{return supply.taken;}
    Page take(unsigned column)noexcept{
        return column && column<=6 && (columns&(1u<<column)) ? supply.take() : nullptr;
    }
};
// The queue only sees retired, accelerator-owned storage. A ready batch
// contains empty columns. Its old ordinals are never used as row identities.
class BandRecycle {
public:
    using Page=std::unique_ptr<RowBand>;
    using Pages=std::array<Page,128>;
    static constexpr unsigned minimum=8,keep=32;
private:
    struct Batch {
        Pages pages{};
        unsigned remaining=0;
    };
    using Storage=std::shared_ptr<Batch>;
    std::future<Storage> pending;
    Storage clean;
    bool wanted=true;
    bool ready()const noexcept{
        return pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }
public:
    unsigned recycled=0;
    // A paint or user action ends reuse. Let any detached worker finish
    // freeing its own pages, even if the table has already been destroyed.
    void boundary()noexcept{
        clean.reset();
        wanted=false;
        if(ready())pending={};
    }
    Page take()noexcept{
        if(!clean && wanted && ready()){
            try{clean=pending.get();}catch(...){return {};}
        }
        if(!clean || !clean->remaining)return {};
        ++recycled;
        return std::move(clean->pages[--clean->remaining]);
    }
    // A new fill cannot build up an unbounded queue of old grids. If the
    // prior batch is still outstanding, fall back to ordinary local cleanup.
    unsigned retire(Pages& pages,accel17::Pool* pool)noexcept{
        clean.reset();
        if(!pool || (pending.valid() && !ready()))return 0;
        pending={};
        unsigned n=0;
        for(auto& page:pages)n+=bool(page);
        if(n<minimum)return 0;
        try{
            auto batch=std::make_shared<Batch>();
            unsigned next=0;
            for(auto& page:pages)if(page)batch->pages[next++]=std::move(page);
            batch->remaining=(std::min)(n,keep);
            // At most eight dispatch lanes. Split into disjoint ranges of
            // bands; a late result never delays the next native message.
            const auto parts=(std::min)(8u,(n+3)/4);
            pending=pool->independent({},false,parts,
                [batch,n,parts](size_t a,size_t b){
                    for(auto i=a*n/parts;i<b*n/parts;++i){
                        if(i<batch->remaining)batch->pages[i]->clear();
                        else batch->pages[i].reset();
                    }
                    return b;
                },[batch](std::vector<size_t>){return batch;});
            wanted=pending.valid();
            return wanted?n:0;
        }catch(...){return 0;}
    }
};
}
