#define NOMINMAX
#include <windows.h>
#include "activation018.h"
#include "objects269.hpp"
#include <fstream>
#include <random>
#include <sstream>
#include <cstdio>

using namespace accel17;
using Fast=opening018::ActivationIndex;
using Clock=std::chrono::steady_clock;
static void check(bool b){if(!b)throw std::runtime_error("activation mismatch");}
static double ms(Clock::time_point t){
    return std::chrono::duration<double,std::milli>(Clock::now()-t).count();
}

// Synthetic hashes and names, actual P115 distribution. Ordinals are independent
// of sort order. The reference links form the same low-bit-terminated chains as P44.
static Rows generate(const char* file){
    std::ifstream in(file);
    std::string line;
    check(bool(std::getline(in,line)) && line.find("q0,q1,q2,q3,buckets")!=std::string::npos);
    Rows rows;
    unsigned bucket=0;
    uint64_t visits=0;
    while(std::getline(in,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream parser(line);
        unsigned n[4]{},repeat=0;
        check(bool(parser>>n[0]>>n[1]>>n[2]>>n[3]>>repeat));
        check(repeat<=4096-bucket && *std::max_element(n,n+4)<=19);
        for(unsigned i=0;i<repeat;++i,++bucket){
            unsigned length=0;
            for(unsigned q=0;q<4;++q)for(unsigned j=0;j<n[q];++j){
                uint32_t hash=bucket+(q<<12)+(j<<14);
                auto id=unsigned(rows.size()+1);
                rows.push_back({{hash,id,"Entry-"+std::to_string(id)},uint16_t(id-1)});
                visits+=++length;
            }
        }
    }
    check(bucket==4096 && rows.size()==24979 && visits==101272);
    return rows;
}
struct Oracle {
    std::vector<map44::Node> nodes;
    std::vector<uintptr_t*> buckets;
    std::vector<unsigned char> identities;
    map44::Key key(const Key& q)const{
        auto p=q.bytes.data();
        return {p,p+q.bytes.size(),q.hash,q.token?&identities.at(size_t(q.token)):nullptr};
    }
    explicit Oracle(const Rows& rows):nodes(rows.size()),buckets(4096),identities(65537){
        for(size_t i=rows.size();i--;){
            auto& r=rows[i];
            auto& head=buckets[r.key.hash&4095];
            auto& item=nodes[i];
            item={r.key.hash,key(r.key),head?*head&~uintptr_t(1):uintptr_t(&item.next)|1};
            if(!head)head=&item.next;
            *head=uintptr_t(&item.next)|1;
        }
    }
    template<class F>
    void visit(const Rows& source,F add)const{
        for(auto head:buckets){
            if(!head)continue;
            auto next=*head&~uintptr_t(1);
            while(next){
                auto* node=reinterpret_cast<map44::Node*>(next-offsetof(map44::Node,next));
                auto& key=node->key;
                auto p=static_cast<const unsigned char*>(key.identity);
                auto id=p?uint64_t(p-identities.data()):0;
                add(node->hash,id,source[size_t(node-nodes.data())].ordinal,key);
                if(node->next&1)break;
                next=node->next;
            }
        }
    }
    std::shared_ptr<const Rows> capture(const Rows& source)const{
        Rows copy;
        copy.reserve(nodes.size());
        visit(source,[&](unsigned hash,uint64_t id,uint16_t ord,const map44::Key& key){
            copy.push_back({{hash,id,std::string(key.first,key.last)},ord});
        });
        check(copy.size()==nodes.size());
        return std::make_shared<const Rows>(std::move(copy));
    }
    Hit find(const Key& q,const Rows& rows)const{
        auto p=map44::find(buckets.data(),unsigned(buckets.size()),q.hash,key(q));
        return p?Hit(rows[size_t(p-nodes.data())].ordinal):Hit{};
    }
};
static void collisions(Pool& pool){
    auto token=std::make_shared<std::atomic<uint64_t>>(7);
    Ticket t{token,token->load()};
    auto tagged=std::make_shared<const Fast>(3,t,[](auto push){
        push(7,1,7);push(7,2,6);push(7,1,1);
    });
    auto q=std::make_shared<const Fast::Queries>(Fast::Queries{{7,2,"a"},{7,1,"b"},{7,3,"c"},{8,1,"a"}});
    auto matched=Fast::query(pool,tagged,q).get();
    Hit value;
    check(matched.read(0,value) && value==6 && matched.read(1,value) && value==7);
    check(matched.read(2,value) && !value && matched.read(3,value) && !value);
    bool failed=false;
    try{
        auto bad=std::make_shared<const Fast::Queries>(Fast::Queries{{7,0,"a"}});
        Fast::query(pool,tagged,bad).get();
    }catch(const std::invalid_argument&){failed=true;}
    check(failed);
    failed=false;
    try{Fast bad(1,t,[](auto push){push(5,0,1);});}
    catch(const std::invalid_argument&){failed=true;}
    check(failed);
    auto one=[](unsigned n){return Key{11,n/2,std::string(n%2?"a\0b":"a\0x",3)};};
    for(unsigned i=0;i<216;++i){
        Rows source;
        unsigned digits=i;
        for(unsigned j=0;j<3;++j){
            source.push_back({one(digits%6),uint16_t(9-j)});
            digits/=6;
        }
        auto rows=std::make_shared<const Rows>(source);
        auto index=std::make_shared<const Fast>(rows,Ticket{token,token->load()});
        Fast::Queries queries;
        for(unsigned j=0;j<6;++j)queries.push_back(one(j));
        queries.push_back({27,1,"miss"});
        auto inputs=std::make_shared<const Fast::Queries>(queries);
        auto b=Fast::query(pool,index,inputs).get();
        Oracle oracle(source);
        for(unsigned j=0;j<queries.size();++j){
            Hit h;
            check(b.read(j,h) && h==oracle.find(queries[j],source));
        }
        // Invalidation even when a write changes neither length nor capacity.
        ++*token;
        Hit h;
        check(!b.read(0,h) && !Fast::query(pool,index,inputs).valid());
    }
}

static void replay(unsigned lanes,std::shared_ptr<const Rows> rows,
                   std::shared_ptr<const Fast::Queries> queries){
    Pool pool(lanes);
    if(lanes==1)collisions(pool);
    auto epoch=std::make_shared<std::atomic<uint64_t>>(1);
    Ticket generation{epoch,1};
    Oracle oracle(*rows);
    for(unsigned trial=0;trial<6;++trial){
        std::vector<Hit> ref;
        Fast::Batch fast{},compact{};
        double original=0,capture=0,build=0,total=0;
        double taggedBuild=0,taggedTotal=0;
        size_t bytes=0,taggedBytes=0;
        for(unsigned k=0;k<3;++k){
            auto mode=(trial/2+(trial%2?2-k:k))%3;
            auto t=Clock::now();
            if(mode==0){
                ref.reserve(queries->size());
                for(auto& q:*queries)ref.push_back(oracle.find(q,*rows));
                original=ms(t);
            }else if(mode==2){
                auto idx=std::make_shared<const Fast>(rows->size(),generation,[&](auto push){
                    oracle.visit(*rows,[&](unsigned hash,uint64_t id,uint16_t ordinal,const map44::Key&){
                        push(hash,id,ordinal);
                    });
                });
                taggedBuild=ms(t);
                taggedBytes=idx->bytes();
                compact=Fast::query(pool,idx,queries).get();
                check(compact.valid());
                taggedTotal=ms(t);
            }else{
                auto snapshot=oracle.capture(*rows);
                capture=ms(t);
                auto idx=std::make_shared<const Fast>(snapshot,generation);
                build=ms(t)-capture;
                bytes=idx->bytes();
                fast=Fast::query(pool,idx,queries).get();
                check(fast.valid());
                total=ms(t);
            }
        }
        for(size_t j=0;j<ref.size();++j){
            Hit actual;
            check(fast.read(j,actual) && actual==ref[j]);
            check(compact.read(j,actual) && actual==ref[j]);
        }
        printf("%u,%zu,%u,%zu,%.5f,%.5f,%.5f,%.5f,%.5f,%zu,%.5f,%.5f\n",
               lanes,queries->size(),trial+1,bytes,original,capture,build,total-capture,total,
               taggedBytes,taggedBuild,taggedTotal);
    }
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    auto rows=std::make_shared<const Rows>(generate(argv[1]));
    std::mt19937 rnd(98745);
    puts("workers,queries,trial,index_bytes,chain_ms,capture_ms,build_ms,index_and_query_ms,cold_ms,tagged_bytes,tagged_build_ms,tagged_cold_ms");
    for(unsigned repeats:{1u,8u}){
        Fast::Queries q;
        for(unsigned pass=0;pass<repeats;++pass)for(auto& r:*rows)q.push_back(r.key);
        std::shuffle(q.begin(),q.end(),rnd);
        auto input=std::make_shared<const Fast::Queries>(std::move(q));
        for(unsigned n:{1u,2u,4u,8u})replay(n,rows,input);
    }
}
