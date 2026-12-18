#pragma once
#include "scheduler17.h"
#include "p279_17.h"

namespace opening018 {
// Precondition: each source bucket appears in its actual traversal order.
// Equal hashes must stay in that order. Entries never contain an editor pointer.
class ActivationIndex {
    struct Entry {uint32_t hash,position;};
    using Results=std::vector<accel17::Hit>;
    std::shared_ptr<const accel17::Rows> rows;
    accel17::Ticket generation;
    std::vector<uint32_t> offsets;
    std::vector<Entry> entries;
    uint32_t mask=0;
    struct Tagged {
        uint64_t token;
        uint32_t hash;
        uint16_t ordinal,next;
    };
    static_assert(sizeof(Tagged)==16);
    static constexpr uint16_t end=65535;
    std::vector<uint16_t> heads;
    std::vector<Tagged> tagged;
    accel17::Hit lookup(const accel17::Key& key)const{
        auto slot=key.hash&mask;
        if(!heads.empty()){
            // A missing token requires the byte comparison in P269. Reject the
            // entire speculative batch in this case, never report a false miss.
            if(!key.token)throw std::invalid_argument("untagged query");
            for(auto i=heads[slot];i!=end;i=tagged[i].next){
                auto& item=tagged[i];
                if(item.hash==key.hash && item.token==key.token)return item.ordinal;
            }
            return {};
        }
        for(auto i=offsets[slot];i<offsets[slot+1];++i){
            auto e=entries[i];
            if(e.hash!=key.hash)continue;
            auto& row=(*rows)[e.position];
            if(accel17::equal(row.key,key))return row.ordinal;
        }
        return {};
    }
public:
    using Queries=std::vector<accel17::Key>;
    ActivationIndex(std::shared_ptr<const accel17::Rows> input,accel17::Ticket ticket):
        rows(std::move(input)),generation(ticket){
        if(!rows || rows->size()>65535 || !ticket.owner || ticket.stale())
            throw std::invalid_argument("invalid registry snapshot");
        // Compact, stable counting sort. Fill from the back so the end
        // offsets become starts. No cursor vector or per-key allocation.
        uint32_t count=16;
        while(count<rows->size() && count<16384)count*=2;
        mask=count-1;
        offsets.assign(count+1,0);
        entries.resize(rows->size());
        for(auto& row:*rows)++offsets[row.key.hash&mask];
        for(unsigned i=1;i<=count;++i)offsets[i]+=offsets[i-1];
        for(unsigned i=unsigned(rows->size());i;--i){
            auto hash=(*rows)[i-1].key.hash;
            entries[--offsets[hash&mask]]={hash,i-1};
        }
        if(ticket.stale())throw std::runtime_error("registry changed");
    }
    // Only for snapshots whose rows AND requests all carry nonzero, stable
    // identity tokens. Capture in original traversal order on the owner thread.
    template<class Visit>
    ActivationIndex(size_t expected,accel17::Ticket ticket,Visit visit):generation(ticket){
        if(!expected || expected>end || !ticket.owner || ticket.stale())
            throw std::invalid_argument("invalid tagged registry");
        uint32_t count=16;
        while(count<expected && count<16384)count*=2;
        mask=count-1;
        heads.assign(count,end);
        tagged.reserve(expected);
        visit([&](uint32_t hash,uint64_t token,uint16_t ordinal){
            if(!token || tagged.size()==expected)throw std::invalid_argument("incomplete identity");
            tagged.push_back({token,hash,ordinal,end});
        });
        if(tagged.size()!=expected || ticket.stale())throw std::runtime_error("registry changed");
        for(size_t i=tagged.size();i;--i){
            auto& e=tagged[i-1];
            auto& head=heads[e.hash&mask];
            e.next=head;
            head=uint16_t(i-1);
        }
    }
    size_t bytes()const{
        return entries.capacity()*sizeof(Entry)+offsets.capacity()*sizeof(uint32_t)+
               heads.capacity()*sizeof(uint16_t)+tagged.capacity()*sizeof(Tagged);
    }
    class Batch {
        accel17::Ticket ticket;
        Results results;
    public:
        Batch()=default;
        Batch(accel17::Ticket generation,Results values):ticket(generation),results(std::move(values)){}
        bool valid()const{return ticket.owner && !ticket.stale();}
        // Only consume on the original thread, before any mutation or callback.
        // Recheck the epoch for every result. An empty hit is not permission to insert.
        bool read(size_t i,accel17::Hit& hit)const{
            if(!valid() || i>=results.size())return false;
            hit=results[i];
            return true;
        }
    };
    static auto query(accel17::Pool& pool,std::shared_ptr<const ActivationIndex> self,
                      std::shared_ptr<const Queries> keys){
        if(!self || !keys || keys->empty() || keys->size()>500000)
            throw std::invalid_argument("invalid query size");
        auto epoch=self->generation;
        auto out=std::make_shared<Results>(keys->size());
        return pool.blocks(epoch,true,keys->size(),256,
            [self,keys,out](size_t a,size_t b){
                for(auto i=a;i<b;++i)(*out)[i]=self->lookup((*keys)[i]);
                return b;
            },[out,epoch](std::vector<size_t>){return Batch{epoch,std::move(*out)};});
    }
};
}
