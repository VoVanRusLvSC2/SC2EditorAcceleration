// Standalone alternatives for deferred tree labels, included in namespace catalog.
struct LabelBlocks {
    std::shared_ptr<wchar_t> active;
    size_t used=0;
    static constexpr size_t limit=16384;
    void reset(){active.reset();used=0;}
};
struct BlockText {
    std::shared_ptr<wchar_t> owner;
    wchar_t* start=nullptr;
    size_t count=0;
    void assign(const wchar_t* s,LabelBlocks* pool=nullptr) {
        size_t length=wcslen(s);
        auto previous=std::move(owner);
        if(!pool || length>=LabelBlocks::limit) {
            owner=std::shared_ptr<wchar_t>(new wchar_t[length+1],std::default_delete<wchar_t[]>());
            start=owner.get();
        } else {
            if(!pool->active || length+1>LabelBlocks::limit-pool->used) {
                pool->active=std::shared_ptr<wchar_t>(new wchar_t[LabelBlocks::limit],
                                                     std::default_delete<wchar_t[]>());
                pool->used=0;
            }
            owner=pool->active;
            start=owner.get()+pool->used;
            pool->used+=length+1;
        }
        count=length;
        wmemcpy(start,s,length+1);
        previous.reset();
    }
    BlockText& operator=(const wchar_t* s) {assign(s);return *this;}
    size_t size() const {return count;}
    wchar_t* data() {static wchar_t empty[1]{};return start?start:empty;}
    const wchar_t* data() const {return start;}
    const wchar_t* c_str() const {return start?start:L"";}
    wchar_t operator[](size_t i) const {return start[i];}
    bool operator==(const wchar_t* other) const {return !wcscmp(other,c_str());}
};

struct PendingGroup {
    size_t count=0;
    std::vector<HTREEITEM> order;
    bool complete=true;
    void add(HTREEITEM item) {
        ++count;
        if(!complete) return;
        try { order.push_back(item); }
        catch(const std::bad_alloc&) { drop(); }
    }
    void drop(){
        complete=false;
        std::vector<HTREEITEM>().swap(order);
    }
    size_t operator--() {
        --count;
        // A rolling sequence of replacements can leave stale handles. The
        // map remains authoritative and native enumeration is always valid.
        if(complete && order.size()>count*2+128) drop();
        return count;
    }
};

static thread_local size_t lastBuildSize[2]={};
