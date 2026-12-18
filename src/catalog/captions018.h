#pragma once
#include "scheduler17.h"
#include "text_slots018.h"
#include <array>
#include <string>
#include <string_view>

namespace opening018 {
// The only cross-thread values are immutable, reference-counted captions.
// Identical text never implies identical items, parents, sort order or IDs.
class Captions {
public:
    using Label=std::shared_ptr<const std::wstring>;
    static constexpr unsigned batchSize=2048;
private:
    using Batch=std::vector<Label>;
    struct Index {
        const Batch labels;
        TextSlots slots;
        explicit Index(Batch&& batch):labels(std::move(batch)),slots(labels.size()){}
        std::wstring_view operator()(unsigned i)const{return *labels[i];}
    };
    using Ready=std::shared_ptr<const Index>;
    // Short-range repeats can be used before the first full batch is ready.
    // These are UI-owned references. A collision only evicts a hint.
    std::array<Label,128> recent{};
    static unsigned hint(std::wstring_view key)noexcept{
        if(key.empty())return 0;
        return (unsigned(key.size())*17+key.front()*7+key[key.size()/2]*31+key.back())&127;
    }
    accel17::Epoch version;
    Batch buffer;
    std::future<Ready> building;
    Ready ready;
    unsigned check=0;
    void poll(){
        if(building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            ready=building.get();
    }
public:
    unsigned hits=0,submitted=0,missed=0,nearby=0;
    void clear(){
        if(version)++*version;
        buffer.clear();ready.reset();building={};recent.fill({});
        check=hits=submitted=missed=nearby=0;
    }
    ~Captions(){if(version)++*version;}
    Label find(std::wstring_view text){
        auto& last=recent[hint(text)];
        if(last && text==*last){++hits;++nearby;return last;}
        if(!(check++%32))poll();
        if(!ready)return {};
        auto id=ready->slots.find(text,*ready);
        if(!id)return {};
        ++hits;
        last=ready->labels[id-1];
        return last;
    }
    void add(accel17::Pool& pool,Label label){add(&pool,std::move(label));}
    void add(accel17::Pool* pool,Label label){
        if(!label || label->size()>510)return;
        recent[hint(*label)]=label;
        if(!buffer.capacity())buffer.reserve(batchSize);
        // While the asynchronous pool starts, remember the first batch only.
        // The next miss can submit it. Never allocate an unbounded backlog.
        if(buffer.size()<batchSize)buffer.push_back(std::move(label));
        if(buffer.size()<batchSize || !pool)return;
        poll();
        if(building.valid()){buffer.clear();++missed;return;}
        if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
        auto index=std::make_shared<Index>(std::move(buffer));
        buffer.clear();
        building=pool->blocks({version,version->load()},true,index->labels.size(),128,
            [index](size_t a,size_t b){
                for(auto i=a;i<b;++i)index->slots.intern(unsigned(i),*index);
                return b;
            },[index](std::vector<size_t>)->Ready{return index;});
        if(building.valid())++submitted;
        else ++missed;
    }
};
}
