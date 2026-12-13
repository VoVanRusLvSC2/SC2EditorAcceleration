// Temporary measurement on the owned offscreen worker only.
namespace {
thread_local HHOOK firstRow=nullptr;
thread_local DWORD since=0;
constexpr UINT_PTR layoutId=0x13245;
struct Snapshot {
    unsigned long long hash;
    unsigned parent,mask,state,image,selected;
};
struct Scan {
    unsigned rows=0, matched=0, skipped=0, deletes=0,unknownParent=0,sameParent=0,sameMeta=0;
    unsigned reads=0,updates=0,sorts=0,nested=0,other=0,params=0;
    bool entering=false;
    Snapshot keys[12182]{};
    std::unordered_map<HTREEITEM,unsigned> ordinal;
};
static thread_local Scan scan;
static void mark() {
    catalog::sessionMark("inserts",25,scan.rows);
    catalog::sessionMark("same-label",25,scan.matched);
    catalog::sessionMark("unknown",25,scan.skipped);
    catalog::sessionMark("unknown-parent",25,scan.unknownParent);
    catalog::sessionMark("same-parent",25,scan.sameParent);
    catalog::sessionMark("same-metadata",25,scan.sameMeta);
    catalog::sessionMark("read",25,scan.reads);
    catalog::sessionMark("modify",25,scan.updates);
    catalog::sessionMark("sort",25,scan.sorts);
    catalog::sessionMark("nested",25,scan.nested);
    catalog::sessionMark("other-tree",25,scan.other);
    catalog::sessionMark("has-param",25,scan.params);
}
static LRESULT CALLBACK countProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    if(msg==TVM_INSERTITEMW && lp) {
        const auto row=scan.rows++;
        const auto& ins=*reinterpret_cast<const TVINSERTSTRUCTW*>(lp);
        const auto& item=ins.item;
        const auto text=item.pszText;
        Snapshot s{};
        if(ins.hParent && ins.hParent!=TVI_ROOT) {
            auto iter=scan.ordinal.find(ins.hParent);
            if(iter==scan.ordinal.end()) ++scan.unknownParent;
            else s.parent=iter->second;
        }
        s.mask=item.mask;
        if(item.mask&TVIF_PARAM) ++scan.params;
        if(item.mask&TVIF_STATE) s.state=item.state&item.stateMask;
        if(item.mask&TVIF_IMAGE) s.image=item.iImage;
        if(item.mask&TVIF_SELECTEDIMAGE) s.selected=item.iSelectedImage;
        if((item.mask&TVIF_TEXT) && text && !IS_INTRESOURCE(text) && text!=LPSTR_TEXTCALLBACKW) {
            unsigned long long hash=14695981039346656037ull;
            size_t n=0;
            while(n<1024 && text[n]) { hash^=text[n++]; hash*=1099511628211ull; }
            if(n>=1024) ++scan.skipped;
            else s.hash=hash;
        } else ++scan.skipped;
        if(row<12182) scan.keys[row]=s;
        else if(row<24364) {
            const auto& old=scan.keys[row-12182];
            if(old.hash==s.hash) ++scan.matched;
            if(old.parent==s.parent) ++scan.sameParent;
            if(old.mask==s.mask && old.state==s.state && old.image==s.image && old.selected==s.selected)
                ++scan.sameMeta;
        }
        bool nested=scan.entering;
        if(nested) ++scan.nested;
        scan.entering=true;
        const auto result=DefSubclassProc(h,msg,wp,lp);
        scan.entering=nested;
        if(result) {
            try {scan.ordinal[reinterpret_cast<HTREEITEM>(result)]=(row%12182)+1;}
            catch(...) {++scan.unknownParent;}
        } else ++scan.unknownParent;
        return result;
    }
    if(msg==TVM_DELETEITEM) {
        ++scan.deletes;
        catalog::sessionMark(reinterpret_cast<HTREEITEM>(lp)==TVI_ROOT?"clear":"delete",25,scan.rows);
        mark();
        scan.ordinal.clear();
    } else if(msg==TVM_SORTCHILDREN || msg==TVM_SORTCHILDRENCB) ++scan.sorts;
    else if(msg==TVM_SETITEMW || msg==TVM_SETITEMA || msg==TVM_SELECTITEM || msg==TVM_EXPAND) ++scan.updates;
    else if(msg==TVM_GETITEMW || msg==TVM_GETITEMA || msg==TVM_GETCOUNT || msg==TVM_GETNEXTITEM ||
            msg==TVM_GETITEMRECT || msg==TVM_GETITEMSTATE || msg==TVM_GETVISIBLECOUNT) ++scan.reads;
    else if(msg>=TV_FIRST && msg<TV_FIRST+100) ++scan.other;
    if(msg==WM_PAINT || msg==WM_NCDESTROY) {
        mark();
        catalog::sessionMark("deletes",25,scan.deletes);
        RemoveWindowSubclass(h,countProc,key);
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static void beginFill(HWND h) {if(GetDlgCtrlID(h)==25) SetWindowSubclass(h,countProc,layoutId,0);}
static LRESULT CALLBACK onRow(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp && firstRow) {
        const auto* m=reinterpret_cast<const CWPSTRUCT*>(lp);
        if(GetTickCount()-since>10000 || m->message==TVM_INSERTITEMW) {
            UnhookWindowsHookEx(firstRow);
            firstRow=nullptr;
            if(m->message==TVM_INSERTITEMW) {
                auto h=m->hwnd;
                auto id=GetDlgCtrlID(h);
                auto style=GetWindowLongW(h,GWL_STYLE);
                wchar_t cls[64]{};
                GetClassNameW(h,cls,64);
                catalog::sessionMark("initial-style",id,DWORD(style));
                if((id==25) && !_wcsicmp(cls,WC_TREEVIEWW) && TreeView_GetCount(h)==0)
                    beginFill(h);
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
}
extern "C" __declspec(dllexport) LRESULT CALLBACK EditorLayoutTest(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp && ready() && !firstRow) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs && (event->lpcs->style&WS_CHILD)) {
            auto id=reinterpret_cast<UINT_PTR>(event->lpcs->hMenu);
            wchar_t cls[64]{};
            if((id==25) && GetClassNameW(HWND(wp),cls,64) && !_wcsicmp(cls,WC_TREEVIEWW)) {
                since=GetTickCount();
                firstRow=SetWindowsHookExW(WH_CALLWNDPROC,onRow,nullptr,GetCurrentThreadId());
            }
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
