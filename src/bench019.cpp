#include "config.hpp"
#include "catalog/routes019.h"
#include "catalog/scheduler17.h"
using namespace app;
using namespace opening019;
namespace {
void verifyCore(){
    require(std::size(routes)==95 && lookup(0)==nullptr,"Incomplete P1005 routes");
    uint32_t previous=0;
    for(auto& row:routes){
        require(row.first>=previous && row.end>row.first && lookup(row.first)==&row &&
            lookup(row.end-1)==&row && lookup(row.end)!=&row,"Ambiguous unwind ranges");
        previous=row.end;
    }
    require(!lookup(0x2DB1790) && lookup(0x2DAA920) && origin(0x6393AF) && origin(0x63A8C8),
        "Mixed 97563/98745");
    auto automatic=parse({});
    require(automatic.workers==8 && !automatic.extension() && parse({L"--mode",L"Original"}).workers==0,
        "Unvalidated Auto or modified Original");
    auto trial=parse({L"--mode",L"Experimental",L"--enable",L"routes19"});
    require(trial.workers==8 && trial.flags().at(L"SC2_V19_POOL")==L"0","Tracing started a worker pool");
    accel17::Pool pool(8,32,true);
    pool.adapt(90,80,true,true);
    require(pool.metrics().lanes==8 && pool.capacity(true)==32 && pool.capacity(false)==28,"Pool policy");
    auto owner=std::make_shared<std::atomic<uint64_t>>(2);
    require(!pool.submit({owner,1},true,[]{return 0;}).valid(),"Obsolete task accepted");
    auto f=pool.blocks({owner,2},true,1024,128,[](size_t a,size_t b){return b-a;},
        [](std::vector<size_t> blocks){size_t n=0;for(auto size:blocks)n+=size;return n;});
    require(f.valid() && f.get()==1024,"Missing block");
    std::cout<<"core: 95 ranges, 2 Data routes, fixed 8, 32/28, cancellation OK\n";
}
}
int wmain(int argc,wchar_t** argv){
    try{
        Words a(argv+1,argv+argc);
        if(a==Words{L"verify"}){verifyCore();return 0;}
        throw std::invalid_argument("Expected verify");
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}
}
