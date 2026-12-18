#pragma once
#include "background17.h"
namespace opening018 {
// Window build intervals only. This is diagnostic accounting and never
// replaces the external stopwatch through selection and panel readiness.
struct Phase {
    struct Sample {
        uint64_t wall=0,total=0,idle=0,process=0,ui=0;
        accel17::Pool::Metrics pool{};
        bool read(accel17::Pool* lanes){
            FILETIME i{},k{},u{},a{},b{};
            auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
            wall=GetTickCount64();
            if(!GetSystemTimes(&i,&k,&u))return false;
            total=ticks(k)+ticks(u);idle=ticks(i);
            if(!GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u))return false;
            process=ticks(k)+ticks(u);
            if(!GetThreadTimes(GetCurrentThread(),&a,&b,&k,&u))return false;
            ui=ticks(k)+ticks(u);
            if(lanes)pool=lanes->metrics();
            return true;
        }
    } start;
    accel17::Pool* pool=nullptr;
    unsigned phase=0;
    void begin(accel17::Pool* p,unsigned id){
        pool=p;
        if(accel17::option(L"SC2_V18_METRICS") && start.read(p))phase=id;
    }
    template<class Mark> void end(Mark mark){
        if(!phase)return;
        int id=int(phase);
        phase=0;
        Sample now;
        if(!now.read(pool) || now.total<=start.total)return;
        auto delta=now.total-start.total,own=now.process-start.process;
        auto ui=now.ui-start.ui,workers=now.pool.cpu-start.pool.cpu;
        auto other=own-(std::min)(own,ui+workers);
        auto external=delta-(std::min)(delta,own+now.idle-start.idle);
        mark("phase18-wall-ms",id,now.wall-start.wall);
        mark("phase18-ui-us",id,ui/10);
        mark("phase18-workers-us",id,workers/10);
        mark("phase18-other-us",id,other/10);
        mark("phase18-external-pct",id,100*external/delta);
        mark("phase18-queue-us",id,now.pool.waitUs-start.pool.waitUs);
        mark("phase18-active",id,now.pool.running);
        mark("phase18-high",id,now.pool.high);
    }
};
}
