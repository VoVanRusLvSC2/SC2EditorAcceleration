#pragma once
#include "scheduler17.h"
#include <string>
#include <unordered_map>
#include <limits>
#include <optional>

namespace opening019 {
// Positions start at 1. Zero is the synthetic root. Parents have already
// been inserted. No HWND, item handle, LPARAM or editor buffer enters a job.
struct TreeItem19 {
    uint32_t parent=0;
    std::wstring caption;
    std::vector<uint32_t> references;
    uint32_t type=0;
};
struct TreeLink19 {
    uint32_t parent=0,first=0,last=0,previous=0,next=0;
};
using TreeRows19=std::vector<TreeItem19>;
struct TreeIndex19 {
    std::vector<TreeLink19> links;
    std::unordered_map<std::wstring,std::vector<uint32_t>> byCaption;
    std::unordered_map<uint32_t,std::vector<uint32_t>> byType,dependents;
    std::shared_ptr<const TreeRows19> rows;
    using Result=std::shared_ptr<const TreeIndex19>;
    using Parents=std::vector<uint32_t>;
    // Navigation queries need no labels, types, or references. A block
    // owns only its own rows. For an older parent keep a local sibling
    // range and stitch its two boundaries after all writers finish.
    static auto linksOnly(accel17::Pool& pool,accel17::Ticket ticket,std::shared_ptr<const Parents> parents){
        if(!ticket.owner || !parents || parents->empty() || parents->size()>65536)
            throw std::invalid_argument("Incomplete navigation");
        auto index=std::make_shared<TreeIndex19>();
        index->links.resize(parents->size()+1);
        struct Range {uint32_t first=0,last=0;};
        using Part=std::unordered_map<uint32_t,Range>;
        return pool.blocks(ticket,true,parents->size(),256,
            [index,parents,ticket](size_t a,size_t b){
                Part prior;
                auto& links=index->links;
                for(uint32_t pos=uint32_t(a)+1;pos<=b;++pos){
                    auto parent=parents->at(pos-1);
                    if(parent>=pos || ticket.stale())throw std::invalid_argument("Invalid parent");
                    auto& row=links[pos];
                    row.parent=parent;
                    auto append=[&](auto& range){
                        row.previous=range.last;
                        if(range.last)links[range.last].next=pos;
                        else range.first=pos;
                        range.last=pos;
                    };
                    if(parent>a)append(links[parent]);
                    else append(prior[parent]);
                }
                return prior;
            },[index,ticket](std::vector<Part> parts)->Result{
                auto& links=index->links;
                for(const auto& part:parts){
                    if(ticket.stale())return {};
                    for(const auto& [id,range]:part){
                        auto& parent=links[id];
                        if(parent.last){
                            links[parent.last].next=range.first;
                            links[range.first].previous=parent.last;
                        }else parent.first=range.first;
                        parent.last=range.last;
                    }
                }
                return index;
            });
    }
    static auto build(accel17::Pool& pool,accel17::Ticket ticket,std::shared_ptr<const TreeRows19> rows){
        if(!ticket.owner || !rows || rows->empty() || rows->size()>65536)
            throw std::invalid_argument("Incomplete tree");
        auto index=std::make_shared<TreeIndex19>();
        index->rows=rows;
        index->links.resize(rows->size()+1);
        // Keep equal labels and duplicate links in insertion order. Each
        // partition only touches its own parent field and local buckets.
        struct Part {
            decltype(byCaption) names;
            decltype(byType) types,edges;
        };
        return pool.blocks(ticket,true,rows->size(),256,
            [index,ticket](size_t a,size_t b){
                Part part;
                for(uint32_t pos=uint32_t(a)+1;pos<=b;++pos){
                    const auto& row=index->rows->at(pos-1);
                    if(row.parent>=pos || row.caption.size()>1024 || row.references.size()>64 || ticket.stale())
                        throw std::invalid_argument("Unknown tree topology");
                    index->links[pos].parent=row.parent;
                    part.names[row.caption].push_back(pos);
                    part.types[row.type].push_back(pos);
                    for(auto ref:row.references){
                        if(!ref || ref>index->rows->size())throw std::invalid_argument("Unresolved reference");
                        part.edges[ref].push_back(pos);
                    }
                }
                return part;
            },[index,ticket](std::vector<Part> parts)->Result{
                auto merge=[](auto& out,auto& from){
                    for(auto& [key,items]:from){
                        auto [it,inserted]=out.try_emplace(key,std::move(items));
                        if(!inserted)it->second.insert(it->second.end(),items.begin(),items.end());
                    }
                };
                for(auto& part:parts){
                    if(ticket.stale())return {};
                    merge(index->byCaption,part.names);merge(index->byType,part.types);
                    merge(index->dependents,part.edges);
                }
                auto& links=index->links;
                for(uint32_t i=1;i<links.size();++i){
                    auto& parent=links[links[i].parent];
                    links[i].previous=parent.last;
                    if(parent.last)links[parent.last].next=i;
                    else parent.first=i;
                    parent.last=i;
                }
                return index;
            });
    }
};
// Both sources share topology. Template includes and expression references
// are ordinal edges supplied by a verified document snapshot only.
using LayoutIndex19=TreeIndex19;
using TriggerLibraryIndex19=TreeIndex19;

// One sealed first-population snapshot. Subsequent structural edits retire it.
// Poll only from the owner, with no blocking on slow or saturated workers.
struct TreeCheck19 {
    using Epoch=accel17::Epoch;
    bool layout;
    Epoch epoch=std::make_shared<std::atomic<uint64_t>>(1);
    TreeIndex19::Parents parents;
    std::future<TreeIndex19::Result> pending;
    TreeIndex19::Result ready;
    unsigned hits=0,errors=0;
    bool sealed=false;
    explicit TreeCheck19(bool ui):layout(ui){}
    ~TreeCheck19(){++*epoch;}
    void seal(accel17::Pool* pool){
        if(sealed || parents.empty() || !pool)return;
        sealed=true;
        auto data=std::make_shared<const TreeIndex19::Parents>(std::move(parents));
        pending=TreeIndex19::linksOnly(*pool,{epoch,epoch->load()},data);
    }
    void verify(uint32_t id,uint32_t expected,unsigned field){
        if(!ready && pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            ready=pending.get();
        if(!ready)return;
        const auto& r=ready->links.at(id);
        const auto value=field==0?r.first:field==1?r.next:field==2?r.parent:r.previous;
        if(value==expected)++hits;else ++errors;
    }
};
}
