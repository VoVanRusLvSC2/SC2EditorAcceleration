// Offline comparison against the recovered traversal, on small value fixtures.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "catalog/owners018.h"
#include "catalog/data_index17.h"
#include "live110.hpp"
#include <iostream>

namespace {
using Index=opening018::OwnerIndex;
using Phase=Index::Phase;
using Epoch=accel17::Epoch;
using namespace live110;
using namespace std::chrono_literals;
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
Epoch makeEpoch(){return std::make_shared<std::atomic<uint64_t>>(1);}
accel17::Ticket ticket(const Epoch& e){return {e,e->load()};}
Index::Ready ready(std::future<Index::Ready> job){
    // Only the test waits. The UI would continue linearly if not ready.
    check(job.valid() && job.wait_for(2s)==std::future_status::ready,"missing index");
    auto result=Index::take(job);
    check(bool(result),"failed preparation");
    return result;
}
struct Example {
    View source{};
    Row rows[24]{};
    Row* slots[24]{};
    Key keys[4]{};
    Epoch a=makeEpoch(),b=makeEpoch();
    bool change;
    std::vector<uint64_t> events;
    explicit Example(bool mutate):change(mutate){
        for(unsigned i=0;i<24;++i){
            rows[i].handle=100+i;
            rows[i].owner=(i%3)?7:2;
            rows[i].key=keys+i%4;
            slots[i]=rows+i;
        }
        keys[3].tag=2;
        slots[4]=nullptr;
        slots[5]=slots[1];
        source.first={6,{},slots};
        source.second={6,{},slots+12};
    }
    void first(U* h){
        events.push_back(*h);
        if(change && *h==101){
            ++*a;
            source.first.rows=slots+6;
            source.first.count=0; // the loop has already latched 6
            ++*b;
            source.second.count=5; // must be captured later
        }
    }
    bool equal(Key* k,Key*){
        events.push_back(300+uint64_t(k-keys));
        if(change && source.second.rows==slots+12){
            ++*b;
            source.second.rows=slots+18;
            source.second.count=1;
        }
        return true;
    }
    void second(Row* r){events.push_back(400+r->handle);}
    void indexed(accel17::Pool& pool){
        auto phase=[&](Array& src,Phase stage,const Epoch& e,auto apply){
            const auto count=src.count;
            Index::Owners owners(count);
            auto captured=ticket(e);
            for(unsigned i=0;i<count;++i)if(src.rows[i])owners[i]=src.rows[i]->owner;
            auto view=ready(Index::prepare(pool,captured,stage,std::move(owners)));
            const auto start=Index::visit(view,ticket(e),stage,count,7,apply);
            check(change?start==2:start==count,"incorrect resume point");
            for(auto i=start;i<count;++i)if(src.rows[i] && src.rows[i]->owner==7)apply(i);
        };
        phase(source.first,Phase::First,a,[&](unsigned i){first(&source.first.rows[i]->handle);});
        phase(source.second,Phase::Second,b,[&](unsigned i){
            auto key=source.second.rows[i]->key;
            auto match=keys;
            if(key==match || (key && key->tag==match->tag && equal(key,match)))
                second(source.second.rows[i]);
        });
    }
};
void dependencies(accel17::Pool& pool){
    using Catalog=accel17::DataCatalogIndex17;
    Catalog::Snapshot s;
    s.complete=true;s.revision=88;
    s.objects.resize(64);
    s.objects[3].parent=2;
    s.objects[4].parent=3;
    s.objects[5].references={2,2,4};
    s.objects[2].references={5};
    s.objects[6].references={7};
    auto data=std::make_shared<const Catalog::Snapshot>(s);
    std::vector<Catalog::Part> parts;
    parts.push_back(Catalog::prepare(s,0,4,{}));
    parts.push_back(Catalog::prepare(s,4,64,{}));
    Catalog serial(data,std::move(parts),{});
    auto index=Catalog::parallel(pool,data,{}).get();
    check(serial.children==index.children && serial.reverse==index.reverse,"direct graph ordering");
    check(index.affected({5,5},88)==Catalog::Positions({2,3,4,5}),"sparse cycle and shared descendants");
    check(index.affected({7,5,7},88)==Catalog::Positions({2,3,4,5,6,7}),"dense traversal");
    check(!index.affected({1},87) && !index.affected({64},88),"invalid revision or ordinal");
    s.objects[2].references.push_back(64);
    bool rejected=false;
    try{Catalog::parallel(pool,std::make_shared<const Catalog::Snapshot>(s),{}).get();}
    catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"invalid reference");
}
void verify(){
    accel17::Pool pool(2);
    dependencies(pool);
    for(bool change:{false,true}){
        Example stock(change),candidate(change);
        visit(stock.source,7,stock.keys,stock);
        candidate.indexed(pool);
        check(stock.events==candidate.events,"callback order or source reload");
    }
    auto e=makeEpoch();
    Index::Owners ids(514);
    ids[0]=0;ids[2]=9;ids[511]=0;ids[512]=0;ids[513]=0;
    auto view=ready(Index::prepare(pool,ticket(e),Phase::First,std::move(ids)));
    std::vector<unsigned> positions;
    auto push=[&](unsigned i){positions.push_back(i);};
    check(Index::visit(view,ticket(e),Phase::First,514,0,push)==514 &&
          positions==std::vector<unsigned>({0,511,512,513}),"block boundaries or null row");
    positions.clear();
    check(!Index::visit(view,ticket(e),Phase::Second,514,0,push),"phase");
    check(!Index::visit(view,ticket(makeEpoch()),Phase::First,514,0,push),"wrong collection");
    check(!Index::visit(view,ticket(e),Phase::First,513,0,push),"count");
    auto stale=ticket(e);
    ++*e;
    check(!Index::visit(view,stale,Phase::First,514,0,push) && positions.empty(),"in-place mutation");
    check(!Index::prepare(pool,stale,Phase::First,{1}).valid(),"stale dispatch");
    std::promise<Index::Ready> pending;
    auto job=pending.get_future();
    check(!Index::take(job) && job.valid(),"pending must not wait");
    pending.set_value(view);
    check(!Index::take(job),"late completion");
}
}
int main(){
    try{verify();std::cout<<"OK Data dependency graphs, P110 callbacks, mutation and phase boundaries\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
