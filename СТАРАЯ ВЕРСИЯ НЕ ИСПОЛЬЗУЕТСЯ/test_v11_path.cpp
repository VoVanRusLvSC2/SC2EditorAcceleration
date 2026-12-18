// Standalone owned controls; reuse the private desktop and mutation helpers.
#define wmain dispatch_fixture_main
#include "test_v11_dispatch.cpp"
#undef wmain

namespace proof {
using namespace lab;
static LRESULT CALLBACK interrupt(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR token,DWORD_PTR leaf) {
    if(msg==TVM_GETITEMW) {
        RemoveWindowSubclass(h,interrupt,token);
        if(token==81) {
            rename(h,reinterpret_cast<HTREEITEM>(leaf),L"Changed during read");
            return DefSubclassProc(h,msg,wp,lp);
        }
        if(token==82) {
            assert(TreeView_DeleteAllItems(h));
            return FALSE;
        }
        if(token==83) {
            assert(DestroyWindow(h));
            return FALSE;
        }
        if(token==84) {
            auto* p=reinterpret_cast<TVITEMW*>(lp);
            p->pszText=LPSTR_TEXTCALLBACKW;
            return TRUE;
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static unsigned run(int id,bool delayed,bool editable,int mutation,bool enabled) {
    auto title=id==18?L"UI - [Test.SC2Map] - StarCraft II Editor":
                      L"Triggers - [Test.SC2Map] - StarCraft II Editor";
    auto frame=root(delayed?L"Loading":title);
    auto h=child(frame,WC_TREEVIEWW,id,editable?TVS_EDITLABELS:0);
    auto section=put(h,TVI_ROOT,L"  G \t");
    auto parent=put(h,section,L"Ветка",13);
    auto needle=put(h,parent,L"\x2002Строка \U0001f600 \x3000",14);
    auto spare=put(h,parent,L"Запасная",15);
    auto different=put(h,TVI_ROOT,L"Другая",16);
    put(h,different,L"Строка \U0001f600",17);
    if(delayed) assert(SetWindowTextW(frame,title));
    assert(TreeView_SelectItem(h,section));
    late(h,6);
    auto path=std::wstring(L"G")+L'\0'+L"Ветка"+L'\0'+L"Строка \U0001f600";
    auto check=[&]{return query(h,catalog::candidatePathTag,path);};
    auto picked=[&]{return query(h,catalog::verifyPathTag,path);};
    assert(!!GetPropW(h,catalog::candidatePathProperty)==(enabled && !editable));
    if(!enabled || editable) {
        assert(!check());
        assert(query(h,catalog::navigationTag,path)==needle);
        assert(TreeView_GetSelection(h)==section);
        assert(DestroyWindow(frame));
        return 1;
    }
    assert(check()==needle && !picked() && TreeView_GetSelection(h)==section);
    assert(check()==needle);
    for(const auto& invalid : {std::wstring(),path+L'\0',L'\0'+path,path+L"X",
                                std::wstring(2049,L'F'),path.substr(2)}) {
        assert(!query(h,catalog::candidatePathTag,invalid));
    }
    wchar_t invalid[]=L"Wrong";
    for(DWORD bytes:{0ul,1ul,2ul,3ul,4ul,7ul,8ul,4098ul}) {
        COPYDATASTRUCT data{catalog::candidatePathTag,bytes,invalid};
        assert(!SendMessageW(h,WM_COPYDATA,0,LPARAM(&data)));
    }
    assert(TreeView_SelectItem(h,needle) && picked()==needle);
    rename(h,spare,L"Строка \U0001f600");
    assert(!check() && !picked());
    rename(h,spare,L"Запасная");
    assert(check()==needle && picked()==needle);
    assert(TreeView_SortChildren(h,parent,FALSE));
    assert(TreeView_GetSelection(h)==needle && picked()==needle);
    auto duplicate=put(h,section,L" Ветка ");
    assert(!check() && !picked());
    assert(TreeView_DeleteItem(h,duplicate));
    assert(check()==needle && picked()==needle);
    rename(h,section,L"H");
    assert(!check() && !picked());
    rename(h,section,L"G");
    assert(check()==needle && picked()==needle);
    if(mutation) {
        assert(SetWindowSubclass(h,interrupt,mutation,DWORD_PTR(needle)));
        assert(!check());
        if(mutation==81 || mutation==82) assert(!check() && !picked());
        if(mutation==83) assert(!IsWindow(h));
        if(mutation==84) assert(check()==needle && picked()==needle);
    } else {
        TVITEMW change{};
        change.mask=TVIF_TEXT;
        change.hItem=spare;
        change.pszText=LPSTR_TEXTCALLBACKW;
        assert(TreeView_SetItem(h,&change));
        assert(!GetPropW(h,catalog::candidatePathProperty));
        assert(!GetPropW(h,catalog::verifyPathProperty));
        assert(!check() && !picked());
    }
    assert(DestroyWindow(frame));
    assert(!catalog::lastTree && !catalog::live.contains(h));
    return 1;
}
}
#ifndef V11_PATH_HELPERS
int wmain(int argc,wchar_t**argv) {
    if(argc!=2) return 2;
    wchar_t current[256]{};
    DWORD used=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,current,sizeof(current),&used) ||
       wcsncmp(current,lab::prefix,wcslen(lab::prefix)) || wcscmp(current,argv[1])) return 3;
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_TREEVIEW_CLASSES};
    assert(InitCommonControlsEx(&init));
    auto hook=SetWindowsHookExW(WH_CBT,lab::creation,nullptr,GetCurrentThreadId());
    assert(hook);
    printf("%lu,%lu,proof\n",GetCurrentProcessId(),GetCurrentThreadId());
    unsigned tests=0;
    for(int id:{18,28}) for(bool late:{false,true}) {
        assert(SetEnvironmentVariableW(L"SC2_V11_NATIVE_PATH",L"0"));
        tests+=proof::run(id,late,false,0,false);
        assert(SetEnvironmentVariableW(L"SC2_V11_NATIVE_PATH",L"1"));
        tests+=proof::run(id,late,true,0,true);
        for(int variant:{0,81,82,83,84})
            tests+=proof::run(id,late,false,variant,true);
    }
    assert(UnhookWindowsHookEx(hook));
    printf("cases,%u\n",tests);
    return 0;
}

#endif
