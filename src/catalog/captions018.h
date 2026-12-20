#pragma once
#include "scheduler17.h"
#ifdef SC2_V21
#include "cpu021.h"
#endif
#include "text_slots018.h"
#include <algorithm>
#include <array>
#include <mutex>
#include <string>
#include <string_view>

namespace opening018 {
// Append-only caption index for a single control fill. Only the UI appends;
// workers receive disjoint sealed ranges and publish their ordinals. No
// worker reads the cursor. A failed or not-yet-published lookup is a miss.
class CaptionDirectory {
public:
    using Label=std::shared_ptr<const std::wstring>;
    static constexpr unsigned limit=32768, pageSize=256, buckets=4096;
private:
    struct Chain {
        // Only a published entry can be read. An ordinal is stored plus one.
        std::array<uint16_t,pageSize> next,tag;
    };
    struct Page : Chain { std::array<Label,pageSize> labels; };
    // Module trees can build the strings directly in the indexed pages.
    // A row owns an alias to its page, never the directory or a worker.
    struct TextPage : Chain { std::array<std::wstring,pageSize> strings; };
    using TextPages=std::array<std::shared_ptr<TextPage>,limit/pageSize>;
#ifdef SC2_V21
    std::unique_ptr<opening021::CaptionSupply<TextPage>> supply;
#endif
    using Head=std::atomic<unsigned>;
    std::array<std::unique_ptr<Page>,limit/pageSize> pages{};
    const std::unique_ptr<TextPages> packed;
    std::unique_ptr<Head[]> heads;
    std::once_flag allocation;
    std::atomic<bool> initialized{false};
    unsigned used=0;
    static unsigned hash(std::wstring_view key) noexcept{
        return unsigned(std::hash<std::wstring_view>{}(key));
    }
    Chain& chain(unsigned i)const noexcept{
        if(packed)return *(*packed)[i/pageSize];
        return *pages[i/pageSize];
    }
    const std::wstring& text(unsigned i)const noexcept{
        if(packed)return (*packed)[i/pageSize]->strings[i%pageSize];
        return *pages[i/pageSize]->labels[i%pageSize];
    }
    Label label(unsigned i)const noexcept{
        if(packed)return Label((*packed)[i/pageSize],&text(i));
        return pages[i/pageSize]->labels[i%pageSize];
    }
public:
    explicit CaptionDirectory(bool own=false):packed(own?std::make_unique<TextPages>():nullptr){
#ifdef SC2_V21
        if(own && opening021::Budget::enabled())
            supply.reset(new(std::nothrow) opening021::CaptionSupply<TextPage>);
#endif
    }
#ifdef SC2_V21
    template<class Mark> void report21(unsigned module,Mark mark)const{
        if(supply)supply->report(module,mark);
    }
    void stop21()noexcept{if(supply)supply->stop();}
#endif
    unsigned size()const noexcept{return used;}
    size_t reservedBytes()const noexcept{
        const size_t count=(used+pageSize-1)/pageSize;
        return sizeof(*this)+(packed?sizeof(TextPages)+count*sizeof(TextPage):count*sizeof(Page))+
               (initialized.load(std::memory_order_acquire)?buckets*sizeof(Head):0);
    }
    Label store(std::wstring_view value,[[maybe_unused]] accel17::Pool* pool=nullptr){
        if(!packed || used==limit || value.size()>510)return {};
        auto& page=(*packed)[used/pageSize];
#ifdef SC2_V21
        if(!page && supply)page=supply->take();
#endif
        if(!page)page=std::make_shared<TextPage>();
        auto& result=page->strings[used%pageSize];
#ifdef SC2_V21
        if(supply)supply->consume(result,value.size());
#endif
        result.assign(value);
        ++used;
#ifdef SC2_V21
        if(supply)supply->observe(pool,used,value.size(),(limit-used)/pageSize);
#endif
        return Label(page,&result);
    }
    bool append(Label value){
        if(packed || !value || used==limit)return false;
        auto& page=pages[used/pageSize];
        if(!page)page=std::make_unique<Page>();
        page->labels[used%pageSize]=std::move(value);
        ++used;
        return true;
    }
    // The first publishing block prepares the directory. Only workers enter
    // call_once. Readers use an acquire check and miss while it is being built.
    void prepare(){
        if(initialized.load(std::memory_order_acquire))return;
        std::call_once(allocation,[this]{
            std::unique_ptr<Head[]> table(new Head[buckets]);
            for(unsigned i=0;i<buckets;++i)std::atomic_init(&table[i],0u);
            heads=std::move(table);
            initialized.store(true,std::memory_order_release);
        });
    }
    // Exactly one worker owns i. The release publishes label, tag AND next.
    // On a CAS failure acquire the new head before linking to its chain.
    void publish(unsigned i){
        auto& page=chain(i);
        const auto pos=i%pageSize;
        const auto& value=text(i);
        const auto code=hash(value);
        auto& head=heads[code&(buckets-1)];
        page.tag[pos]=uint16_t(code>>12);
        auto prior=head.load(std::memory_order_acquire);
        do{
            if(prior && text(prior-1)==value)return;
            page.next[pos]=uint16_t(prior);
        }while(!head.compare_exchange_weak(prior,i+1,std::memory_order_acq_rel,std::memory_order_acquire));
    }
    Label find(std::wstring_view key)const{return lookup(key,hash(key));}
    static Label findAcross(std::wstring_view key,const CaptionDirectory* current,
                            const CaptionDirectory* previous,unsigned& carried){
        if(!previous)return current?current->find(key):Label{};
        const auto code=hash(key);
        if(current)if(auto hit=current->lookup(key,code))return hit;
        auto hit=previous->lookup(key,code);
        if(hit)++carried;
        return hit;
    }
private:
    Label lookup(std::wstring_view key,unsigned code)const{
        if(!initialized.load(std::memory_order_acquire))return {};
        auto link=heads[code&(buckets-1)].load(std::memory_order_acquire);
        // Keep collision cost bounded even for pathological editor content.
        for(unsigned probes=0;link && probes<64;++probes){
            auto i=link-1;
            const auto& page=chain(i);
            const auto pos=i%pageSize;
            if(page.tag[pos]==uint16_t(code>>12) && text(i)==key)return label(i);
            link=page.next[pos];
        }
        return {};
    }
};

// The only cross-thread values are immutable, reference-counted captions.
// Identical text never implies identical items, parents, sort order or IDs.
class Captions {
public:
    using Label=std::shared_ptr<const std::wstring>;
    static constexpr unsigned batchSize=2048;
    // Keep the second wave reachable on short fills. For longer fills,
    // ramp to eight and then sixteen 128-entry blocks per submission.
    static constexpr unsigned threshold(unsigned queued) noexcept{
        return queued<1024?512u:queued<2048?1024u:batchSize;
    }
private:
    using Batch=std::vector<Label>;
    struct Index {
        const Batch labels;
        TextSlots slots;
        explicit Index(Batch&& batch):labels(std::move(batch)),slots(labels.size()){}
        std::wstring_view operator()(unsigned i)const{return *labels[i];}
    };
    // While an opening is in progress, keep all published labels searchable.
    // The UI owns the append cursor. Each immutable slot is assigned once
    // before dispatch. The table publishes its ordinal with release ordering.
    struct Stream {
        CaptionDirectory directory;
        explicit Stream(bool own=false):directory(own){}
        unsigned queued=0,retryAt=0;
        std::atomic<unsigned> active{0},peak{0};
        struct Activity {
            Stream& stream;
            explicit Activity(Stream& s):stream(s){
                auto n=++s.active;
                auto high=s.peak.load();
                while(n>high && !s.peak.compare_exchange_weak(high,n)){}
            }
            ~Activity(){--stream.active;}
        };
    };
    std::shared_ptr<Stream> stream;
    std::shared_ptr<const Stream> priorFill;
    // At most two disjoint ranges in flight. They can publish in either
    // order: each ordinal has one writer, and heads are updated by CAS.
    std::array<std::future<size_t>,2> pending;
    bool continuous=false;
#ifdef SC2_V19
    bool early=false;
    unsigned carriedPasses=0;
    friend struct CaptionProof19; // waits are confined to the standalone test
#endif
    void append(accel17::Pool* pool,Label label){
        if(!stream)stream=std::make_shared<Stream>();
        if(stream->directory.append(std::move(label)))dispatch(pool);
    }
    void dispatch(accel17::Pool* pool){
        auto& table=*stream;
        auto written=table.directory.size();
        auto count=written-table.queued;
        unsigned minimum=threshold(table.queued);
#ifdef SC2_V19
        // Publish the first two 128-entry blocks before a short view ends.
        // Subsequent waves amortize dispatch over progressively larger groups.
        if(early && table.queued<512)minimum=256;
#endif
        if(!pool || count<minimum || written<table.retryAt)return;
        // Never poll a busy future or re-submit a full queue on every row.
        table.retryAt=written+64;
        auto slot=std::find_if(pending.begin(),pending.end(),[](auto& job){
            return !job.valid() || job.wait_for(std::chrono::seconds(0))==std::future_status::ready;
        });
        if(slot==pending.end())return;
        if(slot->valid())slot->get();
        if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
        auto offset=table.queued;
        auto dest=stream;
        auto publish=[dest,offset](size_t a,size_t b){
                dest->directory.prepare();
                Stream::Activity running(*dest);
                for(auto i=a;i<b;++i)dest->directory.publish(offset+unsigned(i));
                return b;
            };
        auto reduce=[](std::vector<size_t> ends){return ends.size();};
        const accel17::Ticket ticket{version,version->load()};
#ifdef SC2_V21
        if(early && opening021::Budget::enabled()){
            // Partition the actual immutable range. The UI never waits on
            // these tasks, and every ordinal still has exactly one writer.
            const auto room=opening021::Budget::available(pool);
            const auto parts=(std::min)((std::max)(1u,room),(count+63)/64);
            *slot=pool->independent(ticket,true,parts,[publish,count,parts](size_t a,size_t b){
                return publish(count*a/parts,count*b/parts);
            },reduce);
        }else
#endif
        *slot=pool->blocks(ticket,true,count,128,publish,reduce);
        if(slot->valid()){table.queued=written;++submitted;}
        else ++missed;
    }
    using Ready=std::shared_ptr<const Index>;
    // Short-range repeats can be used before the first full batch is ready.
    // These are UI-owned references. A collision only evicts a hint.
    std::array<Label,128> recent{};
    static unsigned hint(std::wstring_view key)noexcept{
        if(key.empty())return 0;
        return (unsigned(key.size())*17+key.front()*7+key[key.size()/2]*31+key.back())&127;
    }
    accel17::Epoch version;
    Batch buffer;
    std::future<Ready> building;
    Ready ready;
    unsigned check=0;
    void poll(){
        if(building.valid() && building.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            ready=building.get();
    }
public:
    unsigned hits=0,submitted=0,missed=0,nearby=0,carried=0;
    void discardPrevious(){
        priorFill.reset();
#ifdef SC2_V19
        carriedPasses=0;
#endif
    }
    // Optional, Data only. Retain at most one small literal directory.
    // Cancel outstanding work as usual. Only acquired entries are readable.
    void closeFill(){
#ifdef SC2_V19
        if(early && continuous){
            // One packed directory, for at most three more adjacent passes
            // of the control. Grid admits only 128-code-unit subitems here.
            // Prefer a productive older index over a tiny delta on redisplay.
            const bool reuse=priorFill && carriedPasses<3 && carried && carried>=queued();
            std::shared_ptr<const Stream> keep;
            unsigned age=0;
            if(reuse){keep=priorFill;age=carriedPasses+1;}
            else if(queued()){keep=stream;age=1;}
            clear();
            priorFill=std::move(keep);
            carriedPasses=age;
            return;
        }
#endif
        auto keep=continuous && queued() && staged()<=4096 ? stream : nullptr;
        clear();
        priorFill=std::move(keep);
    }
#ifdef SC2_V21
    template<class Mark> void report21(unsigned module,Mark mark)const{
        if(stream)stream->directory.report21(module,mark);
    }
#endif
    unsigned queued()const{return stream?stream->queued:0;}
    unsigned staged()const{return stream?stream->directory.size():0;}
    unsigned peak()const{return stream?stream->peak.load():0;}
    void streaming(bool value=true){clear();continuous=value;}
#ifdef SC2_V19
    void earlyPages()noexcept{early=true;}
#endif
    void clear(){
        if(version)++*version;
#ifdef SC2_V21
        if(stream)stream->directory.stop21();
#endif
        pending={};stream.reset();discardPrevious();
        buffer.clear();ready.reset();building={};recent.fill({});
        check=hits=submitted=missed=nearby=carried=0;
    }
    ~Captions(){if(version)++*version;}
    Label find(std::wstring_view text){
        auto& last=recent[hint(text)];
        if(last && text==*last){++hits;++nearby;return last;}
        if(continuous){
            auto match=CaptionDirectory::findAcross(text,queued()?&stream->directory:nullptr,
                                                     priorFill?&priorFill->directory:nullptr,carried);
            if(!match)return {};
            ++hits;
            last=std::move(match);return last;
        }
        if(!(check++%32))poll();
        if(!ready)return {};
        auto id=ready->slots.find(text,*ready);
        if(!id)return {};
        ++hits;
        last=ready->labels[id-1];
        return last;
    }
    // A packed stream never changes backing store while a batch is live.
    // A full directory is just a miss; the caller can still store the label.
    Label pack(accel17::Pool* pool,std::wstring_view value){
        if(!continuous || value.size()>510)return {};
        if(!stream)stream=std::make_shared<Stream>(true);
        auto result=stream->directory.store(value,pool);
        if(result){
            recent[hint(value)]=result;
            dispatch(pool);
        }
        return result;
    }
    void add(accel17::Pool& pool,Label label){add(&pool,std::move(label));}
    void add(accel17::Pool* pool,Label label){
        if(!label || label->size()>510)return;
        recent[hint(*label)]=label;
        if(continuous){append(pool,std::move(label));return;}
        if(!buffer.capacity())buffer.reserve(batchSize);
        // While the asynchronous pool starts, remember the first batch only.
        // The next miss can submit it. Never allocate an unbounded backlog.
        if(buffer.size()<batchSize)buffer.push_back(std::move(label));
        if(buffer.size()<batchSize || !pool)return;
        poll();
        if(building.valid()){buffer.clear();++missed;return;}
        if(!version)version=std::make_shared<std::atomic<uint64_t>>(1);
        auto index=std::make_shared<Index>(std::move(buffer));
        buffer.clear();
        building=pool->blocks({version,version->load()},true,index->labels.size(),128,
            [index](size_t a,size_t b){
                for(auto i=a;i<b;++i)index->slots.intern(unsigned(i),*index);
                return b;
            },[index](std::vector<size_t>)->Ready{return index;});
        if(building.valid())++submitted;
        else ++missed;
    }
};
}
