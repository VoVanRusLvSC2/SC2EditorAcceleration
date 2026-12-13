// Owned Win32 controls on an isolated non-interactive desktop. No editor or external handles.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define NOMINMAX
#include <catalog_controls.h>
#include <cassert>
#include <thread>
#include <array>
#include <psapi.h>
#include <cwchar>
#include <string>
#include <cstdio>

namespace lab {
constexpr wchar_t prefix[]=L"SC2V11-Lab-";
static unsigned tests=0;
static unsigned before=0;
static LRESULT CALLBACK creation(int code,WPARAM wp,LPARAM lp) {
    if(code==HCBT_CREATEWND && wp && lp) {
        auto event=reinterpret_cast<const CBT_CREATEWNDW*>(lp);
        if(event->lpcs) {
            ++before;
            catalog::dispatch::created(reinterpret_cast<HWND>(wp),*event->lpcs);
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

HWND root(const wchar_t* name) {
    auto h=CreateWindowW(L"Static",name,WS_POPUP,0,0,800,550,nullptr,nullptr,nullptr,nullptr);
    assert(h);
    return h;
}
HWND child(HWND parent,const wchar_t* cls,int id,DWORD style) {
    auto h=CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,0,0,410,370,parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),nullptr,nullptr);
    assert(h);
    return h;
}
bool tracking(HWND h) {
    auto record=catalog::dispatch::active.find(h);
    if(record && record->forwarded) return true;
    DWORD_PTR context=0;
    return GetWindowSubclass(h,catalog::dispatch::local,catalog::dispatch::token,&context)!=FALSE;
}
HTREEITEM put(HWND h,HTREEITEM parent,const wchar_t* text,LPARAM data=0) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT|TVIF_PARAM;
    x.item.pszText=const_cast<wchar_t*>(text);
    x.item.lParam=data;
    auto r=TreeView_InsertItem(h,&x);
    assert(r);
    return r;
}
void rename(HWND tree,HTREEITEM branch,const wchar_t* label) {
    TVITEMW item{};
    item.hItem=branch;
    item.mask=TVIF_TEXT;
    item.pszText=const_cast<wchar_t*>(label);
    assert(TreeView_SetItem(tree,&item));
}
HTREEITEM query(HWND tree,ULONG_PTR kind,const std::wstring& text) {
    COPYDATASTRUCT data{kind,static_cast<DWORD>((text.size()+1)*sizeof(wchar_t)),
                        const_cast<wchar_t*>(text.c_str())};
    return reinterpret_cast<HTREEITEM>(SendMessageW(tree,WM_COPYDATA,0,LPARAM(&data)));
}
void late(HWND tree,unsigned expected) {
    assert(GetWindowThreadProcessId(tree,nullptr)==GetCurrentThreadId());
    auto done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(done);
    std::thread consumer([&]{
        DWORD_PTR reply=0;
        assert(SendMessageTimeoutW(tree,TVM_GETCOUNT,0,0,SMTO_ABORTIFHUNG,3000,&reply));
        assert(reply==expected);
        SetEvent(done);
    });
    for(;;) {
        auto state=MsgWaitForMultipleObjects(1,&done,FALSE,3500,QS_SENDMESSAGE);
        if(state==WAIT_OBJECT_0) break;
        assert(state==WAIT_OBJECT_0+1);
        MSG msg{};
        PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
    }
    consumer.join();
    CloseHandle(done);
}
void groups(int id,bool delayed,bool editable) {
    const auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                            L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(delayed?L"Loading":title);
    auto h=child(frame,WC_TREEVIEWW,id,TVS_HASBUTTONS|(editable?TVS_EDITLABELS:0));
    assert(tracking(h));
    auto branch=put(h,TVI_ROOT,L"Section",11);
    auto leaf=put(h,branch,L"Первая строка",22);
    auto other=put(h,branch,L"Ячейка",33);
    assert(tracking(h) && !GetPropW(h,catalog::navigationProperty));
    assert(TreeView_GetCount(h)==3 && !GetPropW(h,catalog::navigationProperty));
    if(delayed) {
        late(h,3);
        assert(tracking(h) && !GetPropW(h,catalog::navigationProperty));
        assert(SetWindowTextW(frame,title));
    }
    late(h,3);
    assert(GetPropW(h,catalog::navigationProperty) && !tracking(h));
    assert(!catalog::dispatch::active.find(h));
    assert(!!GetPropW(h,catalog::verifyPathProperty)==!editable);
    assert(TreeView_Expand(h,branch,TVE_EXPAND));
    assert(TreeView_SelectItem(h,leaf));
    const auto path=std::wstring(L"Section")+L'\0'+L"Первая строка";
    auto lookup=[&]{return query(h,catalog::navigationTag,path);};
    auto verify=[&]{return query(h,catalog::verifyPathTag,path);};
    assert(lookup()==leaf);
    if(!editable) assert(verify()==leaf);
    rename(h,other,L"Первая строка");
    assert(!lookup());
    if(!editable) assert(!verify());
    rename(h,other,L"Другое");
    assert(lookup()==leaf);
    assert(TreeView_SortChildren(h,branch,FALSE));
    assert(TreeView_GetSelection(h)==leaf && lookup()==leaf);
    assert(TreeView_Expand(h,branch,TVE_COLLAPSE));
    assert(TreeView_Expand(h,branch,TVE_EXPAND));
    assert(TreeView_SelectItem(h,leaf));
    rename(h,leaf,L"Исправлено");
    assert(!lookup() && TreeView_GetSelection(h)==leaf);
    rename(h,leaf,L"Первая строка");
    assert(lookup()==leaf);
    assert(TreeView_DeleteItem(h,leaf));
    assert(!lookup());
    assert(TreeView_GetSelection(h)!=leaf);
    assert(TreeView_DeleteAllItems(h));
    branch=put(h,TVI_ROOT,L"Section");
    leaf=put(h,branch,L"Первая строка");
    assert(lookup()==leaf);
    assert(DestroyWindow(frame));
    assert(!catalog::live.contains(h) && !catalog::dispatch::active.find(h));
    ++tests;
}
static LRESULT CALLBACK destroyOnCount(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR token,DWORD_PTR) {
    if(msg==TVM_GETCOUNT) {
        RemoveWindowSubclass(h,destroyOnCount,token);
        assert(DestroyWindow(h));
        return 0;
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static LRESULT CALLBACK nestedMutation(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR token,DWORD_PTR) {
    if(msg==TVM_GETCOUNT) {
        RemoveWindowSubclass(h,nestedMutation,token);
        assert(TreeView_DeleteAllItems(h));
    }
    return DefSubclassProc(h,msg,wp,lp);
}

void reentry() {
    auto frame=root(L"UI - [Test.SC2Map] - StarCraft II Editor");
    auto h=child(frame,WC_TREEVIEWW,18,0);
    assert(SetWindowSubclass(h,nestedMutation,45,0));
    auto leaf=put(h,TVI_ROOT,L"After nested mutation");
    auto rec=catalog::dispatch::active.find(h);
    assert(rec && rec->mutated && !rec->labels.literal);
    late(h,1);
    assert(!GetPropW(h,catalog::verifyPathProperty));
    assert(query(h,catalog::navigationTag,L"After nested mutation")==leaf);
    assert(DestroyWindow(h));
    h=child(frame,WC_TREEVIEWW,18,0);
    put(h,TVI_ROOT,L"Temporary");
    assert(SetWindowSubclass(h,destroyOnCount,46,0));
    catalog::attachModule(h,18,false,true,nullptr);
    assert(!IsWindow(h) && !catalog::live.contains(h) && !catalog::dispatch::active.find(h));
    assert(catalog::lastTree!=h);
    assert(DestroyWindow(frame));
    ++tests;
}

void options() {
    auto frame=root(L"UI - [Test.SC2Map] - StarCraft II Editor");
    for(auto option:{L"SC2_V11_UI",L"SC2_ACCEL_UI",L"SC2_ACCEL_CATALOG"}) {
        assert(SetEnvironmentVariableW(option,L"0"));
        auto h=child(frame,WC_TREEVIEWW,18,0);
        assert(!tracking(h));
        assert(DestroyWindow(h));
        assert(SetEnvironmentVariableW(option,L"1"));
    }
    for(auto option:{L"SC2_V11_TRIGGERS",L"SC2_ACCEL_TRIGGERS"}) {
        assert(SetEnvironmentVariableW(option,L"0"));
        auto h=child(frame,WC_TREEVIEWW,28,0);
        assert(!tracking(h));
        assert(DestroyWindow(h));
        assert(SetEnvironmentVariableW(option,L"1"));
    }
    for(auto option:{L"SC2_V11_DATA",L"SC2_ACCEL_DATA"}) {
        assert(SetEnvironmentVariableW(option,L"0"));
        auto h=child(frame,WC_LISTVIEWW,2022,LVS_REPORT);
        assert(!tracking(h));
        assert(DestroyWindow(h));
        assert(SetEnvironmentVariableW(option,L"1"));
    }
    assert(SetEnvironmentVariableW(L"SC2_V11_ASSETS",L"0"));
    auto h=child(frame,WC_TREEVIEWW,25,0);
    DWORD_PTR ptr=0;
    assert(!GetWindowSubclass(h,catalog::dispatch::asset,catalog::dispatch::token,&ptr));
    assert(SetEnvironmentVariableW(L"SC2_V11_ASSETS",L"1"));
    assert(DestroyWindow(frame));
    ++tests;
}

void concurrent() {
    auto frame=root(L"UI - [Many.SC2Map] - StarCraft II Editor");
    std::array<HWND,19> items{};
    for(auto& h:items) {
        h=child(frame,WC_TREEVIEWW,18,0);
        put(h,TVI_ROOT,L"Parent");
    }
    for(auto h:items) put(h,TVI_ROOT,L"Other");
    for(size_t i=0;i<items.size();++i) {
        auto h=items[i];
        late(h,2);
        assert(GetPropW(h,catalog::navigationProperty));
        assert(!!GetPropW(h,catalog::verifyPathProperty)==(i<catalog::dispatch::maxTrees));
        assert(query(h,catalog::navigationTag,L"Other")==TreeView_GetNextSibling(h,TreeView_GetRoot(h)));
    }
    assert(DestroyWindow(frame));
    for(auto h:items) assert(!catalog::live.contains(h) && !catalog::dispatch::active.find(h));
    ++tests;
}
void exclusions() {
    auto frame=root(L"Other - [Test.SC2Map] - StarCraft II Editor");
    for(auto cls:{L"Static",WC_LISTVIEWW,WC_BUTTONW,WC_EDITW})
        assert(!tracking(child(frame,cls,18,0)));
    for(int id:{0,1,16,19,29,1000,1025,2023})
        assert(!tracking(child(frame,WC_TREEVIEWW,id,0)));
    auto h=child(frame,WC_TREEVIEWW,18,0);
    put(h,TVI_ROOT,L"Wrong module");
    late(h,1);
    assert(!GetPropW(h,catalog::navigationProperty));
    assert(DestroyWindow(frame));
    assert(!catalog::dispatch::active.find(h));
    ++tests;
}
static unsigned outerInserts=0;
static LRESULT CALLBACK verifyOuter(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR) {
    if(msg==LVM_INSERTITEMW) ++outerInserts;
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,verifyOuter,id);
    return DefSubclassProc(h,msg,wp,lp);
}

void assets(bool reserve,bool visible,bool late) {
    auto h=root(L"Fixture catalog");
    auto assets=child(h,WC_TREEVIEWW,25,0);
    auto table=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT|(visible?WS_VISIBLE:0),
                             0,0,320,350,h,HMENU(26),nullptr,nullptr);
    assert(table);
    assert(SetWindowSubclass(table,verifyOuter,51,0));
    outerInserts=0;
    DWORD_PTR ref=0;
    assert(GetWindowSubclass(table,catalog::dispatch::asset,catalog::dispatch::token,&ref));
    if(late) {
        ListView_SetItemCount(table,20);
        assert(!GetPropW(table,L"SC2AccelCatalogTable"));
    }
    child(h,L"Button",38,0);
    child(h,L"Edit",40,0);
    LVCOLUMNW col{};
    col.mask=LVCF_WIDTH;
    col.cx=110;
    assert(ListView_InsertColumn(table,0,&col)==0);
    assert(ListView_InsertColumn(table,1,&col)==1);
    auto parent=put(assets,TVI_ROOT,L"Catalog");
    auto item=put(assets,parent,L"Selected",99);
    assert(TreeView_GetCount(assets)==2);
    assert(TreeView_SelectItem(assets,item));
    assert(TreeView_GetSelection(assets)==item);
    assert(GetWindowSubclass(assets,catalog::treeProc,1,&ref));
    if(reserve) ListView_SetItemCount(table,220);
    for(int i=0;i<220;++i) {
        LVITEMW row{};
        row.mask=LVIF_PARAM;
        row.iItem=i;
        row.lParam=i+101;
        assert(ListView_InsertItem(table,&row)==i);
        row.mask=LVIF_TEXT;
        auto text=std::wstring(L"Value ")+std::to_wstring(i);
        row.pszText=text.data();
        assert(ListView_SetItem(table,&row));
        row.iSubItem=1;
        assert(ListView_SetItem(table,&row));
    }
    auto state=reinterpret_cast<catalog::Table*>(GetPropW(table,L"SC2AccelCatalogTable"));
    assert(visible?!state:state && state->pending && !state->original && state->rows.size()==220);
    assert(outerInserts==220 && ListView_GetItemCount(table)==220);
    for(int i=218;i>=0;i-=2) assert(ListView_DeleteItem(table,i));
    assert(ListView_GetItemCount(table)==110);
    if(!visible) ShowWindow(table,SW_SHOWNA);
    assert(outerInserts==220);
    assert(ListView_GetItemCount(table)==110 && (visible || !state->pending));
    for(int i=0;i<110;++i) {
        LVITEMW row{};
        row.mask=LVIF_PARAM;
        row.iItem=i;
        assert(ListView_GetItem(table,&row) && row.lParam==102+i*2);
        for(int j=0;j<2;++j) {
            wchar_t got[64]{};
            ListView_GetItemText(table,i,j,got,64);
            assert(std::wstring(got)==L"Value "+std::to_wstring(i*2+1));
        }
    }
    assert(DestroyWindow(h));
    assert(catalog::lastTable!=table && catalog::lastTree!=assets);
    ++tests;
}
void palettes() {
    auto h=root(L"Fixture palettes");
    auto assets=child(h,WC_TREEVIEWW,25,0);
    for(int id:{1442,1642}) {
        auto tree=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD,0,0,180,220,h,HMENU(INT_PTR(id)),nullptr,nullptr);
        assert(tree);
        auto node=put(tree,TVI_ROOT,L"Palette");
        assert(GetPropW(tree,L"SC2AccelIgnore"));
        assert(TreeView_GetRoot(tree)==node && TreeView_GetCount(tree)==1);
        assert(catalog::ignoredPalette!=tree);
        DWORD_PTR data=0;
        assert(!GetWindowSubclass(tree,catalog::dispatch::asset,catalog::dispatch::token,&data));
        assert(DestroyWindow(tree));
    }
    assert(assets && DestroyWindow(h));
    ++tests;
}
void grid() {
    auto frame=root(L"Data - [Test.SC2Map] - StarCraft II Editor");
    auto reference=child(frame,WC_LISTVIEWW,1111,LVS_REPORT);
    wchar_t text[]=L"текст ширина";
    int expected=ListView_GetStringWidth(reference,text);
    assert(expected>0 && !tracking(reference));
    for(int id:{1025,2022,2023,2024,2025,2026}) {
        auto h=child(frame,WC_LISTVIEWW,id,LVS_REPORT);
        assert(ListView_GetStringWidth(h,text)==expected);
        assert(!tracking(h));
        DWORD_PTR data=0;
        assert(GetWindowSubclass(h,catalog::widthsProc,5,&data));
        auto state=*reinterpret_cast<std::shared_ptr<catalog::WidthCache>*>(data);
        assert(ListView_GetStringWidth(h,text)==expected);
        assert(ListView_GetStringWidth(h,text)==expected);
        assert(state->hits>=1 && state->widths.size()==1);
        for(UINT msg:{WM_THEMECHANGED,WM_DPICHANGED_AFTERPARENT,WM_SETTINGCHANGE,WM_FONTCHANGE}) {
            SendMessageW(h,msg,0,0);
            assert(state->widths.empty());
            assert(ListView_GetStringWidth(h,text)==expected);
        }
        LVITEMW value{};
        value.mask=LVIF_TEXT;
        value.pszText=text;
        assert(ListView_InsertItem(h,&value)==0);
        ListView_SetItemText(h,0,0,text);
        assert(state->widths.empty());
        assert(ListView_GetStringWidth(h,text)==expected);
        assert(ListView_DeleteAllItems(h) && state->widths.empty());
        assert(DestroyWindow(h));
        assert(!catalog::live.contains(h));
        ++tests;
    }
    assert(DestroyWindow(frame));
}
}
int wmain(int argc,wchar_t**argv) {
    using namespace lab;
    if(argc!=2 && argc!=3) return 2;
    int rounds=argc==3?_wtoi(argv[2]):1;
    if(rounds<1 || rounds>150) return 4;
    wchar_t current[256]{};
    DWORD used=0;
    auto desk=GetThreadDesktop(GetCurrentThreadId());
    if(!GetUserObjectInformationW(desk,UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,prefix,wcslen(prefix)) || wcscmp(current,argv[1])) return 3;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%d\n",GetCurrentProcessId(),GetCurrentThreadId(),rounds);
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    for(int round=0;round<rounds;++round) {
    auto begin=catalog::diagnostic::now();
    ULONG64 first=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&first));
    exclusions();
    options();
    reentry();
    for(int id:{18,28}) for(bool late:{false,true}) for(bool edit:{false,true}) groups(id,late,edit);
    concurrent();
    grid();
    for(bool reserve:{false,true}) for(bool visible:{false,true})
        for(bool delayed:{false,true}) assets(reserve,visible,delayed);
    palettes();
    ULONG64 end=0;
    assert(QueryThreadCycleTime(GetCurrentThread(),&end));
    auto duration=catalog::diagnostic::now()-begin;
    for(const auto& record:catalog::dispatch::active.entries) assert(!record.h);
    assert(!catalog::lastGrid && !catalog::lastTable && !catalog::lastTree);
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb=sizeof(memory);
    auto self=GetCurrentProcess();
    DWORD handles=0;
    assert(GetProcessHandleCount(self,&handles));
    assert(K32GetProcessMemoryInfo(self,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)));
    printf("%d,%u,%u,%lu,%lu,%lu,%llu,%llu,%llu,%llu,%llu\n",round,tests,before,
        handles,GetGuiResources(self,GR_GDIOBJECTS),GetGuiResources(self,GR_USEROBJECTS),
        (unsigned long long)memory.PrivateUsage,(unsigned long long)memory.PeakWorkingSetSize,
        duration,(unsigned long long)hz.QuadPart,(unsigned long long)(end-first));
    fflush(stdout);
    }
    assert(UnhookWindowsHookEx(hook));
    return 0;
}
