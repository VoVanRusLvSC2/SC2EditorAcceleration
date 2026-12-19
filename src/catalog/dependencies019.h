#pragma once
#include "scheduler17.h"
#include <tuple>
#include <map>
#include <string>
#include <optional>

namespace opening019 {
// Mutable archive cursors and native request/callback objects are deliberately
// absent. Only independent source reads may be deduplicated. Processing and
// publication still follow the supplied order, including repeated sources.
struct DocumentDependencyIndex19 {
    struct Source {
        std::string path,content,locale,settings;
        uint64_t layer=0;
        bool operator<(const Source& b)const{
            return std::tie(path,content,locale,settings,layer)<std::tie(b.path,b.content,b.locale,b.settings,b.layer);
        }
    };
    struct Request {
        Source source;
        std::vector<uint32_t> requiresEarlier;
    };
    std::vector<Source> unique;
    std::vector<uint32_t> order;
    std::vector<std::vector<uint32_t>> dependents;
    static std::optional<DocumentDependencyIndex19> build(const std::vector<Request>& requests){
        if(requests.empty() || requests.size()>65536)return {};
        DocumentDependencyIndex19 plan;
        plan.dependents.resize(requests.size());
        std::map<Source,uint32_t> ids;
        size_t edges=0;
        for(uint32_t pos=0;pos<requests.size();++pos){
            const auto& r=requests[pos];
            if(r.source.path.empty() || r.source.content.empty() || r.source.locale.empty() ||
                r.source.settings.empty() || (edges+=r.requiresEarlier.size())>500000)return {};
            // An unproven order (including a cycle) returns to the editor.
            for(auto ref:r.requiresEarlier){
                if(ref>=pos)return {};
                plan.dependents[ref].push_back(pos);
            }
            auto [it,inserted]=ids.emplace(r.source,uint32_t(plan.unique.size()));
            if(inserted)plan.unique.push_back(r.source);
            plan.order.push_back(it->second);
        }
        return plan;
    }
    template<class Read>
    auto prepare(accel17::Pool& pool,accel17::Ticket ticket,Read read)const{
        using Item=std::decay_t<decltype(read(unique.at(0)))>;
        using Value=std::shared_ptr<const Item>;
        using Items=std::vector<Value>;
        if(!ticket.owner || unique.empty())throw std::invalid_argument("No document");
        auto sources=std::make_shared<const std::vector<Source>>(unique);
        auto publication=std::make_shared<const std::vector<uint32_t>>(order);
        auto outputs=std::make_shared<Items>(unique.size());
        const auto count=(std::min)(size_t(32),unique.size());
        return pool.independent(ticket,true,count,[sources,outputs,read,count,ticket](size_t lane,size_t){
            for(auto i=lane;i<sources->size();i+=count){
                if(ticket.stale())throw std::runtime_error("Map changed");
                (*outputs)[i]=std::make_shared<const Item>(read(sources->at(i)));
            }
            return lane;
        },[outputs,publication](std::vector<size_t>){
            Items result;
            result.reserve(publication->size());
            for(auto pos:*publication)result.push_back(outputs->at(pos));
            return result;
        });
    }
};
}
