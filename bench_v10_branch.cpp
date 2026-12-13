// Isolated standard Win32 controls, accepting input only from the CPU harness.
// Never attach to a running application. No editor or GPU API involved.
#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#include <catalog_controls.h>
#include <cassert>
#include <cstdint>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>

static LRESULT CALLBACK observeSelf(int n,WPARAM wp,LPARAM lp) {
#ifdef SC2_V10_TRIAL
    if(n==HC_ACTION && lp) catalog::observeWindow(*reinterpret_cast<CWPSTRUCT*>(lp));
#else
    if(n==HC_ACTION && lp) catalog::observe(*reinterpret_cast<CWPSTRUCT*>(lp));
#endif
    return CallNextHookEx(nullptr,n,wp,lp);
}

static HTREEITEM add(HWND h,HTREEITEM parent,const std::wstring& text) {
    TVINSERTSTRUCTW x{};
    x.hParent=parent;
    x.hInsertAfter=TVI_LAST;
    x.item.mask=TVIF_TEXT;
    x.item.pszText=const_cast<wchar_t*>(text.c_str());
    auto item=TreeView_InsertItem(h,&x);
    assert(item);
    return item;
}

#ifdef SC2_V10_TRIAL
static void renameItem(HWND h,HTREEITEM item,const wchar_t* text) {
    TVITEMW change{};
    change.mask=TVIF_TEXT;
    change.hItem=item;
    change.pszText=const_cast<wchar_t*>(text);
    assert(TreeView_SetItem(h,&change));
}
static HTREEITEM verify(HWND h,std::wstring path) {
    COPYDATASTRUCT req{catalog::verifyPathTag,DWORD((path.size()+1)*sizeof(wchar_t)),path.data()};
    return reinterpret_cast<HTREEITEM>(SendMessageW(h,WM_COPYDATA,0,LPARAM(&req)));
}

static LRESULT CALLBACK disturb(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(msg==TVM_GETITEMW) {
        RemoveWindowSubclass(h,disturb,id);
        renameItem(h,reinterpret_cast<HTREEITEM>(data),L"Changed during read");
    }
    return DefSubclassProc(h,msg,wp,lp);
}

static void verifyChanges(HWND h,HTREEITEM branch,HTREEITEM leaf,const std::wstring& path) {
    assert(GetPropW(h,catalog::verifyPathProperty));
    assert(TreeView_SelectItem(h,leaf));
    assert(verify(h,path)==leaf);
    assert(!verify(h,L""));
    assert(!verify(h,L"Other"));
    assert(!verify(h,std::wstring(2049,L'X')));
    assert(!verify(h,path+L'\0'));
    assert(!verify(h,L"\t"+path));
    assert(!verify(h,path.substr(path.find(L'\0')+1)));
    assert(TreeView_SelectItem(h,branch));
    assert(!verify(h,path));
    assert(TreeView_SelectItem(h,leaf));
    auto other=add(h,branch,L"Объект 0");
    assert(!verify(h,path));
    renameItem(h,other,L"Другое имя");
    assert(verify(h,path)==leaf);
    renameItem(h,leaf,L"Исправление");
    assert(!verify(h,path));
    renameItem(h,leaf,L"Объект 0");
    assert(TreeView_SortChildren(h,branch,FALSE));
    assert(verify(h,path)==leaf);
    assert(SetWindowSubclass(h,disturb,19,DWORD_PTR(leaf)));
    assert(!verify(h,path));
    renameItem(h,leaf,L"Объект 0");
    assert(verify(h,path)==leaf);
    assert(TreeView_DeleteItem(h,leaf));
    assert(!verify(h,path));
    assert(TreeView_GetSelection(h)!=leaf);
}

#endif
static void run(int argc,wchar_t** argv){
    assert(argc==6);
    auto desktop=GetThreadDesktop(GetCurrentThreadId());
    wchar_t current[128]{};
    DWORD need=0;
    assert(GetUserObjectInformationW(desktop,UOI_NAME,current,sizeof(current),&need));
    assert(!wcsncmp(current,L"SC2TkTest-",10) && !wcscmp(current,argv[1]));
    int count=_wtoi(argv[2]),depth=_wtoi(argv[3]),width=_wtoi(argv[4]);
    bool ui=!wcscmp(argv[5],L"UI");
    assert(depth>=1 && depth<40 && count>=width && width>=4 && width<=4096);
    unsigned roots=count/width;
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto root=CreateWindowW(L"STATIC",ui?L"UI - [Offline.SC2Map] - StarCraft II Editor":
        L"Triggers - [Offline.SC2Map] - StarCraft II Editor",WS_POPUP,0,0,520,520,nullptr,nullptr,nullptr,nullptr);
    auto h=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS,
        0,0,480,480,root,reinterpret_cast<HMENU>(INT_PTR(ui?18:28)),nullptr,nullptr);
    assert(root && h);
    auto hook=SetWindowsHookExW(WH_CALLWNDPROC,observeSelf,nullptr,GetCurrentThreadId());
    assert(hook);
    std::wstring first;
    HTREEITEM parent=nullptr,target=nullptr;
    ShowWindow(root,SW_SHOWNA);
    UpdateWindow(root);
    for(unsigned i=0;i<roots;++i) {
        auto label=L"Раздел "+std::to_wstring(i);
        auto node=add(h,TVI_ROOT,label);
        if(!i) first=label;
        for(int d=1;d<depth;d++) {
            auto sub=L"Уровень "+std::to_wstring(d);
            node=add(h,node,sub);
            if(!i) first+=L'\0'+sub;
        }
        for(int j=0;j<width;++j) {
            auto text=L"Объект "+std::to_wstring(j);
            auto item=add(h,node,text);
            if(!i && !j) {parent=node;target=item;first+=L'\0'+text;}
        }
    }
    assert(IsWindowVisible(h));
    printf("%llu %llu %u\n",(unsigned long long)root,(unsigned long long)h,TreeView_GetCount(h));
    fflush(stdout);
    const auto timer=SetTimer(nullptr,0,180000,nullptr);
    assert(timer);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        if(msg.hwnd==root && msg.message==WM_CLOSE) break;
        if(!msg.hwnd && msg.message==WM_TIMER && msg.wParam==timer) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(nullptr,timer);
#ifdef SC2_V10_TRIAL
    if(GetPropW(h,catalog::verifyPathProperty)) {
        verifyChanges(h,parent,target,first);
        puts("changes-ok");
    }
#else
    assert(GetPropW(h,catalog::navigationProperty));
    assert(parent && target && !first.empty());
    puts("baseline-ok");
#endif
    assert(DestroyWindow(root));
    assert(UnhookWindowsHookEx(hook));
}
int wmain(int argc,wchar_t** argv){
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    run(argc,argv);
}
