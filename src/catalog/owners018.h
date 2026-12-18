#pragma once
#include "scheduler17.h"
#include <array>
#include <optional>

namespace opening018 {
// P110 (98745 0x21D5960). An epoch belongs to exactly one collection.
// The UI assigns stable scalar IDs. No handles, object pointers, keys,
// ownership operations or editor callbacks cross into worker jobs.
class OwnerIndex {
public:
    using Id=uint64_t;
    using Owners=std::vector<std::optional<Id>>;
    enum class Phase { First,Second };
    using Ready=std::shared_ptr<const OwnerIndex>;
private:
    static constexpr unsigned width=512;
    struct Block {
        std::array<uint16_t,width> heads{},next{};
        static unsigned bucket(Id id){
            return unsigned((id*0x9E3779B97F4A7C15ULL)>>55);
        }
    };
    struct Input {
        const accel17::Ticket epoch;
        const Phase phase;
        const Owners ids;
        Input(accel17::Ticket e,Phase p,Owners&& v):epoch(e),phase(p),ids(std::move(v)){}
    };
    std::shared_ptr<const Input> input;
    // Pool::blocks sizes its result vector on the submitting thread. Keep
    // this vector pointer-sized and initialize each table on its worker.
    using Table=std::unique_ptr<const Block>;
    std::vector<Table> blocks;
    OwnerIndex(std::shared_ptr<const Input> snapshot,std::vector<Table>&& tables):
        input(std::move(snapshot)),blocks(std::move(tables)){}
public:
    // The second snapshot may only be taken after all first-phase callbacks.
    // Unknown mutations or missing identities require a linear traversal.
    static std::future<Ready> prepare(accel17::Pool& pool,accel17::Ticket epoch,Phase phase,Owners ids){
        if(!epoch.owner || epoch.stale() || ids.empty() || ids.size()>500000)return {};
        auto data=std::make_shared<const Input>(epoch,phase,std::move(ids));
        return pool.blocks(epoch,true,data->ids.size(),width,[data](size_t begin,size_t end){
            auto block=std::make_unique<Block>();
            // Reverse insertion preserves source order for collisions and duplicates.
            for(auto i=end;i>begin;){
                --i;
                auto id=data->ids[i];
                if(!id)continue;
                auto& head=block->heads[Block::bucket(*id)];
                block->next[i-begin]=head;
                head=uint16_t(i-begin+1);
            }
            return Table(std::move(block));
        },[data](std::vector<Table> tables)->Ready{
            return Ready(new OwnerIndex(data,std::move(tables)));
        });
    }
    static Ready take(std::future<Ready>& job){
        if(!job.valid() || job.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
        try{
            auto view=job.get();
            if(view && !view->input->epoch.stale())return view;
        }catch(...){ /* The normal traversal remains available. */ }
        return {};
    }
    // Called on the collecting thread. The callback receives the original
    // position, and must reload the source entry as in P110. Never replay a
    // callback after mutation. The return value is the first unprocessed
    // ordinal for a linear fallback, or count if the phase is complete.
    template<class Visit>
    static unsigned visit(Ready view,accel17::Ticket current,Phase phase,unsigned count,Id owner,Visit visitRow){
        if(!view)return 0;
        const auto& data=*view->input;
        if(data.phase!=phase || count!=data.ids.size() || current.owner!=data.epoch.owner ||
           current.value!=data.epoch.value || data.epoch.stale())return 0;
        unsigned resume=0,base=0;
        const auto bucket=Block::bucket(owner);
        for(const auto& table:view->blocks){
            const auto& block=*table;
            if(data.epoch.stale())return resume;
            for(unsigned pos=block.heads[bucket];pos;pos=block.next[pos-1]){
                const auto i=base+pos-1;
                if(*data.ids[i]!=owner)continue;
                visitRow(i);
                resume=i+1;
                if(data.epoch.stale())return resume;
            }
            base+=width;
        }
        return count;
    }
};
}
