#include "config.hpp"
#include "reports019.hpp"
#include "walk_report019.hpp"
#include "archive019.hpp"
#include "data_checks019.hpp"
#include "population_checks019.hpp"
#include "fill_checks019.hpp"
#include "catalog/trees019.h"
#include "catalog/dependencies019.h"
#include "catalog/routes019.h"
#include "catalog/scheduler17.h"
using namespace app;
using namespace opening019;
namespace {
int checked=0;
void check(bool ok,const char* why){require(ok,why);++checked;}
#include "matrix_checks.hpp"
void checkTrees(Pool& pool){
    Ticket t{std::make_shared<std::atomic<uint64_t>>(1),1};
    auto rows=std::make_shared<TreeRows19>();
    for(unsigned i=1;i<=513;++i)
        rows->push_back({i==1?0u:1u,L"item"+std::to_wstring(i%17),{1,1},i%3});
    auto index=LayoutIndex19::build(pool,t,rows).get();
    require(index->dependents.at(1).size()==1026 && index->byCaption.at(L"item1").front()==1 &&
        index->byCaption.at(L"item1").back()==511 && index->byType.at(0).back()==513,"Tree index");
    require(index->links[1].first==2 && index->links[1].last==513,"Root range");
    for(unsigned i=2;i<=513;++i){
        auto r=index->links[i];
        require(r.previous==(i==2?0:i-1) && r.next==(i==513?0:i+1) && r.parent==1 && !r.first,"Tree links");
    }
    auto broken=std::make_shared<TreeRows19>(*rows);
    broken->back().parent=513;
    bool caught=false;
    try{TriggerLibraryIndex19::build(pool,t,broken).get();}catch(const std::invalid_argument&){caught=true;}
    require(caught,"Cycle not rejected");
    TreeCheck19 shadow(false);
    for(const auto& row:*rows)shadow.parents.push_back(row.parent);
    shadow.seal(&pool);
    shadow.pending.wait(); // Standalone test only.
    shadow.verify(256,257,1);shadow.verify(257,256,3);shadow.verify(257,1,2);
    shadow.verify(1,2,0);shadow.verify(1,3,0);
    require(shadow.hits==4 && shadow.errors==1,"Shadow navigation proof");
    auto parents=std::make_shared<TreeIndex19::Parents>();
    std::vector<TreeLink19> expected(514);
    for(uint32_t pos=1;pos<=513;++pos){
        uint32_t parent=pos<7?0:(pos%5==1?pos-1:pos%7);
        parents->push_back(parent);
        auto& dst=expected[pos];
        auto& p=expected[parent];
        dst.parent=parent;
        dst.previous=p.last;
        if(p.last)expected[p.last].next=pos;
        else p.first=pos;
        p.last=pos;
    }
    auto nav=TriggerLibraryIndex19::linksOnly(pool,t,parents).get();
    require(nav && !nav->rows && nav->byCaption.empty() && nav->dependents.empty(),"Unused tree data");
    for(size_t i=0;i<expected.size();++i){
        auto& x=expected[i];auto& y=nav->links.at(i);
        require(x.parent==y.parent && x.first==y.first && x.last==y.last &&
            x.previous==y.previous && x.next==y.next,"Cross-block navigation order");
    }
    auto invalid=std::make_shared<TreeIndex19::Parents>(*parents);
    invalid->at(256)=257;
    caught=false;
    try{LayoutIndex19::linksOnly(pool,t,invalid).get();}catch(const std::invalid_argument&){caught=true;}
    require(caught,"Navigation cycle not rejected");
    std::cout<<"trees: 513 nodes, duplicate labels, 2570 ordered link checks, invalid parent and mismatch OK\n";
}
void checkMap(Pool& pool){
    using D=DocumentDependencyIndex19;
    D::Source source{"base","hash-a","ruRU","settings",1},other=source;
    other.layer=2;
    std::vector<D::Request> requests={{source,{}},{other,{0}},{source,{0,1}}};
    auto plan=D::build(requests);
    require(plan && plan->unique.size()==2 && plan->order==std::vector<uint32_t>{0,1,0} &&
            plan->dependents.at(0)==std::vector<uint32_t>{1,2},"Layer order");
    std::atomic<unsigned> reads{0};
    Ticket t{std::make_shared<std::atomic<uint64_t>>(1),1};
    auto result=plan->prepare(pool,t,[&](const D::Source& s){++reads;return s.layer;}).get();
    require(reads==2 && result.size()==3 && result[0]==result[2] && *result[1]==2,"Duplicate reads");
    requests[2].source.locale="enUS";
    require(D::build(requests)->unique.size()==3,"Locale mismatch");
    requests[0].requiresEarlier={2};
    require(!D::build(requests),"Cycle accepted");
    requests[0].requiresEarlier={99};
    require(!D::build(requests),"Unknown dependency accepted");
    std::cout<<"map model: 3 requests -> 2 reads, original layer order and cycle fallback OK\n";
}
void verifyCore(){
    require(std::size(routes)==95 && lookup(0)==nullptr,"Incomplete P1005 routes");
    uint32_t previous=0;
    for(auto& row:routes){
        require(row.first>=previous && row.end>row.first && lookup(row.first)==&row &&
            lookup(row.end-1)==&row && opening019::primary(row.end)!=&row,"Ambiguous unwind ranges");
        previous=row.end;
    }
    previous=0;
    for(auto& fragment:fragments){
        auto owner=opening019::primary(fragment.owner);
        require(owner && owner->first==fragment.owner && previous<=fragment.first &&
                fragment.end>fragment.first && lookup(fragment.first)==owner && lookup(fragment.end-1)==owner,
                "Invalid chained function fragment");
        previous=fragment.end;
    }
    require(lookup(0x51CB00)==lookup(0x51C950) && lookup(0x3B4FCB)==lookup(0x3B4670) &&
            lookup(0x6393AA)==lookup(0x639050),"Missed active function bodies");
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
    std::cout<<"core: 95 entries, 132 chained ranges, 2 Data routes, fixed 8, 32/28, cancellation OK\n";
}
}
int wmain(int argc,wchar_t** argv){
    try{
        Words a(argv+1,argv+argc);
        if(a.size()==5 && a[0]==L"profile" && a[1]==L"--scenario"){
#ifdef SC2_V20
            if(a[3]==L"--rvas")return reports020::window(a[2],a[4],std::cout);
#endif
            if(a[3]==L"--hot")return reports019::historical(a[2],a[4],std::cout);
            if(a[3]==L"--stacks")return reports019::stacks(a[2],a[4],std::cout);
        }
        if((a.size()==3 || (a.size()==5 && a[3]==L"--marks")) && a[0]==L"profile" && a[1]==L"--scenario")
            return reports019::profile(a[2],a.size()==5?Path(a[4]):Path(),std::cout);
        if(a==Words{L"gate"} || a==Words{L"compare",L"--suite",L"all"}){
            auto root=home().parent_path();
#ifdef SC2_V22
            return reports019::evaluate(a[0]==L"gate",env(L"SC2_V22_FIXTURES",(root/L"fixtures").wstring()),
                env(L"SC2_V22_SERIES",(root/L"series").wstring()),std::cout);
#elif defined(SC2_V21)
            return reports019::evaluate(a[0]==L"gate",env(L"SC2_V21_FIXTURES",(root/L"fixtures").wstring()),
                env(L"SC2_V21_SERIES",(root/L"series").wstring()),std::cout);
#elif defined(SC2_V20)
            return reports019::evaluate(a[0]==L"gate",env(L"SC2_V20_FIXTURES",(root/L"fixtures").wstring()),
                env(L"SC2_V20_SERIES",(root/L"series").wstring()),std::cout);
#else
            return reports019::evaluate(a[0]==L"gate",env(L"SC2_V19_FIXTURES",(root/L"fixtures").wstring()),
                env(L"SC2_V19_SERIES",(root/L"series").wstring()),std::cout);
#endif
        }
        if(a.size()==3 && (a[0]==L"pair-report" || a[0]==L"pair-phases"))
            return pilot::pairFolders(a[1],a[2],a[0]==L"pair-phases");
        if(a.size()==2 && a[0]==L"walk-report")return walkReport19::report(a[1],std::cout);
        if(a==Words{L"verify"}){
            walkReport19::verify();
            verifyCore();reports019::verifyReports();verifyMatrix();
            std::cout<<"matrix: "<<checked<<" synthetic pilot and release-boundary checks OK\n";
        }
        else if(a.size()!=3 || a[0]!=L"replay" || a[1]!=L"--workers" ||
            std::find(widths.begin(),widths.end(),a[2])==widths.end())
            throw std::invalid_argument("Expected verify or replay --workers N");
        const auto workers=a.size()==3?std::stoul(a[2]):2u;
        if(workers>8)require(env(L"SC2_V18_STABLE_HOST")==L"1","Wide experiments paused");
        accel17::Pool pool(workers,32,workers==8);
        checkData(pool);
        PopulationReplay19::run(pool);
        checkFillLabels(pool);
        checkTrees(pool);
        checkMap(pool);
        auto schema=env(L"SC2_SCHEMA19");
        if(!schema.empty())checkSchema(pool,schema);
        else for(auto file:{L"schema-983a694e.csv",L"schema-ff3a6b4d.csv"})
            checkSchema(pool,home().parent_path()/file);
        return 0;

    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}
}
