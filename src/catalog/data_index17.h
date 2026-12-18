#pragma once
#include "scheduler17.h"
#include <string>
#include <unordered_map>
#include <optional>

namespace accel17 {
// IDs are values, not handles. Edges address a specific position, so duplicate
// IDs and equal display strings never collapse objects or change their order.
struct DataCatalogIndex17 {
    using Id=uint64_t;
    using Ordinal=uint32_t;
    using Positions=std::vector<Ordinal>;
    struct Object {
        Id id;
        std::string type;
        std::wstring name;
        std::optional<Ordinal> parent;
        Positions references;
    };
    struct Property {std::string owner,name;Ordinal offset,width;};
    using Schema=std::unordered_map<std::string,std::vector<Property>>;
    struct Snapshot {
        std::vector<Object> objects;
        Schema fields;
        uint64_t revision=0;
        bool complete=false;
    };
    using Source=std::shared_ptr<const Snapshot>;
    Source source;
    std::unordered_map<Id,Positions> byId;
    std::unordered_map<std::string,Positions> byType;
    std::unordered_map<std::wstring,Positions> byName;
    // Compressed sparse rows. The fill cursors advance in original partition
    // order, including duplicates. Empty rows require no heap allocation.
    struct Graph {
        std::vector<size_t> offsets;
        Positions entries;
        struct Slice {
            Positions::const_iterator first,last;
            auto begin()const{return first;}
            auto end()const{return last;}
        };
        Slice operator[](size_t i)const{
            return {entries.begin()+offsets.at(i),entries.begin()+offsets.at(i+1)};
        }
        size_t size()const{return offsets.empty()?0:offsets.size()-1;}
        bool operator==(const Graph& rhs)const{return offsets==rhs.offsets && entries==rhs.entries;}
        template<class Parts,class Member>
        void build(size_t n,const Parts& parts,Member edges,Ticket ticket){
            offsets.assign(n+1,0);
            for(auto& part:parts){
                if(ticket.stale())throw std::runtime_error("obsolete");
                for(auto [from,to]:part.*edges){
                    if(from>=n || to>=n)throw std::invalid_argument("bad position");
                    ++offsets[from+1];
                }
            }
            for(size_t i=1;i<=n;++i)offsets[i]+=offsets[i-1];
            entries.resize(offsets.back());
            auto cursor=offsets;
            for(auto& part:parts){
                if(ticket.stale())throw std::runtime_error("obsolete");
                for(auto [from,to]:part.*edges)entries[cursor[from]++]=to;
            }
        }
    };
    Graph children,reverse;
    std::unordered_map<std::string,std::unordered_map<std::string,Ordinal>> fieldIndex;
    struct Part {
        size_t begin=0,end=0;
        std::unordered_map<Id,Positions> ids;
        std::unordered_map<std::string,Positions> types;
        std::unordered_map<std::wstring,Positions> labels;
        std::vector<std::pair<Ordinal,Ordinal>> parents,edges;
    };
    static Part prepare(const Snapshot& snapshot,size_t begin,size_t end,Ticket ticket){
        const auto size=snapshot.objects.size();
        if(size>500000 || begin>end || end>size)throw std::invalid_argument("snapshot bounds");
        Part p;
        p.begin=begin;p.end=end;
        for(auto i=Ordinal(begin);i<end;++i){
            if(!(i%128) && ticket.stale())throw std::runtime_error("obsolete");
            auto& o=snapshot.objects[i];
            p.ids[o.id].push_back(i);p.types[o.type].push_back(i);p.labels[o.name].push_back(i);
            if(o.parent){
                if(*o.parent>=size || *o.parent==i)throw std::invalid_argument("bad parent");
                p.parents.emplace_back(*o.parent,i);
            }
            for(auto to:o.references){
                if(to>=size)throw std::invalid_argument("bad dependency");
                p.edges.emplace_back(to,i);
            }
        }
        return p;
    }
    template<class Map> static void merge(Map& destination,Map& part){
        for(auto& [key,values]:part){
            auto [it,inserted]=destination.try_emplace(key,std::move(values));
            if(inserted)continue;
            auto& rows=it->second;
            rows.insert(rows.end(),values.begin(),values.end());
        }
    }
    // Each phase owns one map or graph. This avoids creating and merging
    // thousands of short-lived hash buckets per 512-row partition.
    static auto parallel(Pool& pool,Source data,Ticket ticket){
        if(!data || data->objects.size()>500000)throw std::invalid_argument("snapshot bounds");
        auto out=std::shared_ptr<DataCatalogIndex17>(new DataCatalogIndex17());
        out->source=data;
        return pool.independent(ticket,true,6,[out,data,ticket](size_t phase,size_t){
            auto& rows=data->objects;
            std::vector<Part> parts(1);
            if(phase==5){
                out->schema(ticket);
                return phase;
            }
            for(Ordinal i=0;i<rows.size();++i){
                if(!(i%128) && ticket.stale())throw std::runtime_error("obsolete");
                auto& row=rows[i];
                switch(phase){
                case 0:out->byName[row.name].push_back(i);break;
                case 1:out->byType[row.type].push_back(i);break;
                case 2:out->byId[row.id].push_back(i);break;
                case 3:
                    for(auto to:row.references)parts[0].edges.emplace_back(to,i);
                    break;
                case 4:
                    if(row.parent){
                        if(*row.parent==i)throw std::invalid_argument("bad parent");
                        parts[0].parents.emplace_back(*row.parent,i);
                    }
                    break;
                }
            }
            if(phase==3)out->reverse.build(rows.size(),parts,&Part::edges,ticket);
            if(phase==4)out->children.build(rows.size(),parts,&Part::parents,ticket);
            return phase;
        },[out](std::vector<size_t>){return std::move(*out);});
    }
private:
    DataCatalogIndex17()=default;
public:
    // Called on the collecting worker or in replay only. Never wait for a
    // sibling worker on the pool. Parts are already complete at this point.
    explicit DataCatalogIndex17(Source data,std::vector<Part> parts,Ticket ticket):source(std::move(data)){
        if(!source || ticket.stale() || source->objects.size()>500000)throw std::invalid_argument("missing snapshot");
        auto n=source->objects.size();
        byType.reserve(source->fields.size());
        size_t expected=0;
        for(auto& part:parts){
            if(ticket.stale() || part.begin!=expected || part.end<part.begin || part.end>n)
                throw std::invalid_argument("invalid partition");
            expected=part.end;
            merge(byId,part.ids);merge(byType,part.types);merge(byName,part.labels);
        }
        if(expected!=n)throw std::invalid_argument("incomplete partition");
        children.build(n,parts,&Part::parents,ticket);
        reverse.build(n,parts,&Part::edges,ticket);
        schema(ticket);
    }
private:
    void schema(Ticket ticket){
        fieldIndex.reserve(source->fields.size());
        for(auto& [kind,fields]:source->fields){
            if(ticket.stale())throw std::runtime_error("obsolete");
            auto& map=fieldIndex[kind];
            map.reserve(fields.size());
            for(Ordinal i=0;i<fields.size();++i)
                if(!map.emplace(fields[i].name,i).second)throw std::invalid_argument("ambiguous field");
        }
        if(ticket.stale())throw std::runtime_error("obsolete");
    }
public:
    const Property* property(const std::string& kind,const std::string& field)const{
        auto type=fieldIndex.find(kind);
        if(type==fieldIndex.end())return nullptr;
        auto found=type->second.find(field);
        if(found==type->second.end())return nullptr;
        return &source->fields.at(kind)[found->second];
    }
    // A missing graph or new source revision requires a full rebuild.
    std::optional<Positions> affected(Positions seeds,uint64_t revision)const{
        if(!source->complete || source->revision!=revision)return {};
        std::vector<bool> seen(children.size());
        for(size_t j=0;j<seeds.size();++j){
            auto i=seeds[j];
            if(i>=seen.size())return {};
            if(seen[i])continue;
            seen[i]=true;
            for(auto links:{children[i],reverse[i]})
                for(auto to:links)if(!seen[to])seeds.push_back(to);
        }
        seeds.clear();
        for(Ordinal i=0;i<seen.size();++i)if(seen[i])seeds.push_back(i);
        return seeds;
    }
};
}
