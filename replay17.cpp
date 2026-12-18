#define NOMINMAX
#include <windows.h>
#include "scheduler17.h"
#include "p279_17.h"
#include "objects214.hpp"
#include "objects215.hpp"
#include "objects269.hpp"
#include "objects279.hpp"
#include "objects797.hpp"
#include "objects814.hpp"
#include <iostream>
#include <cstring>
#include <chrono>
#include <tuple>
#include <array>
#include <fstream>
#include <random>
#include <sstream>

using namespace accel17;
using Clock=std::chrono::steady_clock;
static void check(bool ok){if(!ok)throw std::runtime_error("reference mismatch");}
struct LabelsTable {
    std::array<loc215::Record*,4096> heads{};
    std::deque<std::string> strings;
    std::deque<loc215::Record> records;
    size_t probes=0;
    void put(const std::string& k,const std::string& v){
        auto h=loc215::hashKey(k);
        auto& chain=heads[h&4095];
        auto& key=strings.emplace_back(k);
        auto& label=strings.emplace_back(v);
        chain=&records.emplace_back(loc215::Record{h,key,label,chain});
    }
    loc215::Record* get(std::string_view k){
        ++probes;
        auto trace=[](int,auto){};
        return loc215::probe(heads.data(),4096,k,trace);
    }
    bool exists(const std::string& k){return get(k)!=nullptr;}
    std::string lookup(const std::string& k){
        auto hit=get(k);
        return hit?std::string(hit->label):k;
    }
    std::string parentText(const labels214::Labels& p){return p.display;}
};
static void localization(const char* family){
    LabelsTable t;
    std::ifstream in(family);
    std::string line;
    std::getline(in,line);
    std::vector<std::string> keys;
    const std::string prefixes[]={"EDSTR_FIELDINDEX_","EDSTR_FIELDNAME_","EDSTR_FIELDHINT_"};
    size_t before=0,after=0;
    while(std::getline(in,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream read(line);
        unsigned mask,n,x,y;
        if(!(read>>mask>>n>>x>>y) || mask>7 || n>32008)throw std::runtime_error("families218.csv");
        before+=x;after+=y;
        for(unsigned j=0;j<n;++j){
            auto id="Field"+std::to_string(keys.size());
            for(unsigned k=0;k<3;++k){
                auto key=prefixes[k]+id;
                keys.push_back(key);
                if(mask&(1u<<k))t.put(key,j%11?"Label"+id:"");
            }
        }
    }
    check(before==29430 && after==19299);
    for(size_t i=t.records.size();i<32008;++i)t.put("unused"+std::to_string(i),"");
    auto read=[&](const std::string& k)->std::optional<std::string>{
        auto p=t.get(k);
        if(!p)return {};
        return std::string(p->label);
    };
    FieldOperation op(read);
    std::vector<std::string> ref;
    for(int round=0;round<2;++round){
        t.probes=0;
        size_t i=0;
        for(auto& k:keys){
            if(!round)ref.push_back(t.exists(k)?t.lookup(k):k);
            else check(ref[i++]==(op.exists(k)?op.lookup(k):k));
        }
        check(t.probes==(round?after:before));
    }
    for(unsigned m=0;m<128;++m){
        labels214::Descriptor d{m&32?"Unit":"","D"+std::to_string(m),m&16?0u:32u},p{"","",m&64?0u:32u};
        labels214::Labels parent{&p,nullptr},a{&d,m&8?&parent:nullptr},b=a;
        parent.display="Parent";
        for(unsigned k=0;k<3;++k)if(m&(1u<<k))
            t.put(prefixes[k]+(d.owner.empty()?"":"Unit_")+d.field,k?"":"INDEX");
        if(m==64)for(auto& x:prefixes)t.put(x+"UPGRADESUFFIX"," suffix");
        a.refresh(t);b.refresh(op);
        check(std::tie(a.index,a.name,a.display,a.hint)==std::tie(b.index,b.name,b.display,b.hint));
    }
    std::cout<<"locale,"<<before<<","<<after<<",128\n";
}
static void registry(){
    using namespace map44;
    std::string s[]={std::string("a\0b",3),std::string("a\0c",3)};
    int identities[2]{};
    auto original=[&](unsigned i){
        auto& v=s[i%2];
        return map44::Key{v.data(),v.data()+v.size(),0,i<2?nullptr:&identities[i/2-1]};
    };
    auto key=[&](unsigned i){return accel17::Key{11,i/2,s[i%2]};};
    size_t tested=0;
    for(unsigned m=0;m<216;++m){
        Node nodes[3]{};
        Rows rows;
        unsigned digits=m;
        std::uintptr_t* tail=&nodes[2].next;
        for(unsigned j=0;j<3;++j){
            auto id=digits%6;digits/=6;
            nodes[j]={11,original(id),uintptr_t(&nodes[(j+1)%3].next)|(j==2?1u:0u)};
            rows.push_back({key(id),uint16_t(j)});
        }
        lookup269::Registry ref{{},1,{},&tail};
        Registry idx(std::move(rows));idx.prepare();
        for(unsigned i=0;i<6;++i){
            auto p=ref.lookup(11,original(i));
            check(idx.find(key(i))==(p?Hit(uint16_t(p-nodes)):Hit{}));
            ++tested;
        }
    }
    Rows initial;initial.reserve(4);initial.push_back({key(0),0});
    Registry idx(std::move(initial));
    for(unsigned i=0;i<384;++i){
        idx.prepare();
        auto q=key((i+1)%2);
        check(!idx.find(q));
        idx.change([&](Rows& rows){
            auto old=rows.data();
            rows.push_back({q,1});
            check(old==rows.data() && idx.find(q)==1);
            idx.prepare(); // cannot publish during a callback
            rows.clear();check(!idx.find(q));
            rows.push_back({q,0});
        });
        idx.prepare();
        check(idx.find(q)==0);
    }
    registry279::Input input{11,{},{{registry279::Child{2,uint16_t(17)}},std::nullopt},{{0,2},{1}}};
    input.slots.resize(65537);input.slots[0]=uint16_t(0);input.slots[65536]=uint16_t(2);
    const auto crc=registry279::checksum(0,input);
    uint32_t expected=0;
    for(auto word:{11,1,1,0,2,2,17,0,2,1})expected=registry278::append(expected,uint16_t(word));
    check(expected==crc);
    input.slots.pop_back();
    check(crc!=registry279::checksum(0,input));
    std::cout<<"registry,"<<tested<<",384,"<<crc<<"\n";
}
static void workers(){
    Pool pool(1,2);
    std::promise<void> go,running;
    auto gate=pool.submit({},false,[&]{running.set_value();go.get_future().wait();});
    running.get_future().wait();
    auto owner=std::make_shared<std::atomic<uint64_t>>(7);
    auto stale=pool.submit({owner,7},false,[]{return 1;});
    std::vector<int> order;
    auto low=pool.submit({},false,[&]{order.push_back(2);});
    check(!pool.submit({},false,[]{}).valid());
    ++*owner;
    auto high=pool.submit({},true,[&]{order.push_back(1);});
    go.set_value();gate.get();low.get();high.get();
    check(order==std::vector<int>{1,2});
    try{stale.get();check(false);}catch(const std::future_error&){}
    auto src=std::make_shared<Owners>(262144);
    std::mt19937 rnd(98745);
    for(auto& x:*src)x=rnd()%64;
    std::shared_ptr<const Owners> snapshot=std::move(src);
    for(unsigned n:{1u,2u,4u,8u}){
        Pool batch(n);
        for(unsigned round=0;round<5;++round){
            auto a=Clock::now();
            Positions reference;
            for(unsigned q=0;q<16;++q)
                for(size_t i=0;i<snapshot->size();++i)
                    if((*snapshot)[i]==q)reference[q].push_back(i);
            auto b=Clock::now();
            std::vector<std::future<Positions>> parts;
            for(unsigned i=0;i<n;++i)parts.push_back(batch.submit({},false,[snapshot,i,n]{
                return group(*snapshot,snapshot->size()*i/n,snapshot->size()*(i+1)/n);
            }));
            Positions result;
            for(auto& task:parts)for(auto& it:task.get()){
                auto& v=result[it.first];
                v.insert(v.end(),it.second.begin(),it.second.end());
            }
            auto c=Clock::now();
            for(auto& x:reference)check(x.second==result.at(x.first));
            using Ms=std::chrono::duration<double,std::milli>;
            std::cout<<"owners,"<<n<<","<<Ms(b-a).count()<<","<<Ms(c-b).count()<<"\n";
        }
    }
}
// Invoke the recovered two layers with mock UI events. A child being
// unchanged only eliminates its own refresh, not its parent's notifications.
static void triggerContracts(){
    using U=uint32_t;
    struct Events {
        const trigger797::ElementView* view=nullptr;
        triggers814::Child child{};
        unsigned allocations=0,updates=0,finished=0,slot43s=0,slot64s=0;
        uint64_t allocate(U size){check(size>0);return ++allocations;}
        uint64_t construct(U,uint64_t p,U,U){return p;}
        void attach(uint64_t){}
        void context(uint64_t,uint64_t ctx,int){child.attach(ctx,false,*this);}
        void enable(uint64_t,uint8_t v){child.setFlag(v,*this);}
        uint64_t target(){return 1;}
        int query(uint64_t ctx,int id,uint64_t* arg){check(ctx==7 && id==12 && *arg==2);return 1;}
        uint8_t apply(uint64_t,int value){return uint8_t(value);}
        void slot(int s){if(s==64)++slot64s;}
        void update(uint64_t,const U* p){
            ++updates;
            triggers814::Words words{};
            static_assert(sizeof(words)==68);
            // The input starts at the 4-byte subtype followed by 64 state bytes.
            words[0]=*p;
            check(view && p==&view->subtype);
            std::memcpy(words.data()+1,view->state,64);
            child.update(words,*this);
        }
        void slot43(){++slot43s;}
        void finish(){++finished;}
    };
    for(U k=0;k<23;++k){
        trigger797::ElementView v{};
        v.context=7;
        if(k<14)v.kind=k;else v.subtype=k-13;
        v.state[24]=std::byte{1};
        Events e;e.view=&v;
        v.refresh(e);v.refresh(e);
        check(v.cache[k]!=0 && e.allocations==1 && e.updates==2 && e.slot64s==1);
        check(e.finished==2 && e.slot43s==2 && e.child.mirror[0]==1);
        v.state[24]=std::byte{2};v.refresh(e);
        check(e.slot64s==2 && e.finished==3 && e.slot43s==3 && e.child.mirror[0]==2);
    }
    std::cout<<"trigger_slots,23,refreshes,69,child_notifications,46\n";
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    try{localization(argv[1]);registry();triggerContracts();workers();}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
