#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>

// All captured state belongs to this synchronous call. The submitting thread
// also takes a stripe. Workers that have not started once every stripe has
// been claimed can be cancelled, and running callbacks always finish here.
namespace row_search {
enum class TeamPolicy { OpenMP, System, One, Adaptive };

inline TeamPolicy teamPolicy() noexcept {
    static const TeamPolicy policy=[] {
        wchar_t value[32]{};
        const auto n=GetEnvironmentVariableW(L"SC2_ACCEL_SEARCH_TEAM",value,32);
        if(n && n<32) {
            if(wcscmp(value,L"adaptive")==0) return TeamPolicy::Adaptive;
            if(wcscmp(value,L"omp")==0) return TeamPolicy::OpenMP;
            if(wcscmp(value,L"system")==0) return TeamPolicy::System;
            if(wcscmp(value,L"one")==0) return TeamPolicy::One;
        }
        return TeamPolicy::Adaptive;
    }();
    return policy;
}

template<class Fn>
struct Work {
    const Fn& run;
    int count;
    std::atomic<int> next{0};

    void drain() noexcept {
        for(;;) {
            int stripe=next.fetch_add(1,std::memory_order_relaxed);
            if(stripe>=count) break;
            run(stripe);
        }
    }
    static void CALLBACK invoke(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) noexcept {
        static_cast<Work*>(context)->drain();
    }
};

template<class Fn>
inline void partition(int team,const Fn& fn) noexcept {
    if(team==1) {fn(0);return;}
    const auto policy=teamPolicy();
    if(policy==TeamPolicy::System || policy==TeamPolicy::Adaptive) {
        Work<Fn> job{fn,team};
        if(auto work=CreateThreadpoolWork(Work<Fn>::invoke,&job,nullptr)) {
            for(int i=1;i<team;++i) SubmitThreadpoolWork(work);
            job.drain();
            WaitForThreadpoolWorkCallbacks(work,TRUE);
            CloseThreadpoolWork(work);
        } else job.drain();
        return;
    }
    if(policy==TeamPolicy::One) {
        for(int i=0;i<team;++i) fn(i);
        return;
    }
    #pragma omp parallel for num_threads(team) schedule(static)
    for(int i=0;i<team;++i) fn(i);
}

inline int boundary(int length,int part,int team) noexcept {
    return int(int64_t(length)*part/team);
}
}
