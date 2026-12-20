#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <memory>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <future>
#include <atomic>
#include <chrono>
#include <algorithm>

#ifdef SC2_V17
#include "background17.h"
#ifdef SC2_V18
#include "captions018.h"
#include "row_cells018.h"
#include "tree_cpu018.h"
#include "display018.h"
#include "phase018.h"
#ifdef SC2_V19
#include "data_shadow019.h"
#include "fill_labels019.h"
#include "read019.h"
#include "trees019.h"
#endif
#endif
#endif

// Shared by the launcher extension and the private Toolkit worker.
// All state is per control, owned by its UI thread.
namespace catalog {
// The paired harness selects one candidate per trial. Release builds only
// compile in the accepted set. All control references are UI-thread local.
enum Trial : unsigned {
    MultiControl=1, ReserveTree=2, DirectLabel=4, ReuseLabel=8,
    WidthCapacity=16, WidthHot=32, WidthReserve=64, TableLookup=128,
    CompactMove=256, FastReveal=512, TableReserve=1024, PartialEvict=2048, RepeatOpen=4096, RootHandles=8192
};
#ifdef V9_BENCH
static thread_local unsigned trials=0;
#else
// Only candidates with verified labels/row identity and a repeatable gain.
static constexpr unsigned trials=MultiControl|DirectLabel|WidthCapacity|TableLookup|
                                 RepeatOpen|RootHandles;
#endif
static inline bool enabled9(Trial x){return (trials & x)!=0;}
struct LiveControls {
    HWND slots[8]{};
    unsigned cursor=0;
    void add(HWND h){slots[cursor++%8]=h;}
    void remove(HWND h){for (auto& s:slots) if(s==h) s=nullptr;}
    bool contains(HWND h)const {for(auto s:slots) if(s==h) return true;return false;}
};
static thread_local LiveControls live;
static thread_local HWND lastTree=nullptr, lastTable=nullptr, lastGrid=nullptr;
static thread_local HWND ignoredPalette=nullptr;

#include "catalog_diagnostics.h"

// Read settings once per process. No diagnostic file or timer calls on the normal path.
static bool tracing(){
    static const bool enabled=GetEnvironmentVariableW(L"SC2_CATALOG_LOG",nullptr,0)>1;
    return enabled || diagnostic::session.page!=nullptr;
}
static void trace(HWND h, const char* event, size_t count=0, size_t detail=0) {
    if (!tracing()) return;
    if(diagnostic::session.page) {
        diagnostic::session.record(h,event,count,detail);
        return;
    }
    static thread_local FILE* log=[] {
        wchar_t file[1024]{};
        DWORD length=GetEnvironmentVariableW(L"SC2_CATALOG_LOG",file,_countof(file));
        FILE* f=nullptr;
        if(length && length<_countof(file)) f=_wfsopen(file,L"a",_SH_DENYWR);
        return f;
    }();
    if (!log) return;
    fprintf(log,"%llu %p %d %s %zu %zu pid=%lu tid=%lu\n",GetTickCount64(),h,h?GetDlgCtrlID(h):0,event,count,detail,GetCurrentProcessId(),GetCurrentThreadId());
    fflush(log);
}

// Bounded first-use markers. No control text, document names or addresses.
static void sessionMark(const char* event,int id,size_t count=0) noexcept {
    static thread_local unsigned emitted=0;
    if(emitted>=256) return;
    // A module may live on a second UI thread. One CRT stream serializes
    // complete rows and avoids a second exclusive open rejecting its markers.
    static FILE* file=[] {
        wchar_t name[1024]{};
        auto n=GetEnvironmentVariableW(L"SC2_V13_MARKS",name,_countof(name));
        return n && n<_countof(name) ? _wfsopen(name,L"a",_SH_DENYWR) : nullptr;
    }();
    if(!file) return;
    ++emitted;
    fprintf(file,"%llu,%s,%d,%zu\n",GetTickCount64(),event,id,count);
    fflush(file);
}

// Sampling is opt-in. Time each synchronous message, including any nested
// control work. Values on different channels must not be added together.
enum class Channel { Dispatch,Insert,Sort,Expand,Cells,Filter,Show,Width,Count };
struct Timing {
    Channel key;
    LARGE_INTEGER start;
    explicit Timing(Channel channel):key(channel) {
        if(tracing()) QueryPerformanceCounter(&start);
    }
    ~Timing() {
        if(!tracing()) return;
        struct Counts {unsigned long long calls,ticks;};
        static thread_local Counts counters[static_cast<unsigned>(Channel::Count)]{};
        static const char* const names[]={"dispatch-qpc","insert-qpc","sort-qpc","expand-qpc",
                                          "cells-qpc","filter-qpc","show-qpc","width-qpc"};
        auto index=static_cast<unsigned>(key);
        auto& stat=counters[index];
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        stat.ticks+=now.QuadPart-start.QuadPart;
        ++stat.calls;
        if(!(stat.calls&(stat.calls-1))) trace(nullptr,names[index],stat.calls,stat.ticks);
    }
};

#include "catalog_blocks.h"
#include "catalog_grid.h"
#include "catalog_rows.h"

static LRESULT CALLBACK tableProc(HWND,UINT,WPARAM,LPARAM);
namespace dispatch {
constexpr UINT_PTR token=0x5C211;
static LRESULT CALLBACK asset(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
}
static LRESULT forwardTable(WNDPROC original,HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    return original?CallWindowProcW(original,h,msg,wp,lp):DefSubclassProc(h,msg,wp,lp);
}
struct Table {
    HiddenRows rows;
    bool pending=true;
    WNDPROC original=nullptr;

    int selectionMark=-1;
    size_t writes=0;
    int inserted=0;
    bool markedText=false,needsCell=false;
    size_t removed=0, shifted=0;
#ifdef CATALOG_TEST
    int failAt=-1, failCell=-1;
#endif

    // Filtering often removes almost every row, in descending order.
    // Preserve the owner's item-data lifetime even without native rows.
    LRESULT notifyRemoval(HWND h,int index) {
        NMLISTVIEW event{};
        event.hdr.hwndFrom=h;
        event.hdr.idFrom=static_cast<UINT_PTR>(GetDlgCtrlID(h));
        event.hdr.code=index<0 ? LVN_DELETEALLITEMS : LVN_DELETEITEM;
        event.iItem=index;
        if (index>=0) event.lParam=rows[index].data;
        return SendMessageW(GetParent(h),WM_NOTIFY,event.hdr.idFrom,reinterpret_cast<LPARAM>(&event));
    }

    void reset(HWND h) {
        if (rows.empty()) return;
        trace(h,"discard",rows.size(),writes);
        if (!notifyRemoval(h,-1)) {
            for (int i=static_cast<int>(rows.size())-1;i>=0;--i) notifyRemoval(h,i);
        }
        rows.clear();
        selectionMark=-1;
    }

    LRESULT apply(HWND h,UINT message,WPARAM index,LVITEMW* item) {
        auto param=reinterpret_cast<LPARAM>(item);
        // The local observer stays in its original subclass slot. Replay native
        // rows only below that slot. Higher layers saw the logical writes already.
        if(!original) return DefSubclassProc(h,message,index,param);
        if(gridOption(NativeRows) && IsWindowUnicode(h) &&
           GetWindowLongPtrW(h,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(tableProc)) {
            return CallWindowProcW(original,h,message,index,param);
        }
        // Preserve the chain whenever another owner has added a subclass.
        return SendMessageW(h,message,index,param);
    }

    bool show(HWND h) {
        if (!pending) return true;
        pending=false;

        Timing timing(Channel::Show);
        trace(h,"materializing",rows.size(),writes);
        if(original) ListView_SetItemCount(h,static_cast<int>(rows.size()));
        else DefSubclassProc(h,LVM_SETITEMCOUNT,rows.size(),0);
        // The native prefix owns its item data. Retry only the uncommitted suffix.
        int& index=inserted;
        while(index<static_cast<int>(rows.size())) {
            auto& row=rows[index];
            LVITEMW item{};
            item.mask=LVIF_PARAM|LVIF_TEXT;
            item.iItem=index;
            item.lParam=row.data;
            item.pszText=row.cells[0].data();
            if(!needsCell) {
#ifdef CATALOG_TEST
                int result=index==failAt ? -1 : static_cast<int>(apply(h,LVM_INSERTITEMW,0,&item));
#else
                int result=static_cast<int>(apply(h,LVM_INSERTITEMW,0,&item));
#endif
                if(result<0) {
                    pending=true;
                    trace(h,"insert-failed",index,rows.size());
                    return false;
                }
                needsCell=true;
            }
            item.iSubItem=1;
            item.mask=LVIF_TEXT;
            item.pszText=row.cells[1].data();
            if(
#ifdef CATALOG_TEST
               index==failCell ||
#endif
               !apply(h,LVM_SETITEMTEXTW,index,&item)) {
                pending=true;
                trace(h,"cell-failed",index,rows.size());
                return false;
            }
            needsCell=false;
            ++index;
        }
        if(original) ListView_SetSelectionMark(h,selectionMark);
        else DefSubclassProc(h,LVM_SETSELECTIONMARK,0,selectionMark);
        if (index && tracing()) {
            int matched=0;
            for (int i : {0,index/2,index-1}) for(int col=0;col<2;++col) {
                wchar_t text[2048]{};
                ListView_GetItemText(h,i,col,text,2048);
                if (rows[i].cells[col]==text) ++matched;
            }
            trace(h,"checked-cells",matched,6);
        }
        if(tracing()) trace(h,"materialized",index,ListView_GetItemCount(h));
        rows.release();
        return true;

    }
};

static bool validText(LPCWSTR text) {
    return text && text!=LPSTR_TEXTCALLBACKW;
}

static LRESULT CALLBACK tableProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    static thread_local HWND cached=nullptr;
    static thread_local Table* value=nullptr;
    Table* current;
    if(enabled9(TableLookup) && cached==h) current=value;
    else {
        current=reinterpret_cast<Table*>(GetPropW(h,L"SC2AccelCatalogTable"));
        if(enabled9(TableLookup)) {cached=h;value=current;}
    }
#ifdef SC2_TRAFFIC
    if(msg>=LVM_FIRST && msg<LVM_FIRST+256){
        static thread_local unsigned totals[256]{};
        auto n=++totals[msg-LVM_FIRST];
        if(n==1 || n%10000==0) sessionMark("list-message",int(msg-LVM_FIRST),n);
    }
#endif
    auto& table=*current;
    WNDPROC original=table.original;
    auto& rows=table.rows;

    if (msg==WM_NCDESTROY) {
        if(enabled9(TableLookup) && cached==h) {cached=nullptr;value=nullptr;}
        if (lastTable==h) lastTable=nullptr;
        if(original) SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
        else RemoveWindowSubclass(h,dispatch::asset,dispatch::token);
        RemovePropW(h,L"SC2AccelCatalogTable");
        trace(h,"delete-stats",table.removed,table.shifted);
        delete &table;
        return forwardTable(original,h,msg,wp,lp);
    }
    if (!table.pending) return forwardTable(original,h,msg,wp,lp);
    if (msg==WM_DESTROY) {
        table.pending=false;
        if(table.inserted || table.needsCell) {
            for(int i=static_cast<int>(rows.size())-1;i>=table.inserted+int(table.needsCell);--i)
                table.notifyRemoval(h,i);
        } else table.reset(h);
    } else if ((msg==WM_SHOWWINDOW && wp) ||
        (msg==WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS*>(lp)->flags & SWP_SHOWWINDOW))) {
        if(tracing()) trace(h,"switch",rows.size(),forwardTable(original,h,LVM_GETITEMCOUNT,0,0));
        table.show(h);
    } else if (msg>=LVM_FIRST && msg<LVM_FIRST+256) {
        if(table.inserted || table.needsCell) {
            if(msg==LVM_GETITEMCOUNT) return rows.size();
            if(!table.show(h)) return msg==LVM_INSERTITEMW ? -1 : FALSE;
            return forwardTable(original,h,msg,wp,lp);
        }
        switch(msg) {
        case LVM_DELETEITEM: {
            Timing timing(Channel::Filter);
            if (wp>=rows.size()) return FALSE;
            int index=static_cast<int>(wp);
            if (rows.size()==1 || rows.size()%4096==0) trace(h,"remove",index,rows.size());
            table.notifyRemoval(h,index);
            if(tracing()) {++table.removed;table.shifted+=rows.size()-wp-1;}
            rows.remove(wp);
            if (table.selectionMark==index) table.selectionMark=-1;
            else if (table.selectionMark>index) --table.selectionMark;
            return TRUE;
        }
        case LVM_DELETEALLITEMS:
            table.reset(h);
            return TRUE;
        case LVM_SETITEMCOUNT:
            if (wp<1000000) rows.reserve(wp);
            return TRUE;
        case LVM_GETITEMCOUNT:
            return rows.size();
        case LVM_INSERTITEMW: {
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (!item || item->mask!=LVIF_PARAM || static_cast<size_t>(item->iItem)>rows.size()) break;
            if(enabled9(TableReserve) && !rows.capacity()) rows.reserve(1024);
            rows.insert(static_cast<size_t>(item->iItem),item->lParam);
            if (table.selectionMark>=item->iItem) ++table.selectionMark;

            return item->iItem;
        }
        case LVM_GETITEMSTATE:
            if (wp<rows.size()) return 0;
            break;
#ifndef SC2_V13_BASELINE
        // Text-only messages carry the row in wParam. Keep the hidden list
        // logical until a stateful operation really needs native rows.
        case LVM_SETITEMTEXTW:
        case LVM_GETITEMTEXTW: {
            auto* cell=reinterpret_cast<LVITEMW*>(lp);
            if(!cell || wp>=rows.size() || unsigned(cell->iSubItem)>1 ||
               !validText(cell->pszText)) break;
            if(!table.markedText) {
                table.markedText=true;
                sessionMark("asset-text",26,rows.size());
            }
            auto& text=rows[wp].cells[cell->iSubItem];
            if(msg==LVM_SETITEMTEXTW) {
                rows.set(text,cell->pszText);
                ++table.writes;
                return TRUE;
            }
            if(cell->cchTextMax<=0) break;
            const size_t copied=(std::min)(text.size(),size_t(cell->cchTextMax-1));
            wmemcpy(cell->pszText,text.c_str(),copied);
            cell->pszText[copied]=0;
            return LRESULT(copied);
        }
#endif
        case LVM_SETITEMW:
        case LVM_GETITEMW: {
            Timing timing(Channel::Cells);
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (!item || static_cast<size_t>(item->iItem)>=rows.size() || static_cast<unsigned>(item->iSubItem)>1) break;
            auto& row=rows[item->iItem];
            if (msg==LVM_GETITEMW && item->mask==LVIF_PARAM) {
                item->lParam=row.data;
                return TRUE;
            }
            if (item->mask!=LVIF_TEXT || !validText(item->pszText)) break;
            auto& text=row.cells[item->iSubItem];
            if (msg==LVM_SETITEMW) {
                rows.set(text,item->pszText);
                ++table.writes;
            } else {
                if (item->cchTextMax<=0) break;
                wcsncpy_s(item->pszText,item->cchTextMax,text.c_str(),_TRUNCATE);
            }
            return TRUE;
        }
        case LVM_SETITEMSTATE: {
            auto* item=reinterpret_cast<LVITEMW*>(lp);
            if (item && !(item->state & item->stateMask) && (static_cast<int>(wp)==-1 || wp<rows.size())) return TRUE;

            break;
        }
        case LVM_SETSELECTIONMARK: {
            int before=table.selectionMark;
            table.selectionMark=static_cast<int>(lp);
            return before;
        }
        case LVM_GETSELECTIONMARK:
            return table.selectionMark;
        case LVM_GETSTRINGWIDTHW:
        case LVM_GETCOLUMNW:
        case LVM_GETHEADER:
        case LVM_GETCOLUMNWIDTH:
        case LVM_SETCOLUMNWIDTH:
        case LVM_GETEXTENDEDLISTVIEWSTYLE:
        case LVM_GETSELECTEDCOUNT:
        case LVM_GETIMAGELIST:
        case LVM_GETNEXTITEM:
            return forwardTable(original,h,msg,wp,lp);
        default: break;
        }
        trace(h,"fallback",msg,wp);
        // Fall back before operations that require real native rows (e.g. sorting).
        if(!table.show(h)) return msg==LVM_INSERTITEMW ? -1 : FALSE;
    }
    return forwardTable(original,h,msg,wp,lp);
}

#include "catalog_paths.h"

struct Branch {
    std::conditional_t<experiment(BlockLabels),BlockText,std::wstring> text;
    HTREEITEM parent=nullptr;
    int image=0,selected=0;
    bool icons=false;
};
static bool feature(const wchar_t* name) {
    wchar_t value[2]{};
    return GetEnvironmentVariableW(name,value,2)!=1 || *value!=L'0';
}

static constexpr wchar_t navigationProperty[] = L"SC2AccelModulePathV5";
static constexpr ULONG_PTR navigationTag = 0x53433550;
#ifdef SC2_INDEX14
#include "catalog_index14.h"
#endif
#ifdef SC2_SCENE15
struct Scene15;
static LRESULT sceneNotify(std::shared_ptr<Scene15>,HWND,UINT,WPARAM,LPARAM);
#endif
struct Tree {
#ifdef SC2_SCENE15
    std::shared_ptr<Scene15> scene;
#endif
#ifdef SC2_INDEX14
    std::shared_ptr<assets14::Live> assets;
#endif
    std::shared_ptr<PathIndex> paths;
    unsigned observedRows=0;
    std::shared_ptr<unsigned long long> readEpoch;
    std::shared_ptr<PathIndex> topology;
    std::shared_ptr<CapturedGroups> captured;
    std::shared_ptr<InsertCursor> tail;
    HWND boundOwner=nullptr, boundRoot=nullptr;
    WNDPROC originalTree=nullptr;
    bool fixedLabels=false;
    bool navigation=false;
    bool defer=true;
#ifndef SC2_V12_BASELINE
    // Scoped to consecutive append bursts on the asset tree. No cross-control state.
    HTREEITEM collapsedParent=nullptr;
    unsigned long long burstEpoch=0;
    void breakBurst() noexcept { collapsedParent=nullptr; ++burstEpoch; }
#endif
    bool collapsed(HTREEITEM parent) {
        return !(TreeView_GetItemState(h,parent,TVIS_EXPANDED)&TVIS_EXPANDED);
    }
    size_t deferred=0;
    HWND h;
    // Stable HTREEITEMs and editor-owned lParams are needed immediately for
    // filtering and selection. Only a collapsed node's presentation is deferred.
    using Branches = std::unordered_map<HTREEITEM,Branch>;
    Branches pending;
    // A sort or expansion needs only the unresolved labels of its own children.
    // Normalize both representations of the root to TVI_ROOT.
    using GroupInfo = std::conditional_t<experiment(ChildLists),PendingGroup,size_t>;
    std::unordered_map<HTREEITEM,GroupInfo> pendingChildren;
    LabelBlocks labels;
    size_t buildSize=0;
    void assignLabel(std::wstring& text,const wchar_t* s) {text=s;}
    void assignLabel(BlockText& text,const wchar_t* s) {text.assign(s,&labels);}
    static void addTo(size_t& count,HTREEITEM) {++count;}
    static void addTo(PendingGroup& group,HTREEITEM item) {group.add(item);}
    void rememberSize() {
        if(experiment(LearnSize) && buildSize>=512) lastBuildSize[navigation]=(std::min)(buildSize,size_t(65536));
        buildSize=0;
    }
    void remember(HTREEITEM item,Branch branch) {
        if(enabled9(ReserveTree) && pending.empty() && pending.bucket_count()<256)
            pending.reserve(512);
        auto parent=branch.parent;
        if(experiment(LearnSize) && ++buildSize==512 && lastBuildSize[navigation]>pending.bucket_count())
            pending.reserve(lastBuildSize[navigation]);
        if(pending.emplace(item,std::move(branch)).second) addTo(pendingChildren[parent],item);
    }
    void forget(Branches::iterator it) {
        auto count=pendingChildren.find(it->second.parent);
        if(count!=pendingChildren.end() && !--count->second) pendingChildren.erase(count);
        pending.erase(it);
    }
    static bool snapshotGroup(size_t, std::vector<HTREEITEM>&) {return false;}
    static bool snapshotGroup(const PendingGroup& group,std::vector<HTREEITEM>& items) {
        if(!group.complete) return false;
        try {
            items=group.order;
            return true;
        } catch(const std::bad_alloc&) {
            return false;
        }
    }
    void bindChildren(HTREEITEM parent) {
        if(!parent) parent=TVI_ROOT;
        auto found=pendingChildren.find(parent);
        if(found==pendingChildren.end()) return;
        if(experiment(ChildLists)) {
            std::vector<HTREEITEM> order;
            if(snapshotGroup(found->second,order)) {
                for(auto item:order) {
                    auto child=pending.find(item);
                    if(child!=pending.end() && child->second.parent==parent) bind(item);
                }
                return;
            }
        }
        auto item=parent==TVI_ROOT ? TreeView_GetRoot(h) : TreeView_GetChild(h,parent);
        while(item) {
            bind(item);
            // Binding can synchronously re-enter the control. Never keep a map
            // iterator across a native message.
            if(!pendingChildren.count(parent)) break;
            item=TreeView_GetNextSibling(h,item);
        }
    }
    struct ReleaseTiming {
        unsigned long long start=0, finish=0, cycles=0;
        DWORD tid=0;
    };
    std::future<ReleaseTiming> releasing;
    inline static std::atomic_flag releaseBusy=ATOMIC_FLAG_INIT;
    void finishRelease(bool wait=false) {
        if (!releasing.valid() ||
            (!wait && releasing.wait_for(std::chrono::seconds(0))!=std::future_status::ready)) return;
        const auto timing=releasing.get();
        if (timing.tid) {
            trace(h,"release-worker-qpc",timing.start,timing.finish);
            trace(h,"release-worker-cycles",timing.cycles,timing.tid);
        }
    }
    ~Tree() { rememberSize(); finishRelease(true); }

    void clearBranches() {
        rememberSize();
        if(experiment(BlockLabels)) labels.reset();
        pendingChildren.clear();
#ifdef V9_BENCH
        const bool enabled=[] {
#else
        static const bool enabled=[] {
#endif
            wchar_t value[2]{};
            return GetEnvironmentVariableW(L"SC2_ACCEL_PARALLEL_CATALOG",value,2)==1 && value[0]==L'1';
        }();
        finishRelease();
        if (enabled && pending.size()>=4096 && !releasing.valid() &&
            !releaseBusy.test_and_set(std::memory_order_acquire)) {
            try {
                auto retired=std::make_unique<Branches>();
                // A synchronous clear retains its buckets for the next rebuild.
                // Keep the new live map ready for the same number of entries.
                retired->rehash(pending.bucket_count());
                const auto count=pending.size();
                const bool measure=tracing();
                retired->swap(pending);
                // Only extension-owned strings, icons and inert map keys leave
                // the UI thread. The editor deletes its own items synchronously.
                releasing=std::async(std::launch::async,[entries=std::move(retired),measure]() mutable noexcept {
                    ReleaseTiming sample;
                    LARGE_INTEGER start{},end{};
                    ULONG64 before=0,after=0;
                    if(measure) {
                        sample.tid=GetCurrentThreadId();
                        QueryThreadCycleTime(GetCurrentThread(),&before);
                        QueryPerformanceCounter(&start);
                    }
                    entries.reset();
                    if(measure) {
                        QueryPerformanceCounter(&end);
                        QueryThreadCycleTime(GetCurrentThread(),&after);
                        sample.start=start.QuadPart;
                        sample.finish=end.QuadPart;
                        sample.cycles=after-before;
                    }
                    releaseBusy.clear(std::memory_order_release);
                    return sample;
                });
                trace(h,"release-enqueued",count);
                return;
            } catch(const std::bad_alloc&) {
                // Both maps have single owners even when worker creation fails.
            } catch(const std::system_error&) {
                // Complete synchronously if the thread pool is unavailable.
            }
            releaseBusy.clear(std::memory_order_release);
        }
        pending.clear();
    }
    // Terrain has two hidden palettes whose root is expanded programmatically.
    bool hidden=false;
    HTREEITEM prepared=nullptr,prior=nullptr;
    unsigned long long generation=0;
    unsigned paints=0,resizes=0;
    // Cache only root handles. Always fetch today's text and check for
    // ambiguity again, even for an identical request on the same document.
    std::vector<HTREEITEM> roots;
    void invalidate(HTREEITEM label=nullptr){
        if(!label) observedRows=0;
        if(readEpoch) ++*readEpoch;
        if(experiment(ChildHandles)) topology.reset();
        if(paths) {
            ++paths->epoch;
            if(experiment(LocalRename) && label) paths->forgetLabel(label);
            else paths.reset();
        }
        prior=prepared=nullptr;
        if(enabled9(RootHandles)) roots.clear();
        ++generation;
    }
    void reveal(HTREEITEM first) {
        for(auto item=first;item;item=TreeView_GetNextSibling(h,item)) {
            bind(item);
            if(enabled9(FastReveal) && pending.empty()) break;
            if (TreeView_GetItemState(h,item,TVIS_EXPANDED)&TVIS_EXPANDED)
                reveal(TreeView_GetChild(h,item));
        }
    }

    void visible() {
        if (!hidden) return;
        hidden=false;
        trace(h,"palette-show",pending.size());
        if (!pending.empty()) reveal(TreeView_GetRoot(h));
    }

    void bind(HTREEITEM item) {
        auto it=pending.find(item);
        if (it==pending.end()) return;
        auto branch=std::move(it->second);
        forget(it);
        TVITEMW update{};
        update.hItem=item;
        update.mask=TVIF_TEXT;
        update.pszText=branch.text.data();
        if (branch.icons) {
            update.mask|=TVIF_IMAGE|TVIF_SELECTEDIMAGE;
            update.iImage=branch.image;
            update.iSelectedImage=branch.selected;
        }
        auto epoch=generation;
        if(!TreeView_SetItem(h,&update) && epoch==generation) {
            remember(item,std::move(branch));
            invalidate();
        }
    }

    void expand(HTREEITEM parent) {
        Timing timing(Channel::Expand);
        if (hidden || !parent || parent==prepared || pending.empty() ||
                (enabled9(RepeatOpen) && prior==parent)) return;
        // TVM_EXPAND can immediately cause TVN_ITEMEXPANDING on the same parent.
        // Never reuse a pass across a mutation or a failed bind.
        auto epoch=generation;
        if(enabled9(RepeatOpen)) prior=prepared;
        prepared=parent;
        size_t before=pending.size();
        bind(parent);
        bindChildren(parent);
        if(epoch!=generation) prior=prepared=nullptr;
        if (before>pending.size()) trace(h,"branch",before-pending.size(),pending.size());
    }

    void erase(HTREEITEM item) {
        if (pending.empty()) return;
        if (!item || item==TVI_ROOT) {
            clearBranches();
            return;
        }
        auto it=pending.find(item);
        if(it!=pending.end()) forget(it);
        if(pending.empty()) return;
        for (auto child=TreeView_GetChild(h,item);child;child=TreeView_GetNextSibling(h,child)) erase(child);
    }
};

static LRESULT CALLBACK treeOwner(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto* tree=reinterpret_cast<Tree*>(data);
    if (msg==WM_NOTIFY && lp) {
        auto* n=reinterpret_cast<NMTREEVIEWW*>(lp);
#ifdef SC2_SCENE15
        if(n->hdr.hwndFrom==tree->h && tree->scene)
            return sceneNotify(tree->scene,h,msg,wp,lp);
#endif
#ifndef SC2_V12_BASELINE
        if(n->hdr.hwndFrom==tree->h) tree->breakBurst();
#endif
        if (n->hdr.hwndFrom==tree->h && (n->hdr.code==TVN_ITEMEXPANDINGW || n->hdr.code==TVN_ITEMEXPANDINGA)
            && (n->action&TVE_EXPAND)) tree->expand(n->itemNew.hItem);
    }
    if (msg==WM_NCDESTROY) {
        tree->boundOwner=nullptr;
        RemoveWindowSubclass(h,treeOwner,id);
    }
    return DefSubclassProc(h,msg,wp,lp);
}

// Read the current filtered catalog in its owning UI thread. A successful
// request returns a real leaf handle. Zero asks the picker to use MSAA.
static constexpr ULONG_PTR lookupTag = 0x5343324D;
static constexpr wchar_t lookupProperty[] = L"SC2AccelCatalogLookupV1";

static bool labelSpace(wchar_t c) {
    // Whitespace stripped by Python str.strip on Windows UTF-16 labels.
    return (c>=9 && c<=13) || (c>=28 && c<=32) || c==0x85 || c==0xA0 ||
           c==0x1680 || (c>=0x2000 && c<=0x200A) || c==0x2028 ||
           c==0x2029 || c==0x202F || c==0x205F || c==0x3000;
}

static void removeOwner(Tree& tree) noexcept {
    // A reparented control can outlive its first parent, or vice versa.
    // Remove only this exact registration from its original owner.
    auto parent=tree.boundOwner;
    tree.boundOwner=nullptr;
    const auto key=reinterpret_cast<UINT_PTR>(tree.h);
    DWORD_PTR current=0;
    if(parent && GetWindowSubclass(parent,treeOwner,key,&current) &&
       current==reinterpret_cast<DWORD_PTR>(&tree))
        RemoveWindowSubclass(parent,treeOwner,key);
}

static bool catalogLabel(HWND h, HTREEITEM node, std::wstring& label) {
    wchar_t text[512]{};
    TVITEMW item{};
    item.mask=TVIF_TEXT;
    item.hItem=node;
    item.pszText=text;
    item.cchTextMax=_countof(text);
    if (!TreeView_GetItem(h,&item)) return false;
    size_t end=wcsnlen_s(text,_countof(text));
    if (end>=_countof(text)-1) return false;
    size_t start=0;
    while(start<end && labelSpace(text[start])) ++start;
    while(end>start && labelSpace(text[end-1])) --end;
    label.assign(text+start,end-start);
    return true;
}

static HTREEITEM catalogLookup(HWND h, const COPYDATASTRUCT& request,Tree* source=nullptr) {
    (void)source;
    if (!request.lpData || request.cbData<4*sizeof(wchar_t) ||
        request.cbData>4096 || request.cbData%sizeof(wchar_t)) return nullptr;
    auto first=static_cast<const wchar_t*>(request.lpData);
    const auto end=first+request.cbData/sizeof(wchar_t);
    const bool path=first[0]==L'P';
    if ((!path && first[0]!=L'N') || first[1] || end[-1]) return nullptr;
    std::vector<std::wstring> fields;
    for(auto at=first+2;at<end;) {
        const auto size=wcsnlen_s(at,end-at);
        if (!size || size>510 || fields.size()>=32) return nullptr;
        fields.emplace_back(at,size);
        at+=size+1;
    }
    if (fields.empty() || (!path && fields.size()>2)) return nullptr;
    auto count=TreeView_GetCount(h);
#ifdef SC2_INDEX14
    if(path && count>600 && source && source->assets) {
        auto cache=source->assets;
        try {
            auto node=cache->find(fields,count);
            if(!node || TreeView_GetChild(h,node))return nullptr;
            auto current=node;
            std::wstring name;
            for(auto it=fields.rbegin();it!=fields.rend();++it) {
                if(!current || !catalogLabel(h,current,name) || name!=*it)return nullptr;
                current=TreeView_GetParent(h,current);
            }
            return current?nullptr:node;
        } catch(...) {return nullptr;}
    }
#endif
    if (!count || count>600) return nullptr;
    unsigned visited=0;
    std::wstring label;
    auto root=TreeView_GetRoot(h);
    if(path) {
        HTREEITEM node=nullptr;
        for(const auto& part:fields) {
            HTREEITEM match=nullptr;
            for(auto item=root;item;item=TreeView_GetNextSibling(h,item)) {
                if (++visited>count || !catalogLabel(h,item,label)) return nullptr;
                if(label==part) {
                    if(match) return nullptr;
                    match=item;
                }
            }
            if(!match) return nullptr;
            node=match;
            root=TreeView_GetChild(h,node);
        }
        return root ? nullptr : node;
    }
    HTREEITEM match=nullptr;
    std::vector<HTREEITEM> stack;
    if(root) stack.push_back(root);
    while(!stack.empty()) {
        auto item=stack.back();
        stack.pop_back();
        if(++visited>count) return nullptr;
        auto sibling=TreeView_GetNextSibling(h,item);
        if(sibling) stack.push_back(sibling);
        auto child=TreeView_GetChild(h,item);
        if(child) {
            stack.push_back(child);
            continue;
        }
        if(!catalogLabel(h,item,label)) return nullptr;
        for(auto& c:label) {
            if(c>127) return nullptr; // Let the picker handle full Unicode case folding.
            if(c>=L'A' && c<=L'Z') c+=L'a'-L'A';
        }
        for(const auto& name:fields) {
            if(name==label) {
                if(match) return nullptr;
                match=item;
                break;
            }
        }
    }
    return match;
}

// Resolve a full path inside this control only. Never return the first of
// two equal siblings, nor reuse native handles across a document change.
static HTREEITEM modulePath(Tree& tree, const COPYDATASTRUCT& request) {
    if(!request.lpData || request.cbData<4 || request.cbData>4096 ||
       request.cbData%sizeof(wchar_t)) return nullptr;
    auto part=static_cast<const wchar_t*>(request.lpData);
    const auto end=part+request.cbData/sizeof(wchar_t);
    if(end[-1]) return nullptr;
    if(writingTree) return nullptr;
    TreeMutation lookupGuard(true);
    if(!tree.readEpoch) tree.readEpoch=std::make_shared<unsigned long long>(0);
    auto stamp=tree.readEpoch;
    const auto epoch=*stamp;
    // In editable or callback trees, reuse only sibling handles. Read every
    // displayed label again on each request. No results survive a mutation.
    if(experiment(ChildHandles) && !tree.defer && !tree.topology)
        tree.topology=std::make_shared<PathIndex>();
    const auto topology=tree.topology;
    HTREEITEM match=nullptr;
    unsigned depth=0,visited=0;
    std::wstring scratch;
    while(part<end) {
        size_t length=wcsnlen_s(part,end-part);
        if(!length || length>510 || ++depth>48) return nullptr;
        bool cached=enabled9(RootHandles) && depth==1 && !tree.roots.empty();
        const auto parent=match;
        auto group=parent && topology ? topology->find(parent):nullptr;
        std::vector<PathIndex::Entry> children;
        auto child=cached ? tree.roots.front() : (group ? group->names.front().item :
            (parent ? TreeView_GetChild(tree.h,parent) : TreeView_GetRoot(tree.h)));
        match=nullptr;
        std::vector<HTREEITEM> roots;
        size_t position=0;
        for(auto node=child;node;) {
            if(++visited>32768 || *stamp!=epoch) return nullptr;
            bool equal=false;
            auto deferred=enabled9(DirectLabel) ? tree.pending.find(node) : tree.pending.end();
            if(deferred!=tree.pending.end()) {
                // Use exactly the same whitespace and truncation rules as catalogLabel.
                const auto& text=deferred->second.text;
                size_t first=0, last=text.size();
                if(last>=511) return nullptr;
                while(first<last && labelSpace(text[first])) ++first;
                while(last>first && labelSpace(text[last-1])) --last;
                equal=(last-first==length && !wmemcmp(text.data()+first,part,length));
            } else {
                std::wstring local;
                auto& name=(enabled9(ReuseLabel)||experiment(ReuseFallback)) ? scratch : local;
                if(!catalogLabel(tree.h,node,name) || *stamp!=epoch) return nullptr;
                equal=name==part;
            }
            if(equal) {
                if(match) return nullptr;
                match=node;
            }
            if(cached) {
                node=++position<tree.roots.size() ? tree.roots[position] : nullptr;
            } else if(group) {
                node=++position<group->names.size() ? group->names[position].item : nullptr;
            } else {
                if(parent && topology && children.size()<=4096) children.push_back({node,0});
                if(enabled9(RootHandles) && depth==1 && roots.size()<=4096) roots.push_back(node);
                node=TreeView_GetNextSibling(tree.h,node);
            }
        }
        if(*stamp!=epoch || !match) return nullptr;
        if(parent && topology && !group) topology->add(parent,children);
        if(enabled9(RootHandles) && !cached && depth==1 && roots.size()<=4096)
            tree.roots.swap(roots);
        part+=length+1;
    }
    return match;
}

#include "catalog_lookup.h"
#include "catalog_observation.h"

#include "catalog_active.h"
static LRESULT CALLBACK treeProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static LRESULT treeBody(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& tree=*reinterpret_cast<Tree*>(data);
#ifndef SC2_V12_BASELINE
    // Keep only inert metadata updates between siblings. Any expansion,
    // input, sort, deletion, nested insert or other message expires the hint.
    const bool metadata=msg==TVM_SETITEMW && lp &&
        !(reinterpret_cast<const TVITEMW*>(lp)->mask & ~(TVIF_PARAM|TVIF_IMAGE|TVIF_SELECTEDIMAGE));
    if(msg!=TVM_INSERTITEMW && !metadata) tree.breakBurst();
#endif
    // Save the procedure, never the tree object, across synchronous calls or deletion.
    const auto pass=[original=tree.originalTree](HWND window,UINT code,WPARAM first,LPARAM second) {
        return original?CallWindowProcW(original,window,code,first,second):
                        DefSubclassProc(window,code,first,second);
    };
    if (tree.navigation && msg==WM_COPYDATA && lp) {
        if(!tree.boundOwner || GetParent(h)!=tree.boundOwner || GetAncestor(h,GA_ROOT)!=tree.boundRoot)
            return pass(h,msg,wp,lp);
        const auto& request=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if(request.dwData==candidatePathTag && GetPropW(h,candidatePathProperty)) {
            try {return reinterpret_cast<LRESULT>(checkedPath(tree,request,false));}
            catch(const std::bad_alloc&) {return 0;}
        }
        if(request.dwData==verifyPathTag) {
            try {return reinterpret_cast<LRESULT>(selectedPath(tree,request));}
            catch(const std::bad_alloc&) {return 0;}
        }
        if(request.dwData==navigationTag) {
            try {
                auto result=tree.fixedLabels?indexedPath(tree,request):modulePath(tree,request);
                if(result && tracing()) trace(h,"path-hit",1);
                return reinterpret_cast<LRESULT>(result);
            } catch(const std::bad_alloc&) {
                return 0; // let the caller use its ordinary navigation path
            }
        }
    }
    if (msg==WM_COPYDATA && lp && GetPropW(h,lookupProperty)) {
        tree.finishRelease();
        auto& request=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if(request.dwData==lookupTag) return reinterpret_cast<LRESULT>(catalogLookup(h,request,&tree));
    }

    bool structural=msg==TVM_INSERTITEMW || msg==TVM_INSERTITEMA || msg==TVM_DELETEITEM ||
        msg==TVM_SORTCHILDREN || msg==TVM_SORTCHILDRENCB ||
        (msg==TVM_EXPAND && (wp&TVE_COLLAPSERESET));
    bool writing=false;
    HTREEITEM rename=nullptr;
    if(tree.fixedLabels) {
        bool uncertain=msg==TVM_INSERTITEMA || msg==TVM_EDITLABELW || msg==TVM_EDITLABELA ||
                       msg==TVM_ENDEDITLABELNOW || (msg==WM_STYLECHANGED && textStyleChanged(h,wp,lp));
        if(msg==TVM_INSERTITEMW && lp) {
            auto& item=reinterpret_cast<TVINSERTSTRUCTW*>(lp)->item;
            uncertain=!(item.mask&TVIF_TEXT) || !validText(item.pszText);
        }
        if(msg==TVM_SETITEMW && lp) {
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            writing=(item.mask&TVIF_TEXT)!=0;
            uncertain=writing && !validText(item.pszText);
            if(writing && !uncertain) rename=item.hItem;
        }
        if(msg==TVM_SETITEMA && lp)
            uncertain=(reinterpret_cast<TVITEMA*>(lp)->mask&TVIF_TEXT)!=0;
        writing=structural || writing || uncertain;
        if(uncertain) {
            if(tracing()) trace(h,"label-invalidated",msg);
            tree.fixedLabels=false;
            RemovePropW(h,candidatePathProperty);
            RemovePropW(h,verifyPathProperty);
        }
    }
    if(experiment(CaptureNames) && tree.captured &&
       (msg==WM_NCDESTROY || (writing && (writingTree || !tree.fixedLabels ||
         (msg!=TVM_INSERTITEMW && msg!=TVM_SORTCHILDREN && msg!=TVM_SORTCHILDRENCB))))) {
        tree.captured.reset();
    }
    // A literal read in a callback or editable tree can re-enter here.
    // Invalidate that in-flight lookup even on non-structural text writes.
    if(!tree.fixedLabels && tree.readEpoch && lp &&
       ((msg==TVM_SETITEMW && (reinterpret_cast<TVITEMW*>(lp)->mask&TVIF_TEXT)) ||
        (msg==TVM_SETITEMA && (reinterpret_cast<TVITEMA*>(lp)->mask&TVIF_TEXT))))
        ++*tree.readEpoch;
    bool plainAppend=false;
    if(experiment(AppendTail) && tree.tail && (writing || structural || msg==WM_NCDESTROY)) {
        auto& cursor=*tree.tail;
        ++cursor.epoch;
        if(!writingTree && msg==TVM_INSERTITEMW && lp && tree.fixedLabels) {
            auto* src=reinterpret_cast<TVINSERTSTRUCTW*>(lp);
            plainAppend=src->hInsertAfter==TVI_LAST && src->item.mask==TVIF_TEXT;
        }
        if(!plainAppend) cursor.item=nullptr;
    }
    bool paletteAppend=false;
    if(experiment(PaletteTail) && !tree.navigation && tree.tail &&
       (structural || msg==WM_NCDESTROY)) {
        auto& cursor=*tree.tail;
        ++cursor.epoch;
        if(!writingTree && msg==TVM_INSERTITEMW && lp) {
            auto* src=reinterpret_cast<TVINSERTSTRUCTW*>(lp);
            paletteAppend=tree.hidden && src->hInsertAfter==TVI_LAST && src->item.mask==TVIF_TEXT &&
                validText(src->item.pszText);
        }
        if(!paletteAppend) cursor.item=nullptr;
    }
    TreeMutation guard(writing || (experiment(PaletteTail) && !tree.navigation && structural));
    if(structural || writing || msg==WM_NCDESTROY) tree.invalidate(rename);
    if(tracing()) {
        if(msg==WM_PAINT) ++tree.paints;
        if(msg==WM_SIZE) ++tree.resizes;
    }
    if (msg==WM_NCDESTROY) {
        RemovePropW(h,lookupProperty);
        if(tree.navigation) {
            RemovePropW(h,candidatePathProperty);
            RemovePropW(h,verifyPathProperty);
            RemovePropW(h,navigationProperty);
            trace(h,"module-end",tree.deferred,tree.pending.size());
        }
        if(enabled9(MultiControl)) live.remove(h);
        if (lastTree==h) lastTree=nullptr;
        removeOwner(tree);
        if(tree.originalTree) opened::windows.close(tree);
        else RemoveWindowSubclass(h,treeProc,id);
        trace(h,"tree-end",tree.pending.size(),tree.hidden);
        trace(h,"paint-size",tree.paints,tree.resizes);
        delete &tree;
    } else if ((msg==WM_SHOWWINDOW && wp) || (msg==WM_WINDOWPOSCHANGING && lp &&
                (reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW)) || (msg==WM_PAINT && tree.hidden && (GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE))) {
        tree.visible();
    } else if (msg==TVM_INSERTITEMW && lp) {
        Timing timing(Channel::Insert);
        auto* src=reinterpret_cast<TVINSERTSTRUCTW*>(lp);
        auto parent=src->hParent;
        bool child=parent && parent!=TVI_ROOT;
        if(experiment(AppendTail) && plainAppend) {
            auto cursor=tree.tail;
            auto epoch=cursor->epoch;
            TVINSERTSTRUCTW copy{};
            if(cursor->item && cursor->parent==parent) {
                copy.hParent=parent;
                copy.hInsertAfter=cursor->item;
                copy.item=src->item;
                lp=reinterpret_cast<LPARAM>(&copy);
            }
            cursor->item=nullptr;
            auto result=pass(h,msg,wp,lp);
            if(result && cursor->epoch==epoch) {
                cursor->parent=parent;
                cursor->item=reinterpret_cast<HTREEITEM>(result);
            }
            return result;
        }
        if(experiment(CaptureNames) && tree.captured) {
            if(tree.captured->complete) {
                auto source=tree.captured;
                size_t hash=0;
                if(experiment(CaptureHash)) {
                    const auto* label=src->item.pszText;
                    size_t begin=0, end=wcsnlen_s(label,511);
                    if(end<511) {
                        while(begin<end && labelSpace(label[begin])) ++begin;
                        while(end>begin && labelSpace(label[end-1])) --end;
                        hash=PathIndex::key(label+begin,end-begin);
                    }
                }
                auto result=pass(h,msg,wp,lp);
                source->add(child?parent:TVI_ROOT,reinterpret_cast<HTREEITEM>(result),hash);
                return result;
            }
            tree.captured.reset();
        }
#ifndef SC2_V12_BASELINE
        const bool sameBurst=child && tree.collapsedParent==parent;
        tree.breakBurst();
        const auto appendEpoch=tree.burstEpoch;
#else
        constexpr bool sameBurst=false;
#endif
        if (tree.defer && src->hInsertAfter==TVI_LAST && src->item.mask==TVIF_TEXT && validText(src->item.pszText) &&
            (tree.hidden || (child && (sameBurst || tree.collapsed(parent))))) {
            Branch branch;
            branch.parent=parent ? parent : TVI_ROOT;
            tree.assignLabel(branch.text,src->item.pszText);
            TVINSERTSTRUCTW insert{};
            insert.hParent=parent;
            insert.hInsertAfter=TVI_LAST;
#ifdef SC2_INDEX14
            if(tree.assets && tree.assets->valid) {
                auto group=tree.assets->link(parent);
                if(group && group->last)insert.hInsertAfter=group->last;
            }
#endif
            auto cursor=paletteAppend?tree.tail:nullptr;
            const auto epoch=cursor?cursor->epoch:0;
            if(cursor && cursor->item && cursor->parent==parent) insert.hInsertAfter=cursor->item;
            if(cursor) cursor->item=nullptr;
            insert.item.mask=TVIF_TEXT;
            wchar_t empty[]=L"";
            insert.item.pszText=empty;
#ifndef SC2_V12_BASELINE
            const auto stable=tree.burstEpoch;
#endif
            auto result=pass(h,msg,wp,reinterpret_cast<LPARAM>(&insert));
            if (result) {
                if(cursor && cursor->epoch==epoch) {
                    cursor->parent=parent;
                    cursor->item=reinterpret_cast<HTREEITEM>(result);
                }
#ifndef SC2_V12_BASELINE
                if(!tree.navigation && !tree.hidden && child && stable==tree.burstEpoch &&
                   (stable==appendEpoch || stable==appendEpoch+1))
                    tree.collapsedParent=parent;
#endif
                tree.remember(reinterpret_cast<HTREEITEM>(result),std::move(branch));
                ++tree.deferred;
                if(tree.navigation && !(tree.deferred&(tree.deferred-1)))
                    trace(h,"module-deferred",tree.deferred);
            }
            return result;
        }
    } else if (msg==TVM_DELETEITEM) {
        if (!lp || reinterpret_cast<HTREEITEM>(lp)==TVI_ROOT)
            trace(h,"reset",tree.pending.size(),tree.hidden);
        const bool measure=tracing() && (!lp || reinterpret_cast<HTREEITEM>(lp)==TVI_ROOT) && tree.pending.size()>=4096;
        tree.erase(reinterpret_cast<HTREEITEM>(lp));
        if(measure) {
            LARGE_INTEGER start{},end{};
            QueryPerformanceCounter(&start);
            LRESULT removed=pass(h,msg,wp,lp);
            QueryPerformanceCounter(&end);
            trace(h,"release-native-qpc",start.QuadPart,end.QuadPart);
            return removed;
        }
    } else if (tree.pending.empty()) {
        // No unresolved labels. In particular do not enumerate a whole branch
        // before every native sort while the module is being populated.
        return pass(h,msg,wp,lp);
    } else if (msg==TVM_EXPAND && (wp&TVE_EXPAND)) {
        tree.expand(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_SORTCHILDREN) {
        Timing timing(Channel::Sort);
        // The common control compares its own label storage.
        tree.bindChildren(reinterpret_cast<HTREEITEM>(lp));
        return pass(h,msg,wp,lp);
    } else if (msg==TVM_SELECTITEM || msg==TVM_ENSUREVISIBLE) {
        tree.bind(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_MAPHTREEITEMTOACCID) {
        tree.bind(reinterpret_cast<HTREEITEM>(wp));
    } else if ((msg==TVM_SETITEMA || msg==TVM_GETITEMA) && lp) {
        tree.bind(reinterpret_cast<TVITEMA*>(lp)->hItem);
    } else if (msg==TVM_GETITEMRECT && lp) {
        auto item=*reinterpret_cast<HTREEITEM*>(lp);
        if (tree.pending.count(item)) return FALSE;
    } else if ((msg==TVM_GETITEMW || msg==TVM_SETITEMW) && lp) {
        auto& item=*reinterpret_cast<TVITEMW*>(lp);
        if (msg==TVM_SETITEMW && (item.mask&TVIF_STATE) &&
            (item.stateMask&item.state&TVIS_EXPANDED)) tree.expand(item.hItem);
        if (!(item.mask&(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE))) return pass(h,msg,wp,lp);
        auto it=tree.pending.find(item.hItem);
        if (it!=tree.pending.end()) {
            auto& branch=it->second;
            if (item.mask==TVIF_TEXT && validText(item.pszText)) {
                if (msg==TVM_SETITEMW) {
                    branch.text=item.pszText;

                } else if (item.cchTextMax>0) wcsncpy_s(item.pszText,item.cchTextMax,branch.text.c_str(),_TRUNCATE);
                return TRUE;
            }
            if (item.mask==(TVIF_IMAGE|TVIF_SELECTEDIMAGE)) {
                if (msg==TVM_SETITEMW) {
                    branch.image=item.iImage;
                    branch.selected=item.iSelectedImage;
                    branch.icons=true;
                    return TRUE;
                }
                if (branch.icons) {
                    item.iImage=branch.image;
                    item.iSelectedImage=branch.selected;
                    return TRUE;
                }
            }
            if (item.mask&(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE)) tree.bind(item.hItem);
        }
    }
    return pass(h,msg,wp,lp);
}

#ifdef SC2_SCENE15
#include "catalog_scene15.h"
#endif
static LRESULT CALLBACK treeProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
#ifdef SC2_INDEX14
    auto& owner=*reinterpret_cast<Tree*>(data);
#ifdef SC2_SCENE15
    if(owner.scene && msg!=WM_NCDESTROY){
#ifdef SC2_V19
        // Only the pure ordinal reads may borrow the scene. The full route
        // below must pin it before any reentrant native or owner callback.
#ifdef SC2_V22
        if(msg==TVM_GETITEMW && !wp && lp &&
           owner.scene->parameter22(*reinterpret_cast<TVITEMW*>(lp)))return TRUE;
#endif
#ifdef SC2_V23
        if(msg==TVM_GETITEMW && !wp && lp &&
           owner.scene->literal23(*reinterpret_cast<TVITEMW*>(lp)))return TRUE;
#endif
        if(msg==TVM_GETNEXTITEM && lp){
            auto& current=*owner.scene;
            if((current.fastLabels
#ifdef SC2_V23
                || current.model->labels23
#endif
               ) && !current.internal && !current.flat && !current.clearing &&
               current.model->valid && current.owns(HTREEITEM(lp))){
                HTREEITEM answer=nullptr;
                if(opening019::readLink19(*current.model,current.index(HTREEITEM(lp)),wp,answer,
                    [&](unsigned pos){return current.key(pos);})){
                    ++current.linkReads;
                    return LRESULT(answer);
                }
            }
        }
#endif
        auto scene=owner.scene;
        try{return scene->route(owner,msg,wp,lp);}
        catch(...){sessionMark("scene-failure",msg);return 0;}
    }
#endif
    if(owner.assets && owner.assets->valid && lp) {
        auto& liveIndex=*owner.assets;
        if(msg==TVM_GETNEXTITEM && (wp==TVGN_CHILD || wp==TVGN_NEXT) && HTREEITEM(lp)!=TVI_ROOT) {
            auto link=liveIndex.link(HTREEITEM(lp));
            if(link)return LRESULT(wp==TVGN_CHILD?link->first:link->next);
        }
        if(msg==TVM_GETITEMW || msg==TVM_SETITEMW) {
            auto& item=*reinterpret_cast<TVITEMW*>(lp);
            if(item.hItem && item.hItem!=TVI_ROOT && (item.mask&TVIF_PARAM)) {
                if(auto link=liveIndex.link(item.hItem)){
                    if(msg==TVM_GETITEMW && item.mask==TVIF_PARAM && link->known) {
                        item.lParam=link->param;
                        return TRUE;
                    }
                    if(msg==TVM_SETITEMW) {
                        link->known=false;
                        if(item.mask==TVIF_PARAM) {
                            auto keep=owner.assets;
                            auto result=treeBody(h,msg,wp,lp,id,data);
                            if(result && keep->valid)if(auto current=keep->link(item.hItem)){
                                current->known=true;
                                current->param=item.lParam;
                            }
                            return result;
                        }
                    }
                }
            }
        }
    }
    if(owner.assets && (msg==TVM_INSERTITEMW || msg==TVM_DELETEITEM || msg==TVM_EXPAND ||
       msg==TVM_SETITEMW || msg==TVM_INSERTITEMA || msg==TVM_SETITEMA ||
       msg==TVM_SORTCHILDREN || msg==TVM_SORTCHILDRENCB || msg==TVM_EDITLABELW ||
       msg==TVM_EDITLABELA || msg==TVM_GETCOUNT || msg==WM_PAINT)) {
        auto cache=owner.assets;
        if(msg==TVM_INSERTITEMW && lp && cache->valid) {
            auto& src=*reinterpret_cast<TVINSERTSTRUCTW*>(lp);
            if(src.hInsertAfter==TVI_LAST && src.item.mask==TVIF_TEXT) {
                auto result=treeBody(h,msg,wp,lp,id,data);
                try {cache->add(reinterpret_cast<HTREEITEM>(result),src.hParent,src.item.pszText);}
                catch(...) {cache->valid=false;}
                return result;
            }
        }
        if(msg==TVM_DELETEITEM) {
            auto whole=!lp || HTREEITEM(lp)==TVI_ROOT;
            const bool prior=cache->valid;
            if(whole)try {cache->reset();} catch(...) {cache->valid=false;}
            cache->valid=false;
            auto size=cache->handles.size();
            auto result=treeBody(h,msg,wp,lp,id,data);
            if(result && size==cache->handles.size()) {
                cache->valid=whole || prior;
                if(!whole)try {cache->remove(HTREEITEM(lp));} catch(...) {cache->valid=false;}
            }
            return result;
        }
        try {
            if(msg==TVM_GETCOUNT || msg==WM_PAINT || (msg==TVM_EXPAND && !(wp&TVE_COLLAPSERESET)))
                cache->submit();
            else if(msg==TVM_SETITEMW && lp) {
                auto& item=*reinterpret_cast<TVITEMW*>(lp);
                if(item.mask&TVIF_TEXT) {
                    auto result=treeBody(h,msg,wp,lp,id,data);
                    if(result) {
                        try {cache->rename(item.hItem,item.pszText);}catch(...) {cache->valid=false;}
                    }
                    return result;
                }
            } else cache->valid=false;
        } catch(...) {cache->valid=false;}
    }
#endif
    return treeBody(h,msg,wp,lp,id,data);
}

// Cache only measurements. Item values, state and control notifications
// remain the Editor's, including for unsaved edits and inherited fields.
static LRESULT CALLBACK documentWidths(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(msg==WM_SETTEXT || msg==WM_NCDESTROY) {
        auto state=*reinterpret_cast<std::shared_ptr<WidthCache>*>(data);
        state->clear();
        if(msg==WM_NCDESTROY) {
            state->frame=nullptr;
            RemoveWindowSubclass(h,documentWidths,id);
        }
        auto result=DefSubclassProc(h,msg,wp,lp);
        state->clear();
        return result;
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static LRESULT CALLBACK widthsProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto owner=reinterpret_cast<std::shared_ptr<WidthCache>*>(data);
    if(msg==WM_NCDESTROY) {
        if(enabled9(MultiControl)) live.remove(h);
        if (lastGrid==h) lastGrid=nullptr;
        trace(h,"width-end",(*owner)->hits,(*owner)->misses);
        (*owner)->clear();
        if((*owner)->frame)
            RemoveWindowSubclass((*owner)->frame,documentWidths,reinterpret_cast<UINT_PTR>(h));
        RemoveWindowSubclass(h,widthsProc,id);
        delete owner;
    } else if(msg==WM_SETFONT || msg==WM_THEMECHANGED || msg==WM_SETTINGCHANGE ||
              msg==WM_DPICHANGED || msg==WM_DPICHANGED_AFTERPARENT || msg==WM_FONTCHANGE ||
              msg==LVM_SETEXTENDEDLISTVIEWSTYLE || msg==WM_DISPLAYCHANGE ||
              msg==LVM_DELETEALLITEMS) {
        auto state=*owner;
        state->clear();
        // Another subclass can synchronously ask for a measurement while
        // the font, scale or contents are changing. Retire that value too.
        auto result=DefSubclassProc(h,msg,wp,lp);
        state->clear();
        return result;
    } else if(msg==LVM_SETITEMTEXTW || msg==LVM_SETITEMTEXTA ||
              ((msg==LVM_SETITEMW || msg==LVM_SETITEMA) && lp &&
               (reinterpret_cast<LVITEMW*>(lp)->mask & LVIF_TEXT))) {
        if(gridOption(ChangedText) && lp && (msg==LVM_SETITEMTEXTW || msg==LVM_SETITEMW)) {
            (*owner)->forget(reinterpret_cast<LVITEMW*>(lp)->pszText);
        } else (*owner)->clear();
    } else if(msg==LVM_GETSTRINGWIDTHW && validText(reinterpret_cast<LPWSTR>(lp))) {
        Timing timing(Channel::Width);
        const auto text=reinterpret_cast<LPCWSTR>(lp);
        const size_t length=wcsnlen_s(text,257);
        if(length>256) return DefSubclassProc(h,msg,wp,lp);
        auto& cache=**owner;
        if((enabled9(WidthHot)||gridOption(LastWidth)) && cache.hot && cache.hot->first.size()==length &&
           wmemcmp(cache.hot->first.data(),text,length)==0) {
            ++cache.hits;
            return cache.hot->second;
        }
        cache.scratch.assign(text,length);
        auto it=cache.widths.find(cache.scratch);
        if(it!=cache.widths.end()) {
            if((enabled9(WidthHot)||gridOption(LastWidth))) cache.hot=&*it;
            auto width=it->second;
            ++cache.hits;
            if(!(cache.hits&(cache.hits-1))) trace(h,"width-hits",cache.hits,cache.misses);
            return width;
        }
        if(gridOption(DualGenerations)) {
            auto old=cache.older.find(cache.scratch);
            if(old!=cache.older.end()) {
                ++cache.hits;
                return old->second;
            }
        }
        // Keep both the cache and this key alive across reentrant messages.
        auto state=*owner;
        std::wstring copy=std::move(cache.scratch);
        auto version=state->generation;
        LRESULT value=0;
        if(gridOption(MeasuredDC)) {
            int extent=state->probe.extent(h,copy.data(),length,version,state->generation);
            if(version!=state->generation) {
                DWORD_PTR check=0;
                if(!IsWindow(h) || !GetWindowSubclass(h,widthsProc,id,&check) || check!=data) return 0;
                return DefSubclassProc(h,msg,wp,lp);
            }
            // The first sixteen eligible misses calibrate against the real
            // control. One disagreement disables the shortcut for this epoch.
            if(extent>0 && state->probe.confirmations>=16) {
                ++state->probe.beyond;
                value=extent;
            } else {
                value=DefSubclassProc(h,msg,wp,lp);
                if(extent>0 && version==state->generation) {
                    if(value==extent) ++state->probe.confirmations;
                    else state->probe.blocked=true;
                }
            }
        } else value=DefSubclassProc(h,msg,wp,lp);
        if(value>0 && version==state->generation) {
            if(enabled9(WidthReserve) && state->widths.bucket_count()<256) state->widths.reserve(512);
            state->makeRoom(WidthCache::bytes(copy));
            auto stored=state->widths.emplace(std::move(copy),value);
            if(gridOption(LimitBytes) && stored.second)
                state->charge+=WidthCache::bytes(stored.first->first);
            if((enabled9(WidthHot)||gridOption(LastWidth))) state->hot=&*stored.first;
            ++state->misses;
        }
        return value;
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static bool moduleTitle(HWND root,LPCWSTR module) {
    wchar_t title[96]{};
    GetWindowTextW(root,title,_countof(title));
    return wcsncmp(title,module,wcslen(module))==0;
}

namespace dispatch::forward {
static WNDPROC navigation(HWND h,int id);
}
static void attachModule(HWND h,int id,bool list,bool probe=false,
                         const InitialTree* observed=&initialTree,bool tryDirect=false) {
    if(GetPropW(h,L"SC2AccelModuleV5")) {
        if (list) lastGrid=h; else lastTree=h;
        return;
    }
    auto attempt=reinterpret_cast<UINT_PTR>(GetPropW(h,L"SC2AccelProbeV5"));
    if(!probe && attempt && (attempt&(attempt-1))) {
        SetPropW(h,L"SC2AccelProbeV5",reinterpret_cast<HANDLE>(attempt+1));
        return;
    }
    SetPropW(h,L"SC2AccelProbeV5",reinterpret_cast<HANDLE>(attempt+1));
    wchar_t cls[64]{};
    GetClassNameW(h,cls,64);
    if(_wcsicmp(cls,list?WC_LISTVIEWW:WC_TREEVIEWW)) return;
    HWND root=GetAncestor(h,GA_ROOT);
    if(!attempt) trace(h,"module-probe",id,list);
    if(list) {
        if(!feature(L"SC2_ACCEL_DATA") || !moduleTitle(root,L"Data - ")) return;
        auto state=std::make_unique<std::shared_ptr<WidthCache>>(std::make_shared<WidthCache>());
        auto reference=reinterpret_cast<DWORD_PTR>(state.get());
        if(!SetWindowSubclass(h,widthsProc,5,reference)) return;
        if(gridOption(ContentEpoch)) {
            if(!SetWindowSubclass(root,documentWidths,reinterpret_cast<UINT_PTR>(h),reference)) {
                RemoveWindowSubclass(h,widthsProc,5);
                return;
            }
            (*state)->frame=root;
        }
        state.release();
        SetPropW(h,L"SC2AccelModuleV5",HANDLE(1));
        if(feature(L"SC2_ACCEL_BUFFERED") && !(GetWindowLongW(h,GWL_STYLE)&LVS_OWNERDATA))
            ListView_SetExtendedListViewStyleEx(h,LVS_EX_DOUBLEBUFFER,LVS_EX_DOUBLEBUFFER);
        DWORD_PTR stillAttached=0;
        if(!GetWindowSubclass(h,widthsProc,5,&stillAttached) || stillAttached!=reference) return;
        lastGrid=h;
        if(enabled9(MultiControl)) live.add(h);
        sessionMark("data-widths",id);
        trace(h,"attached-widths",id);
    } else {
        // The root may change its document between probes. Use a single live title
        // for both decisions and never carry a successful caption over to another HWND.
        wchar_t current[96]{};
        if(!GetWindowTextW(root,current,_countof(current))) return;
        const bool layout=id==18 && !wcsncmp(current,L"UI - ",5) &&
                          feature(L"SC2_ACCEL_UI") && feature(L"SC2_V11_UI");
        const bool triggers=(id==18 || id==28) && !wcsncmp(current,L"Triggers - ",11) &&
                            feature(L"SC2_ACCEL_TRIGGERS") && feature(L"SC2_V11_TRIGGERS");
        if(!layout && !triggers) return;
        DWORD_PTR occupied=0;
        if(opened::windows.find(h) || GetWindowSubclass(h,treeProc,1,&occupied)) return;
        auto pending=std::make_unique<Tree>();
        auto* tree=pending.get();
        tree->h=h;
        tree->navigation=true;
        const bool editable=(GetWindowLongW(h,GWL_STYLE)&TVS_EDITLABELS)!=0;
        tree->defer=!experiment(EagerText) && feature(L"SC2_ACCEL_DEFER_MODULES") && !editable;
        auto ref=reinterpret_cast<DWORD_PTR>(tree);
        tree->boundOwner=GetParent(h);
        tree->boundRoot=root;
        if(!SetWindowSubclass(tree->boundOwner,treeOwner,reinterpret_cast<UINT_PTR>(h),ref)) return;
        auto forwardTree=tryDirect?dispatch::forward::navigation(h,id):nullptr;
        const bool direct=forwardTree && opened::windows.install(*tree,forwardTree);
        if(!direct && !SetWindowSubclass(h,treeProc,1,ref)) {
            removeOwner(*tree);
            return;
        }
        // From here WM_NCDESTROY owns deletion. A synchronous probe can
        // destroy the window, so do not retain unique_ptr across a send.
        pending.release();
        if(direct) trace(h,"direct-navigation",id);
        const auto attachedNow=[direct,h,ref] {
            if(direct) return reinterpret_cast<DWORD_PTR>(opened::windows.find(h))==ref;
            DWORD_PTR test=0;
            return GetWindowSubclass(h,treeProc,1,&test) && test==ref;
        };
        SetPropW(h,navigationProperty,HANDLE(1));
        lastTree=h;
        // lastTree is set before this synchronous message, so observation
        // can't recursively attach another subclass to the same control.
        if(!tree->defer && !editable && (experiment(RootNames)||experiment(BranchNames)||experiment(RecentPaths))) {
            const unsigned total=TreeView_GetCount(h);
            if(!attachedNow()) return;
            tree->fixedLabels=total==0 || (experiment(ObserveLabels) && observed && observed->matches(h,total));
            if(tree->fixedLabels && SetPropW(h,verifyPathProperty,HANDLE(1))) {
                tree->observedRows=total;
                wchar_t policy[2]{};
                if(GetEnvironmentVariableW(L"SC2_V11_NATIVE_PATH",policy,2)==1 && policy[0]==L'1')
                    SetPropW(h,candidatePathProperty,HANDLE(1));
            }
            if(tracing()) {
                trace(h,"insert-count",observed?static_cast<size_t>(observed->inserted):0,total);
                trace(h,"label-index",tree->fixedLabels);
            }
        }
        if(experiment(AppendTail) && !experiment(CaptureNames) && tree->fixedLabels) {
            try { tree->tail=std::make_shared<InsertCursor>(); }
            catch(const std::bad_alloc&) {}
        }
        if(experiment(CaptureNames) && tree->fixedLabels && IsWindowUnicode(h)) {
            try { tree->captured=std::make_shared<CapturedGroups>(); }
            catch(const std::bad_alloc&) {} // retain ordinary lookup
        }
        trace(h,layout?"attached-ui":"attached-triggers",id,tree->defer);
        if(enabled9(MultiControl)) live.add(h);
        if(feature(L"SC2_ACCEL_BUFFERED"))
            TreeView_SetExtendedStyle(h,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
        if(!attachedNow()) return;
    }
    SetPropW(h,L"SC2AccelModuleV5",HANDLE(1));
    RemovePropW(h,L"SC2AccelProbeV5");
}

static void observe(const CWPSTRUCT& m,bool scoped=false) {
    // All values are aggregate activity ticks. Never retain key codes, text or positions.
    if(m.message==WM_MOUSEWHEEL || m.message==WM_LBUTTONDOWN || m.message==WM_KEYDOWN ||
       m.message==WM_HSCROLL || m.message==WM_VSCROLL ||
       (m.message==WM_MOUSEMOVE && (m.wParam&(MK_LBUTTON|MK_RBUTTON|MK_MBUTTON)))) {
        static thread_local DWORD lastTick=0;
        auto tick=GetTickCount();
        if(tick-lastTick>=50) {
            lastTick=tick;
            auto root=GetAncestor(m.hwnd,GA_ROOT);
            if(root && (!moduleTitle(root,L"Terrain - [") || feature(L"SC2_ACCEL_TERRAIN")))
                SetPropW(root,L"SC2AccelActiveTick",reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(tick)));
        }
        return;
    }
    const bool treeMsg=m.message==TVM_INSERTITEMW || m.message==TVM_INSERTITEMA ||
                       m.message==TVM_GETCOUNT;
    const bool listMsg=m.message==LVM_GETSTRINGWIDTHW || m.message==LVM_GETITEMCOUNT ||
                       m.message==LVM_SETITEMCOUNT || m.message==LVM_INSERTITEMW ||
                       m.message==LVM_INSERTITEMA || m.message==LVM_SETITEMW;
    if(!treeMsg && !listMsg) return;
    Timing timing(Channel::Dispatch);
    static const bool enabled=[] {
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(L"SC2_ACCEL_CATALOG",flag,2)!=1 || flag[0]!=L'0';
    }();
    if (!enabled) return;
    HWND h=m.hwnd;
    if (!h || h==lastTree || h==lastTable || h==lastGrid ||
        (enabled9(MultiControl) && live.contains(h))) return;
    auto id=GetDlgCtrlID(h);
    if(treeMsg && (id==18 || id==28)) {
        attachModule(h,id,false,m.message==TVM_GETCOUNT && InSendMessage());
        return;
    }
    if(listMsg && (id==1025 || (id>=2022 && id<=2026))) {
        attachModule(h,id,true,m.message==LVM_GETITEMCOUNT && InSendMessage());
        return;
    }
    if(m.message!=TVM_INSERTITEMW && m.message!=LVM_SETITEMCOUNT && m.message!=LVM_INSERTITEMW) return;
    if (id!=25 && id!=26 && id!=1442 && id!=1642) return;
    bool list=id==26;
    if (list==(m.message==TVM_INSERTITEMW)) return;
    if (GetPropW(h,L"SC2AccelIgnore")) return;
    // During construction retry at exponentially spaced insertions. The retry
    // counter belongs to the HWND and disappears with that window.
    auto attempt=reinterpret_cast<UINT_PTR>(GetPropW(h,L"SC2AccelRetry"));
    if (attempt && (attempt&(attempt-1))) {
        SetPropW(h,L"SC2AccelRetry",reinterpret_cast<HANDLE>(attempt+1));
        return;
    }
    DWORD_PTR data=0;
    if (list ? GetPropW(h,L"SC2AccelCatalogTable")!=nullptr : GetWindowSubclass(h,treeProc,1,&data)) return;
    wchar_t cls[64]{};
    GetClassNameW(h,cls,64);
    if (_wcsicmp(cls,list?WC_LISTVIEWW:WC_TREEVIEWW)) return;
    auto style=GetWindowLongW(h,GWL_STYLE);
    struct Signature {
        unsigned assets=0, table=0, edit=0, add=0, viewport=0, terrain=0;
    } signature;
    EnumChildWindows(GetAncestor(h,GA_ROOT),[](HWND child,LPARAM data)->BOOL {
        auto& controls=*reinterpret_cast<Signature*>(data);
        auto id=GetDlgCtrlID(child);
        wchar_t cls[64]{};
        GetClassNameW(child,cls,64);
        if (id==25 && !_wcsicmp(cls,WC_TREEVIEWW)) ++controls.assets;
        if (id==26 && !_wcsicmp(cls,WC_LISTVIEWW)) ++controls.table;
        if (id==38 && !_wcsicmp(cls,L"Button")) ++controls.add;
        if (id==40 && !_wcsicmp(cls,L"Edit")) ++controls.edit;
        if (id==22 && !_wcsicmp(cls,L"GfxViewClass")) ++controls.viewport;
        if ((id==1442||id==1642) && !_wcsicmp(cls,WC_TREEVIEWW)) ++controls.terrain;
        return TRUE;
    },reinterpret_cast<LPARAM>(&signature));
    bool scene=signature.assets==1 && signature.table==1 && signature.edit && signature.add;
    bool terrain=signature.assets==1 && signature.terrain && feature(L"SC2_ACCEL_TERRAIN");
    trace(h,"signature",signature.assets+signature.table*2+signature.edit*4+signature.add*8+signature.viewport*16+signature.terrain*32,style);
    if ((!scene && !terrain) || (list && !scene) || (id!=25 && !list && !terrain)) {
        SetPropW(h,L"SC2AccelRetry",reinterpret_cast<HANDLE>(attempt+1));
        return;
    }
    RemovePropW(h,L"SC2AccelRetry");
    if (list) {
        // A visible, sorted or already populated list must remain entirely native.
        if ((style&(WS_VISIBLE|LVS_OWNERDATA|LVS_SORTASCENDING|LVS_SORTDESCENDING)) ||
            (style&LVS_TYPEMASK)!=LVS_REPORT || ListView_GetItemCount(h)!=0) {
            SetPropW(h,L"SC2AccelIgnore",HANDLE(1));
            return;
        }
        auto table=std::make_unique<Table>();
        if (!SetPropW(h,L"SC2AccelCatalogTable",table.get())) return;
        bool installed=false;
        if(scoped) {
            installed=SetWindowSubclass(h,dispatch::asset,dispatch::token,0)!=FALSE;
        } else {
            table->original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(tableProc)));
            installed=table->original!=nullptr;
        }
        if (!installed) RemovePropW(h,L"SC2AccelCatalogTable");
        else {
            table.release();
            lastTable=h;
            sessionMark("asset-table",id);
            trace(h,"attached-list",style,ListView_GetItemCount(h));
        }
    } else {
        // This experiment applies only to the hidden palette controls.
        // Leave the asset tree and any separate lookup window unchanged.
        if(experiment(NativePalette) && terrain && (id==1442 || id==1642) && !(style&WS_VISIBLE)) {
            if(SetPropW(h,L"SC2AccelIgnore",HANDLE(1)) && !scoped && experiment(RememberPalette))
                ignoredPalette=h;
            return;
        }
        auto tree=std::make_unique<Tree>();
        tree->h=h;
#ifdef SC2_INDEX14
        if(scene && id==25 && !TreeView_GetCount(h)) {
            try {
                tree->assets=std::make_shared<assets14::Live>();
#ifdef SC2_SCENE15
                if(feature(L"SC2_SCENE15")){
                    tree->scene=std::make_shared<Scene15>(h,tree->assets);
#ifdef SC2_V23
                    if(feature(L"SC2_V23_SCENE")){
                        tree->scene->slots.reserve(12288);
                        tree->scene->skeleton.reserve(12288);
                        tree->assets->enable23();
                    }
#endif
                }
#endif
            } catch(...) {}
        }
#endif
        tree->hidden=terrain && id!=25 && !(style&WS_VISIBLE);
        if(tree->hidden && experiment(EagerPalette)) tree->defer=false;
        if(tree->hidden && experiment(PaletteTail)) {
            try { tree->tail=std::make_shared<InsertCursor>(); }
            catch(const std::bad_alloc&) {}
        }
        auto ref=reinterpret_cast<DWORD_PTR>(tree.get());
        tree->boundOwner=GetParent(h);
        if (!SetWindowSubclass(tree->boundOwner,treeOwner,reinterpret_cast<UINT_PTR>(h),ref)) return;
        if (!SetWindowSubclass(h,treeProc,1,ref)) {
            removeOwner(*tree);
            return;
        }
        if(scene && id==25) SetPropW(h,lookupProperty,HANDLE(1));
        tree.release();
        lastTree=h;
        sessionMark("asset-tree",id);
        trace(h,"attached-tree",style);
    }
}

// Until the helper actually asks for navigation, let Windows populate
// the control without entering a per-message tree subclass.
static inline void observeWindow(const CWPSTRUCT& m) {
    if(experiment(RememberPalette) && ignoredPalette && m.hwnd==ignoredPalette) {
        if(m.message==WM_NCDESTROY) ignoredPalette=nullptr;
        return;
    }
    if(experiment(LateNavigation)) {
        const auto h=m.hwnd;
        if(h && h==initialTree.window) {
            if(m.message==WM_NCDESTROY) {
                initialTree={};
                return;
            }
            if(experiment(ObserveLabels)) initialTree.note(m);
        }
        if(h && (m.message==TVM_INSERTITEMW || m.message==TVM_INSERTITEMA ||
                 m.message==TVM_GETCOUNT)) {
            if(h==lastTree || (enabled9(MultiControl) && live.contains(h))) return;
            if(m.message==TVM_GETCOUNT && InSendMessage() && !initialTree.reading) {
                observe(m);
                if(initialTree.window==h && lastTree==h) initialTree={};
                return;
            }
            if(h==initialTree.window) return;
            int id=GetDlgCtrlID(h);
            if(id==18 || id==28) {
                initialTree={};
                initialTree.window=h;
                if(experiment(ObserveLabels)) initialTree.begin(m);
                return;
            }
        }
    }
    observe(m);
}

static inline void measuredWindow(const CWPSTRUCT& m) {
    auto& session=diagnostic::session;
    if(!session.page || !session.detailMode) return observeWindow(m);
    diagnostic::Scope timing(session,m);
    observeWindow(m);
}

#include "catalog_dispatch.h"
}
