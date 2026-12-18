// Compare identical immutable inputs. Only the lab waits on futures.
// Timings exclude fixture creation, process startup and pool construction.
#include "config.hpp"
#include "catalog/background17.h"
#include "catalog/captions018.h"
#include "catalog/display018.h"
#include <random>
namespace {
using namespace app;
using namespace opening018;
using accel17::Pool;
using accel17::Ticket;
Words makeRows(unsigned n,unsigned unique){
    Words rows;
    for(unsigned i=0;i<n;++i){
        auto id=i%unique;
        rows.push_back(id?L"Модель / Actor / \U0001f680 / "+std::to_wstring(id):L"");
    }
    std::shuffle(rows.begin(),rows.end(),std::mt19937(12345));
    return rows;
}
bool selected(const W& name){
    return FindStringOrdinal(FIND_FROMSTART,name.c_str(),-1,L"actor / \U0001f680 / 1",-1,TRUE)>=0;
}
void verify(Pool& pool){
    for(auto count:{1024u,2048u,2049u,4097u,10142u,50000u}){
        for(auto distinct:{1u,17u,count/2,count/2+1,count}){
            DisplayIndex original;
            original.names=makeRows(count,distinct);
            original.build({});
            auto result=DisplayIndex::parallel(pool,{},Words(original.names)).get();
            require(bool(result)==!original.first.empty(),"Fallback mismatch");
            if(!result)continue;
            require(result->first==original.first && result->group==original.group &&
                    result->names==original.names,"Order or duplicates");
            require(DisplayIndex::search(pool,{},result,selected).get()==original.matches({},selected),"Selection");
        }
    }
    auto epoch=std::make_shared<std::atomic<uint64_t>>(2);
    require(!DisplayIndex::parallel(pool,{epoch,1},makeRows(4096,1024)).valid(),"Obsolete task");
    Display view;
    auto rows=makeRows(6720,2000);
    for(int test=0;test<4;++test){
        view.begin();
        for(unsigned i=0;i<rows.size();++i){
            if(test==3 && !i)continue;
            view.capture(i,rows[i].c_str());view.capture(i,rows[i].c_str());
            require(view.startWorkers()==(i==(test==3?512u:511u)),"Startup threshold");
        }
        auto queued=view.finish(&pool);
        if(test==3){require(!queued,"Incomplete capture accepted");continue;}
        require(queued==rows.size() && view.repeats==rows.size(),"Snapshot count");
        if(test==1)view.begin();
        else for(int i=0;i<1000 && !view.ready();++i)Sleep(1);
        require(view.prepared()==(test==1?0u:unsigned(rows.size())),"Ready checkpoint");
        auto copy=rows;
        if(test==2)copy.front()+=L"X";
        require(bool(view.verified(copy))==(test==0),"Stale snapshot accepted");
    }
    Captions bank;
    for(unsigned i=0;i<Captions::batchSize;++i)
        bank.add(pool,std::make_shared<const W>(L"Name"+std::to_wstring(i)));
    require(bank.submitted==1,"Missing caption dispatch");
    // All these labels have identical hint slots. Require an actual worker hit.
    for(int i=0;i<1000 && bank.hits==bank.nearby;++i){
        bank.find(L"Name1000");bank.find(L"Name1100");Sleep(1);
    }
    require(bank.hits>bank.nearby,"No worker result");
    for(unsigned i=0;i<Captions::batchSize;++i){
        auto text=L"Name"+std::to_wstring(i);
        auto label=bank.find(text);
        require(label && *label==text,"Caption mismatch");
    }
    auto saved=bank.find(L"Name1");
    bank.clear();
    require(!bank.find(L"Name1") && saved && *saved==L"Name1","Generation reset");
    require(!bank.find(L"NAME1"),"Case change");
    for(unsigned i=0;i<Captions::batchSize;++i)bank.add(pool,saved);
    bank.clear();
    require(!bank.find(*saved),"Late completion");
    bank.streaming();
    auto key=[](int i){return L"Класс / "+std::to_wstring(i+10000)+L"/Unit";};
    for(int i=0;i<8192;++i){
        bank.add(pool,std::make_shared<const W>(key(i)));
        auto hit=bank.find(key(i/3));
        if(hit)require(*hit==key(i/3),"Partial publication");
    }
    for(int i=0;i<500 && !bank.find(key(42));++i)Sleep(1);
    auto first=bank.find(key(42));
    require(first && *first==key(42) && bank.hits>bank.nearby && bank.submitted>0,"Streaming lookup");
    for(int i=0;i<512;++i){
        auto label=bank.find(key(i));
        require(label && *label==key(i),"First batch lost");
    }
    bank.clear();
    require(!bank.find(key(42)) && *first==key(42),"Retained label after reset");
    for(int round=0;round<4;++round){
        for(int i=0;i<512;++i)bank.add(pool,std::make_shared<const W>(key(i)));
        bank.clear();
        require(!bank.find(key(82)),"Stale epoch");
    }

}
void sample(const char* label,unsigned n,unsigned width,int rep,Pool& pool){
    auto rows=makeRows(n,n/3);
    DisplayIndex serial;
    serial.names=rows;
    Words copy=rows;
    DisplayIndex::Result parallel;
    double build[2]{},lookup[2]{};
    std::vector<int> matches[2];
    for(int k=0;k<2;++k){
        int arm=(rep+k)%2;
        auto t=Clock::now();
        if(arm)parallel=DisplayIndex::parallel(pool,{},std::move(copy)).get();
        else serial.build({});
        build[arm]=ms(t);
        t=Clock::now();
        if(arm)matches[arm]=DisplayIndex::search(pool,{},parallel,selected).get();
        else matches[arm]=serial.matches({},selected);
        lookup[arm]=ms(t);
    }
    require(parallel && serial.group==parallel->group && serial.first==parallel->first &&
            matches[0]==matches[1],"Different results");
    std::cout<<label<<','<<n<<','<<width<<','<<rep<<','<<build[0]<<','<<build[1]<<','
             <<lookup[0]<<','<<lookup[1]<<','<<matches[0].size()<<'\n';
}
}
int main(int argc,char** argv){
    try{
        int pairs=argc==2?std::stoi(argv[1]):0;
        require(pairs>=0 && pairs<=50,"paralleltest018 [0..50]");
        bool rejected=false;
        try{Pool tooMany(17);}catch(const std::invalid_argument&){rejected=true;}
        require(rejected,"Pool bound");
        std::cout<<"dataset,rows,workers,pair,serial_build_ms,parallel_build_ms,serial_search_ms,parallel_search_ms,hits\n";
        for(unsigned width:{1u,2u,4u,8u,12u,16u}){
            Pool pool(width);
            require(pool.metrics().lanes==width,"Pool size");
            verify(pool);
            pool.adapt(90,65,false,false);
            require(pool.metrics().lanes==(std::max)(1u,width/2),"Load response");
            std::cerr<<"verified "<<width<<" workers, peak "<<pool.metrics().high<<'\n';
        }
        for(int i=1;i<=pairs;++i){
            for(int j=0;j<2;++j){
                unsigned width=(i+j)%2?8u:16u;
                Pool pool(width);
                sample("Actors",6720,width,i,pool);
                sample("Models",10142,width,i,pool);
                sample("Large",50000,width,i,pool);
            }
            Sleep(40);
        }
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
