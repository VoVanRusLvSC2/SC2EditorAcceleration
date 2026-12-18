#pragma once
// Alternative registration policy for the editor GUI thread. All methods are called by
// that thread. The observer never owns item strings, item handles, or user selection.
namespace dispatch {
constexpr unsigned maxTrees=16;
#include "catalog_milestones.h"

struct Record {
    InitialTree labels{};
    milestone::Fill measured{};
    milestone::Traffic traffic{};
    HWND h=nullptr;
    unsigned long long inserts=0,lastComplex=0;
    unsigned long long rootLast=0,rootPrior=0,rootThird=0,heldSince=0;
    unsigned labelBudget=0;
    bool markedPaint=false,considered=false;
    bool entering=false,mutated=false,forwarded=false;
    bool internalPaint=false,hostPaint=false,stopPaint=false,expectsDisable=false;
    HWND frame=nullptr;
    unsigned long long generation=0;
    void reset() noexcept { *this={}; }
};
struct Active {
    Record entries[maxTrees]{};
    Record* last=nullptr;
    unsigned long long next=0;

    Record* find(HWND h) noexcept {
        if(last && last->h==h) return last;
        for(auto& record:entries) if(record.h==h) return last=&record;
        return nullptr;
    }
    void add(HWND h) noexcept {
        if(!h) return;
        if(auto old=find(h)) old->reset();
        for(auto& entry:entries) if(!entry.h) {
            entry.h=h;
            entry.generation=++next;
            last=&entry;
            return;
        }
        // Never evict another live control, notably during a nested notification.
        trace(h,"tracking-limit",maxTrees);
    }
    void remove(HWND h) noexcept {
        if(auto found=find(h)) found->reset();
        last=nullptr;
    }
};
static thread_local Active active;
#include "catalog_batch.h"

static bool treeId(int id) {return id==18 || id==28;}
static bool gridId(int id) {return id==1025 || (id>=2022 && id<=2026);}
static bool isTreeMessage(UINT code) {
    switch(code) {
        case TVM_INSERTITEMW: case TVM_INSERTITEMA: case TVM_SETITEMW: case TVM_SETITEMA:
        case TVM_DELETEITEM: case TVM_EXPAND: case TVM_EDITLABELW: case TVM_EDITLABELA:
        case TVM_ENDEDITLABELNOW: case TVM_GETCOUNT: case WM_STYLECHANGED: return true;
        default: return false;
    }
}
static bool isGridMessage(UINT code) {
    return code==LVM_GETSTRINGWIDTHW || code==LVM_GETITEMCOUNT || code==LVM_SETITEMCOUNT ||
           code==LVM_INSERTITEMW || code==LVM_INSERTITEMA || code==LVM_SETITEMW;
}
static bool configured(int id,bool tree) {
    if(tree) return (id==18 && feature(L"SC2_V11_UI") && feature(L"SC2_ACCEL_UI")) ||
                    (id==28 && feature(L"SC2_V11_TRIGGERS") && feature(L"SC2_ACCEL_TRIGGERS"));
    return feature(L"SC2_V11_DATA") && feature(L"SC2_ACCEL_DATA");
}
static LRESULT CALLBACK local(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);

static void untrack(HWND h) {
    if(batch::holding) {
        if(auto r=active.find(h);r && r->frame) batch::finish(*r,WM_NCDESTROY);
    }
    if(diagnostic::session.page) {
        if(auto r=active.find(h)) {
            r->measured.close(h);
            r->traffic.sample(h);
        }
    }
    const auto r=active.find(h);
    const bool direct=r && r->forwarded;
    active.remove(h);
    if(!direct) RemoveWindowSubclass(h,local,token);
}

static void treeMessage(const CWPSTRUCT& m,int id) {
    auto h=m.hwnd;
    auto rec=active.find(h);
    if(rec && rec->entering) {
        // A re-entrant mutation makes the first literal-label certificate ambiguous.
        if(m.message!=TVM_GETCOUNT) {
            rec->labels.literal=false;
            rec->mutated=true;
        }
        return;
    }
    if(m.message==TVM_GETCOUNT) {
        if(!InSendMessage() || (rec && (rec->labels.reading || rec->internalPaint))) return;
        if(!feature(L"SC2_V11_NAVIGATION")) return;
        // An external observer can ask a still-empty hidden tree for its size.
        // Leave that query to the control and attach on a subsequent request.
        if(rec && !rec->inserts && !IsWindowVisible(h)) {
            wchar_t setting[2]{};
            if(GetEnvironmentVariableW(L"SC2_V11_WAIT_ROWS",setting,2)==1 && setting[0]==L'1') {
                if(tracing()) trace(h,"count-empty",id);
                return;
            }
        }
        if(GetDlgCtrlID(h)!=id) {
            untrack(h);
            return;
        }
        if(rec) rec->entering=true;
        attachModule(h,id,false,true,rec?&rec->labels:nullptr,rec && rec->forwarded);
        if(rec && rec->h==h) rec->entering=false;
        if(GetPropW(h,navigationProperty)) untrack(h);
        return;
    }
    if(!rec) return;
    const bool insert=m.message==TVM_INSERTITEMW || m.message==TVM_INSERTITEMA;
    const bool release=batch::releaseForText(*rec,m);
    if(release) {
        rec->considered=true;
        if(diagnostic::session.page) trace(h,"batch-text",rec->inserts+unsigned(insert),rec->frame?1:0);
    }
    bool eligibleNow=false;
    if(insert) {
        ++rec->inserts;
        if(!rec->considered) eligibleNow=batch::consider(*rec,m);
        if(rec->inserts==1) {
            if(GetDlgCtrlID(h)!=id) {
                untrack(h);
                return;
            }
            sessionMark("tree-first-row",id);
            if(tracing()) trace(h,"local-first",m.message,
                (IsWindowVisible(h)?1u:0u)|((GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE)?2u:0u));
            static const bool labels=feature(L"SC2_V11_LABELS");
            if(labels && experiment(ObserveLabels)) {
                const auto generation=rec->generation;
                rec->entering=true;
                rec->mutated=false;
                InitialTree provisional{};
                provisional.window=h;
                provisional.begin(m);
                if(rec->h==h && rec->generation==generation) {
                    if(!rec->mutated) rec->labels=provisional;
                    rec->entering=false;
                }
            }
            return;
        }
    }
    if(rec->labels.literal) rec->labels.note(m);
    if(eligibleNow) {
        if(diagnostic::session.page) {
            const auto frame=GetAncestor(h,GA_ROOT);
            const auto style=GetWindowLongW(h,GWL_STYLE);
            const unsigned flags=unsigned(IsWindowVisible(h)!=FALSE)
                | (unsigned((style&WS_VISIBLE)!=0)<<1) | (unsigned((style&TVS_EDITLABELS)!=0)<<2)
                | (unsigned(frame && (GetWindowLongW(frame,GWL_STYLE)&WS_VISIBLE))<<3)
                | (unsigned(rec->labels.literal)<<4) | (unsigned(rec->hostPaint)<<5)
                | (unsigned(batch::enabled())<<6);
            trace(h,"batch-check",rec->inserts,flags);
        }
        batch::begin(*rec,id);
    }
    else if(rec->frame && (release || !rec->labels.literal)) batch::requestEnd(*rec,m.message);
}

static void route(const CWPSTRUCT& m,int id) {
    if(treeId(id)) {
        treeMessage(m,id);
    } else {
        if(GetDlgCtrlID(m.hwnd)!=id) {
            untrack(m.hwnd);
            return;
        }
        observe(m);
        if(GetPropW(m.hwnd,L"SC2AccelModuleV5")) untrack(m.hwnd);
    }
}
static LRESULT deliver(HWND h,UINT message,WPARAM wp,LPARAM lp,DWORD_PTR context,WNDPROC original) {
    const auto saved=original?active.find(h):nullptr;
    const auto generation=saved?saved->generation:0;
    const auto id=static_cast<int>(context);
    const bool tree=treeId(id);
    if(tree && message==WM_PAINT) {
        if(auto r=active.find(h);r && r->inserts && !r->markedPaint && IsWindowVisible(h)) {
            r->markedPaint=true;
            sessionMark("first-paint-start",id,r->inserts);
        }
    }
    if(tree && (batch::holding || message==WM_SETREDRAW || (batch::commit && message==batch::commit)) &&
       batch::event(h,message,wp,lp)) return 0;
    if(message==WM_NCDESTROY) {
        if(tracing() && tree) {
            const auto rec=active.find(h);
            trace(h,"local-end",rec?static_cast<size_t>(rec->inserts):0);
        }
        untrack(h);
    } else if(message==WM_CREATE) {
        if(tree) {
            active.add(h);
            if(diagnostic::session.page)
                diagnostic::session.record(h,"tree-create",id,active.find(h)?1:0);
            if(original) {
                if(auto rec=active.find(h)) rec->forwarded=true;
                else if(!SetWindowSubclass(h,local,token,context)) trace(h,"tracker-declined",id);
            }
        }
    } else if(tree?isTreeMessage(message):isGridMessage(message)) {
        const CWPSTRUCT messageData{lp,wp,message,h};
        try {
            auto& profile=diagnostic::session;
            if(profile.page && profile.detailMode) {
                diagnostic::Scope measurement(profile,messageData);
                route(messageData,id);
            } else route(messageData,id);
        } catch(const std::bad_alloc&) {
            trace(h,"tracker-allocation");
            untrack(h);
        }
    }
    if(original) {
        // A synchronous probe can destroy the control before the native call.
        if(saved && (saved->h!=h || saved->generation!=generation) &&
           message!=WM_NCDESTROY && !IsWindow(h)) return 0;
        return CallWindowProcW(original,h,message,wp,lp);
    }
    return DefSubclassProc(h,message,wp,lp);
}

static LRESULT dispatchLocal(HWND h,UINT message,WPARAM wp,LPARAM lp,DWORD_PTR context,WNDPROC original) {
    if(diagnostic::session.page && treeId(static_cast<int>(context))) {
        if(auto r=active.find(h)) {
            r->traffic.note(h,message);
            if(message==TVM_INSERTITEMW || message==TVM_INSERTITEMA) {
                if(!r->measured.running) {
                    const auto generation=r->generation;
                    r->measured.running=true;
                    const auto begin=diagnostic::now();
                    const auto result=deliver(h,message,wp,lp,context,original);
                    if(r->h==h && r->generation==generation) r->measured.stop(h,begin);
                    return result;
                }
                ++r->measured.nested;
            } else r->measured.mark(h,message);
        }
    }
    return deliver(h,message,wp,lp,context,original);
}
#include "catalog_forward.h"
static LRESULT CALLBACK local(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR context) {
    return dispatchLocal(h,message,wp,lp,context,nullptr);
}

static bool assetId(int id) {return id==25 || id==26 || id==1442 || id==1642;}

// During construction the siblings may not yet be present. Reuse the same signature,
// retry backoff and native fallbacks as the established control path.
static LRESULT CALLBACK asset(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR context) {
    if(!context) return tableProc(h,msg,wp,lp);
    const int id=static_cast<int>(context);
    if(msg==WM_NCDESTROY) {
        RemoveWindowSubclass(h,asset,key);
        return DefSubclassProc(h,msg,wp,lp);
    }
    const bool list=id==26;
    if(list?(msg!=LVM_SETITEMCOUNT && msg!=LVM_INSERTITEMW):msg!=TVM_INSERTITEMW)
        return DefSubclassProc(h,msg,wp,lp);
    if(GetDlgCtrlID(h)!=id) {
        RemoveWindowSubclass(h,asset,key);
        return DefSubclassProc(h,msg,wp,lp);
    }
    try {
        observe({lp,wp,msg,h},true);
    } catch(const std::bad_alloc&) {
        trace(h,"asset-allocation");
        RemoveWindowSubclass(h,asset,key);
        return DefSubclassProc(h,msg,wp,lp);
    }
    DWORD_PTR data=0;
    if(list && GetWindowSubclass(h,asset,key,&data) && !data) {
        // Only the stored context changed. Keep the subclass order stable.
        return tableProc(h,msg,wp,lp);
    }
    if(!list && GetWindowSubclass(h,treeProc,1,&data) && data) {
        RemoveWindowSubclass(h,asset,key);
        return treeProc(h,msg,wp,lp,1,data);
    }
    if(GetPropW(h,L"SC2AccelIgnore")) RemoveWindowSubclass(h,asset,key);
    return DefSubclassProc(h,msg,wp,lp);
}

[[maybe_unused]] static void created(HWND h,const CREATESTRUCTW& create) {
    if(!h || !(create.style&WS_CHILD) || !create.hwndParent || !create.hMenu) return;
    auto number=reinterpret_cast<UINT_PTR>(create.hMenu);
    if(number>65535) return;
    const int id=static_cast<int>(number);
    const bool assets=assetId(id);
    const bool tree=treeId(id) || (assets && id!=26);
    if(!tree && !gridId(id) && !assets) return;
    if(GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       GetWindowThreadProcessId(create.hwndParent,nullptr)!=GetCurrentThreadId()) return;
    wchar_t cls[64]{};
    if(!GetClassNameW(h,cls,64) || _wcsicmp(cls,tree?WC_TREEVIEWW:WC_LISTVIEWW)) return;
    if(!feature(L"SC2_ACCEL_CATALOG")) return;
    if(assets?!feature(L"SC2_V11_ASSETS"):!configured(id,tree)) return;
    DWORD_PTR previous=0;
    auto handler=assets?asset:local;
    if(tree && !assets) {
        sessionMark("tree-create",id);
        if(auto r=active.find(h);r && r->forwarded) return;
        if(forward::standard) {
            auto current=reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h,GWLP_WNDPROC));
            if(current==forward::tree<18> || current==forward::tree<28>) return;
        }
    }
    if(GetWindowSubclass(h,handler,token,&previous)) return;
    if(tree && !assets && forward::install(h,id)) {
        trace(h,"local-tree",number,1);
        return;
    }
    if(SetWindowSubclass(h,handler,token,number)) trace(h,assets?"local-asset":tree?"local-tree":"local-grid",number);
    else trace(h,"tracker-declined",number);
}
} // namespace dispatch
