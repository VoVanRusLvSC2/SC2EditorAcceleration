#pragma once
#include "background17.h"

namespace opening020 {
// Estimate headroom for *additional* independent tasks. Existing foreground
// jobs keep their configured pool. Never manufacture work to hit a percentage.
struct Burst {
    static constexpr unsigned target=60;
    static unsigned width(unsigned busy,unsigned logical,unsigned limit)noexcept{
        if(busy>=target || !logical || !limit)return 0;
        return (std::min)(limit,((target-busy)*logical+99)/100);
    }
    static bool enabled()noexcept{
        static const bool boost=accel17::option(L"SC2_V20_BURST");
        return boost;
    }
    struct Load {
        uint64_t all=0,idle=0;
        unsigned pct=100;
        DWORD at=0;
        bool measured=false;
    };
    static Load& sample()noexcept{
        static thread_local Load prior;
        const auto now=GetTickCount();
        if(prior.all && now-prior.at<100)return prior;
        FILETIME i{},k{},u{};
        if(!GetSystemTimes(&i,&k,&u)){prior={};return prior;}
        const auto number=[](FILETIME f){return (uint64_t(f.dwHighDateTime)<<32)|f.dwLowDateTime;};
        const auto all=number(k)+number(u),idle=number(i);
        unsigned busy=100;
        const bool measured=prior.all && all>prior.all && idle>=prior.idle && idle-prior.idle<=all-prior.all;
        if(measured)
            busy=100u-unsigned((idle-prior.idle)*100/(all-prior.all));
        prior={all,idle,busy,now,measured};
        return prior;
    }
    static void begin()noexcept{if(enabled())sample();}
    static unsigned slots(accel17::Pool* pool)noexcept{
        if(!enabled() || !pool)return 0;
        const auto stats=pool->metrics();
        auto free=stats.lanes-(std::min)(stats.running,stats.lanes);
        return width(sample().pct,GetActiveProcessorCount(ALL_PROCESSOR_GROUPS),free);
    }
};
}
