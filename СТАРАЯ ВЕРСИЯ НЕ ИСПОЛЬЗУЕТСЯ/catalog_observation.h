// A provisional record for just one UI-thread tree. Never keep a message
// pointer, node handle or a text buffer. Ambiguity disables label indexing.
static bool textStyleChanged(HWND h,WPARAM wp,LPARAM lp) {
    if(!lp || static_cast<int>(wp)!=GWL_STYLE) return true;
    const auto& style=*reinterpret_cast<const STYLESTRUCT*>(lp);
    if(tracing() && ((style.styleOld^style.styleNew)&~(WS_VSCROLL|WS_HSCROLL)))
        trace(h,"tree-style",style.styleOld,style.styleNew);
    return ((style.styleOld^style.styleNew)&~(WS_VSCROLL|WS_HSCROLL))!=0;
}
struct InitialTree {
    HWND window=nullptr;
    unsigned long long inserted=0;
    bool literal=false, reading=false;

    void note(const CWPSTRUCT& m) {
        if(!literal) return;
        switch(m.message) {
            case TVM_INSERTITEMW: {
                if(!m.lParam) {literal=false; break;}
                const auto& item=reinterpret_cast<const TVINSERTSTRUCTW*>(m.lParam)->item;
                literal=(item.mask&TVIF_TEXT)!=0 && validText(item.pszText);
                ++inserted;
                break;
            }
            case TVM_SETITEMW: {
                if(!m.lParam) {literal=false; break;}
                const auto& item=*reinterpret_cast<const TVITEMW*>(m.lParam);
                if((item.mask&TVIF_TEXT) && !validText(item.pszText)) literal=false;
                break;
            }
            case TVM_INSERTITEMA: case TVM_SETITEMA: case TVM_DELETEITEM:
            case TVM_EDITLABELW: case TVM_EDITLABELA: case TVM_ENDEDITLABELNOW:
                literal=false;break;
            case WM_STYLECHANGED:
                if(textStyleChanged(window,m.wParam,m.lParam)) literal=false;
                break;
            case TVM_EXPAND: if(m.wParam&TVE_COLLAPSERESET) literal=false;break;
            default: break;
        }
        if(!literal && tracing()) trace(window,"label-fallback",m.message,inserted);
    }

    void begin(const CWPSTRUCT& m) {
        wchar_t cls[64]{};
        if(!feature(L"SC2_ACCEL_CATALOG") || !GetClassNameW(window,cls,64) ||
           _wcsicmp(cls,WC_TREEVIEWW) || !IsWindowUnicode(window) ||
           (GetWindowLongW(window,GWL_STYLE)&TVS_EDITLABELS)) return;
        reading=true;
        const auto n=TreeView_GetCount(window);
        reading=false;
        if(window!=m.hwnd || n) return;
        literal=true;
        if(tracing()) trace(window,"label-start",m.message);
        note(m);
    }

    bool matches(HWND h,unsigned n) const {
        return h && h==window && n>0 && inserted==n && literal && !reading;
    }
};
static thread_local InitialTree initialTree;
