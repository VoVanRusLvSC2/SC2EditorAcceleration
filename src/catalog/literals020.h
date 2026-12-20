#pragma once
#include "background17.h"
#include "burst020.h"
#include <array>
#include <cstdint>
#include <future>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace opening020 {
// P1030 path projection. Only a diagnostic for path-shaped, ASCII display
// strings. A displayed string is never accepted as a Blizzard object key.
// Fixed output size in bytes, no filesystem access, and no folding of case.
struct PathKey {
    std::array<char,260> bytes{};
    unsigned size=0,prefix=0,component=0,lastDot=0;
    static bool slash(char c)noexcept{return c=='/' || c=='\\';}
    static unsigned root(std::string_view s)noexcept{
        if(s.size()<2)return 0;
        if(s[1]==':')return s.size()>2 && slash(s[2])?3u:2u;
        if(!slash(s[0]) || !slash(s[1]))return 0;
        unsigned separators=0;
        for(unsigned i=2;i<s.size();++i)
            if(slash(s[i]) && ++separators==2)return i+1;
        return unsigned(s.size());
    }
    static bool project(std::wstring_view literal,PathKey& out)noexcept{
        if(literal.size()>510 || literal.find_first_of(L"/\\")==literal.npos)return false;
        char input[510];
        for(size_t i=0;i<literal.size();++i){
            if(literal[i]>127 || !literal[i])return false;
            input[i]=char(literal[i]);
        }
        const std::string_view src(input,literal.size());
        const auto start=root(src);
        out={};
        auto& dst=out.bytes;
        auto& n=out.size;
        for(;n<start && n<dst.size();++n)dst[n]=slash(src[n])?'\\':src[n];
        unsigned floor=n;
        out.prefix=out.component=n;
        for(size_t i=start;i<src.size() && n<dst.size();++i){
            if(!slash(src[i])){dst[n++]=src[i];continue;}
            const auto part=std::string_view(dst.data()+out.component,n-out.component);
            if(part.empty() || part==".")n=out.component;
            else if(part==".." && out.component>floor){
                n=out.component-1;
                while(n>floor && dst[n-1]!='\\')--n;
            }else{
                dst[n++]='\\';
                if(part=="..")floor=n;
            }
            out.component=n;
        }
        // A trailing "." or ".." is a literal final component.
        out.lastDot=n;
        for(unsigned i=n;i>out.component;--i)if(dst[i-1]=='.'){out.lastDot=i-1;break;}
        return true;
    }
};

// A sealed page has a single owner on the window thread and an immutable
// snapshot on the existing pool. The raw page stays usable until publication.
class LiteralPages {
    static constexpr unsigned width=256,limit=65536;
    using Names=std::vector<std::wstring>;
    struct Packed {
        std::wstring chars;
        struct Slice { unsigned begin,count; };
        std::array<Slice,width> cells{};
        unsigned unique=0,paths=0,aliases=0;
        std::wstring_view at(unsigned i)const noexcept{
            const auto cell=cells[i];
            return {chars.data()+cell.begin,cell.count};
        }
    };
    using Result=std::shared_ptr<const Packed>;
    struct Page {
        std::shared_ptr<Names> names;
        std::future<Result> pending;
        Result packed;
    };
    std::vector<Page> pages;
    std::future<size_t> retiring;
    // The full batch is detached only after all cells become inaccessible.
    // No UI objects, HWNDs, Blizzard buffers or tree handles are retained.
    void retire()noexcept{
        if(pages.size()<4 || !Burst::enabled())return;
        auto* pool=accel17::available();
        const auto slots=Burst::slots(pool);
        if(!slots || (retiring.valid() && retiring.wait_for(std::chrono::seconds(0))!=std::future_status::ready))return;
        try{
            const auto count=pages.size();
            const auto parts=(std::min)(size_t(slots),count);
            auto owned=std::make_shared<std::vector<Page>>();
            owned->swap(pages);
            retiring=pool->independent({},false,parts,
                [owned,count,parts](size_t a,size_t b){
                    const auto end=count*b/parts;
                    for(auto i=count*a/parts;i<end;++i)(*owned)[i]=Page{};
                    return end-count*a/parts;
                },[](std::vector<size_t> counts){
                    size_t n=0;for(auto v:counts)n+=v;return n;
                });
            if(retiring.valid())catalog::sessionMark("data20-retire",int(parts),count);
        }catch(...){/* Local destruction still releases any unqueued pages. */}
    }
    // Per-fill concurrency for actual literal work, not the configured width
    // or a process-wide high-water mark from an earlier window.
    struct Activity {
        std::atomic<unsigned> live{0},peak{0};
        struct Scope {
            Activity& owner;
            explicit Scope(Activity& counter):owner(counter){
                const auto count=++owner.live;
                unsigned prior=owner.peak.load();
                while(prior<count && !owner.peak.compare_exchange_weak(prior,count)){}
            }
            ~Scope(){--owner.live;}
        };
    };
    std::shared_ptr<Activity> activity;
    unsigned high=0;
    void finishActivity()noexcept{
        if(activity)high=(std::max)(high,activity->peak.load());
        activity.reset();
    }
    accel17::Epoch epoch=std::make_shared<std::atomic<uint64_t>>(1);
    unsigned size=0,queued=0,ready=0,used=0,paths=0,aliases=0,duplicates=0;
    static Result prepare(const Names& names,accel17::Ticket ticket){
        auto result=std::make_shared<Packed>();
        std::unordered_map<std::wstring_view,unsigned> byText;
        std::unordered_set<std::string> byPath;
        byText.reserve(names.size());
        for(unsigned i=0;i<names.size();++i){
            if(!(i%32) && ticket.stale())return {};
            const std::wstring_view text=names[i];
            auto [entry,fresh]=byText.emplace(text,i);
            if(!fresh){
                result->cells[i]=result->cells[entry->second];
                continue;
            }
            result->cells[i]={unsigned(result->chars.size()),unsigned(text.size())};
            result->chars.append(text);
            result->chars.push_back(0);
            ++result->unique;
            PathKey key;
            if(PathKey::project(text,key)){
                ++result->paths;
                if(!byPath.emplace(key.bytes.data(),key.size).second)++result->aliases;
            }
        }
        // Validate every exact range before the UI can consume the packed copy.
        for(unsigned i=0;i<names.size();++i)
            if(result->at(i)!=std::wstring_view(names[i]))throw std::logic_error("literal packing");
        return result;
    }
public:
    void reset()noexcept{++*epoch;finishActivity();retire();pages.clear();size=0;}
    void report()noexcept{
        finishActivity();
        if(retiring.valid() && retiring.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{catalog::sessionMark("data20-released",int(retiring.get()));}catch(...){}
        }
        if(queued || ready || used){
            catalog::sessionMark("data20-peak",int(high),queued);
            catalog::sessionMark("data20-pages",int(ready),queued);
            catalog::sessionMark("data20-paths",int(aliases),paths);
            catalog::sessionMark("data20-reads",int(used),duplicates);
        }
        high=queued=ready=used=paths=aliases=duplicates=0;
    }
    unsigned add(std::wstring&& value){
        if(size==limit)return UINT_MAX;
        if(size%width==0){
            Page p;
            p.names=std::make_shared<Names>();
            p.names->reserve(width);
            pages.push_back(std::move(p));
        }
        auto& page=pages.back();
        page.names->push_back(std::move(value));
        if(page.names->size()==width){
            if(auto* pool=accel17::available()){
                const accel17::Ticket ticket{epoch,epoch->load()};
                std::shared_ptr<const Names> frozen=page.names;
                if(!activity)activity=std::make_shared<Activity>();
                page.pending=pool->submit(ticket,true,[counter=activity,frozen,ticket]{
                    Activity::Scope active(*counter);
                    return prepare(*frozen,ticket);
                });
                if(page.pending.valid())++queued;
            }
        }
        return size++;
    }
    void served(unsigned id)noexcept{
        if(id<size && pages[id/width].packed)++used;
    }
    std::wstring_view get(unsigned id){
        auto& page=pages.at(id/width);
        const auto local=id%width;
        if(page.pending.valid() && page.pending.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            auto next=page.pending.get();
            if(next){
                ++ready;duplicates+=width-next->unique;
                paths+=next->paths;aliases+=next->aliases;
                page.packed=std::move(next);
                if(!Burst::enabled())page.names.reset();
            }
        }
        if(page.packed){
            return page.packed->at(local);
        }
        return page.names->at(local);
    }
};
}
