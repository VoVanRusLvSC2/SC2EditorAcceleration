#pragma once
#include "burst020.h"
#include <array>
#include <memory>
#include <string>

namespace opening021 {
// The logical processor budget is shared with the host. A budget is an
// admission limit for a new batch, never a request to spin or start a pool.
struct Budget {
    static bool enabled()noexcept{
#ifdef SC2_V22
        static const bool on=accel17::option(L"SC2_V21_CPU") || accel17::option(L"SC2_V22_LAYOUT_POOL");
#else
        static const bool on=accel17::option(L"SC2_V21_CPU");
#endif
        return on;
    }
    static unsigned spare(unsigned busy,unsigned logical,unsigned lanes,unsigned running)noexcept{
        return opening020::Burst::width(busy,logical,lanes-(std::min)(lanes,running));
    }
    static unsigned available(accel17::Pool* pool)noexcept{
        if(!pool)return 0;
        auto metrics=pool->metrics();
        auto& current=opening020::Burst::sample();
        const unsigned logical=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        if(!current.all || !logical)return 0;
        // A short fill may end before a second system sample exists.
        // Admit at most two workers until a real delta becomes available.
        if(!current.measured)return (std::min)({2u,logical,
            metrics.lanes-(std::min)(metrics.lanes,metrics.running)});
        return spare(current.pct,logical,metrics.lanes,metrics.running);
    }
};

// Supply the actual backing store of immutable captions. There are no
// copies of editor objects in a task, only the capacity learned from the
// last group of literals. Each page has one producer and one UI consumer.
template<class Page,class Policy=Budget> class CaptionSupply {
    static constexpr unsigned maxPages=8;
    struct Metrics {
        std::atomic<unsigned> live{0},peak{0},built{0};
        std::atomic<uint64_t> cycles{0};
        struct Scope {
            Metrics& m;
            ULONG64 begin=0;
            explicit Scope(Metrics& state):m(state){
                auto n=++m.live;
                auto high=m.peak.load();
                while(n>high && !m.peak.compare_exchange_weak(high,n)){}
                QueryThreadCycleTime(GetCurrentThread(),&begin);
            }
            ~Scope(){
                ULONG64 end=0;
                if(begin && QueryThreadCycleTime(GetCurrentThread(),&end) && end>=begin)m.cycles+=end-begin;
                --m.live;
            }
        };
    };
    struct Entry {
        std::atomic<bool> ready{false};
        std::shared_ptr<Page> value;
    };
    struct Batch {
        std::array<Entry,maxPages> pages{};
        accel17::Epoch version=std::make_shared<std::atomic<uint64_t>>(1);
        unsigned count=0;
    };
    std::shared_ptr<Batch> active;
    std::shared_ptr<Metrics> stats;
    unsigned next=0,large=0,longer=0,taken=0,offered=0,used=0,asked=0;
    bool prepared=false;
    void submit(accel17::Pool* pool,unsigned count,unsigned reserve)noexcept{
        try{
            if(!stats)stats=std::make_shared<Metrics>();
            auto batch=std::make_shared<Batch>();
            batch->count=count;
            const accel17::Ticket ticket{batch->version,1};
            auto future=pool->independent(ticket,true,count,
                [batch,m=stats,reserve,ticket](size_t a,size_t b){
                    typename Metrics::Scope timing(*m);
                    for(auto i=a;i<b && !ticket.stale();++i){
                        auto& entry=batch->pages[i];
                        auto page=std::make_shared<Page>();
                        if(reserve){
                            unsigned pos=0;
                            for(auto& text:page->strings){
                                if(!(pos++%32) && ticket.stale())return size_t(0);
                                text.reserve(reserve);
                            }
                        }
                        entry.value=std::move(page);
                        ++m->built;
                        entry.ready.store(true,std::memory_order_release);
                    }
                    return b-a;
                },[](std::vector<size_t> parts){return parts.size();});
            if(future.valid()){
                next=0;offered+=count;
                active=std::move(batch);
            }
        }catch(...){/* Local allocation remains available on every miss. */}
    }
public:
    CaptionSupply(){opening020::Burst::sample();}
    ~CaptionSupply(){stop();}
    void stop()noexcept{
        if(active)++*active->version;
        active.reset();prepared=false;
    }
    // Called after a successful store, including on the local fallback path.
    void observe(accel17::Pool* pool,unsigned size,size_t length,unsigned remaining)noexcept{
        large+=length>7;
        longer+=length>23;
        if(size%64)return;
        // Reserve only when the observed labels are long enough to make
        // small-string storage insufficient for most of this input.
        const unsigned capacity=large<40?0u:longer>=32?47u:23u;
        large=longer=0;
        if(!pool || !remaining || (active && next<active->count))return;
        const auto room=Policy::available(pool);
        const auto count=(std::min)({maxPages,room,remaining});
        if(!count)return;
        asked=(std::max)(asked,count);
        submit(pool,count,capacity);
    }
    std::shared_ptr<Page> take()noexcept{
        prepared=false;
        if(!active || next==active->count)return {};
        // Pages are empty and interchangeable. A late first worker must
        // not hide another worker's completed page from the UI.
        for(unsigned i=0;i<active->count;++i){
            auto& entry=active->pages[i];
            if(!entry.ready.load(std::memory_order_acquire) || !entry.value)continue;
            ++next;++taken;prepared=true;
            return std::move(entry.value);
        }
        return {};
    }
    void consume(const std::wstring& slot,size_t length)noexcept{
        // Count only non-inline literals which used a worker's allocation.
        if(prepared && length>7 && slot.capacity()>=length)++used;
    }
    template<class Mark> void report(unsigned module,Mark mark)const{
        if(!offered)return;
        const bool data=module==0,layout=module==1;
        mark(data?"data21-pages":layout?"layout21-pages":"trigger21-pages",int(taken),offered);
        mark(data?"data21-peak":layout?"layout21-peak":"trigger21-peak",int(stats->peak.load()),asked);
        mark(data?"data21-storage":layout?"layout21-storage":"trigger21-storage",int(used),stats->built.load());
        mark(data?"data21-cycles":layout?"layout21-cycles":"trigger21-cycles",int(module),stats->cycles.load());
    }
};
}
