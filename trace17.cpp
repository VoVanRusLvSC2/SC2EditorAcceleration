// Read only sampled instruction addresses and matching stacks for one UI thread.
// Nothing from unrelated processes is exported. x64 Windows kernel logger only.
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <algorithm>
using Q=uint64_t;
struct Sample {Q ip=0; std::vector<unsigned> frames;};
static std::unordered_map<Q,Sample> samples;
static unsigned tid,pid;
static Q base;
template<class T> static T read(const void* ptr,size_t pos){
    T value;std::memcpy(&value,static_cast<const char*>(ptr)+pos,sizeof value);return value;
}
static void WINAPI receive(EVENT_RECORD* e){
    const auto& hdr=e->EventHeader;
    const auto op=hdr.EventDescriptor.Opcode;
    const auto n=e->UserDataLength;
    const auto p=e->UserData;
    if(hdr.ProviderId.Data1==0xce1dbfb4 && op==46 && n>=12 && read<unsigned>(p,8)==tid){
        samples[hdr.TimeStamp.QuadPart].ip=read<Q>(p,0);
    }
    if(hdr.ProviderId.Data1==0xdef2fe46 && op==32 && n>=24 &&
       read<unsigned>(p,8)==pid && read<unsigned>(p,12)==tid){
        auto t=read<Q>(p,0);
        auto& stack=samples[t].frames;
        for(unsigned j=16;j+8<=n;j+=8){
            Q off=read<Q>(p,j)-base;
            if(off<0x3500000)stack.push_back(static_cast<unsigned>(off));
        }
    }
}
int wmain(int argc,wchar_t** argv){
    if(argc!=5)return 2;
    pid=wcstoul(argv[2],nullptr,10);tid=wcstoul(argv[3],nullptr,10);base=wcstoull(argv[4],nullptr,0);
    if(!pid||!tid||!base)return 2;
    EVENT_TRACE_LOGFILEW log{};
    log.LogFileName=argv[1];
    log.ProcessTraceMode=PROCESS_TRACE_MODE_EVENT_RECORD|PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback=receive;
    auto handle=OpenTraceW(&log);
    if(handle==INVALID_PROCESSTRACE_HANDLE)return 3;
    auto status=ProcessTrace(&handle,1,nullptr,nullptr);
    CloseTrace(handle);
    if(status!=ERROR_SUCCESS || log.EventsLost)return 4;
    unsigned good=0;
    for(const auto& item:samples){
        auto& s=item.second;
        if(!s.ip)continue;
        if(!s.frames.empty())++good;
        printf("%llu,%x",static_cast<unsigned long long>(item.first),
               s.ip-base<0x3500000?static_cast<unsigned>(s.ip-base):0u);
        for(auto frame:s.frames)printf(",%x",frame);
        puts("");
    }
    return good?0:5;
}
