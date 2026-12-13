// Private diagnostic. Aggregate control operations without labels or editor-owned pointers.
namespace traffic {
struct Counter {
    unsigned reads[256]{}, param[256]{},write[256]{},misc[256]{},next[32]{};
    unsigned n=0, expand[16]{}, after[4]{};
};
static thread_local Counter counts[3];
static thread_local ULONGLONG until=0;
static FILE* log(){
    static thread_local FILE* handle=[] {
        wchar_t path[1024]{};
        if(!GetEnvironmentVariableW(L"SC2_TRAFFIC",path,1024))return (FILE*)nullptr;
        return _wfsopen(path,L"w",_SH_DENYWR);
    }();
    return handle;
}
static void dump(){
    auto f=log();
    if(!f)return;
    for(int id=0;id<3;++id){
        auto& c=counts[id];
        if(!c.n)continue;
        fprintf(f,"%llu %d %u ",GetTickCount64(),id,c.n);
        auto output=[f](const char* label,auto& a){
            for(unsigned k=0;k<_countof(a);++k)if(a[k])fprintf(f,"%s%u:%u ",label,k,a[k]);
        };
        output("expand",c.expand);output("insert",c.after);output("m",c.reads); output("get",c.param);output("set",c.write);output("next",c.next);output("other",c.misc);
        fprintf(f,"\n"); c={};
    }
    fflush(f);
}
static LRESULT CALLBACK observe(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR which){
    auto& c=counts[which];
    ++c.n;
    if(msg>=0x1000 && msg<0x1200){
        ++c.reads[msg&255];
        if(lp && (msg==TVM_GETITEMW||msg==LVM_GETITEMW)) ++c.param[*reinterpret_cast<UINT*>(lp)&255];
        if(lp && (msg==TVM_SETITEMW||msg==LVM_SETITEMW)) ++c.write[*reinterpret_cast<UINT*>(lp)&255];
        if(msg==TVM_EXPAND)++c.expand[wp&15];
        if(msg==TVM_INSERTITEMW && lp){
            auto& x=*reinterpret_cast<TVINSERTSTRUCTW*>(lp);
            ++c.after[x.hInsertAfter==TVI_LAST?0:x.hInsertAfter==TVI_FIRST?1:x.hInsertAfter==TVI_SORT?2:3];
        }
        if(msg==TVM_GETNEXTITEM) ++c.next[wp&31];
    } else ++c.misc[msg&255];
    auto now=GetTickCount64();
    if(now>until || msg==WM_NCDESTROY || msg==TVM_DELETEITEM || msg==LVM_DELETEALLITEMS) {
        dump();until=now+350;
    }
    if(msg==WM_NCDESTROY || msg==WM_CREATE || msg==WM_SHOWWINDOW || msg==WM_SETREDRAW || msg==TVM_DELETEITEM) {
        if(auto f=log())fprintf(f,"%llu event %llu %u %u %u\n",now,which,msg,unsigned(wp),unsigned(IsWindowVisible(h)));
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(h,observe,key);
    return DefSubclassProc(h,msg,wp,lp);
}
static void attach(HWND frame,HWND tree,HWND list){
    SetWindowSubclass(tree,observe,141,0);
    SetWindowSubclass(list,observe,141,1);
    SetWindowSubclass(frame,observe,141,2);
}
}
