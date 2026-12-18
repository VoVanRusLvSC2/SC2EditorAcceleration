// Default: UI samples. Optional --editor: also include sampled threads
// with StackWalk attribution to this exact PID. --system retains the UI TID
// only, plus relative offsets in an explicit allowlist of Windows modules.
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
#include <string>

using Q=uint64_t;
struct Sample {Q ip=0; std::vector<unsigned> frames;std::vector<Q> native;};
static std::map<std::pair<Q,unsigned>,Sample> samples;
static bool editor=false,systemFrames=false;
template<class T> static T read(const void* ptr,size_t pos);
static unsigned tid,pid;
struct Image {Q start,size;unsigned timestamp,checksum;std::string name;};
static std::map<Q,Image> images;
// Only retain Microsoft images participating in the selected process.
// On-disk matching is performed separately before attributing an export.
static void imageRecord(const void* data,unsigned n){
    if(n<58 || (n&1) || read<unsigned>(data,16)!=pid)return;
    bool complete=false;
    std::wstring name;
    for(unsigned i=56;i+2<=n;i+=2){
        auto c=read<wchar_t>(data,i);
        if(!c){complete=true;break;}
        if(c==L'\\')name.clear();else name+=c;
    }
    if(!complete)return;
    for(auto allowed:{L"advapi32.dll",L"kernelbase.dll",L"kernel32.dll",L"user32.dll",
                      L"win32u.dll",L"ntdll.dll",L"gdi32.dll",L"comctl32.dll",L"gdi32full.dll"}){
        if(_wcsicmp(name.c_str(),allowed))continue;
        auto& m=images[read<Q>(data,0)];
        m.start=read<Q>(data,0);m.size=read<Q>(data,8);
        m.checksum=read<unsigned>(data,20);m.timestamp=read<unsigned>(data,24);
        m.name.clear();
        for(auto p=allowed;*p;++p)m.name+=char(*p);
        return;
    }
}
static Q base;
template<class T> static T read(const void* ptr,size_t pos){
    T value;std::memcpy(&value,static_cast<const char*>(ptr)+pos,sizeof value);return value;
}
static void WINAPI receive(EVENT_RECORD* e){
    const auto& hdr=e->EventHeader;
    const auto op=hdr.EventDescriptor.Opcode;
    const auto n=e->UserDataLength;
    const auto p=e->UserData;
    if(systemFrames && hdr.ProviderId.Data1==0x2cb15d1d && (op==10 || op==3 || op==4) &&
       hdr.EventDescriptor.Version>=2 && !(hdr.Flags&EVENT_HEADER_FLAG_32_BIT_HEADER))
        imageRecord(p,n);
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
        auto& sample=samples[{t,read<unsigned>(p,12)}];
        auto& stack=sample.frames;
        for(unsigned j=16;j+8<=n;j+=8){
            if(systemFrames)sample.native.push_back(read<Q>(p,j));
            Q off=read<Q>(p,j)-base;
            if(off<0x3500000)stack.push_back(static_cast<unsigned>(off));
        }
    }
}
int wmain(int argc,wchar_t** argv){
    editor=argc==6 && !std::wcscmp(argv[5],L"--editor");
    systemFrames=argc==6 && !std::wcscmp(argv[5],L"--system");
    if(argc!=5 && !editor && !systemFrames)return 2;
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
    if(systemFrames){
        if(images.empty())return 6;
        for(auto& image:images){
            auto& m=image.second;
            printf("image,%s,%llx,%x,%x\n",m.name.c_str(),m.size,m.timestamp,m.checksum);
        }
    }
    unsigned good=0;
    for(const auto& item:samples){
        auto& s=item.second;
        auto [time,thread]=item.first;
        if(!s.ip || (thread!=tid && s.frames.empty()))continue;
        if(systemFrames){
            if(s.frames.empty())continue;
            ++good;
            printf("stack,%llu",time);
            for(auto ip:s.native){
                if(ip-base<0x3500000){printf(",e:%x",unsigned(ip-base));continue;}
                auto it=images.upper_bound(ip);
                if(it!=images.begin()){
                    auto& m=(--it)->second;
                    if(ip-m.start<m.size){
                        printf(",%s:%x",m.name.c_str(),unsigned(ip-m.start));
                        continue;
                    }
                }
                // Do not collapse a gap into a false direct call.
                printf(",?");
            }
            puts("");
            continue;
        }
        if(editor)printf("%u,",thread);
        if(!s.frames.empty())++good;
        printf("%llu,%x",static_cast<unsigned long long>(time),
               s.ip-base<0x3500000?static_cast<unsigned>(s.ip-base):0u);
        for(auto frame:s.frames)printf(",%x",frame);
        puts("");
    }
    return good?0:5;
}
