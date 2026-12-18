#pragma once
#include "scheduler17.h"
#include "text_slots018.h"
#include <string>
#include <string_view>
#include <unordered_map>
namespace opening018 {
// Only displayed text and original positions are meaningful for this snapshot.
// The temporary views borrow the sealed vector during construction only.
struct DisplayIndex {
    using Names=std::vector<std::wstring>;
    Names names;
    std::vector<unsigned> first,group;
    using Result=std::shared_ptr<const DisplayIndex>;
    // No UI objects. Each lane writes only its disjoint range. The worker
    // winning a slot is arbitrary; the final ordinal always follows row order.
    static std::future<Result> parallel(accel17::Pool& pool,accel17::Ticket ticket,Names&& names){
        auto index=std::make_shared<DisplayIndex>();
        index->names=std::move(names);
        const size_t count=index->names.size();
        if(count<2048){
            return pool.submit(ticket,true,[ticket,index]()->Result{
                index->build(ticket);
                if(ticket.stale() || index->first.empty())return {};
                return index;
            });
        }
        auto slots=std::make_shared<TextSlots>(count);
        index->group.resize(count);
        return pool.blocks(ticket,true,count,256,
            [index,slots](size_t begin,size_t end){
                auto read=[&](unsigned i)->std::wstring_view{return index->names[i];};
                for(auto i=begin;i<end;++i)index->group[i]=slots->intern(unsigned(i),read);
                return end;
            },[ticket,index,count](std::vector<size_t>)->Result{
                std::vector<unsigned> order(count,~0u);
                index->first.reserve(count/2);
                for(unsigned i=0;i<count;++i){
                    if(!(i%256) && ticket.stale())return {};
                    auto& id=order[index->group[i]];
                    if(id==~0u){
                        id=unsigned(index->first.size());
                        if(id>=count/2)return {};
                        index->first.push_back(i);
                    }
                    index->group[i]=id;
                }
                return index;
            });
    }
    template<class Predicate>
    static std::future<std::vector<int>> search(accel17::Pool& pool,accel17::Ticket ticket,
                                                 Result data,Predicate accepts){
        if(data->group.size()!=data->names.size())throw std::logic_error("incomplete groups");
        if(data->first.size()<1024)
            return pool.submit(ticket,true,[data,accepts,ticket]{return data->matches(ticket,accepts);});
        auto flags=std::make_shared<std::vector<unsigned char>>(data->first.size());
        return pool.blocks(ticket,true,flags->size(),128,
            [data,accepts,flags](size_t a,size_t b){
                for(auto i=a;i<b;++i){
                    auto& name=data->names[data->first[i]];
                    (*flags)[i]=!name.empty() && accepts(name);
                }
                return b;
            },[data,flags,ticket](std::vector<size_t>){
                std::vector<int> result;
                for(unsigned i=0;i<data->group.size();++i){
                    if(!(i%256) && ticket.stale())return std::vector<int>{};
                    if((*flags)[data->group[i]])result.push_back(int(i));
                }
                return result;
            });
    }
    void build(accel17::Ticket ticket){
        std::unordered_map<std::wstring_view,unsigned> ids;
        ids.reserve(names.size()/2+1);
        group.reserve(names.size());
        for(unsigned i=0;i<names.size();++i){
            if(!(i%128) && ticket.stale())throw std::runtime_error("obsolete");
            auto [pos,added]=ids.try_emplace(names[i],unsigned(first.size()));
            if(added)first.push_back(i);
            // Search already falls back to the row scan above 50% unique.
            if(first.size()*2>names.size()){
                group.clear();
                first.clear();
                return;
            }
            group.push_back(pos->second);
        }
    }
    template<class Predicate>
    std::vector<int> matches(accel17::Ticket ticket,Predicate accepts)const{
        if(group.size()!=names.size())throw std::logic_error("incomplete groups");
        std::vector<unsigned char> accepted(first.size());
        for(unsigned i=0;i<first.size();++i){
            if(!(i%128) && ticket.stale())return {};
            auto& text=names[first[i]];
            accepted[i]=!text.empty() && accepts(text);
        }
        std::vector<int> result;
        for(unsigned i=0;i<group.size();++i){
            if(!(i%256) && ticket.stale())return {};
            if(accepted[group[i]])result.push_back(int(i));
        }
        return result;
    }
};

class Display {
    accel17::Epoch epoch;
    DisplayIndex::Names input;
    std::vector<unsigned char> seen;
    using Result=std::shared_ptr<const DisplayIndex>;
    std::future<Result> building;
    Result completed;
    unsigned filled=0;
    bool valid=false,started=false;
public:
    unsigned repeats=0;
    ~Display(){if(epoch)++*epoch;}
    void begin()noexcept{
        if(epoch)++*epoch;
        building={};completed.reset();input.clear();seen.clear();filled=repeats=0;valid=true;started=false;
    }
    void capture(int row,const wchar_t* text)noexcept{
        if(!valid)return;
        if(unsigned(row)>=50000 || !text){valid=false;return;}
        const auto length=wcsnlen_s(text,512);
        if(length>=511){valid=false;return;}
        try{
            if(input.size()<=unsigned(row)){
                input.resize(size_t(row)+1);
                seen.resize(input.size());
            }
            if(!seen[row]){seen[row]=1;++filled;}
            else if(input[row]==std::wstring_view(text,length)){++repeats;return;}
            input[row].assign(text,length);
        }catch(...){valid=false;}
    }
    bool startWorkers()noexcept{
        if(!valid || started || filled<512)return false;
        started=true;return true;
    }
    bool eligible()const noexcept{return valid && filled>=1024 && filled==input.size();}
    unsigned finish(accel17::Pool* pool)noexcept{
        if(!pool || !eligible()){valid=false;return 0;}
        valid=false;
        try{
            if(!epoch)epoch=std::make_shared<std::atomic<uint64_t>>(1);
            accel17::Ticket ticket{epoch,epoch->load()};
            building=DisplayIndex::parallel(*pool,ticket,std::move(input));
            return building.valid()?filled:0;
        }catch(...){return 0;}
    }
    bool ready()const{
        return building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }
    unsigned prepared()noexcept{
        if(ready()){
            try{completed=building.get();}
            catch(...){completed.reset();}
        }
        return completed?unsigned(completed->names.size()):0;
    }
    Result verified(const DisplayIndex::Names& rows)noexcept{
        if(!prepared())return {};
        auto index=std::move(completed);
        return index->names==rows?index:Result{};
    }
};
}
