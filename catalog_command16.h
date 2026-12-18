#pragma once
// Only the launching thread of the verified Editor. No process-wide or
// persistent priority changes. A nested command shares its outer scope.
namespace command16 {
static bool enabled(){
    return catalog::feature(L"SC2_V16_COMMANDS") && catalog::feature(L"SC2_V11_PRIORITY") &&
        catalog::feature(L"SC2_ACCEL_BOOST_OPEN") && catalog::feature(L"SC2_ACCEL_CATALOG");
}
struct Scope {
    bool changed=false;
    Scope(){
        if(GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_NORMAL)
            changed=SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL)!=FALSE;
    }
    Scope(const Scope&)=delete;
    ~Scope(){
        if(changed && GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_ABOVE_NORMAL)
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_NORMAL);
    }
};
static bool title(HMENU menu,int pos,const wchar_t* en,const wchar_t* ru,
                  const wchar_t* secondEn=nullptr,const wchar_t* secondRu=nullptr){
    wchar_t text[128]{};
    if(!GetMenuStringW(menu,UINT(pos),text,128,MF_BYPOSITION))return false;
    auto out=text;
    for(auto at=text;*at && *at!=L'\t';++at)if(*at!=L'&')*out++=*at;
    *out=0;
    return !_wcsicmp(text,en) || !_wcsicmp(text,ru) ||
           (secondEn && secondRu && (!_wcsicmp(text,secondEn) || !_wcsicmp(text,secondRu)));
}
static HMENU modules(HWND h){
    auto bar=GetMenu(h);
    if(!bar)return nullptr;
    auto count=GetMenuItemCount(bar);
    for(int i=0;i<count;++i)
#ifdef SC2_V18
        if(title(bar,i,L"Modules",L"Модули",L"Module",L"Модуль"))
#else
        if(title(bar,i,L"Modules",L"Модули") || title(bar,i,L"Module",L"Модуль"))
#endif
            return GetSubMenu(bar,i);
    return nullptr;
}
static bool relevant(HWND h,UINT id){
    auto menu=modules(h);
    if(!menu || !id || id==0xffff)return false;
    auto count=GetMenuItemCount(menu);
    for(int i=0;i<count;++i)
        if(GetMenuItemID(menu,i)==id)return true;
    if(!GetDlgItem(h,1025) || !GetDlgItem(h,2025) || !GetDlgItem(h,2026) ||
       !GetDlgItem(h,2020))return false;
    auto bar=GetMenu(h);
    for(int i=0;i<GetMenuItemCount(bar);++i){
        auto sub=GetSubMenu(bar,i);
        if(!sub)continue;
        if(title(bar,i,L"Data",L"Данные")){
            for(int j=0;j<GetMenuItemCount(sub);++j){
                auto categories=GetSubMenu(sub,j);
                if(categories && GetMenuState(categories,id,MF_BYCOMMAND)!=UINT(-1))return true;
            }
        }else if(title(bar,i,L"View",L"Вид")){
            for(int j=0;j<GetMenuItemCount(sub);++j)
                if(GetMenuItemID(sub,j)==id &&
                   (title(sub,j,L"Table View",L"Таблица") || title(sub,j,L"XML View",L"XML") ||
                    title(sub,j,L"Detail View",L"Подробно")))return true;
        }
    }
    return false;
}
static LRESULT CALLBACK route(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR){
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,route,key);
    if(m==WM_COMMAND && !lp && HIWORD(wp)<=1 && relevant(h,LOWORD(wp)) && enabled()){
        auto before=GetTickCount();
        LRESULT r;
        bool changed;
        {
            Scope priority;
            changed=priority.changed;
            r=DefSubclassProc(h,m,wp,lp);
        }
        catalog::sessionMark(changed?"command16":"command16-nochange",LOWORD(wp),GetTickCount()-before);
        return r;
    }
    return DefSubclassProc(h,m,wp,lp);
}
static void attach(HWND frame){
    DWORD_PTR context=0;
    if(!frame || GetWindowThreadProcessId(frame,nullptr)!=GetCurrentThreadId() ||
       GetWindowSubclass(frame,route,160,&context) ||
#ifdef SC2_V18
       !enabled() || !modules(frame))return;
#else
       !modules(frame) || !enabled())return;
#endif
    if(SetWindowSubclass(frame,route,160,1))catalog::sessionMark("command16-ready",1);
}
}
