#pragma once
#include "scheduler17.h"
#include <string>
#include <string_view>
#include <unordered_map>

namespace opening018 {
// The only cross-thread values are immutable, reference-counted captions.
// Identical text never implies identical items, parents, sort order or IDs.
class Captions {
public:
    using Label=std::shared_ptr<const std::wstring>;
private:
    using Table=std::unordered_map<std::wstring_view,Label>;
    using Batch=std::vector<Label>;
    accel17::Epoch version;
    Batch buffer;
    std::future<Table> building;
    Table ready;
    unsigned check=0;
    void poll(){
        if(building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            ready=building.get();
    }
public:
    unsigned hits=0,submitted=0,missed=0;
    void clear(){
        if(version)++*version;
        buffer.clear();ready.clear();building={};
        check=hits=submitted=missed=0;
    }
    ~Captions(){if(version)++*version;}
    Label find(std::wstring_view text){
        if(!(check++%32))poll();
        auto it=ready.find(text);
        if(it==ready.end())return {};
        ++hits;
        return it->second;
    }
    void add(accel17::Pool& pool,Label label){
        if(!label || label->size()>510)return;
        buffer.push_back(std::move(label));
        if(buffer.size()<1024)return;
        poll();
        if(building.valid()){buffer.clear();++missed;return;}
        if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
        auto batch=std::make_shared<const Batch>(std::move(buffer));
        buffer.clear();
        building=pool.blocks({version,version->load()},true,batch->size(),256,
            [batch](size_t a,size_t b){
                Table t;
                t.reserve(b-a);
                for(auto i=a;i<b;++i)t.try_emplace(*(*batch)[i],(*batch)[i]);
                return t;
            },[](std::vector<Table> chunks){
                Table t;
                t.reserve(1024);
                for(auto& c:chunks)t.merge(c);
                return t;
            });
        if(building.valid())++submitted;
        else ++missed;
    }
};
}
