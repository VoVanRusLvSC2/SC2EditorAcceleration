#include <thread>
#include <cassert>

// In-process synthetic trees on the test-only Win32 desktop.
static LRESULT CALLBACK watchLocalFixture(int code,WPARAM wp,LPARAM lp) {
    if(code==HC_ACTION && lp) catalog::observeWindow(*reinterpret_cast<CWPSTRUCT*>(lp));
    return CallNextHookEx(nullptr,code,wp,lp);
}

template<typename Make>
static void checkObservedNavigation(HWND parent,Make make) {
    using namespace catalog;
    if(!experiment(LateNavigation)) return;
    SetWindowTextW(parent,L"UI - [Observe.SC2Map]");
    auto desktop=GetThreadDesktop(GetCurrentThreadId());
    auto add=[](HWND view,HTREEITEM p,LPCWSTR text){
        TVINSERTSTRUCTW x{};x.hParent=p;x.hInsertAfter=TVI_LAST;
        x.item.mask=TVIF_TEXT;x.item.pszText=const_cast<LPWSTR>(text);
        return TreeView_InsertItem(view,&x);
    };
    for(int pass=0;pass<21;++pass) {
        const int mode=pass%7;
        HWND h=make(WC_TREEVIEW,18,WS_VISIBLE|(mode==1?TVS_EDITLABELS:0));
        HTREEITEM top=nullptr;
        if(mode==2) top=add(h,TVI_ROOT,L"Top"); // attachment began too late
        auto watch=SetWindowsHookExW(WH_CALLWNDPROC,watchLocalFixture,nullptr,GetCurrentThreadId());
        assert(watch);
        if(!top) top=add(h,TVI_ROOT,L"Top");
        auto target=add(h,top,L"Leaf");
        assert(top && target);
        if(mode==6) {
            for(int i=0;i<256;++i) assert(add(h,TVI_ROOT,L"Extra row extending the scrollbar"));
            assert(GetWindowLongW(h,GWL_STYLE)&WS_VSCROLL);
        }
        if(mode==3) assert(add(h,TVI_ROOT,LPSTR_TEXTCALLBACKW));
        if(mode==4) {
            auto transient=add(h,TVI_ROOT,L"Discard");
            assert(transient && TreeView_DeleteItem(h,transient));
        }
        if(mode==5) {
            TVITEMW change{};change.hItem=target;change.mask=TVIF_TEXT;
            change.pszText=LPSTR_TEXTCALLBACKW;
            assert(TreeView_SetItem(h,&change));
        }
        assert(!GetPropW(h,navigationProperty));
        assert(TreeView_GetCount(h)>=2);
        assert(!GetPropW(h,navigationProperty)); // a local count is not a request
        HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        assert(done);
        std::thread sender([=]{
            assert(SetThreadDesktop(desktop));
            DWORD_PTR result=0;
            assert(SendMessageTimeoutW(h,TVM_GETCOUNT,0,0,SMTO_BLOCK,5000,&result));
            assert(result>=2 && SetEvent(done));
        });
        for(;;) {
            auto signal=MsgWaitForMultipleObjectsEx(1,&done,6000,QS_SENDMESSAGE,MWMO_INPUTAVAILABLE);
            if(signal==WAIT_OBJECT_0) break;
            assert(signal==WAIT_OBJECT_0+1);
            MSG message{};
            PeekMessageW(&message,nullptr,0,0,PM_NOREMOVE|PM_QS_SENDMESSAGE);
        }
        sender.join();
        assert(CloseHandle(done));
        DWORD_PTR state=0;
        assert(GetPropW(h,navigationProperty));
        assert(GetWindowSubclass(h,treeProc,1,&state));
        auto tree=reinterpret_cast<Tree*>(state);
        assert(tree->fixedLabels==((mode==0 || mode==6) && experiment(ObserveLabels)));
        if(mode<=2) {
            wchar_t path[]=L"Top\0Leaf";
            COPYDATASTRUCT req{navigationTag,sizeof(path),path};
            assert(reinterpret_cast<HTREEITEM>(SendMessageW(h,WM_COPYDATA,0,(LPARAM)&req))==target);
            assert(add(h,top,L"Leaf"));
            assert(!SendMessageW(h,WM_COPYDATA,0,(LPARAM)&req));
        }
        assert(DestroyWindow(h));
        assert(!live.contains(h) && initialTree.window!=h && lastTree!=h);
        assert(UnhookWindowsHookEx(watch));
    }
}
