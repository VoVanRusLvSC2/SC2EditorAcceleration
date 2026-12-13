#pragma once
// Cooperative counters for one owned GUI thread. Included inside namespace catalog.
// The lab creates the page before launch and reads it after exit. No file writes in dispatch.
namespace diagnostic {
using Tick=unsigned long long;
inline constexpr unsigned magic=0x31504647, format=1, capacity=8192;
enum Bucket : unsigned {
    Other, FirstTree, RepeatTree, CountTree, TreeChange, List, Measure, External, Life, BucketCount
};
struct Header {
    unsigned signature,version,limit,stride;
    volatile LONG pid;
    DWORD tid;
    volatile LONG committed,lost;
    Tick frequency,opened,calls,maxDepth;
};
struct Sample {
    Tick time,inclusive,own,window,n,detail,systemMs;
    int id;
    unsigned depth;
    char tag[32];
};
struct Totals {
    Tick calls,inclusive,own,longest,first,last,lastEnd,nested;
};
static_assert(sizeof(Header)==64 && sizeof(Sample)==96 && sizeof(Totals)==64);
struct Page {
    Header header;
    Totals total[BucketCount];
    Sample rows[capacity];
};
static_assert(sizeof(Page)==64*(1+BucketCount)+96*capacity);

static inline Tick now() noexcept {
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    return static_cast<Tick>(tick.QuadPart);
}
struct Level { Level* parent; Tick children; };
struct Recorder {
    Page* page=nullptr;
    bool detailMode=false;
    Level* level=nullptr;
    unsigned depth=0;
    HWND marked=nullptr;
    int id=0;
    Tick sequence=0;
    bool connect() noexcept {
        if(page) return true;
        constexpr wchar_t prefix[]=L"Local\\SC2V11-Stats-";
        wchar_t name[96]{};
        DWORD n=GetEnvironmentVariableW(L"SC2_V11_PROFILE",name,_countof(name));
        if(n!=_countof(prefix)-1+32 || wcsncmp(name,prefix,_countof(prefix)-1)) return false;
        for(size_t i=_countof(prefix)-1;i<n;++i) {
            if(!(name[i]>=L'0' && name[i]<=L'9') && !(name[i]>=L'a' && name[i]<=L'f')) return false;
        }
        HANDLE map=OpenFileMappingW(FILE_MAP_WRITE,FALSE,name);
        if(!map) return false;
        auto p=static_cast<Page*>(MapViewOfFile(map,FILE_MAP_WRITE,0,0,sizeof(Page)));
        CloseHandle(map);
        if(!p) return false;
        auto& h=p->header;
        LARGE_INTEGER hz{};
        if(h.signature!=magic || h.version!=format || h.limit!=capacity || h.stride!=sizeof(Sample)
           || h.committed || h.lost || !QueryPerformanceFrequency(&hz) ||
           InterlockedCompareExchange(&h.pid,static_cast<LONG>(GetCurrentProcessId()),0)!=0) {
            UnmapViewOfFile(p);
            return false;
        }
        h.tid=GetCurrentThreadId();
        h.frequency=static_cast<Tick>(hz.QuadPart);
        h.opened=now();
        wchar_t value[2]{};
        detailMode=GetEnvironmentVariableW(L"SC2_V11_PROFILE_DETAIL",value,2)==1 && value[0]==L'1';
        page=p;
        return true;
    }
    void disconnect() noexcept {
        if(!page || level) return;
        UnmapViewOfFile(page);
        *this={};
    }
    void record(HWND h,const char* tag,Tick n=0,Tick detail=0,Tick total=0,Tick own=0,
                Tick at=0) noexcept {
        if(!page) return;
        auto& head=page->header;
        const auto i=static_cast<unsigned>(head.committed);
        if(i>=capacity) {
            if(head.lost<0x7fffffff) InterlockedIncrement(&head.lost);
            return;
        }
        auto& row=page->rows[i];
        row.time=at?at:now();
        row.systemMs=GetTickCount64();
        row.window=static_cast<Tick>(reinterpret_cast<UINT_PTR>(h));
        row.id=h?(h==marked?id:GetDlgCtrlID(h)):0;
        row.n=n;
        // Never transport a raw message payload, even on a fallback path.
        row.detail=strcmp(tag,"fallback")==0?0:detail;
        row.depth=depth;
        row.inclusive=total;
        row.own=own;
        size_t length=0;
        while(length+1<sizeof(row.tag) && tag[length]) {
            row.tag[length]=tag[length];
            ++length;
        }
        row.tag[length]=0;
        MemoryBarrier();
        InterlockedExchange(&head.committed,static_cast<LONG>(i+1));
    }
    Bucket classify(const CWPSTRUCT& m,Tick tick) noexcept {
        HWND h=m.hwnd;
        const bool same=h && h==marked;
        switch(m.message) {
            case TVM_INSERTITEMW: case TVM_INSERTITEMA: {
                if(!h) return Other;
                if(!same) {
                    int number=GetDlgCtrlID(h);
                    if(number!=18 && number!=28) return Other;
                    wchar_t cls[64]{};
                    if(!GetClassNameW(h,cls,64) || _wcsicmp(cls,WC_TREEVIEWW)) return Other;
                    marked=h;
                    id=number;
                    sequence=0;
                }
                ++sequence;
                if(!(sequence&(sequence-1)) || !(sequence%1024)) {
                    const auto style=GetWindowLongW(h,GWL_STYLE);
                    unsigned flags=unsigned(IsWindowVisible(h)!=FALSE)
                         | (unsigned((style&WS_VISIBLE)!=0)<<1) | (unsigned((style&TVS_EDITLABELS)!=0)<<2)
                         | (unsigned(m.message==TVM_INSERTITEMW)<<3);
                    record(h,"tree-before",sequence,flags,0,0,tick);
                }
                return same?RepeatTree:FirstTree;
            }
            case TVM_GETCOUNT:
                if(same) {
                    record(h,"tree-count",sequence,InSendMessage()!=FALSE,0,0,tick);
                    return InSendMessage()?External:CountTree;
                }
                return CountTree;
            case TVM_SELECTITEM: case TVM_EXPAND: case TVM_SORTCHILDREN: case TVM_SORTCHILDRENCB:
                if(same) record(h,"tree-operation",sequence,m.message,0,0,tick);
                return TreeChange;
            case WM_SETREDRAW:
                if(h && (same || GetDlgCtrlID(h)==18 || GetDlgCtrlID(h)==28))
                    record(h,"redraw",same?sequence:0,m.wParam!=0,0,0,tick);
                return Life;
            case WM_SHOWWINDOW: case WM_PAINT: case WM_NCDESTROY:
                if(same) {
                    record(h,m.message==WM_PAINT?"tree-paint":m.message==WM_SHOWWINDOW?
                           "tree-show":"tree-destroy",sequence,m.message==WM_SHOWWINDOW && m.wParam,0,0,tick);
                    if(m.message==WM_NCDESTROY) {
                        marked=nullptr;
                        id=0;
                        sequence=0;
                    }
                }
                return Life;
            case LVM_GETSTRINGWIDTHW: return Measure;
            case LVM_SETITEMCOUNT: case LVM_GETITEMCOUNT: case LVM_INSERTITEMW:
            case LVM_INSERTITEMA: case LVM_SETITEMW: return List;
            default: return Other;
        }
    }
};
static thread_local Recorder session;

struct Scope {
    Recorder& recorder;
    Level level;
    Tick start;
    Bucket type;
    explicit Scope(Recorder& r,const CWPSTRUCT& m) noexcept:
          recorder(r),level{r.level,0},start(now()),type(Other) {
        r.level=&level;
        ++r.depth;
        auto& head=r.page->header;
        if(head.maxDepth<r.depth) head.maxDepth=r.depth;
        ++head.calls;
        type=r.classify(m,start);
    }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
    ~Scope() noexcept {
        const auto stop=now();
        auto& r=recorder;
        const auto interval=stop-start;
        const auto own=interval>=level.children?interval-level.children:0;
        auto& sum=r.page->total[type];
        if(!sum.calls || start<sum.first) sum.first=start;
        ++sum.calls;
        sum.last=start>sum.last?start:sum.last;
        sum.lastEnd=stop;
        sum.own+=own;
        sum.inclusive+=interval;
        if(interval>sum.longest) sum.longest=interval;
        if(level.parent) ++sum.nested;
        if(interval>=r.page->header.frequency/500)
            r.record(nullptr,"slow-observe",type,sum.calls,interval,own,start);
        r.level=level.parent;
        --r.depth;
        if(level.parent) level.parent->children+=now()-start;
    }
};
} // namespace diagnostic
