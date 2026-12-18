// Default: UI samples. Optional --editor: also include sampled threads
// with StackWalk attribution to this exact PID. Keep only in-image RVAs.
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
#include <map>
#include <cwchar>
using Q=uint64_t;
struct Sample {Q ip=0; std::vector<unsigned> frames;};
static std::map<std::pair<Q,unsigned>,Sample> samples;
static bool editor=false;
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
    if(hdr.ProviderId.Data1==0xce1dbfb4 && op==46 && n>=12){
        unsigned thread=read<unsigned>(p,8);
        if(thread==tid || editor){
            // A SampledProfile event has a TID but no trustworthy PID.
            // Keep a presence marker only for other threads until attribution.
            samples[{Q(hdr.TimeStamp.QuadPart),thread}].ip=thread==tid?read<Q>(p,0):1;
        }
    }
    if(hdr.ProviderId.Data1==0xdef2fe46 && op==32 && n>=24 &&
       read<unsigned>(p,8)==pid && (editor || read<unsigned>(p,12)==tid)){
        auto t=read<Q>(p,0);
        auto& stack=samples[{t,read<unsigned>(p,12)}].frames;
        for(unsigned j=16;j+8<=n;j+=8){
            Q off=read<Q>(p,j)-base;
            if(off<0x3500000)stack.push_back(static_cast<unsigned>(off));
        }
    }
}
int wmain(int argc,wchar_t** argv){
    editor=argc==6 && !std::wcscmp(argv[5],L"--editor");
    if(argc!=5 && !editor)return 2;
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
        auto [time,thread]=item.first;
        if(!s.ip || (thread!=tid && s.frames.empty()))continue;
        if(editor)printf("%u,",thread);
        if(!s.frames.empty())++good;
        printf("%llu,%x",static_cast<unsigned long long>(time),
               s.ip-base<0x3500000?static_cast<unsigned>(s.ip-base):0u);
        for(auto frame:s.frames)printf(",%x",frame);
        puts("");
    }
    return good?0:5;
}
