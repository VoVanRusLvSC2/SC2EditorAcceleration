#pragma once
#include "data019.h"
#include <cstring>

namespace opening019 {
// This validates the identity of repeated literal column-zero writes only.
// A label is not an object ID or a locale sort key. No native write is skipped.
class LiteralCheck19 {
    static constexpr unsigned width=512,limit=16384;
    using Names=std::vector<std::wstring>;
    struct Page {
        Names text;
        std::future<DataSortCache19::Ready> job;
        DataSortCache19::Ready keys;
    };
    DataPopulationTransaction19 transaction;
    std::array<Page,limit/width> pages{};
    Ticket ticket;
    View19 view;
    unsigned filled=0;
    bool valid=false;
public:
    unsigned matched=0,different=0,late=0,queued=0,verified=0;
    static data98745::FrozenRow literal(const std::wstring& name){
        return {std::string(reinterpret_cast<const char*>(name.data()),name.size()*sizeof(wchar_t)),{},0,0};
    }
    void end(){
        transaction.reset();valid=false;
        for(auto& page:pages)page={};
    }
    void begin(){
        end();
        view.document=1; // local redraw scope only
        ++view.revision;view.columns={1};
        ticket=transaction.enter(view);
        filled=matched=different=late=queued=verified=0;valid=true;
    }
    void observe(int row,const wchar_t* text,Pool* pool){
        if(!valid)return;
        if(!text || unsigned(row)>filled || unsigned(row)>=limit){end();return;}
        const auto n=wcsnlen_s(text,257);
        if(n>256){end();return;}
        auto& page=pages[unsigned(row)/width];
        const auto offset=unsigned(row)%width;
        if(unsigned(row)==filled){
            if(offset==0)page.text.reserve(width);
            page.text.emplace_back(text,n);
            ++filled;
            if(offset+1==width && pool){
                auto data=std::make_shared<const Names>(std::move(page.text));
                page.job=DataSortCache19::prepare<std::wstring>(*pool,ticket,view,data,literal);
                if(page.job.valid())queued+=width;
            }
            return;
        }
        if(!page.keys && page.job.valid() &&
           page.job.wait_for(std::chrono::seconds(0))==std::future_status::ready)page.keys=page.job.get();
        bool same=false;
        if(page.keys){
            ++verified;
            auto& key=page.keys->objects.at(offset).name;
            same=key.size()==n*sizeof(wchar_t) && !std::memcmp(key.data(),text,key.size());
        }else if(offset<page.text.size())same=std::wstring_view(text,n)==page.text[offset];
        else{++late;return;}
        if(same)++matched;
        else{++different;end();}
    }
};
}
