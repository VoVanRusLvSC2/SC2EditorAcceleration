// UI-thread-only navigation state. Included inside namespace catalog.
// The private benchmark passes a mask explicitly for comparisons. The
// standalone V9 benchmark needs the old deferred-label policy.
enum Candidate10 : unsigned { EagerText=1, RootNames=2, BranchNames=4, RecentPaths=8,
                             LocalRename=16, PatchLabel=32, CaptureNames=64, CaptureHash=128,
                             BlockLabels=256, ChildLists=512, LearnSize=1024,
                             MorePaths=2048, MoreGroups=4096, InlineCompare=8192, AppendTail=16384, WideGroups=32768,
                             ReuseFallback=65536, ChildHandles=131072,
                             GrowGroups=262144, LateNavigation=524288, ObserveLabels=1048576,
                             EagerPalette=2097152, PaletteTail=4194304, NativePalette=8388608, RememberPalette=16777216 };
#ifndef SC2_V10_TRIAL
#ifdef V9_BENCH
#define SC2_V10_TRIAL 0
#else
#ifdef SC2_V12_BASELINE
#define SC2_BRANCH_POLICY 0
#else
#define SC2_BRANCH_POLICY ChildLists
#endif
#define SC2_V10_TRIAL (SC2_BRANCH_POLICY|EagerText|RootNames|BranchNames|RecentPaths|LocalRename|PatchLabel|MorePaths|MoreGroups|WideGroups|ReuseFallback|ChildHandles|LateNavigation|ObserveLabels|NativePalette|RememberPalette)
#endif
#endif
static constexpr bool experiment(Candidate10 bit) {return (SC2_V10_TRIAL & bit)!=0;}

struct InsertCursor {
    HTREEITEM parent=nullptr, item=nullptr;
    unsigned long long epoch=0;
};
struct PathIndex {
    struct Entry { HTREEITEM item; mutable size_t key; };
    struct Group {
        HTREEITEM parent=nullptr;
        mutable std::vector<Entry> names;
        mutable unsigned scans=0;
        mutable bool ordered=false,dirty=false;
        // Bound repeated scans of broad groups without extra copies of labels or handles.
        // Entries in one bucket still require full hash and native text comparisons.
        mutable std::unique_ptr<unsigned[]> offsets;
        void partition() const {
            if(offsets || ordered || dirty || names.size()<4096 || ++scans<8) return;
            std::unique_ptr<unsigned[]> ranges(new(std::nothrow) unsigned[257]{});
            if(!ranges) return;
            for(const auto& e:names) ++ranges[(e.key&255)+1];
            unsigned next[256];
            for(unsigned i=0;i<256;++i) {
                next[i]=ranges[i];
                ranges[i+1]+=ranges[i];
            }
            // Each step places exactly one entry in its final bucket.
            for(unsigned i=0;i<256;++i) while(next[i]<ranges[i+1]) {
                const auto dest=names[next[i]].key&255;
                if(dest==i) ++next[i];
                else {
                    std::swap(names[next[i]],names[next[dest]]);
                    ++next[dest];
                }
            }
            offsets=std::move(ranges);
        }
        // Sorting is local to the index. The Win32 order never changes.
        void prepare() const {
            if(ordered || dirty || names.size()<512 || ++scans<8) return;
            std::sort(names.begin(),names.end(),[](auto& a,auto& b){return a.key<b.key;});
            ordered=true;
        }
    };
    struct Hit { std::wstring path; HTREEITEM item=nullptr; };
    static constexpr size_t groupLimit=experiment(WideGroups)?128:(experiment(MoreGroups)?64:8);
    static constexpr size_t entryLimit=experiment(WideGroups)?262144:65536;
    static constexpr size_t hitLimit=experiment(MorePaths)?32:8;
    static constexpr size_t initialGroups=experiment(GrowGroups)&&groupLimit>64?64:groupLimit;
    Group groups[initialGroups+1]; // slot zero reserved for the root
    std::unique_ptr<Group[]> extra;
    size_t activeGroups=0;
    const Group& at(size_t i) const {
        return i<=initialGroups ? groups[i] : extra[i-initialGroups-1];
    }
    Hit recent[hitLimit];
    size_t slots=0;
    unsigned long long epoch=0;
    size_t cursor=0,last=0;
    size_t visitLimit=32768,groupSize=4096;
    bool buckets=false,order=false,inlineRead=false,inlineLarge=false;
    size_t reserveHint=0;

    void configure(unsigned observed=0) {
        auto enabled=[](const wchar_t* name) {
            wchar_t value[2]{};
            return GetEnvironmentVariableW(name,value,2)==1 && value[0]==L'1';
        };
        if(enabled(L"SC2_V11_QUERY_WIDE") && experiment(MoreGroups)) {
            visitLimit=65536;
            groupSize=65536;
        }
        order=enabled(L"SC2_V11_QUERY_ORDER");
        buckets=!order && enabled(L"SC2_V11_QUERY_BUCKETS");
        inlineRead=enabled(L"SC2_V11_QUERY_INLINE");
        inlineLarge=enabled(L"SC2_V11_QUERY_LARGE");
        if(observed>4096 && groupSize>4096 && enabled(L"SC2_V11_QUERY_RESERVE"))
            reserveHint=(std::min)(groupSize,size_t(observed));
    }
    void forgetLabel(HTREEITEM item) {
        // Renaming another sibling can turn any recent hit into an ambiguous
        // path. Invalidate those hits, but retain unrelated groups of names.
        for(auto& hit:recent) hit.item=nullptr;
        for(size_t i=0;i<=(experiment(GrowGroups)?activeGroups:groupLimit);++i) {
            auto& g=i<=initialGroups?groups[i]:extra[i-initialGroups-1];
            if(!g.parent) continue;
            for(const auto& name:g.names) {
                if(name.item!=item) continue;
                if(experiment(PatchLabel)) {
                    // Zero forces one verified native read on the next lookup.
                    // This also handles a vetoed or adjusted rename.
                    name.key=0;
                    g.offsets.reset();
                    g.ordered=false;
                    g.dirty=true;
                    g.scans=0;
                } else {
                    g.parent=nullptr;
                    g.names.clear();
                }
                return;
            }
        }
    }
    static size_t key(const wchar_t* name,size_t count) {
        size_t value=14695981039346656037ull;
        for(size_t i=0;i<count;++i) value=(value^name[i])*1099511628211ull;
        return value;
    }
    const Group* find(HTREEITEM parent) const {
        if(experiment(GrowGroups)) {
            if(parent==TVI_ROOT) return groups[0].parent==TVI_ROOT ? &groups[0] : nullptr;
            for(size_t i=1;i<=activeGroups;++i) if(at(i).parent==parent) return &at(i);
            return nullptr;
        }
        for(const auto& g:groups) if(g.parent==parent) return &g;
        return nullptr;
    }
    void add(HTREEITEM parent,std::vector<Entry>& names) {
        if(names.empty() || names.size()>groupSize || find(parent)) return;
        size_t position=parent==TVI_ROOT ? 0 : 1+cursor++%groupLimit;
        if(experiment(GrowGroups) && position>initialGroups && !extra)
            extra=std::make_unique<Group[]>(groupLimit-initialGroups);
        auto& g=position<=initialGroups?groups[position]:extra[position-initialGroups-1];
        if(experiment(MoreGroups)) {
            // Charge vector capacity to the per-control memory limit.
            // Count vector capacity, including slots retained after rename.
            if(slots-g.names.capacity()+names.capacity()>entryLimit) return;
            slots=slots-g.names.capacity()+names.capacity();
        }
        if(experiment(GrowGroups) && position>activeGroups) activeGroups=position;
        g.parent=parent;
        g.scans=0;
        g.ordered=g.dirty=false;
        g.offsets.reset();
        g.names.swap(names);
    }
    HTREEITEM previous(const wchar_t* text,size_t size) const {
        for(const auto& x:recent)
            if(x.item && x.path.size()==size && !wmemcmp(x.path.data(),text,size)) return x.item;
        return nullptr;
    }
    void remember(const wchar_t* text,size_t size,HTREEITEM item) {
        auto& x=recent[last++%hitLimit];
        x.path.assign(text,size);
        x.item=item;
    }
};

// Captured while a newly attached tree is populated. A group is useful
// only if every successful insert was observed. On uncertainty discard
// the whole set and fall back to the enumerator.
struct CapturedGroups {
    std::unordered_map<HTREEITEM,PathIndex::Group> groups;
    size_t items=0;
    bool complete=true;
    const PathIndex::Group* find(HTREEITEM parent) const {
        if(!complete) return nullptr;
        auto found=groups.find(parent);
        return found==groups.end()?nullptr:&found->second;
    }
    void add(HTREEITEM parent,HTREEITEM item,size_t key) {
        if(!complete || !item) return;
        try {
            auto& g=groups[parent];
            if(++items>100000 || groups.size()>4096 || g.names.size()>=4096) {
                complete=false;
                return;
            }
            g.parent=parent;
            g.names.push_back({item,key});
        } catch(const std::bad_alloc&) {
            complete=false;
        }
    }
};

// Nested sends during native mutation must not populate a cache with an
// intermediate state. This guard has no reference to a possibly destroyed HWND.
static thread_local unsigned writingTree=0;
struct TreeMutation {
    bool active;
    explicit TreeMutation(bool write):active(write) { if(active) ++writingTree; }
    ~TreeMutation() { if(active) --writingTree; }
};
