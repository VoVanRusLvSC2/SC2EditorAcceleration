// Functional checks only. No Editor, files, window creation or timing loop.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "catalog/captions018.h"
#include "catalog/row_cells018.h"
#include "catalog/band_recycle018.h"
#include "catalog/row_bounds018.h"
#include "catalog/tree_cpu018.h"
#include "catalog/display018.h"
#include <iostream>

namespace {
using namespace opening018;
void check(bool ok,const char* why){
    if(!ok)throw std::runtime_error(why);
}
auto make(const wchar_t* s){return std::make_shared<const std::wstring>(s);}

void capacity(){
    // One worker and a FIFO barrier, only in this test. Never time a fill.
    accel17::Pool pool(1);
    Display display;
    display.begin(true);
    display.announce(50001);
    check(!display.needsPool(),"unbounded count");
    display.announce(2048);
    display.stage(nullptr);
    check(display.needsPool(),"cold pool");
    display.stage(&pool);
    display.announce(8192);
    check(!display.needsPool(),"duplicate announcement");
    pool.submit({},true,[]{return true;}).get();
    for(int i=0;i<2048;++i)display.capture(i,i%2?L"A":L"B");
    check(display.finish(&pool)==2048 && display.usedRows && display.usedTables,"staged storage");
    pool.submit({},true,[]{return true;}).get();
    check(display.prepared()==2048,"prepared display");
    display.begin(true);
    for(int i=2048;i--;)display.capture(i,i%2?L"A":L"B");
    check(!display.finish(&pool) && display.reused && display.indexed,"parallel reuse");
    display.begin(true);
    display.announce(2048);display.stage(&pool);
    pool.submit({},true,[]{return true;}).get();
    for(int i=0;i<1024;++i)display.capture(i,L"Y");
    check(display.finish(&pool)==1024 && !display.usedTables,"overestimate");
    pool.submit({},true,[]{return true;}).get();
    check(bool(display.verified(DisplayIndex::Names(1024,L"Y"))),"wrong actual length");
    display.begin();
    display.announce(1024);display.stage(&pool);
    display.capture(1024,L"last");
    check(!display.eligible() && !display.finish(&pool),"incomplete estimate");
    display.begin();
    check(!display.needsPool() && !display.usedRows && !display.prepared(),"reset");
}
void reuse(){
    accel17::Pool pool(1);
    Display display;
    const auto drain=[&]{pool.submit({},true,[]{return true;}).get();};
    DisplayIndex::Names names(1024);
    for(int i=0;i<1024;++i)names[i]=i%3==0?L"Model":i%3==1?L"Actor":L"";
    auto fill=[&](bool enabled=true){
        display.begin(enabled);
        for(int i=int(names.size());i--;)display.capture(i,names[i].c_str());
    };
    fill();
    check(display.finish(&pool)==1024,"initial capture");
    drain();
    display.begin(true);
    display.announce(2048);display.stage(&pool);
    for(int i=0;i<1024;++i)display.capture(i,names[i].c_str());
    display.capture(1,L"Actor");
    check(!display.finish(&pool) && display.reused && display.indexed && display.repeats==1 &&
          display.retained==1024 && !display.usedRows && !display.usedTables,"complete reuse");
    auto held=display.verified(names);
    check(held && held->first.size()==3 && held->group[1023]==0,"preserved order");
    fill();
    check(!display.retained && display.finish(&pool)==1024,"immutable search snapshot");
    drain();
    names[1]=L"actor";
    fill();
    check(display.finish(&pool)==1024 && !display.reused && display.retained==1023,"one changed");
    drain();
    fill();
    display.capture(7,L"");display.capture(7,L"Actor");
    check(display.finish(&pool)==1024 && !display.reused,"transient change");
    drain();
    display.boundary();
    fill();
    check(!display.retained && display.finish(&pool)==1024,"interaction");
    drain();
    display.begin(true);
    for(int i=1;i<1024;++i)display.capture(i,names[i].c_str());
    check(!display.finish(&pool) && !display.reused && !display.prepared(),"hole");
    check(held->names[1]==L"Actor","borrowed mutable result");
    for(int i=0;i<1024;++i)names[i]=std::to_wstring(i);
    fill();
    check(display.finish(&pool)==1024,"unique names");
    drain();
    check(!display.prepared(),"must not publish incomplete groups");
    fill();
    check(!display.finish(&pool) && display.reused && !display.indexed &&
          !display.verified(names),"plain reuse");
    fill(false);
    check(!display.retained && display.finish(&pool)==1024,"opt out");
    drain();
    fill();
    check(!display.retained && !display.finish(nullptr),"no pool");
}
void moduleRows(){
    using Label=CaptionDirectory::Label;
    struct Row {unsigned parent;Label text;};
    struct Edge {unsigned parent,previous,depth; Label initial;};
    std::vector<Row> previous;
    unsigned shared=0,created=0;
    auto read=[&](unsigned i,unsigned parent,std::wstring_view value){
        return rowCaption(previous,i,parent,value,shared,[&](){
            ++created;return std::make_shared<const std::wstring>(value);
        });
    };
    for(unsigned i=0;i<4;++i)previous.push_back({1,read(i,1,i==3?L"":L"Label")});
    auto cached=previous[0].text;
    check(created==4 && !shared,"first fill");
    check(read(0,1,L"Label")==cached && !previous[0].text,"move exact label");
    check(read(0,1,L"Label")!=cached,"do not dereference consumed hint");
    check(*read(1,1,L"label")==L"label" && *read(2,2,L"Label")==L"Label","text or parent changed");
    check(read(3,1,L"")->empty() && shared==2 && created==7,"empty label");
    std::cout<<"tree edge="<<sizeof(Edge)<<" row="<<sizeof(Row)<<'\n';
}
void siblings(){
    struct Model {
        bool valid=true;
        struct Row {unsigned parent=0;};
        struct Link {unsigned first=0,next=0;};
        std::array<Row,4> rows{};
        std::array<Link,4> links{};
    } model;
    struct Tree {
        bool flat=false,clearing=false;
        unsigned module=1;
        Model* model=nullptr;
        struct Slot {bool actual=false,open=false;unsigned previous=0;};
        std::array<Slot,4> slots{};
        unsigned key(unsigned i)const{return 100+i;}
        unsigned index(unsigned id)const{return id-100;}
        bool owns(unsigned id)const{return index(id)<slots.size();}
    } t;
    t.model=&model;
    for(unsigned i=1;i<4;++i)model.rows[i].parent=1;
    model.links[0].first=101;
    model.links[1].next=102;
    t.slots[2].previous=2;
    unsigned out=999;
    check(previousVirtual(t,101u,out) && !out,"head");
    check(previousVirtual(t,102u,out) && out==101,"sibling");
    t.module=2;
    model.links[1].next=103;
    model.links[3].next=102;
    check(!previousVirtual(t,102u,out),"middle insertion must invalidate hint");
    t.slots[2].previous=4;t.slots[3].previous=2;
    check(previousVirtual(t,102u,out) && out==103 && previousVirtual(t,103u,out) && out==101,
          "relinked siblings");
    model.links[0].first=102;
    model.links[2].next=101;
    model.links[3].next=0;
    check(previousVirtual(t,102u,out) && !out && !previousVirtual(t,101u,out),"reordered");
    t.slots[1].previous=3;
    model.rows[2].parent=4;
    check(!previousVirtual(t,101u,out),"wrong parent");
    model.rows[2].parent=1;
    t.slots[1].actual=true;
    check(!previousVirtual(t,101u,out),"native item");
    t.slots[1].actual=false;
    t.clearing=true;
    check(!previousVirtual(t,101u,out),"reset");
    t.clearing=false;
    check(!previousVirtual(t,99u,out) && !previousVirtual(t,100u,out),"generation and root");
}
void cells(){
    RowBand band;
    check(!band.slot(0,0,true) && !band.slot(128,1,true) && !band.slot(0,7,true),"grid bounds");
    check(!band.slot(0,1,false),"lazy band");
    auto* a=band.slot(127,1,true);
    check(a && !a->matches(L"") && !a->generation,"new cell");
    a->assign(L"",{});
    check(a->matches(L"") && !band.slot(127,2,false),"empty or unused");
    auto source=make(L"Actors");
    std::weak_ptr<const std::wstring> life=source;
    a->assign(*source,source);
    source.reset();
    auto* b=band.slot(127,6,true);
    check(a==band.slot(127,1,false) && b!=a && !life.expired(),"stable pooled cell");
    check(a->matches(L"Actors") && !a->matches(L"actors") && !b->matches(L"Actors"),"exact match");
    std::wstring longText(128,L'X');
    a->assign(longText,{});
    check(life.expired() && a->matches(longText) && !a->matches(longText+L"X"),"owned fallback");
    a->assign(L"Models",{});
    check(a->matches(L"Models") && !band.slot(0,1,false)->matches(L"Models"),"independent rows");
    struct OldCell {unsigned long long generation;std::wstring text;RowCell::Label shared;};
    const auto oldBytes=128*6*sizeof(OldCell);
    const auto one=sizeof(RowBand)+128*sizeof(RowCell);
    const auto full=sizeof(RowBand)+128*6*sizeof(RowCell);
    check(full<oldBytes && one*5<oldBytes,"band size");
    std::cout<<"grid band: old="<<oldBytes<<" one="<<one<<" full="<<full<<'\n';
}
void bounds(){
    RowBounds runs;
    RECT value{};
    auto rect=[](int n){return RECT{-30,n*19-120,210,n*19-101};};
    for(int i=0;i<130;++i)runs.record(1,i,rect(i));
    for(auto i:{0,64,128,129}){
        auto expected=rect(i);
        check(runs.find(1,i,value) && value.top==expected.top && value.bottom==expected.bottom &&
              value.left==-30 && value.right==210,"observed rectangle");
    }
    check(!runs.find(1,130,value) && !runs.find(1,WPARAM(-1),value) && !runs.find(2,1,value),"no extrapolation");
    runs.record(2,8,rect(8));runs.record(2,7,rect(7));runs.record(2,5,rect(5));
    check(runs.find(2,7,value) && value.top==13 && !runs.find(2,6,value) && !runs.find(1,1,value),
          "descending or missing row");
    runs.record(2,4,RECT{0,1,80,40});
    check(runs.find(2,4,value) && value.bottom==40 && value.left==0,"changed geometry");
    runs.record(3,2,RECT{0,LONG_MIN,8,LONG_MAX});
    check(runs.find(3,2,value) && value.top==LONG_MIN && value.bottom==LONG_MAX,"coordinate overflow");
    for(unsigned i=0;i<5;++i)runs.record(4,i*3,rect(3*i));
    check(!runs.find(4,0,value) && runs.find(4,12,value) && !runs.find(4,11,value),"range eviction");
}
void queueWidth(){
    // Two sleeping jobs keep both lanes occupied without any CPU load.
    // Leave one queue entry for a two-part request, then none for the next.
    using namespace std::chrono_literals;
    accel17::Pool pool(2,2);
    std::promise<void> release;
    auto gate=release.get_future().share();
    std::promise<void> entered1,entered2;
    auto f1=entered1.get_future(),f2=entered2.get_future();
    auto first=pool.submit({},true,[&entered1,gate]{entered1.set_value();gate.wait();return 1;});
    auto second=pool.submit({},true,[&entered2,gate]{entered2.set_value();gate.wait();return 2;});
    const auto both=f1.wait_for(2s)==std::future_status::ready && f2.wait_for(2s)==std::future_status::ready;
    auto queued=pool.submit({},true,[]{return 3;});
    auto group=[&]{
        return pool.independent({},true,4,[](size_t i,size_t){return i;},
            [](std::vector<size_t> v){return v;});
    };
    auto partial=group();
    auto full=group();
    release.set_value();
    check(both && first.get()==1 && second.get()==2 && queued.get()==3,"queue control");
    check(partial.valid() && partial.wait_for(2s)==std::future_status::ready &&
          partial.get()==std::vector<size_t>{0,1,2,3},"one free slot must complete all parts");
    check(!full.valid(),"full queue exceeded");
}
void stage(){
    accel17::Pool pool(1);
    auto drain=[&]{pool.submit({},false,[]{return true;}).get();};
    FirstBands bands;
    bands.announce(50001);
    check(!bands.observe(1),"invalid capacity");
    bands.announce(1024);
    check(!bands.observe(0) && !bands.observe(7),"invalid staged column");
    for(unsigned i=1;i<=32;++i)check(bands.observe(i%2?1:4)==(i==32),"sampling");
    bands.start(nullptr);
    check(!bands.offered(),"cold submission");
    bands.start(&pool);
    drain();
    check(bands.offered()==7 && !bands.take(5),"column inference");
    for(unsigned i=0;i<7;++i){
        auto page=bands.take(1);
        check(page && page->slot(7,4,false) && !page->slot(7,3,false) &&
              !page->slot(0,1,false)->generation,"unexpected column contents");
    }
    check(bands.taken()==7 && !bands.take(1),"double handoff");
    bands.reset();
    check(!bands.offered() && !bands.taken(),"stale telemetry");
    CaptionPages pages;
    pages.prepare(&pool,2);
    drain();
    auto label=pages.make(L"immutable label");
    for(unsigned i=0;i<128;++i)pages.make(L"entry");
    check(pages.taken()==2,"caption handoff");
    pages.reset();
    check(!pages.taken() && *label==L"immutable label","caption lifetime");

    std::promise<void> release;
    auto stalled=pool.submit({},true,[f=release.get_future()]{f.wait();return true;});
    pages.prepare(&pool,2);
    auto local=pages.make(L"immediate fallback");
    auto used=pages.taken();
    pages.reset();
    release.set_value();
    drain();
    check(stalled.get() && !used && !pages.offered() && *local==L"immediate fallback","cancelled supply");
}
void bands(){
    accel17::Pool pool(1);
    BandRecycle cache;
    BandRecycle::Pages rows{};
    auto fill=[&]{
        auto label=make(L"Actors");
        for(unsigned i=0;i<8;++i){
            auto& row=rows[3*i];
            row=std::make_unique<RowBand>();
            auto cell=row->slot(7,3,true);
            cell->assign(*label,label);cell->generation=71;
            row->slot(32,1,true)->assign(L"private",nullptr);
        }
        return std::weak_ptr<const std::wstring>(label);
    };
    auto life=fill();
    check(!cache.retire(rows,nullptr) && rows[0] && !life.expired(),"cold fallback");
    check(cache.retire(rows,&pool)==8 && !rows[0],"detached pages");
    pool.submit({},false,[]{return true;}).get();
    check(life.expired(),"retained document reference");
    for(unsigned i=0;i<8;++i){
        auto page=cache.take();
        check(bool(page),"missing clean page");
        auto cell=page->slot(7,3,false);
        auto local=page->slot(32,1,false);
        check(cell && !cell->generation && cell->value.index()==0 &&
              local && local->value.index()==0 && !page->slot(0,6,false),"stale cell");
    }
    check(!cache.take() && cache.recycled==8,"page reused twice");
    fill();
    check(cache.retire(rows,&pool)==8,"next fill");
    cache.boundary();
    pool.submit({},false,[]{return true;}).get();
    check(!cache.take(),"interaction retained result");
    rows[0]=std::make_unique<RowBand>();
    check(!cache.retire(rows,&pool) && rows[0],"small fill");
    // Hold the only worker to force a genuinely late result. Always
    // release it before assertions, even when the policy changes.
    std::promise<void> release;
    auto gate=release.get_future().share();
    auto held=pool.submit({},true,[gate]{gate.wait();return true;});
    fill();
    auto first=cache.retire(rows,&pool);
    auto late=cache.take();
    fill();
    auto second=cache.retire(rows,&pool);
    release.set_value();
    held.get();
    check(first==8 && !late && !second && rows[0],"late batch fallback");
}
void directory(){
    CaptionDirectory d;
    auto first=make(L"Модель");
    const auto empty=d.reservedBytes();
    check(d.append(first),"first");
    auto page=d.reservedBytes();
    check(page>empty && !d.find(*first),"early lookup");
    for(unsigned i=1;i<256;++i)check(d.append(make(L"A")),"append");
    check(d.reservedBytes()==page,"page grew early");
    check(d.append(make(L"Actor")) && d.reservedBytes()>page,"second page");
    d.prepare();
    check(!d.find(*first),"unpublished value");
    d.publish(256);
    d.publish(0);
    d.prepare();
    check(d.find(*first)==first,"second block must preserve publication");
    check(d.find(L"Модель")==first && !d.find(L"модель"),"case");
    auto actor=d.find(L"Actor");
    check(actor && *actor==L"Actor" && !d.find(L"A"),"selective publication");
    // Publishing the same text twice must preserve exact matching.
    d.publish(1);d.publish(2);
    check(d.find(L"A") && !d.find(L"AA"),"duplicate");
    CaptionDirectory next;
    auto newer=make(L"Actor");
    check(next.append(newer),"new label");
    next.prepare();next.publish(0);
    unsigned carried=0;
    check(CaptionDirectory::findAcross(L"Actor",&next,&d,carried)==newer && !carried,"current wins");
    check(CaptionDirectory::findAcross(*first,&next,&d,carried)==first && carried==1,"prior hit");
    check(!CaptionDirectory::findAcross(L"actOr",&next,&d,carried) && carried==1,"cross case");
    for(unsigned i=257;i<512;++i)check(d.append(first),"append after publish");
    const auto previous=32768*sizeof(CaptionDirectory::Label)+65536*sizeof(std::atomic<unsigned>);
    check(d.reservedBytes()<previous,"allocation regression");
    std::cout<<"reserved: empty="<<empty<<" one="<<page<<" at512="<<d.reservedBytes()
             <<" old_arrays="<<previous<<'\n';
}
void packedTree(){
    CaptionDirectory::Label kept;
    {
        CaptionDirectory packed(true),references;
        check(!references.store(L"mixed") && !packed.append(make(L"mixed")),"mixed page kinds");
        check(!packed.store(std::wstring(511,L'X')) && !packed.size(),"long label");
        for(unsigned i=0;i<512;++i){
            auto label=packed.store(i?L"":L"Before");
            check(label && references.append(label),"indexed page");
            if(!i)kept=label;
        }
        check(!packed.find(L"Before"),"early tree label");
        packed.prepare();references.prepare();
        packed.publish(256);packed.publish(0);packed.publish(1);
        check(packed.find(L"Before")==kept && !packed.find(L"before") &&
              packed.find(L"")->empty(),"exact empty label and case");
        const auto old=references.reservedBytes()+512*sizeof(std::wstring);
        check(packed.reservedBytes()<old,"no storage reduction");
        std::cout<<"tree captions 512: separate="<<old<<" packed="<<packed.reservedBytes()<<'\n';
    }
    check(kept && *kept==L"Before","page outlives directory");
    accel17::Pool pool(1);
    Captions bank;
    check(!bank.pack(&pool,L"no"),"nonstreaming");
    bank.streaming();
    auto first=bank.pack(nullptr,L"x1value");
    for(unsigned i=1;i<512;++i)check(bool(bank.pack(&pool,L"x2value")),"pack tree");
    pool.submit({},true,[]{return true;}).get();
    check(bank.submitted==1 && bank.queued()==512 && bank.find(*first)==first &&
          bank.hits==1 && !bank.nearby,"worker lookup");
    bank.clear();
    auto newer=bank.pack(nullptr,*first);
    check(newer && newer!=first && *newer==*first && bank.find(*first)==newer,"new generation");
}
void functional(){
    accel17::Pool pool(2);
    Captions bank;
    bank.streaming();
    // Equal length, first, middle and last characters force a recent-hint
    // collision. Only the worker index can supply the first caption.
    auto first=make(L"x1value"),later=make(L"x2value");
    bank.add(pool,first);
    for(unsigned i=1;i<511;++i)bank.add(pool,later);
    check(bank.submitted==0 && !bank.find(*first),"short fill");
    bank.add(pool,later);
    check(bank.submitted==1 && bank.queued()==512,"first batch");
    auto second=make(L"x3value");
    bank.add(pool,second);
    for(unsigned i=1;i<512;++i)bank.add(pool,later);
    check(bank.submitted==2 && bank.queued()==1024,"short fill second batch");
    static_assert(Captions::threshold(1024)==1024 && Captions::threshold(2048)==2048);

    using namespace std::chrono_literals;
    auto limit=std::chrono::steady_clock::now()+2s;
    while(!bank.find(*first) || !bank.find(*second)){
        check(std::chrono::steady_clock::now()<limit,"publication");
        Sleep(5);
    }
    check(bank.hits>bank.nearby && bank.find(*first)==first,"worker result");
    check(bank.find(*second)==second,"second worker result");
    bank.closeFill();
    check(!bank.queued() && !bank.staged() && bank.find(*first)==first && bank.carried==1,"two fills");
    check(!bank.find(L"X1value"),"exact carry");
    bank.discardPrevious();
    check(!bank.find(*second),"paint discards previous fill");
    bank.closeFill();
    check(!bank.find(*first),"expired hints");
    bank.clear();
    check(!bank.queued() && !bank.find(*second),"stale range");
    check(!bank.find(*first) && bank.staged()==0 && *first==L"x1value","reset");
    pool.adapt(90,60,false,false);
    auto single=pool.submit({},true,[]{return 17;});
    check(single.wait_for(2s)==std::future_status::ready && single.get()==17,"restricted wake");
    pool.adapt(0,0,false,false);
    auto task=pool.submit({},true,[]{return 19;});
    check(task.wait_for(2s)==std::future_status::ready && task.get()==19,"single wake");
}
}
int main(){
    try{capacity();reuse();moduleRows();siblings();cells();bounds();queueWidth();stage();bands();directory();packedTree();functional();std::cout<<"OK offline functional checks\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
