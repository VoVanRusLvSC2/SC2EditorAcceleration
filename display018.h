#pragma once
#include "data_index17.h"
namespace opening018 {
// Captured row ordinals describe the view, never native object identifiers.
// Treat writes as hints until the full fresh list has matched in order.
class Display {
    using Index=accel17::DataCatalogIndex17;
    accel17::Epoch epoch;
    Index::Snapshot input;
    std::future<Index> building;
    unsigned filled=0;
    bool valid=false;
public:
    unsigned repeats=0;
    ~Display(){if(epoch)++*epoch;}
    void begin()noexcept{
        if(epoch)++*epoch;
        building={};input={};filled=repeats=0;valid=true;
    }
    void capture(int row,const wchar_t* text)noexcept{
        if(!valid)return;
        if(unsigned(row)>=50000 || !text || wcsnlen_s(text,512)>=511){valid=false;return;}
        try{
            auto& data=input.objects;
            if(data.size()<=unsigned(row))data.resize(size_t(row)+1);
            auto& obj=data[row];
            if(obj.type.empty()){obj.id=unsigned(row);obj.type="display";++filled;}
            else if(obj.name==text){++repeats;return;}
            obj.name=text;
        }catch(...){valid=false;}
    }
    unsigned finish(accel17::Pool* pool)noexcept{
        if(!pool || !valid || filled<1024 || filled!=input.objects.size()){valid=false;return 0;}
        valid=false;
        try{
            if(!epoch)epoch=std::make_shared<std::atomic<uint64_t>>(1);
            input.revision=epoch->load();
            auto snapshot=std::make_shared<const Index::Snapshot>(std::move(input));
            building=Index::parallel(*pool,snapshot,{epoch,snapshot->revision});
            return building.valid()?filled:0;
        }catch(...){return 0;}
    }
    bool ready()const{
        return building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }
    template<class Rows>
    std::shared_ptr<const Index> verified(const Rows& rows)noexcept{
        if(!ready())return {};
        try{
            auto index=std::make_shared<const Index>(building.get());
            auto& data=index->source->objects;
            if(index->source->revision!=epoch->load() || data.size()!=rows.size())return {};
            for(size_t i=0;i<rows.size();++i)if(data[i].name!=rows[i].name)return {};
            return index;
        }catch(...){return {};}
    }
};
}
