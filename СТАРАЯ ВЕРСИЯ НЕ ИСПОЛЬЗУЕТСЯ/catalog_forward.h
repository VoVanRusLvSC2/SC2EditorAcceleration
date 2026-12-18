#pragma once
// Included inside catalog::dispatch. Opt-in for a newly created Unicode tree that
// still has the exact procedure registered by its original window class. This
// path does not replace any existing host subclass. Ordinary forwarded messages
// neither look up window properties nor allocate memory.
namespace forward {
static thread_local WNDPROC standard=nullptr;
static bool enabled() noexcept {
    static const bool flag=[] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SC2_V11_TREE_FORWARD",value,2)==1 && value[0]==L'1';
    }();
    return flag;
}

static bool fastRead() noexcept {
    static const bool flag=[] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SC2_V11_TREE_READ",value,2)==1 && value[0]==L'1';
    }();
    return flag;
}

static bool fastCount() noexcept {
    static const bool flag=[] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"SC2_V11_TREE_COUNT",value,2)==1 && value[0]==L'1';
    }();
    return flag;
}

template<int Id> static LRESULT CALLBACK tree(HWND h,UINT code,WPARAM wp,LPARAM lp) {
    auto original=standard;
    if(!original) return DefWindowProcW(h,code,wp,lp);
    // These are pure reads for a provisional tree. The direct navigation slots
    // are restricted to eager trees, so neither route has deferred items here.
    // Forward text callbacks as usual. They may change or destroy the control.
    // A cross-thread count can activate navigation. Keep all external and
    // detailed count probes on the full path, as well as GETITEMRECT for layout.
    if(((code==TVM_GETNEXTITEM || code==TVM_GETITEMW || code==TVM_GETITEMA) && fastRead()) ||
       (code==TVM_GETCOUNT && fastCount() && !diagnostic::session.detailMode && !InSendMessage())) {
        if(diagnostic::session.page) {
            if(auto rec=active.find(h)) rec->traffic.note(h,code);
        }
        return CallWindowProcW(original,h,code,wp,lp);
    }
    if(code==WM_NCDESTROY) {
        // A host subclass installed above us owns its own chain. Never unlink it.
        if(GetWindowLongPtrW(h,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(tree<Id>))
            SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
    }
    if(auto module=opened::windows.find(h)) {
        if(code==WM_NCDESTROY && active.find(h)) untrack(h);
        return treeProc(h,code,wp,lp,1,reinterpret_cast<DWORD_PTR>(module));
    }
    const auto rec=active.find(h);
    if(code!=WM_CREATE && (!rec || !rec->forwarded))
        return CallWindowProcW(original,h,code,wp,lp);
    return dispatchLocal(h,code,wp,lp,Id,original);
}

static WNDPROC navigation(HWND h,int id) {
    if(!standard || !treeId(id)) return nullptr;
    auto rec=active.find(h);
    if(!rec || !rec->forwarded) return nullptr;
    const WNDPROC expected=id==18?tree<18>:tree<28>;
    if(GetWindowLongPtrW(h,GWLP_WNDPROC)!=reinterpret_cast<LONG_PTR>(expected)) return nullptr;
    wchar_t flag[2]{};
    return GetEnvironmentVariableW(L"SC2_V11_TREE_ACTIVE",flag,2)==1 && flag[0]==L'1'?standard:nullptr;
}

static bool install(HWND h,int id) {
    if(!enabled() || !IsWindowUnicode(h) || !treeId(id)) return false;
    bool free=false;
    for(const auto& entry:active.entries) if(!entry.h) {free=true;break;}
    if(!free) return false;
    auto current=reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h,GWLP_WNDPROC));
    auto cls=reinterpret_cast<WNDPROC>(GetClassLongPtrW(h,GCLP_WNDPROC));
    if(!current || current!=cls || (standard && current!=standard)) return false;
    // The creation hook is confined to the same GUI thread as this control.
    // The original, once recorded, is immutable for the thread's lifetime.
    const WNDPROC proc=id==18?tree<18>:tree<28>;
    if(current==tree<18> || current==tree<28>) return false;
    standard=current;
    auto previous=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h,GWLP_WNDPROC,
                                                             reinterpret_cast<LONG_PTR>(proc)));
    if(!previous) return false;
    if(previous!=current) {
        SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(previous));
        return false;
    }
    return true;
}
} // namespace forward
