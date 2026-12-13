// Optional lab-only monitor. Never build this into either editor library.
// Consume CSwitch in real time. Keep only the selected self-created test GUI thread.
// No stacks, filenames, global logger changes, file output, or foreign thread IDs.
#define NOMINMAX
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <objbase.h>
#include <cstring>
#include <cwchar>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")

namespace lab {
constexpr GUID threadProvider={0x3d6fa8d1,0xfe05,0x11d0,{0x9d,0xda,0,0xc0,0x4f,0xd7,0xba,0x7c}};
struct Properties {
    EVENT_TRACE_PROPERTIES p;
    wchar_t room[128];
};
struct Switch { LONGLONG qpc; DWORD incoming,state,reason,version; };
struct Stream {
    Properties props{};
    wchar_t name[96]{};
    DWORD target{},lost{},unrecognized{},count{};
    TRACEHANDLE session{},reader{INVALID_PROCESSTRACE_HANDLE};
    HANDLE worker{};
    ULONG result{};
    Switch* rows{};
    DWORD capacity{};
    EVENT_TRACE_LOGFILEW log{};
};
static Stream stream;

static void WINAPI consume(PEVENT_RECORD ev) {
    auto& head=ev->EventHeader;
    if(head.EventDescriptor.Opcode!=36 || !IsEqualGUID(head.ProviderId,threadProvider)) return;
    if(ev->UserDataLength<16 || !ev->UserData) {
        ++stream.unrecognized;
        return;
    }
    const auto* raw=static_cast<const unsigned char*>(ev->UserData);
    DWORD next{},previous{};
    memcpy(&next,raw,sizeof(next));
    memcpy(&previous,raw+4,sizeof(previous));
    if(next!=stream.target && previous!=stream.target) return;
    if(next==previous) return;
    if(stream.count>=stream.capacity) { ++stream.lost; return; }
    const bool incoming=next==stream.target;
    // Do not store the outgoing thread's fields when our thread is switching in.
    bool v2=head.EventDescriptor.Version>=2;
    stream.rows[stream.count++]={head.TimeStamp.QuadPart,DWORD(incoming),
        v2 && !incoming?DWORD(raw[14]):255u,v2 && !incoming?DWORD(raw[12]):255u,
        DWORD(head.EventDescriptor.Version)};
}
static DWORD WINAPI drain(LPVOID) {
    stream.result=ProcessTrace(&stream.reader,1,nullptr,nullptr);
    return 0;
}
static ULONG stop() {
    auto& s=stream;
    if(!s.session) return ERROR_INVALID_STATE;
    auto status=ControlTraceW(s.session,nullptr,&s.props.p,EVENT_TRACE_CONTROL_STOP);
    if(status!=ERROR_SUCCESS && status!=ERROR_MORE_DATA && status!=ERROR_WMI_INSTANCE_NOT_FOUND)
        return status;
    s.session=0;
    if(s.worker) {
        WaitForSingleObject(s.worker,INFINITE);
        CloseHandle(s.worker);
        s.worker=nullptr;
    }
    if(s.reader!=INVALID_PROCESSTRACE_HANDLE) {
        CloseTrace(s.reader);
        s.reader=INVALID_PROCESSTRACE_HANDLE;
    }
    return 0;
}
// Accept only a live direct child created for one of our two verified control hosts.
static bool verified(HANDLE process,HANDLE thread) {
    if(!process || !thread || !GetThreadId(thread) || !GetProcessId(process) ||
       GetProcessIdOfThread(thread)!=GetProcessId(process) ||
       WaitForSingleObject(thread,0)!=WAIT_TIMEOUT) return false;
    wchar_t path[32768]{};
    DWORD length=32768;
    if(!QueryFullProcessImageNameW(process,0,path,&length)) return false;
    const auto file=wcsrchr(path,L'\\');
    if(!file || (_wcsicmp(file,L"\\slices10.exe") && _wcsicmp(file,L"\\slices11.exe"))) return false;
    HMODULE module=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&verified),&module)) return false;
    wchar_t parent[32768]{};
    DWORD n=GetModuleFileNameW(module,parent,32768);
    if(!n || n>=32768) return false;
    auto end=wcsrchr(parent,L'\\');
    return end && file-path==end-parent && !_wcsnicmp(parent,path,end-parent);
}
}
extern "C" __declspec(dllexport) ULONG WINAPI BeginLabSlices(HANDLE process,HANDLE thread,
                                                           lab::Switch* rows,DWORD capacity) {
    using namespace lab;
    if(stream.session || !rows || !capacity || !verified(process,thread)) return ERROR_INVALID_PARAMETER;
    auto& s=stream;
    s=Stream{};
    s.target=GetThreadId(thread);
    s.rows=rows;
    s.capacity=capacity;
    auto& p=s.props.p;
    p.Wnode.BufferSize=sizeof(s.props);
    p.Wnode.Flags=WNODE_FLAG_TRACED_GUID;
    p.Wnode.ClientContext=1;
    if(FAILED(CoCreateGuid(&p.Wnode.Guid))) return ERROR_NOT_SUPPORTED;
    wcscpy_s(s.name,L"SC2V11-Lab-Slices-");
    if(!StringFromGUID2(p.Wnode.Guid,s.name+wcslen(s.name),64)) return ERROR_NOT_SUPPORTED;
    p.EnableFlags=EVENT_TRACE_FLAG_CSWITCH;
    p.LogFileMode=EVENT_TRACE_SYSTEM_LOGGER_MODE|EVENT_TRACE_REAL_TIME_MODE;
    p.LoggerNameOffset=offsetof(Properties,room);
    p.BufferSize=64;
    p.FlushTimer=1;
    TRACEHANDLE session=0;
    auto result=StartTraceW(&session,s.name,&p);
    if(result) return result;
    s.session=session;
    s.log.LoggerName=s.name;
    s.log.ProcessTraceMode=PROCESS_TRACE_MODE_REAL_TIME|PROCESS_TRACE_MODE_RAW_TIMESTAMP|
                           PROCESS_TRACE_MODE_EVENT_RECORD;
    s.log.EventRecordCallback=consume;
    s.reader=OpenTraceW(&s.log);
    if(s.reader!=INVALID_PROCESSTRACE_HANDLE) {
        s.worker=CreateThread(nullptr,0,drain,nullptr,0,nullptr);
        if(s.worker) return ERROR_SUCCESS;
    }
    result=GetLastError();
    stop();
    return result?result:ERROR_INVALID_HANDLE;
}
extern "C" __declspec(dllexport) ULONG WINAPI EndLabSlices(DWORD* counts) {
    using namespace lab;
    auto result=stop();
    if(result) return result;
    counts[0]=stream.count;
    counts[1]=stream.lost;
    counts[2]=stream.unrecognized;
    counts[3]=stream.props.p.EventsLost;
    counts[4]=stream.props.p.RealTimeBuffersLost;
    counts[5]=stream.result;
    return 0;
}
