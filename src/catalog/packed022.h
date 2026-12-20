#pragma once
#include <array>
#include <bitset>
#include <string_view>
#include "background17.h"

// A fill is row-major, the subsequent width pass is column-major. Capture
// successful literal writes in one append-only stream. A worker only sees a
// sealed stream and publishes an immutable column index. No HWNDs, fonts,
// caller buffers, editor identifiers or callbacks enter the worker queue.
namespace opening022 {
constexpr unsigned rows=16384, columns=7, band=128, slots=band*columns, batch=8;
constexpr size_t limit=4*1024*1024; // UTF-16 units per fill
constexpr unsigned maxChars=510;
struct Stream {
    std::vector<wchar_t> text;
    std::bitset<slots> present;
    void append(unsigned cell,std::wstring_view value){
        text.push_back(wchar_t(cell));
        text.push_back(wchar_t(value.size()));
        text.insert(text.end(),value.begin(),value.end());
        present.set(cell);
    }
};
struct Index {
    // Offset zero is absent. An empty literal still occupies one unit.
    std::array<unsigned,slots> offsets{};
    std::vector<wchar_t> values;
    std::wstring_view get(unsigned cell)const noexcept{
        const auto i=offsets[cell];
        return i?std::wstring_view(values.data()+i,values[i-1]):std::wstring_view{};
    }
    void build(const Stream& input){
        const auto& text=input.text;
        for(unsigned i=0;i<text.size();){
            offsets[text[i]]=i+2;
            i+=2+text[i+1];
        }
        values.reserve(text.size());
        for(unsigned col=0;col<columns;++col){
            unsigned last=slots;
            for(unsigned cell=col*band;cell<(col+1)*band;++cell){
                auto& at=offsets[cell];
                if(!at)continue;
                std::wstring_view value(text.data()+at,text[at-1]);
                if(last!=slots && get(last)==value){at=offsets[last];continue;}
                values.push_back(wchar_t(value.size()));
                at=unsigned(values.size());
                values.insert(values.end(),value.begin(),value.end());
                last=cell;
            }
        }
    }
};
struct Publication {
    Index index;
    std::atomic<bool> ready{false};
    void publish(const Stream& input){
        index.build(input);
        ready.store(true,std::memory_order_release);
    }
};
struct Strip {
    std::shared_ptr<Stream> pending;
    std::shared_ptr<Publication> result;
    std::bitset<slots> changed;
    bool worker=false,counted=false;
};
struct Counters {
    unsigned submitted=0,consumed=0,misses=0,serial=0;
    unsigned skipped=0,confirmed=0,reads=0,checked=0,packed=0,fonts=0;
};
struct Snapshot {
    std::array<Strip,rows/band> pages{};
    accel17::Epoch epoch=std::make_shared<std::atomic<uint64_t>>(0);
    size_t units=0;
    unsigned next=0;
    bool parallel=false;
    Counters stats;
    void clear()noexcept{
        ++*epoch;
        for(auto& page:pages)page=Strip{};
        units=next=0;
    }
    ~Snapshot(){++*epoch;}
    static unsigned slot(unsigned row,unsigned col){return col*band+row%band;}
    void seal(unsigned end,accel17::Pool* pool){
        const auto start=next;
        next=end;
        // Submit a group only once a useful run of rows has arrived.
        for(auto i=start;i<end;++i){
            auto& page=pages[i];
            if(!page.pending)continue;
            std::shared_ptr<const Stream> input=std::move(page.pending);
            auto result=page.result=std::make_shared<Publication>();
            if(pool){
                const accel17::Ticket stamp{epoch,epoch->load()};
                auto task=pool->submit(stamp,true,[input,result,stamp]{
                    if(!stamp.stale())result->publish(*input);
                });
                if(task.valid()){
                    ++stats.submitted;
                    page.worker=true;
                    continue;
                }
                // A saturated queue cannot push a burst of work onto the UI.
                page.result.reset();
                continue;
            }
            if(parallel){page.result.reset();continue;}
            result->publish(*input);
            ++stats.serial;
        }
    }
    void advance(unsigned end){
        while(next<end)seal((std::min)(end,next+batch),parallel?accel17::available():nullptr);
    }
    void append(unsigned row,unsigned col,std::wstring_view text){
        auto index=row/band;
        if(index>=next+batch)advance(index-index%batch);
        auto& page=pages[index];
        const auto cell=slot(row,col);
        if(index<next){page.changed.set(cell);return;}
        if(!page.pending)page.pending=std::make_shared<Stream>();
        auto& stream=*page.pending;
        if(stream.text.empty())stream.text.reserve(16384);
        stream.append(cell,text);
        units+=2+text.size();
    }
    void forget(unsigned row,unsigned col)noexcept{
        pages[row/band].changed.set(slot(row,col));
    }
    // A changed bit is final, even if a pending job publishes afterwards.
    std::wstring_view lookup(unsigned row,unsigned col,bool& worker){
        const auto index=row/band;
        auto& page=pages[index];
        const auto cell=slot(row,col);
        if(page.changed.test(cell))return {};
        if(index>=next){
            if(!page.pending || !page.pending->present.test(cell))return {};
            advance(index+1);
        }
        if(!page.result)return {};
        if(!page.result->ready.load(std::memory_order_acquire)){++stats.misses;return {};}
        worker=page.worker;
        return page.result->index.get(cell);
    }
    void used(unsigned row,bool worker){
        if(!worker)return;
        ++stats.packed;
        auto& page=pages[row/band];
        if(!page.counted){page.counted=true;++stats.consumed;}
    }
};
}
