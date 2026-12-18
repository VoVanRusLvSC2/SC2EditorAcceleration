// Standalone replay. Only this harness consumes futures synchronously.
#include "config.hpp"
#include "catalog/data_sort98745.h"
#include <fstream>
#include <sstream>
using namespace app;
using namespace data98745;
namespace {
constexpr uint64_t seed=14695981039346656037ull;
void update(uint64_t& h,unsigned i){h=(h^i)*1099511628211ull;}
unsigned key(unsigned i,unsigned n,unsigned pattern){
    switch(pattern){
        case 0:return i;
        case 1:return n-i;
        case 2:return 0;
        case 3:return (i*17+i/3)%7;
        default:return (i*2654435761u)>>16;
    }
}
void golden(const Path& file){
    std::ifstream in(file);
    std::string line;
    require(bool(std::getline(in,line)),"Missing sort evidence");
    std::set<std::pair<unsigned,unsigned>> identities;
    while(std::getline(in,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        unsigned n,p,c;uint64_t wanted,expected;
        require(bool(row>>n>>p>>c>>wanted>>expected) && n<=257 && p<=4 && identities.emplace(n,p).second,"Invalid case");
        uint64_t trace=seed,hash=seed;
        unsigned calls=0;
        auto order=sortOrdinals(n,[&](unsigned a,unsigned b){
            ++calls;update(trace,a);update(trace,b);
            return int(key(a,n,p))-int(key(b,n,p));
        });
        for(auto id:order)update(hash,id);
        if(hash!=wanted || trace!=expected || calls!=c){
            std::cerr<<n<<" pattern "<<p<<" expected "<<c<<" got "<<calls<<" order "<<(hash==wanted)<<"\n";
            throw std::runtime_error("98745 order or comparison sequence changed");
        }
    }
    require(identities.size()==75 && in.eof(),"Missing sort cases");
}
OrderResult baseline(const SortInput& input){
    SortPlan plan(input);
    uint64_t calls=0;
    auto order=sortOrdinals(input.count(),[&](unsigned a,unsigned b){
        ++calls;
        return plan.compare(input.at(a),input.at(b));
    });
    return {1,std::move(order),calls};
}
OrderResult scheduled(accel17::Pool& pool,std::shared_ptr<const SortInput> s){
    auto epoch=std::make_shared<std::atomic<uint64_t>>(1);
    auto splitJob=prepareOrder(pool,{epoch,1},std::move(s));
    require(splitJob.valid(),"Full queue");
    auto finish=splitJob.get();
    require(finish.valid(),"Full merge queue");
    return finish.get();
}
void sameOrder(const OrderResult& a,const OrderResult& b){
    require(b.generation==a.generation && b.comparisons==a.comparisons && b.order==a.order,"Parallel mismatch");
}
void verify(accel17::Pool& pool){
    require(columnKinds(0)==std::vector<Ordinal>{1} && columnKinds(0x78)==std::vector<Ordinal>({0,1,2,3,4}),"Logical columns");
    auto data=std::make_shared<SortInput>();
    data->kinds=columnKinds(0x30);
    for(unsigned i=0;i<2300;++i){
        data->objects.push_back({std::string("a\0",2)+std::to_string(i%13),std::to_string(i%9),i%7,i});
        data->filter.push_back((i*37)%1200);
    }
    for(bool up:{true,false})for(unsigned col=0;col<=data->kinds.size();++col){
        data->ascending=up;data->primary=col;
        auto ref=baseline(*data);
        auto copy=std::make_shared<const SortInput>(*data);
        sameOrder(ref,scheduled(pool,copy));
        for(size_t i=1;i<ref.order.size();++i){
            auto& a=data->at(ref.order[i-1]);auto& b=data->at(ref.order[i]);
            int v=col==1?int(a.sourceRank)-int(b.sourceRank):col==2?int(a.number)-int(b.number):
                  col==3?a.extra.compare(b.extra):0;
            if(!v)v=a.name.compare(b.name);
            require(up?v<=0:v>=0,"Wrong key precedence");
        }
    }
    data->primary=0;
    data->filter.assign(5000,0);
    sameOrder(baseline(*data),scheduled(pool,std::make_shared<const SortInput>(*data)));
    auto epoch=std::make_shared<std::atomic<uint64_t>>(2);
    require(!prepareOrder(pool,{epoch,1},data).valid(),"Stale ticket");
    data->filter[155]=2400;
    bool refused=false;
    try{scheduled(pool,data);}catch(const std::out_of_range&){refused=true;}
    require(refused,"Invalid source mapping");
}
std::shared_ptr<const SortInput> load(const Path& root,const std::string& sample){
    auto input=std::make_shared<SortInput>();
    input->kinds=columnKinds(0);
    input->primary=1;
    if(sample=="Actors" || sample=="Models" || sample=="Units"){
        unsigned n=sample=="Actors"?6720u:sample=="Models"?10142u:1097u;
        for(unsigned i=0;i<n;++i){
            auto v=key(i,n,4);
            input->objects.push_back({"Object_"+std::to_string(v%2048),"Group_"+std::to_string(v%61)});
        }
    }else{
        std::ifstream in(root/(sample+".tsv"));
        std::string row;
        while(std::getline(in,row)){
            auto a=row.find('\t'),b=row.find('\t',a+1),c=row.find('\t',b+1);
            require(a<b && b<c && c!=row.npos && input->count()<500000,"Bad TSV");
            input->objects.push_back({row.substr(b+1,c-b-1),row.substr(a+1,b-a-1)});
        }
        require(in.eof() && input->count()>0,"No TSV");
    }
    return input;
}
}
int wmain(int argc,wchar_t** argv){
    try{
        require(argc==4,"sorttest018 GOLDEN TSV_DIR PAIRS");
        golden(argv[1]);
        auto reps=std::stoi(argv[3]);
        require(reps>=0 && reps<=50,"Bounded run");
        std::cout<<"dataset,rows,workers,pair,parallel_first,serial_ms,parallel_ms,comparisons,order_fnv\n";
        for(unsigned width:{1u,2u,4u,8u}){
            accel17::Pool pool(width);
            verify(pool);
            if(!reps)continue;
            for(auto sample:{"Units","Actors","Models","DustlineJunction","NightfallEvacuation","DangerZone"}){
                auto input=load(argv[2],sample);
                for(int rep=0;rep<reps;++rep){
                    OrderResult serial{},parallel{};double times[2]{};
                    for(int i=0;i<2;++i){
                        auto arm=(i+rep)%2;
                        auto start=Clock::now();
                        if(arm)parallel=scheduled(pool,input);else serial=baseline(*input);
                        times[arm]=ms(start);
                    }
                    sameOrder(serial,parallel);
                    uint64_t h=seed;
                    for(auto id:serial.order)update(h,id);
                    std::cout<<sample<<","<<input->count()<<","<<width<<","<<rep+1<<","<<rep%2<<","
                             <<times[0]<<","<<times[1]<<","<<serial.comparisons<<","<<h<<"\n";
                }
            }
        }
        std::cerr<<"Verified 75 emulated sort traces and 4 pool widths\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
