#pragma once
// Compile-time counters confined to calls originating in the catalog code of the lab.
// No library import rewriting. No text, addresses, environment names, or keys are saved.
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <future>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <thread>
#include <cassert>
namespace census {
enum Number {
    Class,Ancestor,Title,Parent,Control,Feature,Read,Write,Remove,Style,SetStyle,
    Subclass,FindSubclass,RemoveSubclass,Native,Send,Count,GetText,Next,Visible,Unicode,Width,Retry,Probe,
    Delivery,Created,Depth,External,Size
};
using Value=unsigned long long;
struct Counters {Value n[Size]{};unsigned depth{};};
static thread_local Counters counters;
static void hit(Number number){++counters.n[number];}
struct Level {
    Level(){counters.n[Depth]=(std::max)(counters.n[Depth],Value(++counters.depth));}
    ~Level(){--counters.depth;}
};
static LRESULT WINAPI send(HWND h,UINT code,WPARAM wp,LPARAM lp) {
    hit(Send);
    switch(code){
        case TVM_GETCOUNT: hit(Count);break;
        case TVM_GETITEMW: hit(GetText);break;
        case TVM_GETNEXTITEM: hit(Next);break;
        case LVM_GETSTRINGWIDTHW: hit(Width);break;
        default: break;
    }
    return ::SendMessageW(h,code,wp,lp);
}
static BOOL WINAPI prop(HWND h,LPCWSTR name,HANDLE value) {
    hit(Write);
    if(!IS_INTRESOURCE(name)) {
        if(!wcscmp(name,L"SC2AccelRetry")) hit(Retry);
        if(!wcscmp(name,L"SC2AccelProbeV5")) hit(Probe);
    }
    return ::SetPropW(h,name,value);
}
}
#define LAB_API(name,number) (census::hit(census::number),::name)
#define GetClassNameW(...) LAB_API(GetClassNameW,Class)(__VA_ARGS__)
#define GetAncestor(...) LAB_API(GetAncestor,Ancestor)(__VA_ARGS__)
#define GetWindowTextW(...) LAB_API(GetWindowTextW,Title)(__VA_ARGS__)
#define GetParent(...) LAB_API(GetParent,Parent)(__VA_ARGS__)
#define GetDlgCtrlID(...) LAB_API(GetDlgCtrlID,Control)(__VA_ARGS__)
#define GetEnvironmentVariableW(...) LAB_API(GetEnvironmentVariableW,Feature)(__VA_ARGS__)
#define GetPropW(...) LAB_API(GetPropW,Read)(__VA_ARGS__)
#define SetPropW census::prop
#define RemovePropW(...) LAB_API(RemovePropW,Remove)(__VA_ARGS__)
#define GetWindowLongW(...) LAB_API(GetWindowLongW,Style)(__VA_ARGS__)
#define SetWindowLongW(...) LAB_API(SetWindowLongW,SetStyle)(__VA_ARGS__)
#define SetWindowSubclass(...) LAB_API(SetWindowSubclass,Subclass)(__VA_ARGS__)
#define GetWindowSubclass(...) LAB_API(GetWindowSubclass,FindSubclass)(__VA_ARGS__)
#define RemoveWindowSubclass(...) LAB_API(RemoveWindowSubclass,RemoveSubclass)(__VA_ARGS__)
#define DefSubclassProc(...) LAB_API(DefSubclassProc,Native)(__VA_ARGS__)
#define SendMessageW census::send
#define IsWindowVisible(...) LAB_API(IsWindowVisible,Visible)(__VA_ARGS__)
#define IsWindowUnicode(...) LAB_API(IsWindowUnicode,Unicode)(__VA_ARGS__)
#include <catalog_controls.h>
#undef LAB_API
#undef GetClassNameW
#undef GetAncestor
#undef GetWindowTextW
#undef GetParent
#undef GetDlgCtrlID
#undef GetEnvironmentVariableW
#undef GetPropW
#undef SetPropW
#undef RemovePropW
#undef GetWindowLongW
#undef SetWindowLongW
#undef SetWindowSubclass
#undef GetWindowSubclass
#undef RemoveWindowSubclass
#undef DefSubclassProc
#undef SendMessageW
#undef IsWindowVisible
#undef IsWindowUnicode
