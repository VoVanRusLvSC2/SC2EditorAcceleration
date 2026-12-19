#pragma once
#include "data_rows98745.h"
#include "scheduler17.h"
#include <numeric>
#include <string>
#include <utility>
#include <array>

namespace data98745 {
// Evidence from 0x638d80, 0x63a230 and slots 45..48. Layout only. No live
// object is passed to the pool. The tail after the filtered array is omitted.
struct CatalogPrefix {
    ViewPrefix view;
    std::byte unknown80[56];
    uint64_t provider,extraContext;
    std::byte unknownc8[12];
    uint32_t flags;
    int32_t colors[6];
    IndexArray kinds;
    std::byte unknown108[184];
    IndexArray filtered;
};
static_assert(offsetof(CatalogPrefix,provider)==184 && offsetof(CatalogPrefix,extraContext)==192);
static_assert(offsetof(CatalogPrefix,flags)==212 && offsetof(CatalogPrefix,colors)==216);
static_assert(offsetof(CatalogPrefix,kinds)==240 && offsetof(CatalogPrefix,filtered)==448);

// 0x63A4D0. These tags describe logical fields, never ListView destinations.
inline std::vector<Ordinal> columnKinds(unsigned flags){
    std::vector<Ordinal> result;
    if(flags&8)result.push_back(0);
    result.push_back(1);
    if(flags&64)result.push_back(2);
    if(flags&16)result.push_back(3);
    if(flags&32)result.push_back(4);
    return result;
}

// 0x2A9F40 -> 0x2A9BB0, four-byte ordinal specialization. Ascending scans
// include ties. The gap between scans need not be visited. The smaller span
// is processed first. Changing that order changes the comparison trace.
struct Span {int lo,hi;};
template<class Compare>
std::pair<Span,Span> split(std::vector<Ordinal>& rows,Span range,Compare& compare){
    auto [lo,hi]=range;
    std::swap(rows[lo],rows[lo+(hi-lo+1)/2]);
    int l=lo,r=hi+1;
    for(;;){
        do{++l;}while(l<=hi && compare(rows[l],rows[lo])<=0);
        do{--r;}while(r>lo && compare(rows[r],rows[lo])>=0);
        if(r<l)break;
        std::swap(rows[l],rows[r]);
    }
    std::swap(rows[lo],rows[r]);
    Span lower{lo,r-1},upper{l,hi};
    return r-lo<=hi-l?std::make_pair(lower,upper):std::make_pair(upper,lower);
}
template<class Compare>
void sortSpan(std::vector<Ordinal>& rows,Span range,Compare& compare){
    while(range.hi-range.lo>=8){
        auto parts=split(rows,range,compare);
        if(parts.first.lo<parts.first.hi)sortSpan(rows,parts.first,compare);
        range=parts.second;
    }
    auto [lo,hi]=range;
    while(lo<hi){
        int best=lo;
        for(int i=lo+1;i<=hi;++i)
            if(compare(rows[i],rows[best])>0)best=i;
        std::swap(rows[best],rows[hi--]);
    }
}
template<class Compare>
std::vector<Ordinal> sortOrdinals(size_t count,Compare compare){
    if(count>500000)throw std::length_error("snapshot bound");
    std::vector<Ordinal> rows(count);
    std::iota(rows.begin(),rows.end(),0u);
    sortSpan(rows,{0,int(count)-1},compare);
    return rows;
}

// The posted keys must already have the correct collation for their locale.
// The replay supplies byte keys only. Opaque keys may contain embedded NULs.
// Never call the editor's global collation cache from a worker.
struct FrozenRow {
    std::string name,extra;
    Ordinal sourceRank=0,number=0;
};
struct SortInput {
    std::vector<FrozenRow> objects;
    std::vector<Ordinal> filter;
    std::vector<Ordinal> kinds;
    Ordinal primary=0;
    bool ascending=true;
    size_t count()const{return filter.empty()?objects.size():filter.size();}
    const SortInput& definition()const noexcept{return *this;}
    const FrozenRow& at(Ordinal row)const{return objects.at(filter.empty()?row:filter.at(row));}
};
struct SortPlan {
    enum class Key {Name,Extra,Source,Number};
    Key key;
    bool secondary,ascending;
    explicit SortPlan(const SortInput& s):ascending(s.ascending){
        if(s.primary==s.kinds.size())key=Key::Extra;
        else switch(s.kinds.at(s.primary)){
            case 1:key=Key::Name;break;
            case 3:key=Key::Source;break;
            case 4:key=Key::Number;break;
            default:throw std::invalid_argument("missing frozen column");
        }
        secondary=key!=Key::Name && std::find(s.kinds.begin(),s.kinds.end(),1u)!=s.kinds.end();
    }
    template<class Row>
    int compare(const Row& a,const Row& b)const{
        int result=0;
        switch(key){
            case Key::Name:result=a.name.compare(b.name);break;
            case Key::Extra:result=a.extra.compare(b.extra);break;
            case Key::Source:result=(a.sourceRank>b.sourceRank)-(a.sourceRank<b.sourceRank);break;
            case Key::Number:result=(a.number>b.number)-(a.number<b.number);break;
        }
        if(!result && secondary)result=a.name.compare(b.name);
        return ascending?(result>0)-(result<0):(result<0)-(result>0);
    }
};
struct OrderResult {
    uint64_t generation;
    std::vector<Ordinal> order;
    uint64_t comparisons;
};
// A read-only adapter can lend already prepared keys without building
// another vector of strings. Keep the 0.18 owned-key API below.
template<class Input>
struct OrderJob {
    std::shared_ptr<const Input> input;
    SortPlan plan;
    accel17::Ticket ticket;
    std::vector<Ordinal> order;
    uint64_t initial=0;
    explicit OrderJob(std::shared_ptr<const Input> in,accel17::Ticket t)
        :input(std::move(in)),plan(input->definition()),ticket(t),order(input->count()){}
    auto comparison(uint64_t& calls)const{
        return [this,&calls](Ordinal a,Ordinal b){
            if(!(++calls%256) && ticket.stale())throw std::runtime_error("sort cancelled");
            return plan.compare(input->at(a),input->at(b));
        };
    }
    std::vector<Span> divide(unsigned width){
        std::iota(order.begin(),order.end(),0u);
        for(Ordinal i=0;i<order.size();++i){
            if(!(i%256) && ticket.stale())throw std::runtime_error("stale input");
            const auto& row=input->at(i);
            if((plan.key==SortPlan::Key::Source && row.sourceRank>INT32_MAX) ||
               (plan.key==SortPlan::Key::Number && row.number>INT32_MAX))
                throw std::out_of_range("unverified numeric domain");
        }
        // Every remaining span is disjoint. Only compare copied immutable keys.
        // Equal keys can leave an already-final gap, even the entire range.
        std::vector<Span> spans={{0,int(order.size())-1}};
        auto compare=comparison(initial);
        auto shorter=[](Span a,Span b){return a.hi-a.lo<b.hi-b.lo;};
        auto target=(std::min)(32u,width*2);
        for(unsigned n=0;n<target && !spans.empty() && spans.size()<target;++n){
            auto largest=std::max_element(spans.begin(),spans.end(),shorter);
            if(largest->hi-largest->lo<512)break;
            auto parts=split(order,*largest,compare);
            spans.erase(largest);
            for(auto span:{parts.first,parts.second})if(span.hi>span.lo)spans.push_back(span);
        }
        if(spans.empty())spans.push_back({0,-1});
        std::sort(spans.rbegin(),spans.rend(),shorter);
        return spans;
    }
};
// The first stage queues independent spans and returns immediately. No future
// is waited on by a worker, even with one lane. Consumers must check the ticket
// again before use and fall back on any missing or cancelled result.
template<class Input>
inline auto prepareOrderView(accel17::Pool& pool,accel17::Ticket ticket,std::shared_ptr<const Input> input){
    if(!input || !input->count() || input->count()>500000 || !ticket.owner)
        throw std::invalid_argument("missing snapshot");
    return pool.submit(ticket,true,[&pool,ticket,input=std::move(input)]{
        auto job=std::make_shared<OrderJob<Input>>(input,ticket);
        auto spans=job->divide(pool.metrics().lanes);
        const auto count=spans.size();
        return pool.independent(ticket,true,count,
            [job,spans=std::move(spans)](size_t i,size_t){
                uint64_t calls=0;
                auto compare=job->comparison(calls);
                sortSpan(job->order,spans[i],compare);
                return calls;
            },[job](std::vector<uint64_t> parts){
                auto calls=std::accumulate(parts.begin(),parts.end(),job->initial);
                return OrderResult{job->ticket.value,std::move(job->order),calls};
            });
    });
}
using Job=OrderJob<SortInput>;
inline auto prepareOrder(accel17::Pool& pool,accel17::Ticket ticket,std::shared_ptr<const SortInput> input){
    return prepareOrderView(pool,ticket,std::move(input));
}
}
