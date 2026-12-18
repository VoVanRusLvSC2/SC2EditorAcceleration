#pragma once
// Included inside catalog::dispatch. Never suppress the parent or an already-visible tree.
// Every window touched here belongs to the calling UI thread. A control whose host owns
// WM_SETREDRAW is excluded for its entire lifetime.
namespace batch {
constexpr unsigned threshold=64;
static thread_local unsigned holding=0;
static thread_local UINT commit=0;
static LRESULT CALLBACK owner(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);

static bool enabled() noexcept {
    static const bool flag=[] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SC2_V11_TREE_BATCH",value,2)==1 && value[0]==L'1';
    }();
    return flag;
}

#ifdef V11_SORT_LAB
static bool keepSortedBranch() noexcept {
    static const bool flag=[] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SC2_V11_TREE_SORT",value,2)==1 && value[0]==L'1';
    }();
    return flag;
}

#endif

static unsigned textPolicy() noexcept {
    static const unsigned policy=[] {
        wchar_t value[2]{};
        if(GetEnvironmentVariableW(L"SC2_V11_TREE_TEXT",value,2)!=1) return 0u;
        return value[0]==L'1'?1u:value[0]==L'2'?2u:value[0]==L'3'?3u:0u;
    }();
    return policy;
}

// Native redraw on this Windows build can measure every collapsed child,
// including labels outside the current viewport. Inspect only literal text
// during the owner's synchronous call. No label, pointer or hash survives it.
static bool ordinaryLabel(const wchar_t* text) noexcept {
    if(!text || text==LPSTR_TEXTCALLBACKW || IS_INTRESOURCE(text)) return false;
    for(unsigned i=0;i<256;++i) {
        const auto ch=unsigned(text[i]);
        if(!ch) return true;
        if(ch<0x7fu || (ch>=0xa0 && ch<=0x24f) || (ch>=0x400 && ch<0x530)) continue;
        return false;
    }
    return false;
}
static unsigned rootPolicy() noexcept;
static bool releaseForText(Record& r,const CWPSTRUCT& m) noexcept {
    if((r.considered && !r.frame) || r.hostPaint || !enabled() || !textPolicy()) return false;
    if(m.message!=TVM_INSERTITEMW && m.message!=TVM_SETITEMW) return false;
    if(!m.lParam || InSendMessage()) return true;
    const auto* ins=m.message==TVM_INSERTITEMW?
        reinterpret_cast<const TVINSERTSTRUCTW*>(m.lParam):nullptr;
    // V12 permits only a long, entirely flat prefix with ordinary literal labels.
    // End the scope before the first nested item or complex label.
    // A dense initial burst can include short, nested folders. Leave batching
    // permanently if the shape changes, even before a window becomes visible.
    if(rootPolicy()==16 || rootPolicy()==24) {
        if(ins) {
            if(!ins->hParent || ins->hParent==TVI_ROOT) r.labelBudget=0;
            else if(++r.labelBudget>=rootPolicy()) return true;
        }
        const auto& item=ins?ins->item:*reinterpret_cast<const TVITEMW*>(m.lParam);
        if(ins && !(item.mask&TVIF_TEXT)) return true;
        return (item.mask&TVIF_TEXT) && !ordinaryLabel(item.pszText);
    }
    if(rootPolicy()==5) {
        if(ins && ins->hParent && ins->hParent!=TVI_ROOT) return true;
        const auto& item=ins?ins->item:*reinterpret_cast<const TVITEMW*>(m.lParam);
        if(ins && !(item.mask&TVIF_TEXT)) return true;
        return (item.mask&TVIF_TEXT) && !ordinaryLabel(item.pszText);
    }
    if(ins && (!ins->hParent || ins->hParent==TVI_ROOT)) {
        // Each additional top-level row also increases incremental layout work.
        // Cap the allowance so a long easy prefix cannot mask a complex tail.
        if(textPolicy()==3 && r.labelBudget<3) ++r.labelBudget;
        return false;
    }
    const auto& item=ins?ins->item:*reinterpret_cast<const TVITEMW*>(m.lParam);
    if(!(item.mask&TVIF_TEXT) || ordinaryLabel(item.pszText)) return false;
    if(!ins || textPolicy()==1) return true;
    if(textPolicy()==3) {
        if(!r.labelBudget) return true;
        --r.labelBudget;
        return false;
    }
    auto previous=r.lastComplex;
    r.lastComplex=r.inserts+1;
    return previous && r.lastComplex-previous<=16;
}

static unsigned rootPolicy() noexcept {
    static const unsigned limit=[] {
        wchar_t value[2]{};
        if(GetEnvironmentVariableW(L"SC2_V11_TREE_SHAPE",value,2)!=1) return 0u;
        switch(value[0]) {
            case L'7':return 24u;
            case L'6':return 16u;
            case L'5':return 5u;
            case L'1':return 40u;
            case L'2':return 32u;
            case L'3':return 52u;
            case L'4':return (11u<<8)|40u;
            default:return 0u;
        }
    }();
    return limit;
}

static unsigned rootSpacing() noexcept {return rootPolicy()&255u;}

// Building a deep branch can cost more to lay out all at once. Recognize
// frequent root inserts from their ordinal positions, retaining no node data.
// At most one attempt is made, even when the owner ends a scope early.
static bool consider(Record& r,const CWPSTRUCT& m) noexcept {
    if(!enabled()) { r.considered=true;return false; }
    if((rootPolicy()==5 || rootPolicy()==16) && (!textPolicy() || r.inserts<128)) return false;
    if(rootPolicy()==24 && (!textPolicy() || r.inserts<64)) return false;
    const unsigned limit=rootSpacing();
    if(limit) {
        if(m.message!=TVM_INSERTITEMW || !m.lParam || (r.inserts>1 && !r.labels.literal)) {
            r.considered=true;
            return false;
        }
        auto parent=reinterpret_cast<const TVINSERTSTRUCTW*>(m.lParam)->hParent;
        if(!parent || parent==TVI_ROOT) {
            r.rootThird=r.rootPrior;
            r.rootPrior=r.rootLast;
            r.rootLast=r.inserts;
        } else if(r.inserts!=threshold) return false;
        if(!r.rootThird || r.inserts-r.rootLast>limit ||
           r.rootLast-r.rootPrior>limit || r.rootPrior-r.rootThird>limit) return false;
        // On small trees a late, full layout may cost more than incremental updates.
        const unsigned priorIntervals=rootPolicy()>>8;
        if(priorIntervals && r.inserts<=priorIntervals*(std::max)(
            r.rootLast-r.rootPrior,r.rootPrior-r.rootThird)) return false;
    }
    if(r.inserts<threshold) return false;
    r.considered=true;
    return true;
}

static void requestEnd(Record& r,UINT msg);

static void detach(Record& r) noexcept {
    if(r.frame) {
        auto frame=r.frame;
        r.frame=nullptr;
        --holding;
        RemoveWindowSubclass(frame,owner,reinterpret_cast<UINT_PTR>(r.h));
    }
}

static void finish(Record& r,UINT reason) {
    if(!r.frame) return;
    auto h=r.h;
    const auto generation=r.generation;
    detach(r);
    // Transfer ownership before synchronous calls. Never use a saved item pointer.
    if(r.hostPaint || r.internalPaint) return;
    r.internalPaint=true;
    sessionMark("batch-end",GetDlgCtrlID(h),r.inserts);
    if(tracing()) trace(h,"batch-end",r.inserts,reason);
    SendMessageW(h,WM_SETREDRAW,TRUE,0);
    if(r.h!=h || r.generation!=generation) return;
    r.internalPaint=false;
    if(!r.hostPaint) RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME);
}

static LRESULT CALLBACK owner(HWND frame,UINT code,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR generation) {
    bool end=false;
    switch(code) {
        case WM_SHOWWINDOW: case WM_PAINT: case WM_SETFOCUS: case WM_ACTIVATE:
        case WM_CLOSE: case WM_DESTROY: case WM_NCDESTROY: case WM_SETTEXT:
        case WM_SETREDRAW: case WM_DPICHANGED: case WM_THEMECHANGED:
        case WM_CANCELMODE: case WM_ENABLE:
            end=true;break;
        case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED:
            end=!lp || (reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW)!=0;
            break;
        case WM_STYLECHANGING: case WM_STYLECHANGED:
            end=int(wp)==GWL_STYLE && (!lp || (reinterpret_cast<STYLESTRUCT*>(lp)->styleNew&WS_VISIBLE));
            break;
        default: break;
    }
    if(end) {
        auto r=active.find(reinterpret_cast<HWND>(key));
        if(r && r->generation==generation && r->frame==frame) requestEnd(*r,code);
        else RemoveWindowSubclass(frame,owner,key);
    }
    return DefSubclassProc(frame,code,wp,lp);
}

static bool eligible(HWND h,HWND frame,int id) {
    if(!frame || h==frame || GetDlgCtrlID(h)!=id ||
       GetWindowThreadProcessId(frame,nullptr)!=GetCurrentThreadId() ||
       (GetWindowLongW(frame,GWL_STYLE)&WS_VISIBLE) || IsWindowVisible(h) ||
       GetPropW(h,L"SysSetRedraw") || GetPropW(frame,L"SysSetRedraw")) return false;
    auto style=GetWindowLongW(h,GWL_STYLE);
    if(!(style&WS_VISIBLE) || (style&TVS_EDITLABELS)) return false;
    wchar_t current[1024]{};
    auto n=GetWindowTextW(frame,current,_countof(current));
    if(n<=0 || n>=int(_countof(current)-1)) return false;
    constexpr wchar_t suffix[]=L" - StarCraft II Editor";
    constexpr int units=_countof(suffix)-1;
    return n>units && !wcscmp(current+n-units,suffix) &&
           ((id==18 && !wcsncmp(current,L"UI - [",6)) ||
            ((id==28 || ((rootPolicy()==16 || rootPolicy()==24) && id==18)) &&
             feature(L"SC2_V11_TRIGGERS") && feature(L"SC2_ACCEL_TRIGGERS") &&
             (!wcsncmp(current,L"Triggers - [",12) ||
              ((rootPolicy()==16 || rootPolicy()==24) && !wcsncmp(current,L"Триггеры - [",12)))));
}

static void begin(Record& r,int id) {
    if(!enabled() || r.frame || !r.labels.literal || r.hostPaint || r.internalPaint || r.entering) return;
    auto h=r.h;
    const auto generation=r.generation;
    auto frame=GetAncestor(h,GA_ROOT);
    if(!eligible(h,frame,id) || r.h!=h || r.generation!=generation || r.hostPaint ||
       !r.labels.literal || GetAncestor(h,GA_ROOT)!=frame ||
       (GetWindowLongW(frame,GWL_STYLE)&WS_VISIBLE) || IsWindowVisible(h)) return;
    if(!commit) commit=RegisterWindowMessageW(L"SC2.Editor.Acceleration.V11.FinishHiddenTree.1");
    if(!commit || !SetWindowSubclass(frame,owner,reinterpret_cast<UINT_PTR>(h),generation)) return;
    r.frame=frame;
    r.heldSince=r.inserts;
    ++holding;
    // The first return to the message loop ends the scope even when the editor
    // abandons creation, hides a tab or never issues a final visibility event.
    if(!PostMessageW(h,commit,static_cast<WPARAM>(generation),0)) {
        detach(r);
        return;
    }
    sessionMark("batch-begin",id,r.inserts);
    if(tracing()) trace(h,"batch-start",r.inserts,id);
    r.internalPaint=true;
    r.expectsDisable=true;
    SendMessageW(h,WM_SETREDRAW,FALSE,0);
    if(r.h!=h || r.generation!=generation) return;
    r.internalPaint=false;
    bool missed=r.expectsDisable;
    r.expectsDisable=false;
    if(!r.frame || r.hostPaint) return;
    if(missed || r.stopPaint || GetAncestor(h,GA_ROOT)!=frame ||
       (GetWindowLongW(frame,GWL_STYLE)&WS_VISIBLE) || !(GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE))
        finish(r,WM_SETREDRAW);
}
static void requestEnd(Record& r,UINT msg) {
    if(r.internalPaint) r.stopPaint=true;
    else finish(r,msg);
}
static bool event(HWND h,UINT code,WPARAM wp,LPARAM lp) {
    if(commit && code==commit) {
        if(auto r=active.find(h);r && r->generation==wp) requestEnd(*r,code);
        return true;
    }
    if(code==WM_SETREDRAW) {
        if(auto r=active.find(h)) {
            if(r->internalPaint && r->expectsDisable && !wp) {
                r->expectsDisable=false;
                // An outer subclass can turn redraw back on before forwarding
                // our original FALSE. Do not let that stale request win.
                if(r->hostPaint) return true;
            } else if(!r->internalPaint || r->frame || !wp) {
                // A host request always wins. Its own matching TRUE must be allowed
                // to end its scope, even if its FALSE arrived while we were holding.
                r->hostPaint=true;
                if(r->frame && tracing()) trace(h,"batch-host",r->inserts,wp?1:0);
                detach(*r);
            }
        }
        return false;
    }
    if(!holding) return false;
    switch(code) {
        case WM_NCDESTROY: if(auto r=active.find(h)) detach(*r);return false;
        case WM_SHOWWINDOW: case WM_PAINT: case WM_PRINT: case WM_PRINTCLIENT:
        case WM_SETFOCUS: case WM_SETFONT: case WM_ENABLE: case WM_CANCELMODE:
        case WM_THEMECHANGED: case WM_DPICHANGED_AFTERPARENT:
        case TVM_EDITLABELW: case TVM_EDITLABELA: case TVM_EXPAND: case TVM_ENSUREVISIBLE:
        case TVM_SELECTITEM: case TVM_GETITEMRECT: case TVM_DELETEITEM:
        case TVM_SORTCHILDRENCB:
            break;
        case TVM_SORTCHILDREN:
#ifdef V11_SORT_LAB
            // A plain, nonrecursive sort of one hidden sibling list only.
            // Always forward the request to Windows, with the original arguments.
            if(!wp && lp && reinterpret_cast<HTREEITEM>(lp)!=TVI_ROOT && keepSortedBranch() &&
               !InSendMessage()) {
                auto r=active.find(h);
                if(r && r->frame && r->labels.literal && !r->internalPaint && !r->hostPaint &&
                   GetAncestor(h,GA_ROOT)==r->frame && !(GetWindowLongW(r->frame,GWL_STYLE)&WS_VISIBLE) &&
                   !IsWindowVisible(h)) return false;
            }
#endif
            break;
        case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED:
            if(lp && !(reinterpret_cast<WINDOWPOS*>(lp)->flags&(SWP_SHOWWINDOW|SWP_HIDEWINDOW))) {
                auto r=active.find(h);
                if(!r || !r->frame || r->frame==GetAncestor(h,GA_ROOT)) return false;
            }
            break;
        case TVM_GETCOUNT: if(!InSendMessage()) return false;break;
        default:return false;
    }
    if(auto r=active.find(h);r && r->frame) requestEnd(*r,code);
    return false;
}
} // namespace batch
