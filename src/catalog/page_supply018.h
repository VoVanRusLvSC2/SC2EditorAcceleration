#pragma once
#include "scheduler17.h"
#include <array>

namespace opening018 {
// Workers construct empty, interchangeable pages. There are no UI objects,
// pointers to input rows or text in the job. Each page has one producer and
// one possible consumer. Late pages never block the current allocation.
template<class Page, unsigned Limit>
class PageSupply {
    struct Entry {
        Page page{};
        std::atomic<bool> ready{false};
    };
    struct Batch {
        std::array<Entry,Limit> entries{};
        accel17::Epoch version=std::make_shared<std::atomic<uint64_t>>(1);
    };
    std::shared_ptr<Batch> active;
public:
    unsigned offered=0,taken=0;
    PageSupply()=default;
    PageSupply(const PageSupply&)=delete;
    PageSupply& operator=(const PageSupply&)=delete;
    ~PageSupply(){reset();}
    void reset()noexcept{
        if(active)++*active->version;
        active.reset();
        offered=taken=0;
    }
    template<class Factory>
    void start(accel17::Pool* pool,unsigned count,Factory create)noexcept{
        if(!pool || !count || count>Limit || active)return;
        try{
            auto batch=std::make_shared<Batch>();
            const auto parts=(std::min)(32u,(count+7)/8);
            accel17::Ticket ticket{batch->version,1};
            auto job=pool->independent(ticket,true,parts,
                [batch,count,parts,create,ticket](size_t a,size_t b){
                    for(auto i=a*count/parts;i<b*count/parts && !ticket.stale();++i){
                        auto& entry=batch->entries[i];
                        entry.page=create();
                        entry.ready.store(true,std::memory_order_release);
                    }
                    return b;
                },[](std::vector<size_t> ends){return ends.size();});
            if(job.valid()){
                offered=count;
                active=std::move(batch);
            }
        }catch(...){ /* Allocation is still available on demand. */ }
    }
    Page take()noexcept{
        if(taken==offered)return {};
        auto& next=active->entries[taken];
        if(!next.ready.load(std::memory_order_acquire))return {};
        ++taken;
        return std::move(next.page);
    }
};
}
