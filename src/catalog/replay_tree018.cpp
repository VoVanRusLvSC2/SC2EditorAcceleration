// Standalone CPU checks, no editor process, HWND or renderer.
#include "tree_cpu018.h"
#include "objects945.hpp"
#include <chrono>
#include <cstdio>
#include <set>
#include <random>

using namespace opening018;
using Clock=std::chrono::steady_clock;
static void check(bool ok){if(!ok)throw std::runtime_error("differential mismatch");}
static void verifySlots(){
    FirstFree index;
    constexpr unsigned limit=1u<<18;
    for(unsigned i=0;i<limit;++i)check(index.claim()==i);
    bool rejected=false;
    try{index.claim();}catch(const std::length_error&){rejected=true;}
    check(rejected && !index.release(limit));
    std::set<unsigned> freeSet;
    for(auto i:{limit-1,4096u,63u,64u,4095u,0u,102400u}){
        check(index.release(i) && !index.release(i));
        freeSet.insert(i);
    }
    std::mt19937 rng(18);
    for(unsigned i=0;i<100000;++i){
        if(freeSet.empty() || (rng()&1)){
            unsigned slot=rng()%limit;
            check(index.release(slot)==freeSet.insert(slot).second);
        }else{
            check(index.claim()==*freeSet.begin());
            freeSet.erase(freeSet.begin());
        }
    }
    for(auto i:freeSet)check(index.claim()==i);
    index.reset();
    check(!index.release(0) && index.claim()==0);
}

static void verifyMetrics(){
    TextMetrics m(1);
    TextMetrics::Size size;
    int calls=0;
    auto measure=[&](std::wstring_view s,TextMetrics::Size& out){
        ++calls;
        if(s.empty())return false;
        if(s==L"changed")m.invalidate();
        out={int(s.size()),calls};
        return true;
    };
    auto query=[&](std::wstring_view s){return m.get(s,size,measure);};
    check(query(L"abc") && query(L"abc") && size.cx==3 && calls==1);
    check(query(L"xyz") && query(L"abc") && calls==3);
    m.invalidate();
    check(query(L"abc") && calls==4);
    check(!query(L"") && !query(L"") && calls==6);
    check(query(L"changed") && query(L"changed") && calls==8);
    std::wstring longText(511,L'a');
    check(query(longText) && query(longText) && calls==10);
}

struct Service {
    struct Result {bool found; cache945::Word prior; std::int64_t order;};
    int writes=0,closes=0,stores=0,updates=0;
    bool opened=true,ok=true;
    Result lookup(unsigned id){return {id==1,42,99};}
    void update(cache945::Entry& e){check(e.prior==42 && e.order==99);++updates;}
    void store(cache945::Entry&){++stores;}
    bool open(){return opened;}
    bool setDword(unsigned v){check(v==1);++writes;return ok;}
    bool close(){++closes;return true;}
};
static void verifyPublish(){
    cache945::Cache c;
    Service s;
    cache945::Entry a{1,0},b{2,0};
    c.publish(a,s);
    c.publish(b,s);
    s.ok=false;
    c.publish(b,s);
    check(c.level==2 && c.error==207 && s.writes==3 && s.closes==3);
    s.opened=false;
    c.publish(b,s);
    check(c.error==203 && s.writes==3 && s.stores==4 && s.updates==1);
}
struct Row {unsigned char busy,pad[47];};
static_assert(sizeof(Row)==48);
static double elapsed(Clock::time_point start){
    return std::chrono::duration<double,std::micro>(Clock::now()-start).count();
}
template<bool fast>
static double allocSlots(unsigned n){
    std::vector<Row> rows(n);
    std::vector<unsigned> results(n);
    auto start=Clock::now();
    FirstFree index;
    unsigned count=0;
    for(unsigned k=0;k<n;++k){
        unsigned i=0;
        if constexpr(fast)i=index.claim();
        else{
            while(i<count && rows[i].busy)++i;
            if(i==count)++count;
        }
        rows[i].busy=1;
        results[k]=i;
    }
    auto us=elapsed(start);
    for(unsigned i=0;i<n;++i)check(rows[i].busy && results[i]==i);
    return us;
}
template<bool fast>
static double labels(const std::vector<std::wstring>& strings){
    std::vector<CaptionPages::Label> refs(strings.size());
    auto start=Clock::now();
    CaptionPages pages;
    for(unsigned i=0;i<strings.size();++i){
        auto s=strings[i].c_str();
        if constexpr(fast)refs[i]=pages.make(s);
        else refs[i]=std::make_shared<const std::wstring>(s);
    }
    pages.reset();
    auto us=elapsed(start);
    auto next=pages.make(L"new");
    check(*next==L"new");
    for(unsigned i=0;i<strings.size();++i)check(*refs[i]==strings[i]);
    return us;
}
int main(){
    struct Link {std::intptr_t param=0; bool known=false;} link;
    std::intptr_t value=-1;
    virtualParam(link,value,false);
    check(value==0 && !link.known);
    for(auto x:{0LL,-1LL,0x100000123LL}){
        value=x;
        virtualParam(link,value,true);
        value=77;
        virtualParam(link,value,false);
        check(link.known && value==x);
    }
    struct Slot { int image=0,selected=0;bool icons=false; } slot;
    struct Item { int iImage=0,iSelectedImage=0; } item;
    for(auto i:{0,1,-1,65536}){
        item={i,i+7};
        virtualIcons(slot,item,true);
        item={};
        virtualIcons(slot,item,false);
        check(slot.icons && item.iImage==i && item.iSelectedImage==i+7);
    }
    CaptionPages pages;
    struct Text {CaptionPages::Label text;} row{pages.make(L"node")};
    auto old=row.text;
    unsigned builds=0;
    auto make=[&](std::wstring_view name){++builds;return pages.make(name);};
    check(virtualText(row,L"node",make) && !builds && old==row.text);
    check(virtualText(row,L"",make) && builds==1 && row.text->empty());
    std::wstring longLabel(510,L'я');
    check(virtualText(row,longLabel.c_str(),make) && *row.text==longLabel);
    longLabel.push_back(L'Q');
    check(!virtualText(row,longLabel.c_str(),make) && builds==2 && row.text->size()==510);
    pages.reset();
    check(*old==L"node" && row.text->size()==510);
    verifySlots();
    verifyMetrics();
    verifyPublish();
    puts("items,pair,first,scan_us,index_us,shared_us,pages_us");
    for(unsigned n:{21896u,4263u}){
        std::vector<std::wstring> strings;
        for(unsigned i=0;i<n;++i)
            strings.push_back(std::wstring(i%51,L'\u0410')+std::to_wstring(i));
        for(unsigned i=0;i<10;++i){
            double slots[2],texts[2];
            for(unsigned k=0;k<2;++k){
                unsigned fast=k^(i&1);
                slots[fast]=fast?allocSlots<true>(n):allocSlots<false>(n);
                texts[fast]=fast?labels<true>(strings):labels<false>(strings);
            }
            printf("%u,%u,%s,%.3f,%.3f,%.3f,%.3f\n",n,i+1,i&1?"candidate":"reference",
                   slots[0],slots[1],texts[0],texts[1]);
        }
    }
}
