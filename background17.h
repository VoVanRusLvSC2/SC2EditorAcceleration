#pragma once
#include "scheduler17.h"
namespace accel17 {
inline bool option(const wchar_t* name){
    wchar_t s[2]{};
    return GetEnvironmentVariableW(name,s,2)==1 && s[0]==L'1';
}
inline unsigned workers(){
    wchar_t s[3]{};
    if(GetEnvironmentVariableW(L"SC2_V17_WORKERS",s,3)==1 &&
        (s[0]=='1'||s[0]=='2'||s[0]=='4'||s[0]=='8'))return unsigned(s[0]-L'0');
    return 2;
}
// The catalog DLL is pinned for the Editor lifetime. Never join worker
// threads under loader lock during process detach. Standalone pools use RAII.
inline Pool* runtime() noexcept {
    static Pool* instance=[]() -> Pool* {
        try{return new Pool(workers(),6);}catch(...){return nullptr;}
    }();
    return instance;
}
inline void samplePressure(Pool& pool){
    static thread_local uint64_t prior=0,idle=0;
    FILETIME i{},k{},u{};
    if(!GetSystemTimes(&i,&k,&u))return;
    auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    auto total=ticks(k)+ticks(u);
    if(total<=prior || total-prior<1000000)return;
    if(prior)pool.pressure((ticks(i)-idle)*5<total-prior);
    prior=total;idle=ticks(i);
}
}
