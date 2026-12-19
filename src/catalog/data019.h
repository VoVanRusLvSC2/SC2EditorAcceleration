#pragma once
#include "data_sort98745.h"
#include "data_index17.h"
#include <tuple>

namespace opening019 {
using accel17::Pool;
using accel17::Ticket;
using Ordinal=data98745::Ordinal;
struct View19 {
    uint64_t document=0,revision=0,dependencies=0,locale=0,settings=0,selection=0;
    std::string category,filter;
    std::vector<Ordinal> columns;
    Ordinal primary=0;
    bool ascending=true;
    auto fields()const{return std::tie(document,revision,dependencies,locale,settings,selection,
        category,filter,columns,primary,ascending);}
    bool operator==(const View19& b)const{return fields()==b.fields();}
};

// Worker input consists only of owned strings and values. The supplied
// formatter must return comparison keys for the exact snapshot and locale.
struct DataSortCache19 {
    using Keys=data98745::SortInput;
    using Ready=std::shared_ptr<const Keys>;
    template<class Row,class Format>
    static std::future<Ready> prepare(Pool& pool,Ticket ticket,const View19& view,
        std::shared_ptr<const std::vector<Row>> rows,Format format){
        if(!ticket.owner || !rows || rows->empty() || rows->size()>500000 ||
           !view.document || !view.revision || view.columns.size()>32)
            throw std::invalid_argument("Incomplete Data snapshot");
        auto result=std::make_shared<Keys>();
        result->kinds=view.columns;result->primary=view.primary;result->ascending=view.ascending;
        data98745::SortPlan plan(*result);
        result->objects.resize(rows->size());
        return pool.blocks(ticket,true,rows->size(),128,
            [rows,result,format,ticket,plan](size_t a,size_t b){
                for(auto i=a;i<b;++i){
                    if(ticket.stale())throw std::runtime_error("Data replaced");
                    auto key=format((*rows)[i]);
                    if(key.name.size()>512 || key.extra.size()>256 ||
                       (plan.key==data98745::SortPlan::Key::Source && key.sourceRank>INT32_MAX) ||
                       (plan.key==data98745::SortPlan::Key::Number && key.number>INT32_MAX))
                        throw std::invalid_argument("Key outside verified domain");
                    result->objects[i]=std::move(key);
                }
                return b;
            },[result](std::vector<size_t>)->Ready{return result;});
    }
};

// One instance per owner-thread operation. Every state change, re-entry or
// incomplete view invalidates earlier work, even if the state changes back.
class DataPopulationTransaction19 {
    accel17::Epoch epoch=std::make_shared<std::atomic<uint64_t>>(1);
    View19 view;
    bool active=false;
    DataSortCache19::Ready cached;
public:
    DataPopulationTransaction19()=default;
    DataPopulationTransaction19(const DataPopulationTransaction19&)=delete;
    DataPopulationTransaction19& operator=(const DataPopulationTransaction19&)=delete;
    ~DataPopulationTransaction19(){reset();}
    void reset()noexcept{++*epoch;active=false;cached.reset();}
    Ticket enter(const View19& next,bool observable=false){
        if(observable || !next.document || !next.revision){reset();return {};}
        if(!active || !(view==next)){
            reset();view=next;active=true;
        }
        return {epoch,epoch->load()};
    }
    DataSortCache19::Ready lookup(Ticket t)const{
        return active && t.owner==epoch && !t.stale()?cached:nullptr;
    }
    bool publish(Ticket t,DataSortCache19::Ready keys){
        if(!active || !keys || t.owner!=epoch || t.stale() || keys->kinds!=view.columns ||
            keys->primary!=view.primary || keys->ascending!=view.ascending)return false;
        cached=std::move(keys);return true;
    }
};

// Bounded direct-mapped cache for literal LVM_GETSTRINGWIDTHW during a
// single suppressed redraw. Font, style and DPI changes end the epoch.
// A hit can only replace a read, never a column-zero write or notification.
class TextMetrics19 {
    struct Entry {uint64_t epoch=0;std::wstring text;int pixels=0;};
    std::array<Entry,512> entries{};
    uint64_t epoch=1;
    Entry& slot(std::wstring_view key){
        return entries[std::hash<std::wstring_view>{}(key)%entries.size()];
    }
public:
    unsigned requests=0,hits=0,served=0;
    bool use=false;
    // Confirm the first 16 exact repeats on each layout generation and
    // continue sampling. A miss cannot qualify as a checked repeat.
    bool reusable(int expected)const noexcept{
        return use && enabled && expected>0 && checked>=16 && (hits%32)!=0;
    }
    void confirm()noexcept{if(checked<16)++checked;}
private:
    unsigned checked=0;
    bool enabled=true;
public:
    uint64_t generation()const{return epoch;}
    // Do not confirm a reentrant read during a font or layout transition.
    // Wait for the next suppressed redraw before allowing reuse again.
    void invalidate(bool fresh=true){++epoch;checked=0;enabled=fresh;}
    int lookup(std::wstring_view key){
        ++requests;
        auto& e=slot(key);
        if(e.epoch!=epoch || key!=e.text)return 0;
        ++hits;return e.pixels;
    }
    void remember(std::wstring_view key,int width,uint64_t serial){
        if(serial!=epoch || key.empty() || key.size()>256 || width<=0)return;
        auto& e=slot(key);
        e.epoch=0;e.text.assign(key);e.pixels=width;e.epoch=epoch;
    }
};
}
