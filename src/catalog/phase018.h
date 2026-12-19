#pragma once
#include "background17.h"
#include <powrprof.h>
#pragma comment(lib,"PowrProf.lib")
namespace opening018 {
struct Frequency {
    ULONG mhz=0,limit=0,nominal=0;
    void read(){
        struct Info {ULONG number,maxMhz,currentMhz,limitMhz,maxIdle,idle;};
        Info info[64]{};
        auto n=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        auto current=GetCurrentProcessorNumber();
        if(n>64 || current>=n)return;
        if(CallNtPowerInformation(ProcessorInformation,nullptr,0,info,ULONG(sizeof(Info)*n))!=0)return;
        mhz=info[current].currentMhz;
        limit=info[current].limitMhz;
        nominal=info[current].maxMhz;
    }
};
// Window build intervals only. This is diagnostic accounting and never
// replaces the external stopwatch through selection and panel readiness.
struct Phase {
    struct Sample {
        Frequency freq;
        uint64_t wall=0,total=0,idle=0,process=0,ui=0;
        accel17::Pool::Metrics pool{};
        bool read(accel17::Pool* lanes){
            FILETIME i{},k{},u{},a{},b{};
            auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
            freq.read();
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
        phase=0;
        if(!accel17::option(L"SC2_V18_METRICS"))return;
        // A pre-existing pool has lifetime counters. Capture its baseline
        // even if this particular control hasn't requested a worker yet.
        start={};
        pool=p?p:accel17::available();
        if(start.read(pool))phase=id;
    }
    template<class Mark> void end(Mark mark){
        if(!phase)return;
        int id=int(phase);
        phase=0;
        Sample now;
        // A cold pool can be published between begin and the first paint.
        if(!pool)pool=accel17::available();
        if(!now.read(pool) || now.total<=start.total)return;
        auto delta=now.total-start.total,own=now.process-start.process;
        auto ui=now.ui-start.ui,workers=now.pool.cpu-start.pool.cpu;
        auto other=own-(std::min)(own,ui+workers);
        auto external=delta-(std::min)(delta,own+now.idle-start.idle);
        mark("phase18-wall-ms",id,now.wall-start.wall);
        mark("phase18-start-mhz",id,start.freq.mhz);
        mark("phase18-end-mhz",id,now.freq.mhz);
        mark("phase18-limit-mhz",id,now.freq.limit);
        mark("phase18-cycles",id,now.pool.cycles-start.pool.cycles);
        mark("phase18-jobs",id,now.pool.completed-start.pool.completed);
        // Categories have different row counts. Don't treat Models after
        // Units as a regression of the same operation.
        if(pool && id>0 && id<=3){
            static thread_local uint64_t prior[4]{};
            auto duration=now.wall-start.wall;
            auto& prev=prior[id];
            bool slower=prev && duration>prev+prev/5;
            prev=duration;
            bool capped=now.freq.limit && now.freq.limit<now.freq.nominal;
            pool->adapt(unsigned(100*external/delta),0,capped,slower);
        }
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
