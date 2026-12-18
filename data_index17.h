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
    std::vector<Positions> children,reverse;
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
            auto& rows=destination[key];
            rows.insert(rows.end(),values.begin(),values.end());
        }
    }
    // Called on the collecting worker or in replay only. Never wait for a
    // sibling worker on the pool. Parts are already complete at this point.
    explicit DataCatalogIndex17(Source data,std::vector<Part> parts,Ticket ticket):source(std::move(data)){
        if(!source || ticket.stale() || source->objects.size()>500000)throw std::invalid_argument("missing snapshot");
        auto n=source->objects.size();
        children.resize(n);reverse.resize(n);
        size_t expected=0;
        for(auto& part:parts){
            if(ticket.stale() || part.begin!=expected || part.end<part.begin || part.end>n)
                throw std::invalid_argument("invalid partition");
            expected=part.end;
            merge(byId,part.ids);merge(byType,part.types);merge(byName,part.labels);
            for(auto [parent,i]:part.parents)children.at(parent).push_back(i);
            for(auto [to,i]:part.edges)reverse.at(to).push_back(i);
        }
        if(expected!=n)throw std::invalid_argument("incomplete partition");
        for(auto& [kind,fields]:source->fields){
            auto& map=fieldIndex[kind];
            for(Ordinal i=0;i<fields.size();++i)
                if(!map.emplace(fields[i].name,i).second)throw std::invalid_argument("ambiguous field");
        }
        if(ticket.stale())throw std::runtime_error("obsolete");
    }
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
            for(auto links:{&children[i],&reverse[i]})
                for(auto to:*links)if(!seen[to])seeds.push_back(to);
        }
        seeds.clear();
        for(Ordinal i=0;i<seen.size();++i)if(seen[i])seeds.push_back(i);
        return seeds;
    }
};
}
