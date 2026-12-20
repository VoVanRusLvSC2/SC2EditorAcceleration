#pragma once
#include <windows.h>
#include <commctrl.h>
#include <memory>
#include <new>

// Lifetime belongs to the window. DefSubclassProc may synchronously destroy
// it, start another fill or mutate a row before the outer call returns.
namespace opening020 {
template<class Policy, UINT_PTR Key> struct Binding {
    Policy policy;
    bool closed=false;
    unsigned depth=0;
    static LRESULT CALLBACK receive(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR ref) noexcept {
        auto& self=*reinterpret_cast<Binding*>(ref);
        ++self.depth;
        bool sent=false;
        LRESULT reply=0;
        auto native=[&]()->LRESULT{
            if(!sent){
                sent=true;
                reply=DefSubclassProc(h,msg,wp,lp);
            }
            return reply;
        };
        try{
            if(msg==WM_NCDESTROY){
                RemoveWindowSubclass(h,receive,key);
                self.closed=true;
                self.policy.close();
                native();
            }else if(self.closed || self.policy.disabled)native();
            else reply=self.policy.message(h,msg,wp,lp,self.depth!=1,native);
        }catch(...){
            self.policy.disabled=true;
            self.policy.cancel();
            catalog::sessionMark("opening20-fallback",int(Key));
            if(!sent && !self.closed)native();
        }
        if(!--self.depth && self.closed)delete &self;
        return reply;
    }
    static bool attached(HWND h)noexcept{
        DWORD_PTR ref=0;
        return GetWindowSubclass(h,receive,Key,&ref)!=FALSE;
    }
    static bool install(HWND h)noexcept{
        if(attached(h))return true;
        try{
            auto self=std::make_unique<Binding>();
            if(!SetWindowSubclass(h,receive,Key,reinterpret_cast<DWORD_PTR>(self.get())))return false;
            self.release();
            return true;
        }catch(...){return false;}
    }
};
}
