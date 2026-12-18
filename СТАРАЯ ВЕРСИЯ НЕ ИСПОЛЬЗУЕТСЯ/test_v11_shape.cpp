// Check root-spacing decisions during irregular loads, handoff and early user actions.
#define V11_BATCH_HELPERS
#include "test_v11_batch.cpp"
#undef V11_BATCH_HELPERS

namespace adaptive {
using namespace scope;
static unsigned tests=0;
static unsigned started=0;
static void exercise(int id,unsigned index,unsigned gap) {
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(index==7?L"Loading":title);
    Counters seen{};
    auto h=make(frame,id,seen);
    HWND other=nullptr;
    HTREEITEM first=nullptr,last=nullptr,parent=nullptr;
    unsigned expected=0,actual=0,removed=0;
    for(unsigned i=1;i<=180;++i) {
        bool top=i==1;
        switch(index) {
            case 0: top=true;expected=64;break;
            case 1: break;
            case 2: top=i<=3;break;
            case 3: top=i==1 || i>=101;expected=103;break;
            case 4: top=(i-1)%gap==0;expected=2*gap+1;break;
            case 5: top=(i-1)%(gap+1)==0;break;
            case 6: top=i==1 || i==90 || i==91 || i==150 || i==151 || i==152;expected=152;break;
            case 7: top=i==1 || i>=91;expected=93;break;
            case 8: case 9: case 10: case 11: case 12:
                top=i==1 || i>=108;break;
            case 13: case 14: case 15: case 16: case 17: case 18: case 19:
                top=i==1 || i>=79;expected=81;break;
            case 20: top=i==1 || i==38 || i==70 || i==99; expected=gap==32?99:70;break;
            case 21: top=i==1 || i==2 || i==40 || i==80 || i==81 || i==82;
                expected=gap==32?82:64;break;
            default: assert(false);
        }
        if(i==77) switch(index) {
            case 7: assert(SetWindowTextW(frame,title));break;
            case 8: ShowWindow(frame,SW_SHOWNOACTIVATE);break;
            case 9: SendMessageW(h,WM_SETREDRAW,FALSE,0);break;
            case 10: assert(TreeView_DeleteItem(h,last));++removed;break;
            case 11:
                other=root(L"Unrecognized");
                assert(SetParent(h,other)==frame);
                break;
            case 12: {
                TVITEMW change{};
                change.mask=TVIF_TEXT;
                change.hItem=last;
                change.pszText=LPSTR_TEXTCALLBACKW;
                assert(TreeView_SetItem(h,&change));
                break;
            }
        }
        if(i==116) switch(index) {
            case 13: drain();break;
            case 14: assert(SetWindowTextW(frame,L"Renamed"));break;
            case 15: ShowWindow(frame,SW_SHOWNOACTIVATE);break;
            case 16: assert(TreeView_SelectItem(h,last));break;
            case 17: assert(TreeView_DeleteItem(h,last));++removed;break;
            case 18:
                SendMessageW(h,WM_SETREDRAW,FALSE,0);
                assert(!held(h));
                SendMessageW(h,WM_SETREDRAW,TRUE,0);
                break;
            case 19: SendMessageW(h,WM_CANCELMODE,0,0);break;
        }
        last=put(h,top?(i%2?TVI_ROOT:nullptr):parent,(L"Unit "+std::to_wstring(i)).c_str(),i);
        if(top) parent=last;
        if(!first) first=last;
        if(held(h) && !actual) actual=i;
        if(index>=13 && index<=19 && i>=116) assert(!held(h));
    }
    if(b::rootPolicy()>>8) {
        if(index==4 || index==20) expected=0;
        if(index==21) expected=82;
    }
    if(index==9) SendMessageW(h,WM_SETREDRAW,TRUE,0);
    if(actual!=expected) {
        printf("case %u root gap %u expected %u observed %u\n",index,gap,expected,actual);
        fflush(stdout);
    }
    assert(actual==expected);
    ShowWindow(other?other:frame,SW_SHOWNOACTIVATE);
    drain();
    assert(!held(h) && !b::holding);
    unsigned host=unsigned(index==9 || index==18);
    assert(seen.off==int(host+unsigned(actual!=0)) && seen.on==seen.off-int(index==18));
    assert(TreeView_GetCount(h)==180-removed && TreeView_GetRoot(h)==first);
    assert(TreeView_SelectItem(h,last) && TreeView_GetSelection(h)==last);
    assert(DestroyWindow(frame));
    if(other) assert(DestroyWindow(other));
    assert(!catalog::dispatch::active.find(h));
    ++tests;
    started+=unsigned(actual!=0);
}
}

int wmain(int argc,wchar_t**argv) {
    if(argc!=3) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    auto gap=unsigned(_wtoi(argv[2]));
    if(gap!=32 && gap!=40 && gap!=52) return 4;
    _set_error_mode(_OUT_TO_STDERR);
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,%u\n",GetCurrentProcessId(),GetCurrentThreadId(),gap);
    assert(scope::b::rootSpacing()==gap);
    for(int id:{18,28}) for(unsigned i=0;i<22;++i) adaptive::exercise(id,i,gap);
    assert(UnhookWindowsHookEx(hook));
    printf("cases %u %u\n",adaptive::tests,adaptive::started);
    return 0;
}
