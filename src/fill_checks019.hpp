#pragma once
#include "catalog/fill_labels019.h"
#include "catalog/read019.h"
#include "catalog/data019.h"
namespace opening018 {
struct CaptionProof19 {
    static void settle(Captions& c){
        for(auto& job:c.pending)if(job.valid())job.get();
    }
};
}
namespace opening019 {
inline void checkVirtualText19(){
    using app::require;
    using Label=opening018::Captions::Label;
    FillLabels19 flow;
    unsigned builds=0;
    auto build=[&](std::wstring_view value)->Label{
        ++builds;return std::make_shared<const std::wstring>(value);
    };
    for(auto text:{std::wstring(),std::wstring(L"Имя"),std::wstring(L"A\U0001F642B"),std::wstring(510,L'x')}){
        auto label=build(text);
        auto before=builds;
        for(int n:{1,2,3,4,5,511}){
            std::array<wchar_t,512> expected{},actual{};
            actual.fill(L'!');expected.fill(L'!');
            wcsncpy_s(expected.data(),size_t(n),text.c_str(),_TRUNCATE);
            require(flow.readVirtual(label,actual.data(),n) && !wcscmp(actual.data(),expected.data()) &&
                actual[n]==L'!',"Virtual label length or terminator");
        }
        require(flow.writeVirtual(label,text.c_str(),build) && before==builds,"Rebuilt unchanged text");
        require(!flow.writeVirtual(label,std::wstring(511,L'q').c_str(),build) &&
            *label==text && before==builds,"Long text must fall back");
        require(!flow.writeVirtual(label,L"new",[](auto){return Label{};}) && *label==text,
            "Lost prior text after failure");
        require(flow.writeVirtual(label,L"new",build) && *label==L"new" && before+1==builds,"Rename");
        wchar_t sentinel=L'!';
        require(!flow.readVirtual(label,&sentinel,0) && sentinel==L'!',"Zero-size target");
    }
    require(flow.virtualSame==4 && flow.virtualWrites==4 && flow.virtualReads==24,"Virtual label counters");
    std::cout<<"virtual labels: 24 bounded reads, 4 unchanged writes, 4 renames, "
                "empty text, UTF-16 and failure fallback OK\n";
}
inline void checkFillLabels(Pool& pool){
    using app::require;
    checkVirtualText19();
    {
        ReportCount19 count;
        auto stamp=count.epoch;
        require(count.lookup()<0 && count.observe(stamp,10142) && count.lookup()<0 &&
                count.observe(stamp,10142),"Missing row count confirmations");
        for(unsigned i=1;i<=64;++i)require(count.lookup()==(i==64?-1:10142),"Row count sentinel");
        count.invalidate();
        require(count.observe(stamp,10142) && count.lookup()<0 && !count.confirmations,"Reentrant count");
        require(count.observe(count.epoch,6720) && !count.observe(count.epoch,6719) &&
                count.disabled && count.lookup()<0,"Count mismatch retained");
        struct Row {unsigned parent;};
        struct Link {unsigned first,next;};
        struct TestTree {std::vector<Row> rows;std::vector<Link> links;};
        TestTree mock{{{0},{1},{1},{7}},{{2,0},{0,3},{0,0},{0,0}}};
        unsigned result=0;
        auto read=[&](size_t i,WPARAM mode){
            return readLink19(mock,i,mode,result,[](unsigned pos){return pos+1;});
        };
        require(read(0,TVGN_CHILD) && result==2 && read(1,TVGN_NEXT) && result==3 &&
                read(2,TVGN_PARENT) && result==1 && read(0,TVGN_PARENT) && !result &&
                !read(0,TVGN_CARET) && !read(3,TVGN_PARENT) && !read(4,TVGN_NEXT),"Virtual navigation");
        std::cout<<"hot reads: report size, sentinel, mutation and sibling fallback OK\n";
    }
    opening018::Captions bank;
    bank.streaming();
    bank.earlyPages();
    FillLabels19 labels;
    std::wstring a=L"abXcd",b=L"afXcd";
    auto first=labels.intern(bank,nullptr,1,a);
    auto second=labels.intern(bank,nullptr,1,b);
    require(first!=second && *first==a && *second==b,"Colliding caption hint");
    for(unsigned i=0;i<32;++i){
        auto label=labels.intern(bank,nullptr,1,i%2?b:a);
        require(label==(i%2?second:first),"Repeated column label allocated");
    }
    require(labels.stored==2 && labels.reused==32,"Per-channel accounting");
    require(!labels.intern(bank,&pool,1,std::wstring(511,L'x')),"Oversized caption");
    auto embedded=labels.intern(bank,&pool,1,std::wstring(L"A\0B",3));
    require(embedded && embedded->size()==3,"Embedded zero lost");
    auto empty=labels.intern(bank,&pool,2,L"");
    require(empty && empty->empty(),"Empty caption");
    for(unsigned i=0;i<252;++i){
        auto text=std::to_wstring(i);
        auto label=labels.intern(bank,&pool,i%6,text);
        require(label && *label==text,"Published wrong text");
    }
    require(bank.queued()==256 && bank.submitted==1,"First page did not reach workers");
    opening018::CaptionProof19::settle(bank);
    for(unsigned i=0;i<3;++i){
        labels.reset();bank.closeFill();
        require(labels.intern(bank,&pool,1,a)==first && labels.intern(bank,&pool,1,b)==second &&
            bank.carried==2 && !bank.staged(),"Prior directory lost or reallocated text");
        require(!bank.find(L"AbXcd"),"Carried label changed case");
    }
    labels.reset();bank.closeFill();
    require(!bank.find(a),"Unbounded directory lifetime");
    labels.reset();bank.clear();
    require(*first==a && *second==b && !labels.reused && !bank.staged(),"Page lifetime");
    auto after=labels.intern(bank,&pool,1,a);
    require(after!=first && *after==a,"Value carried to another document");
    TextMetrics19 metrics;
    metrics.use=true;
    auto epoch=metrics.generation();
    metrics.remember(a,81,epoch);
    for(unsigned i=0;i<16;++i){
        require(!metrics.reusable(metrics.lookup(a)),"Premature width reuse");
        metrics.confirm();
    }
    for(unsigned i=17;i<=32;++i)
        require(metrics.reusable(metrics.lookup(a))==(i!=32),"Width sentinel cadence");
    require(!metrics.reusable(metrics.lookup(b)),"Width alias");
    metrics.invalidate();
    metrics.remember(a,81,epoch);
    require(!metrics.lookup(a),"Width survived DPI change");
    metrics.remember(a,97,metrics.generation());
    require(!metrics.reusable(metrics.lookup(a)),"Epoch retained confirmations");
    metrics.invalidate(false);
    metrics.remember(a,98,metrics.generation());
    for(unsigned i=0;i<17;++i)metrics.confirm();
    require(!metrics.reusable(metrics.lookup(a)),"Layout transition permitted stale width");
    auto data=app::parse({L"--mode",L"Experimental",L"--enable",L"data-flow19",L"data-width19"});
    auto tree=app::parse({L"--mode",L"Experimental",L"--enable",L"tree-flow19",L"trigger-tree"});
    require(data.has(L"data-labels") && data.has(L"data-visible") && data.has(L"opening-pool") &&
        data.flags().at(L"SC2_V19_POOL")==L"1" && !data.has(L"layout-tree") &&
        tree.has(L"trigger-tree") && !tree.has(L"layout-tree") && tree.has(L"captions") &&
        !tree.has(L"data-labels") && tree.flags().at(L"SC2_V19_TREE_FLOW")==L"1","Mixed module policy");
    bool refused=false;
    try{app::parse({L"--mode",L"Experimental",L"--enable",L"opening19",L"data-width19"});}
    catch(const std::invalid_argument&){refused=true;}
    require(refused,"Shadow and active width policy mixed");
    std::cout<<"labels: 34 alternating reads, 2 allocations of text, 32 immediate hits, "
                "first 256 captions dispatched, 3 adjacent passes, width sentinels and scope OK\n";
}
}
