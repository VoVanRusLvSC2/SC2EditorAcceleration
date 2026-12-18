#pragma once
// Only a recognized File/Open dialog created on the editor's GUI thread.
// Observe both phases without changing priority or editor behavior.
namespace map17 {
static bool dialog(HWND h){
    if(!h || GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() ||
       GetAncestor(h,GA_ROOT)!=h)return false;
    wchar_t title[96]{};
    if(!GetWindowTextW(h,title,96) || (wcscmp(title,L"Open Document") &&
        wcscmp(title,L"Открыть документ")))return false;
    return first16::is(h,11,L"Button") && first16::is(h,15,L"Button") &&
           first16::is(h,19,WC_LISTVIEWW);
}
static LRESULT CALLBACK route(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR attached){
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,route,key);
    if(m!=WM_COMMAND || LOWORD(wp)!=11 || HIWORD(wp)!=BN_CLICKED ||
       !lp || HWND(lp)!=GetDlgItem(h,11) || !dialog(h) ||
       ListView_GetSelectedCount(GetDlgItem(h,19))!=1)
        return DefSubclassProc(h,m,wp,lp);
    auto start=GetTickCount64();
    auto result=DefSubclassProc(h,m,wp,lp);
    auto duration=GetTickCount64()-start;
    catalog::sessionMark("map17-dialog-ms",19,size_t(start-attached));
    catalog::sessionMark("map17-confirm",0,size_t(duration));
    return result;
}
static void attach(HWND h){
    DWORD_PTR context{};
    if(!h || !accel17::option(L"SC2_V17_MAP_OPEN") ||
       GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() || GetAncestor(h,GA_ROOT)!=h ||
       GetWindowSubclass(h,route,1719,&context))return;
    // At creation one of the children may not yet be accessible. Revalidate
    // all controls and the caption on the actual confirmation message.
    wchar_t title[96]{};
    if(GetWindowTextW(h,title,96) && (!wcscmp(title,L"Open Document") ||
       !wcscmp(title,L"Открыть документ")) && SetWindowSubclass(h,route,1719,GetTickCount64()))
        catalog::sessionMark("map17-dialog",19);
}
}
