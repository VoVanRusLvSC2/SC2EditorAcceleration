// Private-host trial only. Do not select any window outside our own fixture class.
namespace created_lab {
struct Counts {
    unsigned candidate{},recognized{},installed{},created{},inserts{},dead{},miss{},external{};
};
static thread_local Counts counts;
static constexpr UINT_PTR token=0x115c;
static LRESULT CALLBACK observe(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR context) {
    if(msg==WM_CREATE) ++counts.created;
    if(msg==TVM_INSERTITEMW) ++counts.inserts;
    if(msg==TVM_GETCOUNT && InSendMessage()) ++counts.external;
    if(msg==WM_NCDESTROY) {
        ++counts.dead;
        RemoveWindowSubclass(h,observe,id);
    }
    if(context>=3 && (msg==TVM_INSERTITEMW || msg==TVM_GETCOUNT || msg==WM_NCDESTROY ||
                     msg==TVM_SETITEMW || msg==TVM_DELETEITEM || msg==WM_STYLECHANGED)) {
        const CWPSTRUCT message{lp,wp,msg,h};
        catalog::measuredWindow(message);
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static LRESULT CALLBACK creating(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && lp && mode>=2) {
        auto info=reinterpret_cast<CBT_CREATEWNDW*>(lp);
        auto cs=info->lpcs;
        auto h=reinterpret_cast<HWND>(wp);
        if(cs && h && (cs->style&WS_CHILD) && (cs->hMenu==HMENU(18) || cs->hMenu==HMENU(28))) {
            ++counts.candidate;
            wchar_t name[64]{},owner[64]{};
            if(GetClassNameW(h,name,64) && !_wcsicmp(name,WC_TREEVIEWW) && cs->hwndParent &&
               GetClassNameW(cs->hwndParent,owner,64) && !wcscmp(owner,host) &&
               GetWindowThreadProcessId(h,nullptr)==GetCurrentThreadId()) {
                ++counts.recognized;
                if(SetWindowSubclass(h,observe,token,mode)) ++counts.installed;
                else ++counts.miss;
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
} // namespace created_lab
