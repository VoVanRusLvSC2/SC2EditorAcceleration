#pragma once
#include "row_cells018.h"
#include "scheduler17.h"

namespace opening018 {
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
