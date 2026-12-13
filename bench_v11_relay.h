#pragma once
// Forwarding cost only. One tree created by the private fixture itself, not an editor window.
// No path, item, timer or input handling beyond the self-test below.
namespace relay {
static thread_local HWND own=nullptr;
static thread_local WNDPROC previous=nullptr;
static thread_local unsigned policy=0;
static thread_local unsigned visits=0;
static constexpr wchar_t name[]=L"SC2V11Volume.TestOnly";

static LRESULT CALLBACK chain(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR) {
    ++visits;
    if(message==WM_NCDESTROY) {
        assert(RemoveWindowSubclass(h,chain,key));
        own=nullptr;
    }
    return DefSubclassProc(h,message,wp,lp);
}

static LRESULT CALLBACK passthrough(HWND h,UINT message,WPARAM wp,LPARAM lp) {
    ++visits;
    assert(h==own);
    auto proc=policy==5?reinterpret_cast<WNDPROC>(GetPropW(h,name)):previous;
    assert(proc && proc==previous);
    if(message==WM_NCDESTROY) {
        assert(GetWindowLongPtrW(h,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(passthrough));
        assert(SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(proc))==
               reinterpret_cast<LONG_PTR>(passthrough));
        assert(RemovePropW(h,name)==reinterpret_cast<HANDLE>(proc));
        previous=nullptr;
        own=nullptr;
    }
    return CallWindowProcW(proc,h,message,wp,lp);
}

static void install(HWND h,unsigned style) {
    assert(h==host::target && GetParent(h)==host::root && IsWindowUnicode(h));
    assert(GetWindowThreadProcessId(h,nullptr)==GetCurrentThreadId());
    assert(!own && !previous);
    own=h;
    policy=style;
    if(style==3) {
        assert(SetWindowSubclass(h,chain,1,0));
    } else {
        const auto current=GetWindowLongPtrW(h,GWLP_WNDPROC);
        assert(current && !GetPropW(h,name));
        assert(SetPropW(h,name,reinterpret_cast<HANDLE>(current)));
        previous=reinterpret_cast<WNDPROC>(current);
        assert(SetWindowLongPtrW(h,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(passthrough))==current);
    }
}
}
