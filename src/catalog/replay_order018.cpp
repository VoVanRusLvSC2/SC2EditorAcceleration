#define NOMINMAX
#include <windows.h>
#include "order018.h"
#include <random>
#include <cstdio>
namespace recovered {
#include "data_path.cpp"
}
using namespace opening018;
using Row=recovered::Row;
using Table=std::vector<Row>;
using Clock=std::chrono::steady_clock;
static void check(bool ok){if(!ok)throw std::runtime_error("row mismatch");}

static Rows sampleRows(unsigned n,bool ties){
    Rows rows(n);
    std::mt19937 rnd(98745);
    const char* dirs[]={"UI/","a\\","./","../","//","Models\\","ACTORS/","a.b/","B/"};
    for(unsigned i=0;i<n;++i){
        auto& row=rows[i];
        if(!ties){
            for(unsigned j=0;j<4;++j)row.path+=dirs[rnd()%9];
            if(i%71==0)row.overrideName="special";
        }
        row.path+="unit.sc2";
        row.caption=std::to_string(ties?0:i%641);
    }
    return rows;
}
template<size_t N>
static void fill(recovered::Text<N>& dst,const std::string& value,unsigned id){
    check(value.size()<N);
    dst.packed=unsigned(value.size()<<2)|(id&1);
    std::memcpy(dst.data,value.c_str(),value.size()+1);
}
static Table materialize(const Rows& rows){
    Table table(rows.size());
    for(unsigned i=0;i<rows.size();++i){
        auto& t=table[i];
        auto& p=t.payload;
        auto& s=rows[i];
        t.id=i;t.pad=i+7;t.last=i+9;
        fill(p.fields[0],s.path,i);
        fill(p.fields[1],s.caption,i);
        fill(p.fields[2],s.overrideName,i);
        fill(p.extra.s1,std::to_string(i),i);
        fill(p.extra.s2,"s2",i);
        p.extra.data[i%42]=1;p.extra.tail=i;
        p.a=i;p.b=i*3;p.flag=static_cast<unsigned char>(i);
    }
    return table;
}
static void same(const Table& a,const Table& b){
    check(a.size()==b.size());
    for(unsigned i=0;i<a.size();++i){
        // Compare all defined fields and destination bits. Bytes after a
        // terminating NUL are scratch, not part of the inline string.
        Row x{},y{};
        x.payload.fields[0].packed=a[i].payload.fields[0].packed&1;
        y.payload.fields[0].packed=b[i].payload.fields[0].packed&1;
        recovered::assignRow(x,a[i]);recovered::assignRow(y,b[i]);
        check(!std::memcmp(&x,&y,sizeof(x)) && a[i].pad==b[i].pad);
        for(unsigned j=0;j<3;++j)check(a[i].payload.fields[j].packed==b[i].payload.fields[j].packed);
        check(a[i].payload.extra.s1.packed==b[i].payload.extra.s1.packed &&
              a[i].payload.extra.s2.packed==b[i].payload.extra.s2.packed);
    }
}
using Trace=std::vector<unsigned>;
template<class Before>
static void byRows(Table& t,Before less){
    exactOrder(t,[&](const Row& x,const Row& y){return less(x.id,y.id);},
               recovered::assignRow,recovered::exchangeRows);
}
template<class Before>
static void byPosition(Table& t,const Table& source,Before less){
    auto order=permutation(t.size(),less);
    for(unsigned i=0;i<t.size();++i)
        if(order[i]!=i)recovered::assignRow(t[i],source[order[i]]);
}
static void verify(const Rows& rows,const Table& source){
    Keys cache;
    for(auto& row:rows)cache.push_back(prepare(row));
    Trace actual;
    auto less=[&](unsigned a,unsigned b){
        actual.push_back((a<<16)|b);
        bool result=binaryBefore(rows[a],cache[a],rows[b],cache[b]);
        check(result==(compare(rows[a],cache[a],rows[b],cache[b],bytesCompare)<0));
        return result;
    };
    Table fast=source;
    byPosition(fast,source,less);
    Table oracle=source;
    // The local reconstruction writes to a caller-supplied array without a
    // capacity argument. Use it only on small fixtures with quadratic space.
    if(source.size()<=256){
        Trace expected(4*(source.size()+1)*(source.size()+1));
        auto count=recovered::sortRows(oracle.data(),unsigned(oracle.size()),expected.data());
        expected.resize(count);
        check(expected==actual);
    }else{
        size_t index=0;
        byRows(oracle,[&](unsigned a,unsigned b){
            check(actual.at(index++)==((a<<16)|b));
            auto& x=rows[a];auto& y=rows[b];
            const char* args[]={x.path.c_str(),x.caption.c_str(),x.overrideName.c_str(),
                                y.path.c_str(),y.caption.c_str(),y.overrideName.c_str()};
            char log[8*192];unsigned calls=0;
            auto delta=recovered::comparePaths(args,log,&calls);
            check(delta!=-999 && calls<=5);
            return delta<0;
        });
        check(index==actual.size());
    }
    same(fast,oracle);
}
static void bench(Pool& pool,unsigned workers,unsigned n){
    auto rows=std::make_shared<const Rows>(sampleRows(n,false));
    auto& r=*rows;
    auto source=materialize(r);
    verify(r,source);
    for(unsigned pair=0;pair<6;++pair){
        double times[3]{};
        Table results[3];
        for(unsigned k=0;k<3;++k){
            unsigned arm=(pair/2+(pair%2?2-k:k))%3;
            auto start=Clock::now();
            auto& out=results[arm];
            out=source;
            if(!arm){
                byRows(out,[&](unsigned a,unsigned b){
                    auto& x=r[a];auto& y=r[b];
                    if(!x.overrideName.empty() || !y.overrideName.empty())
                        return bytesCompare(x.overrideName.empty()?x.path+x.caption:x.overrideName,
                              y.overrideName.empty()?y.path+y.caption:y.overrideName)<0;
                    return compare(x,prepare(x),y,prepare(y),bytesCompare)<0;
                });
            }else{
                auto prepared=keys(pool,rows,{}).get(); // standalone collector only
                auto less=[&](unsigned a,unsigned b){
                    return binaryBefore(r[a],(*prepared)[a],r[b],(*prepared)[b]);
                };
                if(arm==1)byRows(out,less);
                else byPosition(out,source,less);
            }
            times[arm]=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        }
        same(results[0],results[1]);same(results[0],results[2]);
        printf("%u,%u,%u,%.4f,%.4f,%.4f\n",workers,n,pair+1,times[0],times[1],times[2]);
    }
}
int main(){
    for(unsigned n:{1u,2u,15u,16u,17u,18u,31u,32u,33u,127u,256u})
        for(bool ties:{true,false}){
            auto rows=sampleRows(n,ties);
            verify(rows,materialize(rows));
        }
    puts("workers,items,trial,uncached_ms,prepared_rows_ms,prepared_ordinals_ms");
    for(unsigned workers:{1u,2u,4u,8u}){
        Pool pool(workers);
        for(unsigned n:{6720u,10142u})bench(pool,workers,n);
    }
}
