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
    // Keep ownership of the sealed stream. Each job transposes row-major
    // writes to column-major lookup keys without copying the UTF-16 payload.
    // Last write wins. A zero offset denotes absence, even for empty strings.
    std::shared_ptr<const Stream> source;
    std::array<unsigned,slots> offsets{};
#ifdef SC2_V23
    // Keep length and start in one locality-friendly column lookup.
    // 22 offset bits fit the fill limit except an empty final cell at
    // exactly 2^22, so keep a separate 16-bit length for that boundary.
    std::array<std::uint16_t,slots> lengths{};
#endif
    std::wstring_view get(unsigned cell)const noexcept{
        const auto i=offsets[cell];
#ifdef SC2_V23
        return i?std::wstring_view(source->text.data()+i,lengths[cell]):std::wstring_view{};
#else
        return i?std::wstring_view(source->text.data()+i,source->text[i-1]):std::wstring_view{};
#endif
    }
    void build(const std::shared_ptr<const Stream>& input){
        source=input;
        const auto& text=input->text;
        for(unsigned i=0;i<text.size();){
            offsets[text[i]]=i+2;
#ifdef SC2_V23
            lengths[text[i]]=text[i+1];
#endif
            i+=2+text[i+1];
        }
        // Canonicalise equal runs within each column on the worker.
        // Never merge missing and empty cells or change row identities.
        for(unsigned col=0;col<columns;++col){
            unsigned previous=slots;
            for(unsigned cell=col*band;cell<(col+1)*band;++cell){
                if(!offsets[cell])continue;
                if(previous!=slots && get(previous)==get(cell))offsets[cell]=offsets[previous];
                else previous=cell;
            }
        }
    }
};
struct Activity {
    std::atomic<unsigned> live{0},peak{0};
    struct Scope {
        Activity& stats;
        explicit Scope(Activity& v):stats(v){
            const auto running=++stats.live;
            auto p=stats.peak.load();
            while(p<running && !stats.peak.compare_exchange_weak(p,running)){}
        }
        ~Scope(){--stats.live;}
    };
};
struct Publication {
    Index index;
    std::atomic<bool> ready{false};
    uint64_t cycles=0;
    void publish(const std::shared_ptr<const Stream>& input,Activity* activity=nullptr){
        if(activity){
            Activity::Scope counter(*activity);
            ULONG64 start=0,finish=0;
            QueryThreadCycleTime(GetCurrentThread(),&start);
            index.build(input);
            if(start && QueryThreadCycleTime(GetCurrentThread(),&finish) && finish>=start)cycles=finish-start;
        }else index.build(input);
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
    uint64_t cycles=0;
    unsigned submitted=0,consumed=0,misses=0,serial=0;
    unsigned advisory=0,skipped=0,confirmed=0,reads=0,checked=0,packed=0,fonts=0;
};
struct Snapshot {
    std::array<Strip,rows/band> pages{};
    accel17::Epoch epoch=std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<Activity> activity;
    size_t units=0;
    unsigned next=0,extent=0;
    bool demand=false;
    bool parallel=false;
    Counters stats;
    void clear()noexcept{
        ++*epoch;
        for(auto& page:pages)page=Strip{};
        activity.reset();
        units=next=extent=0;
        demand=false;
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
                if(!activity)activity=std::make_shared<Activity>();
                auto task=pool->submit(stamp,true,[input,result,stamp,work=activity]{
                    if(!stamp.stale())result->publish(input,work.get());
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
            // Only the demanded strip is built inline.
            result->publish(input);
            ++stats.serial;
        }
    }
    void advance(unsigned end){
        // A random first read must not synchronously index the entire table.
        if(end<=next)return;
        next=end-1;
        seal(end,nullptr);
    }
    void ahead(unsigned row){
        if(!parallel || !demand || next>=extent || row/band+2<next)return;
        if(auto* pool=accel17::requestRuntime())
            seal((std::min)(extent,next+batch),pool);
    }
    void confirm(unsigned row){
        // No speculative jobs on a one-pass fill. Start only after a full
        // run of native confirmations in one column on this control.
        demand=true;
        ahead(row);
    }
    void append(unsigned row,unsigned col,std::wstring_view text){
        auto index=row/band;
        extent=(std::max)(extent,index+1);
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
        ahead(row);
        if(!worker)return;
        ++stats.packed;
        auto& page=pages[row/band];
        if(!page.counted){
            page.counted=true;
            ++stats.consumed;
            stats.cycles+=page.result->cycles;
        }
    }
};
}
