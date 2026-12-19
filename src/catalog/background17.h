#pragma once
#include "scheduler17.h"
namespace accel17 {
inline bool option(const wchar_t* name){
    wchar_t s[2]{};
    return GetEnvironmentVariableW(name,s,2)==1 && s[0]==L'1';
}
inline unsigned workers(){
    wchar_t s[3]{};
#ifdef SC2_V18
    if(GetEnvironmentVariableW(L"SC2_V17_WORKERS",s,3)==2 && s[0]=='1' && (s[1]=='2' || s[1]=='6')
       && option(L"SC2_V18_STABLE_HOST"))return 10u+unsigned(s[1]-L'0');
#endif
    if(GetEnvironmentVariableW(L"SC2_V17_WORKERS",s,3)==1 &&
        (s[0]=='1'||s[0]=='2'||s[0]=='4'||s[0]=='8'))return unsigned(s[0]-L'0');
    return 2;
}
// The catalog DLL is pinned for the Editor lifetime. Never join worker
// threads under loader lock during process detach. Standalone pools use RAII.
inline Pool* runtime() noexcept {
    static Pool* instance=[]() -> Pool* {
#ifdef SC2_V18
        constexpr size_t capacity=32;
#else
        constexpr size_t capacity=6;
#endif
        #ifdef SC2_V19
        const auto count=workers();
        try{return new Pool(count,capacity,count==8);}
#else
        try{return new Pool(workers(),capacity);}
#endif
        catch(...){return nullptr;}
    }();
    return instance;
}
#ifdef SC2_V18
// The production DLL is pinned before receiving a control. Only process
// settings are used here. No callback captures an HWND or a document.
inline std::atomic<Pool*> published{nullptr};
inline std::atomic<bool> requested{false};
inline void CALLBACK provision(PTP_CALLBACK_INSTANCE,void*) noexcept{
    published.store(runtime(),std::memory_order_release);
}
inline Pool* available()noexcept{return published.load(std::memory_order_acquire);}
inline Pool* requestRuntime()noexcept{
    if(auto p=available())return p;
    if(!requested.exchange(true) && !TrySubmitThreadpoolCallback(provision,nullptr,nullptr))
        requested.store(false);
    return nullptr;
}
#endif
inline void samplePressure(Pool& pool){
    static thread_local uint64_t prior=0,idle=0,process=0;
    FILETIME i{},k{},u{};
    if(!GetSystemTimes(&i,&k,&u))return;
    auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    auto total=ticks(k)+ticks(u);
    if(total<=prior || total-prior<1000000)return;
    FILETIME a{},b{},pk{},pu{};
    if(!GetProcessTimes(GetCurrentProcess(),&a,&b,&pk,&pu))return;
    auto used=ticks(pk)+ticks(pu);
    if(prior){
#ifdef SC2_V18
        auto delta=total-prior;
        auto ownIdle=ticks(i)-idle+used-process;
        pool.adapt(unsigned(100*(delta-(std::min)(delta,ownIdle))/delta),0,false,false);
#else
        pool.pressure((ticks(i)-idle)*5<total-prior);
        (void)process;
#endif
    }
    prior=total;idle=ticks(i);process=used;
}
}
