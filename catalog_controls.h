#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <cstdio>
#include <share.h>
#include <future>
#include <atomic>
#include <chrono>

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

// Read settings once per process. No diagnostic file or timer calls on the normal path.
static bool tracing(){
    static const bool enabled=GetEnvironmentVariableW(L"SC2_CATALOG_LOG",nullptr,0)>1;
    return enabled;
}
static void trace(HWND h, const char* event, size_t count=0, size_t detail=0) {
    if (!tracing()) return;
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

struct Row {
    LPARAM data;
    std::wstring cells[2];
};
struct Table {
    std::vector<Row> rows;
    bool pending=true;
    WNDPROC original=nullptr;

    int selectionMark=-1;
    size_t writes=0;
    int inserted=0;
    bool needsCell=false;
    size_t removed=0, shifted=0;
#ifdef CATALOG_TEST
    int failAt=-1;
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

    bool show(HWND h) {
        if (!pending) return true;
        pending=false;

        Timing timing(Channel::Show);
        trace(h,"materializing",rows.size(),writes);
        ListView_SetItemCount(h,static_cast<int>(rows.size()));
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
                int result=index==failAt ? -1 : ListView_InsertItem(h,&item);
#else
                int result=ListView_InsertItem(h,&item);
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
            if(!SendMessageW(h,LVM_SETITEMTEXTW,index,reinterpret_cast<LPARAM>(&item))) {
                pending=true;
                trace(h,"cell-failed",index,rows.size());
                return false;
            }
            needsCell=false;
            ++index;
        }
        ListView_SetSelectionMark(h,selectionMark);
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
        std::vector<Row>().swap(rows);
        return true;

    }
};

static bool validText(LPWSTR text) {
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
    auto& table=*current;
    WNDPROC original=table.original;
    auto& rows=table.rows;

    if (msg==WM_NCDESTROY) {
        if(enabled9(TableLookup) && cached==h) {cached=nullptr;value=nullptr;}
        if (lastTable==h) lastTable=nullptr;
        SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
        RemovePropW(h,L"SC2AccelCatalogTable");
        trace(h,"delete-stats",table.removed,table.shifted);
        delete &table;
        return CallWindowProcW(original,h,msg,wp,lp);
    }
    if (!table.pending) return CallWindowProcW(original,h,msg,wp,lp);
    if (msg==WM_DESTROY) {
        table.pending=false;
        if(table.inserted || table.needsCell) {
            for(int i=static_cast<int>(rows.size())-1;i>=table.inserted+int(table.needsCell);--i)
                table.notifyRemoval(h,i);
        } else table.reset(h);
    } else if ((msg==WM_SHOWWINDOW && wp) ||
        (msg==WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS*>(lp)->flags & SWP_SHOWWINDOW))) {
        if(tracing()) trace(h,"switch",rows.size(),CallWindowProcW(original,h,LVM_GETITEMCOUNT,0,0));
        table.show(h);
    } else if (msg>=LVM_FIRST && msg<LVM_FIRST+256) {
        if(table.inserted || table.needsCell) {
            if(msg==LVM_GETITEMCOUNT) return rows.size();
            if(!table.show(h)) return msg==LVM_INSERTITEMW ? -1 : FALSE;
            return CallWindowProcW(original,h,msg,wp,lp);
        }
        switch(msg) {
        case LVM_DELETEITEM: {
            Timing timing(Channel::Filter);
            if (wp>=rows.size()) return FALSE;
            int index=static_cast<int>(wp);
            if (rows.size()==1 || rows.size()%4096==0) trace(h,"remove",index,rows.size());
            table.notifyRemoval(h,index);
            if(tracing()) {++table.removed;table.shifted+=rows.size()-wp-1;}
            if(wp+1==rows.size()) rows.pop_back();
            else rows.erase(rows.begin()+index);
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
            if(static_cast<size_t>(item->iItem)==rows.size()) {
                if(enabled9(TableReserve) && !rows.capacity()) rows.reserve(1024);
                if(enabled9(CompactMove)) {
                    rows.emplace_back();
                    rows.back().data=item->lParam;
                } else rows.push_back(Row{item->lParam,{}});
            }
            else rows.insert(rows.begin()+item->iItem,Row{item->lParam,{}});
            if (table.selectionMark>=item->iItem) ++table.selectionMark;

            return item->iItem;
        }
        case LVM_GETITEMSTATE:
            if (wp<rows.size()) return 0;
            break;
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
                text=item->pszText;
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
            return CallWindowProcW(original,h,msg,wp,lp);
        default: break;
        }
        trace(h,"fallback",msg,wp);
        // Fall back before operations that require real native rows (e.g. sorting).
        if(!table.show(h)) return msg==LVM_INSERTITEMW ? -1 : FALSE;
    }
    return CallWindowProcW(original,h,msg,wp,lp);
}

struct Branch {
    std::wstring text;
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
struct Tree {
    bool navigation=false;
    bool defer=true;
    size_t deferred=0;
    HWND h;
    // Stable HTREEITEMs and editor-owned lParams are needed immediately for
    // filtering and selection. Only a collapsed node's presentation is deferred.
    using Branches = std::unordered_map<HTREEITEM,Branch>;
    Branches pending;
    // A sort or expansion needs only the unresolved labels of its own children.
    // Normalize both representations of the root to TVI_ROOT.
    std::unordered_map<HTREEITEM,size_t> pendingChildren;
    void remember(HTREEITEM item,Branch branch) {
        if(enabled9(ReserveTree) && pending.empty() && pending.bucket_count()<256)
            pending.reserve(512);
        auto parent=branch.parent;
        if(pending.emplace(item,std::move(branch)).second) ++pendingChildren[parent];
    }
    void forget(Branches::iterator it) {
        auto count=pendingChildren.find(it->second.parent);
        if(count!=pendingChildren.end() && !--count->second) pendingChildren.erase(count);
        pending.erase(it);
    }
    void bindChildren(HTREEITEM parent) {
        if(!parent) parent=TVI_ROOT;
        if(!pendingChildren.count(parent)) return;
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
    ~Tree() { finishRelease(true); }

    void clearBranches() {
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
    void invalidate(){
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
        if (n->hdr.hwndFrom==tree->h && (n->hdr.code==TVN_ITEMEXPANDINGW || n->hdr.code==TVN_ITEMEXPANDINGA)
            && (n->action&TVE_EXPAND)) tree->expand(n->itemNew.hItem);
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,treeOwner,id);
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

static HTREEITEM catalogLookup(HWND h, const COPYDATASTRUCT& request) {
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
    auto epoch=tree.generation;
    HTREEITEM match=nullptr;
    unsigned depth=0,visited=0;
    std::wstring scratch;
    while(part<end) {
        size_t length=wcsnlen_s(part,end-part);
        if(!length || length>510 || ++depth>48) return nullptr;
        bool cached=enabled9(RootHandles) && depth==1 && !tree.roots.empty();
        auto child=cached ? tree.roots.front() :
            (match ? TreeView_GetChild(tree.h,match) : TreeView_GetRoot(tree.h));
        match=nullptr;
        std::vector<HTREEITEM> roots;
        size_t position=0;
        for(auto node=child;node;) {
            if(++visited>32768 || tree.generation!=epoch) return nullptr;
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
                auto& name=enabled9(ReuseLabel) ? scratch : local;
                if(!catalogLabel(tree.h,node,name) || tree.generation!=epoch) return nullptr;
                equal=name==part;
            }
            if(equal) {
                if(match) return nullptr;
                match=node;
            }
            if(cached) {
                node=++position<tree.roots.size() ? tree.roots[position] : nullptr;
            } else {
                if(enabled9(RootHandles) && depth==1 && roots.size()<=4096) roots.push_back(node);
                node=TreeView_GetNextSibling(tree.h,node);
            }
        }
        if(tree.generation!=epoch || !match) return nullptr;
        if(enabled9(RootHandles) && !cached && depth==1 && roots.size()<=4096)
            tree.roots.swap(roots);
        part+=length+1;
    }
    return match;
}

static LRESULT CALLBACK treeProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& tree=*reinterpret_cast<Tree*>(data);
    if (tree.navigation && msg==WM_COPYDATA && lp) {
        const auto& request=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if(request.dwData==navigationTag)
            return reinterpret_cast<LRESULT>(modulePath(tree,request));
    }
    if (msg==WM_COPYDATA && lp && GetPropW(h,lookupProperty)) {
        tree.finishRelease();
        auto& request=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if(request.dwData==lookupTag) return reinterpret_cast<LRESULT>(catalogLookup(h,request));
    }

    if(msg==TVM_INSERTITEMW || msg==TVM_INSERTITEMA || msg==TVM_DELETEITEM ||
       msg==TVM_SORTCHILDREN || msg==TVM_SORTCHILDRENCB) tree.invalidate();
    if(tracing()) {
        if(msg==WM_PAINT) ++tree.paints;
        if(msg==WM_SIZE) ++tree.resizes;
    }
    if (msg==WM_NCDESTROY) {
        RemovePropW(h,lookupProperty);
        if(tree.navigation) {
            RemovePropW(h,navigationProperty);
            trace(h,"module-end",tree.deferred,tree.pending.size());
        }
        if(enabled9(MultiControl)) live.remove(h);
        if (lastTree==h) lastTree=nullptr;
        RemoveWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h));
        RemoveWindowSubclass(h,treeProc,id);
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
        if (tree.defer && src->hInsertAfter==TVI_LAST && src->item.mask==TVIF_TEXT && validText(src->item.pszText) &&
            (tree.hidden || (child && !(TreeView_GetItemState(h,parent,TVIS_EXPANDED)&TVIS_EXPANDED)))) {
            Branch branch;
            branch.parent=parent ? parent : TVI_ROOT;
            branch.text=src->item.pszText;
            TVINSERTSTRUCTW insert{};
            insert.hParent=parent;
            insert.hInsertAfter=TVI_LAST;
            insert.item.mask=TVIF_TEXT;
            wchar_t empty[]=L"";
            insert.item.pszText=empty;
            auto result=DefSubclassProc(h,msg,wp,reinterpret_cast<LPARAM>(&insert));
            if (result) {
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
            LRESULT removed=DefSubclassProc(h,msg,wp,lp);
            QueryPerformanceCounter(&end);
            trace(h,"release-native-qpc",start.QuadPart,end.QuadPart);
            return removed;
        }
    } else if (tree.pending.empty()) {
        // No unresolved labels. In particular do not enumerate a whole branch
        // before every native sort while the module is being populated.
        return DefSubclassProc(h,msg,wp,lp);
    } else if (msg==TVM_EXPAND && (wp&TVE_EXPAND)) {
        tree.expand(reinterpret_cast<HTREEITEM>(lp));
    } else if (msg==TVM_SORTCHILDREN) {
        Timing timing(Channel::Sort);
        // The common control compares its own label storage.
        tree.bindChildren(reinterpret_cast<HTREEITEM>(lp));
        return DefSubclassProc(h,msg,wp,lp);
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
        if (!(item.mask&(TVIF_TEXT|TVIF_IMAGE|TVIF_SELECTEDIMAGE))) return DefSubclassProc(h,msg,wp,lp);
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
    return DefSubclassProc(h,msg,wp,lp);
}

// Cache only measurements. Item values, state and control notifications
// remain the Editor's, including for unsaved edits and inherited fields.
struct WidthCache {
    std::unordered_map<std::wstring,LRESULT> widths;
    std::wstring scratch;
    const std::pair<const std::wstring,LRESULT>* hot=nullptr;
    unsigned long long generation=0;
    size_t hits=0,misses=0;
    void clear(){hot=nullptr;++generation;widths.clear();}
};
static LRESULT CALLBACK widthsProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto owner=reinterpret_cast<std::shared_ptr<WidthCache>*>(data);
    if(msg==WM_NCDESTROY) {
        if(enabled9(MultiControl)) live.remove(h);
        if (lastGrid==h) lastGrid=nullptr;
        trace(h,"width-end",(*owner)->hits,(*owner)->misses);
        RemoveWindowSubclass(h,widthsProc,id);
        delete owner;
    } else if(msg==WM_SETFONT || msg==WM_THEMECHANGED || msg==WM_SETTINGCHANGE ||
              msg==WM_DPICHANGED || msg==WM_DPICHANGED_AFTERPARENT || msg==WM_FONTCHANGE ||
              msg==LVM_SETEXTENDEDLISTVIEWSTYLE || msg==WM_DISPLAYCHANGE) {
        (*owner)->clear();
    } else if(msg==LVM_DELETEALLITEMS) {
        (*owner)->clear();
    } else if(msg==LVM_SETITEMTEXTW || msg==LVM_SETITEMTEXTA ||
              ((msg==LVM_SETITEMW || msg==LVM_SETITEMA) && lp &&
               (reinterpret_cast<LVITEMW*>(lp)->mask & LVIF_TEXT))) {
        (*owner)->clear();
    } else if(msg==LVM_GETSTRINGWIDTHW && validText(reinterpret_cast<LPWSTR>(lp))) {
        Timing timing(Channel::Width);
        const auto text=reinterpret_cast<LPCWSTR>(lp);
        const size_t length=wcsnlen_s(text,257);
        if(length>256) return DefSubclassProc(h,msg,wp,lp);
        auto& cache=**owner;
        if(enabled9(WidthHot) && cache.hot && cache.hot->first.size()==length &&
           wmemcmp(cache.hot->first.data(),text,length)==0) {
            ++cache.hits;
            return cache.hot->second;
        }
        cache.scratch.assign(text,length);
        auto it=cache.widths.find(cache.scratch);
        if(it!=cache.widths.end()) {
            if(enabled9(WidthHot)) cache.hot=&*it;
            auto width=it->second;
            ++cache.hits;
            if(!(cache.hits&(cache.hits-1))) trace(h,"width-hits",cache.hits,cache.misses);
            return width;
        }
        // Keep both the cache and this key alive across reentrant messages.
        auto state=*owner;
        std::wstring copy=std::move(cache.scratch);
        auto version=state->generation;
        auto value=DefSubclassProc(h,msg,wp,lp);
        if(value>0 && version==state->generation) {
            if(enabled9(WidthReserve) && state->widths.bucket_count()<256) state->widths.reserve(512);
            if(state->widths.size()>=(enabled9(WidthCapacity)?8192u:2048u)) {
                if(enabled9(PartialEvict)) {
                    state->hot=nullptr;
                    for(unsigned n=0;n<128;++n) state->widths.erase(state->widths.begin());
                } else state->clear();
            }
            auto stored=state->widths.emplace(std::move(copy),value);
            if(enabled9(WidthHot)) state->hot=&*stored.first;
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

static void attachModule(HWND h,int id,bool list,bool probe=false) {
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
        if(!SetWindowSubclass(h,widthsProc,5,reinterpret_cast<DWORD_PTR>(state.get()))) return;
        state.release();
        SetPropW(h,L"SC2AccelModuleV5",HANDLE(1));
        if(feature(L"SC2_ACCEL_BUFFERED") && !(GetWindowLongW(h,GWL_STYLE)&LVS_OWNERDATA))
            ListView_SetExtendedListViewStyleEx(h,LVS_EX_DOUBLEBUFFER,LVS_EX_DOUBLEBUFFER);
        lastGrid=h;
        if(enabled9(MultiControl)) live.add(h);
        trace(h,"attached-widths",id);
    } else {
        const bool layout=id==18 && moduleTitle(root,L"UI - ") && feature(L"SC2_ACCEL_UI");
        const bool triggers=(id==18 || id==28) && moduleTitle(root,L"Triggers - ") && feature(L"SC2_ACCEL_TRIGGERS");
        if(!layout && !triggers) return;
        DWORD_PTR occupied=0;
        if(GetWindowSubclass(h,treeProc,1,&occupied)) return;
        auto tree=std::make_unique<Tree>();
        tree->h=h;
        tree->navigation=true;
        tree->defer=feature(L"SC2_ACCEL_DEFER_MODULES") && !(GetWindowLongW(h,GWL_STYLE)&TVS_EDITLABELS);
        auto ref=reinterpret_cast<DWORD_PTR>(tree.get());
        if(!SetWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h),ref)) return;
        if(!SetWindowSubclass(h,treeProc,1,ref)) {
            RemoveWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h));
            return;
        }
        SetPropW(h,navigationProperty,HANDLE(1));
        trace(h,layout?"attached-ui":"attached-triggers",id,tree->defer);
        tree.release();
        lastTree=h;
        if(enabled9(MultiControl)) live.add(h);
        if(feature(L"SC2_ACCEL_BUFFERED"))
            TreeView_SetExtendedStyle(h,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
    }
    SetPropW(h,L"SC2AccelModuleV5",HANDLE(1));
    RemovePropW(h,L"SC2AccelProbeV5");
}

static void observe(const CWPSTRUCT& m) {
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
        table->original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(tableProc)));
        if (!table->original) RemovePropW(h,L"SC2AccelCatalogTable");
        else {
            table.release();
            lastTable=h;
            trace(h,"attached-list",style,ListView_GetItemCount(h));
        }
    } else {
        auto tree=std::make_unique<Tree>();
        tree->h=h;
        tree->hidden=terrain && id!=25 && !(style&WS_VISIBLE);
        auto ref=reinterpret_cast<DWORD_PTR>(tree.get());
        if (!SetWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h),ref)) return;
        if (!SetWindowSubclass(h,treeProc,1,ref)) {
            RemoveWindowSubclass(GetParent(h),treeOwner,reinterpret_cast<UINT_PTR>(h));
            return;
        }
        if(scene && id==25) SetPropW(h,lookupProperty,HANDLE(1));
        tree.release();
        lastTree=h;
        trace(h,"attached-tree",style);
    }
}
}
