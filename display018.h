#pragma once
#include "scheduler17.h"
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
    unsigned filled=0;
    bool valid=false;
public:
    unsigned repeats=0;
    ~Display(){if(epoch)++*epoch;}
    void begin()noexcept{
        if(epoch)++*epoch;
        building={};input.clear();seen.clear();filled=repeats=0;valid=true;
    }
    void capture(int row,const wchar_t* text)noexcept{
        if(!valid)return;
        if(unsigned(row)>=50000 || !text || wcsnlen_s(text,512)>=511){valid=false;return;}
        try{
            if(input.size()<=unsigned(row)){
                input.resize(size_t(row)+1);
                seen.resize(input.size());
            }
            if(!seen[row]){seen[row]=1;++filled;}
            else if(input[row]==text){++repeats;return;}
            input[row]=text;
        }catch(...){valid=false;}
    }
    unsigned finish(accel17::Pool* pool)noexcept{
        if(!pool || !valid || filled<1024 || filled!=input.size()){valid=false;return 0;}
        valid=false;
        try{
            if(!epoch)epoch=std::make_shared<std::atomic<uint64_t>>(1);
            accel17::Ticket ticket{epoch,epoch->load()};
            auto index=std::make_shared<DisplayIndex>();
            index->names=std::move(input);
            building=pool->submit(ticket,true,[ticket,index]()->Result{
                index->build(ticket);
                if(ticket.stale() || index->first.empty())return {};
                return index;
            });
            return building.valid()?filled:0;
        }catch(...){return 0;}
    }
    bool ready()const{
        return building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }
    template<class Rows>
    Result verified(const Rows& rows)noexcept{
        if(!ready())return {};
        try{
            auto index=building.get();
            if(!index || index->names.size()!=rows.size())return {};
            for(size_t i=0;i<rows.size();++i)if(index->names[i]!=rows[i].name)return {};
            return index;
        }catch(...){return {};}
    }
};
}
