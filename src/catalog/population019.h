#pragma once
#include "data019.h"
#include <string_view>

namespace opening019 {
// The input is an owned, immutable capture, not a view of editor memory.
// Only the verified NAME provider (97563 vtable 3559630) has this recipe.
// Other providers must supply already resolved, inert literal fields.
struct TableSnapshot19 {
    struct Field {
        std::string literal;
        uint32_t first=0,second=0;
    };
    struct Object {
        std::string primary,secondary,display;
        std::vector<Field> fields;
    };
    View19 view;
    std::vector<Object> objects;
    std::vector<Ordinal> matches;
    std::vector<int> destinations;
    unsigned flags=0;
    bool attached=true,knownNameProvider=false;
    // Explicit replay capability. Display text is NOT a general locale key.
    bool bytewiseNameOrder=false;
    size_t count()const{return attached?(matches.empty()?objects.size():matches.size()):0;}
    Ordinal source(Ordinal i)const{return matches.empty()?i:matches.at(i);}
};

class TablePopulation19 {
public:
    using Snapshot=TableSnapshot19;
    using Source=std::shared_ptr<const Snapshot>;
    struct Prepared {
        Source input;
        std::vector<Ordinal> visible;
        std::vector<std::string> expanded;
        std::vector<Ordinal> sources;
        unsigned namesBuilt=0;
        bool hasNames=false;
        std::string_view text(Ordinal source,Ordinal col)const{
            auto& row=input->objects.at(source);
            if(input->view.columns.at(col)==1){
                if(!hasNames)throw std::logic_error("No name column");
                return input->flags&2?expanded.at(source):row.display;
            }
            return row.fields.at(col).literal;
        }
        // Comparison stays with the owner. It chooses the native collation
        // and tie rules. Workers never touch the shared collation cache.
        template<class Compare>
        auto sorted(Compare compare)const{
            return data98745::sortOrdinals(input->count(),[&](Ordinal a,Ordinal b){
                return compare(*this,input->source(a),input->source(b));
            });
        }
    };
    using Ready=std::shared_ptr<const Prepared>;
private:
    struct NameView {
        Ready table;
        data98745::SortInput spec;
        struct Item {std::string_view name,extra;Ordinal sourceRank=0,number=0;};
        explicit NameView(Ready data):table(std::move(data)){
            auto& view=table->input->view;
            spec.kinds=view.columns;spec.primary=view.primary;spec.ascending=view.ascending;
        }
        const data98745::SortInput& definition()const noexcept{return spec;}
        size_t count()const{return table->input->count();}
        Item at(Ordinal row)const{return {table->text(table->input->source(row),spec.primary),{},0,0};}
    };
    struct Order {
        const std::vector<Ordinal> rows;
        Order(std::vector<Ordinal> permutation,size_t count):rows(std::move(permutation)){
            if(rows.size()!=count)throw std::invalid_argument("Incomplete table order");
            std::vector<unsigned char> seen(rows.size());
            for(auto i:rows)if(i>=seen.size() || seen[i]++)throw std::invalid_argument("Bad table order");
        }
    };
    using Permutation=std::shared_ptr<const Order>;
public:
    // Only the permutation is per pass. Reuse prepared text even when the
    // order changes. The sink still receives every per-cell callback.
    class Pass {
        Ready data;
        Ticket ticket;
        Permutation order;
        size_t next=0;
    public:
        Pass(Ready prepared,Ticket t,Permutation permutation)
            :data(std::move(prepared)),ticket(std::move(t)),order(std::move(permutation)){
            if(!data || !ticket.owner || ticket.stale() || !order || order->rows.size()!=data->input->count())
                throw std::invalid_argument("Unusable table pass");
        }
        bool done()const{return next==order->rows.size();}
        template<class Sink>
        bool emit(size_t budget,Sink& sink){
            if(ticket.stale())return false;
            while(budget-- && !done()){
                auto row=Ordinal(next++);
                auto ordinal=order->rows[row];
                auto src=data->input->source(ordinal);
                sink.begin(ordinal);
                for(auto col:data->visible){
                    if(ticket.stale())return false;
                    auto dest=data->input->destinations[col];
                    auto& cell=data->input->objects[src].fields[col];
                    sink.format(src,col);
                    if(ticket.stale())return false;
                    sink.text(row,dest,data->text(src,col));
                    if(ticket.stale())return false;
                    sink.attribute(row,dest,0,cell.first);
                    if(ticket.stale())return false;
                    sink.attribute(row,dest,1,cell.second);
                }
                if(ticket.stale())return false;
                sink.end();
                if(ticket.stale())return false;
            }
            return true;
        }
    };
private:
    DataPopulationTransaction19 transaction;
    Source source;
    Ticket ticket;
    std::future<Ready> pending;
    Ready ready;
    using Sorted=std::future<data98745::OrderResult>;
    std::future<Sorted> dividing;
    Sorted sorting;
    Permutation permutation;
    bool attempted=false;
public:
    void reset()noexcept{
        transaction.reset();ready.reset();pending={};source.reset();
        dividing={};sorting={};permutation.reset();attempted=false;
    }
    void start(Pool& pool,Source input){
        if(!input || input->count()>500000 || input->objects.size()>500000 ||
           input->view.columns.size()!=input->destinations.size() || input->destinations.size()>32 ||
           !input->view.document || !input->view.revision){
            reset();throw std::invalid_argument("Unsupported table snapshot");
        }
        if(input==source && !ticket.stale() && (ready || pending.valid()))return;
        reset();
        ticket=transaction.enter(input->view);source=input;
        auto out=std::make_shared<Prepared>();
        out->input=input;
        for(Ordinal i=0;i<input->destinations.size();++i){
            auto dest=input->destinations[i];
            if(dest< -1)throw std::invalid_argument("Invalid destination");
            if(dest<0)continue;
            out->visible.push_back(i);
            out->hasNames|=input->view.columns[i]==1;
        }
        if(out->hasNames && !input->knownNameProvider)throw std::invalid_argument("Unknown name provider");
        if(!input->count()){ready=out;return;}
        // Deduplicate by source position only. Equal text and IDs can refer
        // to different objects. Match ordinal and source ordinal stay distinct.
        if(!input->matches.empty()){
            std::vector<unsigned char> seen(input->objects.size());
            for(auto src:input->matches){
                if(src>=seen.size())throw std::invalid_argument("Invalid filter");
                if(!seen[src]){seen[src]=1;out->sources.push_back(src);}
            }
        }
        // Unfiltered rows are already unique. No serial scan or ordinal copy.
        const auto count=out->sources.empty()?input->count():out->sources.size();
        if(out->hasNames && (input->flags&2))out->expanded.resize(input->objects.size());
        auto t=ticket;
        pending=pool.blocks(ticket,true,count,128,
            [out,t](size_t a,size_t b){
                unsigned made=0;
                for(auto i=a;i<b;++i){
                    if(t.stale())throw std::runtime_error("Cancelled table");
                    auto src=out->sources.empty()?Ordinal(i):out->sources[i];
                    auto& row=out->input->objects[src];
                    if(row.fields.size()!=out->input->destinations.size())
                        throw std::invalid_argument("Incomplete row");
                    if(out->expanded.empty())continue;
                    if(row.primary.size()>256 || row.secondary.size()>256)
                        throw std::length_error("Name exceeds cache budget");
                    auto& s=out->expanded[src];
                    s.reserve(row.primary.size()+row.secondary.size()+3);
                    s.append(row.primary).append(" (").append(row.secondary).append(")");
                    ++made;
                }
                return made;
            },[out](std::vector<unsigned> parts)->Ready{
                for(auto n:parts)out->namesBuilt+=n;
                return out;
            });
    }
    // A caller can use the native path immediately on a miss. No polling loop.
    Ready poll()noexcept{
        if(ticket.stale())return {};
        if(pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{ready=pending.get();}catch(...){reset();}
        }
        return ready;
    }
    std::optional<Pass> pass(std::vector<Ordinal> order){
        auto result=poll();
        if(!result)return {};
        return Pass(result,ticket,std::make_shared<const Order>(std::move(order),source->count()));
    }
    // A cold call posts immutable keys. Later owner calls collect without
    // waiting. Only a confirmed byte-comparison domain may use this path.
    std::optional<Pass> namePass(Pool& pool)noexcept{
        auto table=poll();
        if(!table || !table->hasNames || !source->bytewiseNameOrder ||
           source->view.primary>=source->view.columns.size() ||
           source->view.columns[source->view.primary]!=1 || !source->count())return {};
        try{
            if(!attempted){
                attempted=true;
                dividing=data98745::prepareOrderView(pool,ticket,std::make_shared<const NameView>(table));
            }
            constexpr auto zero=std::chrono::seconds(0);
            if(dividing.valid() && dividing.wait_for(zero)==std::future_status::ready)sorting=dividing.get();
            if(sorting.valid() && sorting.wait_for(zero)==std::future_status::ready){
                auto result=sorting.get();
                if(ticket.stale() || ticket.value!=result.generation)return {};
                permutation=std::make_shared<const Order>(std::move(result.order),source->count());
            }
            if(permutation)return Pass(table,ticket,permutation);
        }catch(...){reset();}
        return {};
    }
    // Only the standalone harness has access to a blocking check.
    friend struct PopulationReplay19;
};
}
