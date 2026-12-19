#pragma once
#include "config.hpp"
#include <condition_variable>
#include <string_view>
#include <unordered_set>

namespace app {
struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h=nullptr):value(h){}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    explicit operator bool()const{return value && value!=INVALID_HANDLE_VALUE;}
    void reset(){if(*this)CloseHandle(value);value=nullptr;}
    ~Handle(){reset();}
};
struct Library{
    HMODULE h;
    explicit Library(const Path& path):h(LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32)){}
    Library(const Library&)=delete;
    ~Library(){if(h)FreeLibrary(h);}
    template<class T>T get(const char* name)const{
        auto proc=h?GetProcAddress(h,name):nullptr;
        if(!proc)throw std::runtime_error("Missing native library or export");
        T result;
        static_assert(sizeof(result)==sizeof(proc));
        memcpy(&result,&proc,sizeof(result));
        return result;
    }
};
inline constexpr char supported[]="c31f1ac714f237a0190179f5dbb49298c8e2dbcbda30008297a316b1b18394c4";
struct Hash {
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    ~Hash(){if(hash)BCryptDestroyHash(hash);if(alg)BCryptCloseAlgorithmProvider(alg,0);}
};
struct VerificationCost {
    double open=0,read=0,hash=0,total=0;
    uint64_t bytes=0;
};
inline std::string digest(HANDLE file,VerificationCost* cost=nullptr,
                          const std::atomic<bool>* cancelled=nullptr){
    Hash h;
    if(BCryptOpenAlgorithmProvider(&h.alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0 ||
       BCryptCreateHash(h.alg,&h.hash,nullptr,0,nullptr,0,0)<0)throw std::runtime_error("SHA-256 unavailable");
    std::unique_ptr<BYTE[]> buf(new BYTE[1024*1024]);
    for(;;){
        if(cancelled && cancelled->load())throw std::runtime_error("Cancelled file check");
        auto start=Clock::now();
        DWORD n=0;
        if(!ReadFile(file,buf.get(),1024*1024,&n,nullptr))throw std::runtime_error("Read error");
        if(cost){cost->read+=ms(start);cost->bytes+=n;}
        if(!n)break;
        start=Clock::now();
        if(BCryptHashData(h.hash,buf.get(),n,0)<0)throw std::runtime_error("Digest update failed");
        if(cost)cost->hash+=ms(start);
    }
    BYTE raw[32];
    if(BCryptFinishHash(h.hash,raw,32,0)<0)throw std::runtime_error("Digest failed");
    std::string out;
    for(auto byte:raw){
        static constexpr char hex[]="0123456789abcdef";
        out+=hex[byte>>4];out+=hex[byte&15];
    }
    return out;
}
// Hold the file against writes and replacement until CreateProcess returns.
inline HANDLE readLock(const Path& exe){
    return CreateFileW(exe.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
}
struct Identity {
    Time start=Clock::now();
    VerificationCost cost;
    Handle lock;
    bool valid=false;
    explicit Identity(const Path& exe,const std::atomic<bool>* cancelled=nullptr):lock(readLock(exe)){
        cost.open=ms(start);
        if(lock)try{valid=digest(lock.value,&cost,cancelled)==supported;}catch(...){}
        cost.total=ms(start);
    }
    bool matches(HANDLE launchFile)const{
        FILE_ID_INFO a{},b{};
        return valid && lock && launchFile && launchFile!=INVALID_HANDLE_VALUE &&
            GetFileInformationByHandleEx(lock.value,FileIdInfo,&a,sizeof(a)) &&
            GetFileInformationByHandleEx(launchFile,FileIdInfo,&b,sizeof(b)) &&
            a.VolumeSerialNumber==b.VolumeSerialNumber &&
            memcmp(&a.FileId,&b.FileId,sizeof(a.FileId))==0;
    }
};

// One short lease per panel selection. The worker releases the file even when
// the panel's GUI thread is in a modal dialog. No waits from a window procedure.
class Preflight {
    struct State {
        std::mutex mutex;
        std::condition_variable changed;
        const Path path;
        explicit State(const Path& p):path(p){}
        bool done=false,taken=false;
        std::atomic<bool> cancelled{false};
        std::unique_ptr<Identity> id;
    };
    std::shared_ptr<State> current;
    std::vector<std::future<void>> pending;
public:
    Preflight()=default;
    Preflight(const Preflight&)=delete;
    ~Preflight(){cancel();}
    void cancel(){
        auto s=std::move(current);
        if(s){
            std::lock_guard<std::mutex> l(s->mutex);
            s->cancelled=true;s->id.reset();s->changed.notify_all();
        }
    }
    bool ready()const{
        if(!current)return false;
        std::lock_guard<std::mutex> l(current->mutex);
        return current->done && bool(current->id);
    }
    bool start(const Path& path,std::chrono::milliseconds ttl=12s)noexcept{
        try{
            if(current && current->path!=path)cancel();
            if(current){
                std::lock_guard<std::mutex> l(current->mutex);
                if(!current->done || current->id)return true;
            }
            pending.erase(std::remove_if(pending.begin(),pending.end(),[](auto& f){
                return f.wait_for(0ms)==std::future_status::ready;
            }),pending.end());
            if(pending.size()>=2)return false;
            auto s=std::make_shared<State>(path);
            pending.reserve(2);
            pending.emplace_back(std::async(std::launch::async,[s,ttl]{
                std::unique_ptr<Identity> id;
                try{id=std::make_unique<Identity>(s->path,&s->cancelled);}catch(...){}
                std::unique_lock<std::mutex> l(s->mutex);
                if(s->cancelled)return;
                s->id=std::move(id);s->done=true;s->changed.notify_all();
                s->changed.wait_for(l,ttl,[&]{return s->cancelled || s->taken;});
                s->id.reset();
            }));
            current=s;
            return true;
        }catch(...){return false;}
    }
    // Called after the launcher panel has closed. An expired result is a miss.
    std::unique_ptr<Identity> claim(){
        auto s=std::move(current);
        if(!s)return {};
        std::unique_lock<std::mutex> l(s->mutex);
        s->changed.wait(l,[&]{return s->done || s->cancelled;});
        s->taken=true;s->changed.notify_all();
        return std::move(s->id);
    }
};
constexpr uint64_t MiB=1024*1024;
inline bool local(const Path& path){
    auto drive=path.root_path().wstring();
    return drive.size()==3 && drive[1]==L':' && GetDriveTypeW(drive.c_str())==DRIVE_FIXED;
}
inline bool ordinary(const Path& path){
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
           FILE_ATTRIBUTE_OFFLINE|0x40000|0x400000));
}
struct Span {uint64_t offset,length;};
// Keep disjoint, page-aligned half-open spans. A budget rejection cannot
// evict earlier high-priority entries, including a partial final page.
class Ranges {
    std::vector<Span> spans;
    static constexpr uint64_t page=4096,cap=8*MiB;
public:
    uint64_t size,used=0;
    unsigned matched=0,selected=0;
    explicit Ranges(uint64_t bytes):size(bytes){}
    void add(uint64_t start,uint64_t length){
        if(start>size || length>size-start)throw std::runtime_error("Invalid MPQ span");
        if(!length)return;
        ++matched;
        if(length>cap)return;
        auto lo=start-start%page;
        auto hi=start+length;
        if(auto tail=hi%page)hi+=std::min(page-tail,size-hi);
        auto first=std::lower_bound(spans.begin(),spans.end(),lo,[](const Span& s,uint64_t pos){
            return s.offset+s.length<pos;
        });
        auto last=first;
        uint64_t covered=0;
        while(last!=spans.end() && last->offset<=hi){
            lo=std::min(lo,last->offset);
            hi=std::max(hi,last->offset+last->length);
            covered+=last->length;
            ++last;
        }
        const uint64_t extra=hi-lo-covered;
        if(extra>cap-used)return;
        if(first==last)spans.insert(first,Span{lo,hi-lo});
        else if(extra){
            *first={lo,hi-lo};
            spans.erase(first+1,last);
        }
        used+=extra;
        ++selected;
    }
    const std::vector<Span>& merge()const &{return spans;}
    std::vector<Span> merge()&&{return std::move(spans);}
};
struct Storm {
    Library dll;
    using Close=bool(WINAPI*)(HANDLE);
    using Open=bool(WINAPI*)(LPCWSTR,DWORD,DWORD,HANDLE*);
    using Entry=bool(WINAPI*)(HANDLE,LPCSTR,DWORD,HANDLE*);
    using Info=bool(WINAPI*)(HANDLE,DWORD,void*,DWORD,DWORD*);
    using Size=DWORD(WINAPI*)(HANDLE,DWORD*);
    using Read=bool(WINAPI*)(HANDLE,void*,DWORD,DWORD*,void*);
    Open open=dll.get<Open>("SFileOpenArchive");
    Entry entry=dll.get<Entry>("SFileOpenFileEx");
    Info info=dll.get<Info>("SFileGetFileInfo");
    Size size=dll.get<Size>("SFileGetFileSize");
    Read read=dll.get<Read>("SFileReadFile");
    Close close=dll.get<Close>("SFileCloseArchive"),release=dll.get<Close>("SFileCloseFile");
    explicit Storm(const Path& file):dll(file){}
    struct Resource{
        Close fn; HANDLE value=nullptr;
        ~Resource(){if(value && value!=INVALID_HANDLE_VALUE)fn(value);}
    };
    template<class T>T number(HANDLE file,DWORD field){
        T out{};
        if(!info(file,field,&out,sizeof(out),nullptr))throw std::runtime_error("StormLib metadata unavailable");
        return out;
    }
};
inline char fold(char c){return c>='A' && c<='Z'?char(c+32):c;}
inline bool sameExtension(std::string_view text,std::string_view lower){
    return text.size()==lower.size() && std::equal(text.begin(),text.end(),lower.begin(),
        [](char a,char b){return fold(a)==b;});
}
inline int priority(std::string_view n,const W& m){
    if(m==L"Terrain" && sameExtension(n.substr(0,2),"t3"))return 0;
    const auto dot=n.rfind('.');
    if(dot==n.npos)return 2;
    const auto ext=n.substr(dot);
    if(sameExtension(ext,".xml"))return m==L"Data"?0:1;
    if(sameExtension(ext,".sc2layout"))return m==L"UI"?0:1;
    if(sameExtension(ext,".txt"))return m==L"Text"?0:1;
    if(sameExtension(ext,".sc2cutscene"))return m==L"Cutscenes"?0:1;
    if(sameExtension(ext,".galaxy"))return m==L"AI"?0:1;
    return 2;
}
// Views stay within this call. Preserve manifest order inside a priority
// class and original spelling for StormLib. Normalize only archive separators.
template<class Visit>
void mapFiles(std::string_view manifest,const W& module,Visit visit){
    std::vector<std::string_view> ordered;
    if(module==L"Triggers")ordered={"Triggers","MapScript.galaxy"};
    if(module==L"Terrain")ordered={"t3Terrain.xml","Objects"};
    if(module==L"AI")ordered={"MapScript.galaxy","Triggers"};
    if(module==L"Overview Manager")ordered={"MapInfo","Objects"};
    if(module==L"Import")ordered={"(listfile)"};
    if(module==L"Cutscenes")ordered={"Objects"};
    ordered.insert(ordered.end(),{"DocumentHeader","DocumentInfo","MapInfo","Preload.xml","MapScript.galaxy",
                                    "Triggers","Objects","Regions","Attributes","(listfile)"});
    std::vector<std::string_view> classes[2];
    unsigned count=0;
    while(!manifest.empty()){
        require(++count<=4096,"Too many archive entries");
        auto end=manifest.find('\n');
        auto name=manifest.substr(0,end);
        manifest.remove_prefix(end==manifest.npos?manifest.size():end+1);
        if(!name.empty() && name.back()=='\r')name.remove_suffix(1);
        if(name.empty() || name.size()>258 || name.find('\0')!=name.npos)continue;
        int rank=priority(name,module);
        if(rank<2)classes[rank].push_back(name);
    }
    std::unordered_set<std::string> seen;
    seen.reserve(std::min<size_t>(512,ordered.size()+classes[0].size()+classes[1].size()));
    std::string name;
    for(const auto* group:{&ordered,&classes[0],&classes[1]}){
        for(auto raw:*group){
            if(seen.size()>=512)return;
            name.assign(raw);
            std::replace(name.begin(),name.end(),'/','\\');
            auto key=name;
            std::transform(key.begin(),key.end(),key.begin(),fold);
            if(seen.emplace(std::move(key)).second)visit(name);
        }
    }
}
inline Ranges mpq(const Path& path,const W& module,uint64_t size,Time deadline){
    Path dll=env(L"SC2_STORMLIB",(home()/L"bin"/L"StormLib.dll").wstring());
    if(!dll.is_absolute())throw std::runtime_error("StormLib path must be absolute");
    // The launcher owns one immutable StormLib binding for the session.
    static Storm s(dll);
    Storm::Resource archive{s.close};
    require(s.open(path.c_str(),0,0x100,&archive.value),"Cannot inspect archive");
    auto header=s.number<uint64_t>(archive.value,5);
    Ranges ranges(size);
    ranges.add(header,32);
    auto tail=std::min<uint64_t>(size,128*1024);
    ranges.add(size-tail,tail);
    std::string manifest;
    {
        Storm::Resource file{s.release};
        require(s.entry(archive.value,"(listfile)",0,&file.value),"No file list");
        DWORD high=0,n=s.size(file.value,&high),got=0;
        require(!high && n<=2*MiB,"File list too large");
        manifest.resize(n);
        require(!n || (s.read(file.value,manifest.data(),n,&got,nullptr) && got==n),"Short file list");
        require(!n || MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,manifest.data(),int(n),nullptr,0)>0,"Invalid UTF-8");
        if(manifest.rfind("\xef\xbb\xbf",0)==0)manifest.erase(0,3);
    }
    mapFiles(manifest,module,[&](const std::string& n){
        require(Clock::now()<deadline,"MPQ timeout");
        Storm::Resource file{s.release};
        if(!s.entry(archive.value,n.c_str(),0,&file.value))return;
        auto at=s.number<uint64_t>(file.value,49);
        require(at<=size-header,"Invalid entry offset");
        ranges.add(header+at,s.number<DWORD>(file.value,52));
    });
    return ranges;
}
struct Reading {
    uint64_t bytes=0;
    unsigned regions=0,matched=0,selected=0;
    bool complete=false;
    unsigned submitted=0,depth=0,asynchronous=0,pendingDepth=0;
};

// A dedicated read-only handle is owned by warm() for the entire call.
// Each slot has a distinct event, OVERLAPPED and buffer until completion.
// No waits on the frame thread and no extra user-mode worker for each read.
class MapReads {
    static constexpr DWORD block=256*1024;
    struct Request {
        Handle event;
        OVERLAPPED operation{};
        std::unique_ptr<BYTE[]> buffer;
        DWORD bytes=0;
        bool active=false,immediate=false;
    };
    HANDLE file;
    std::array<Request,4> slots{};
public:
    explicit MapReads(HANDLE source):file(source){}
    MapReads(const MapReads&)=delete;
    ~MapReads(){
        // Cancellation is only a request. Always observe completion before
        // releasing a buffer or event, including on timeout and short reads.
        for(auto& slot:slots)if(slot.active)CancelIoEx(file,&slot.operation);
        for(auto& slot:slots)if(slot.active){
            DWORD ignored=0;
            GetOverlappedResult(file,&slot.operation,&ignored,TRUE);
        }
    }
    template<class Receive>
    bool run(const std::vector<Span>& spans,uint64_t size,uint64_t limit,Time end,Reading& out,Receive receive){
        uint64_t expected=0,after=0;
        for(auto part:spans){
            if(!part.length || part.offset<after || part.offset>size || part.length>size-part.offset ||
               part.length>limit-expected)return false;
            after=part.offset+part.length;
            expected+=part.length;
        }
        if(!expected || end<=Clock::now())return false;
        size_t next=0;
        Span current{};
        unsigned active=0,pending=0;
        for(;;){
            for(auto& slot:slots){
                if(slot.active)continue;
                if(!current.length){
                    if(next==spans.size())break;
                    current=spans[next++];
                }
                if(Clock::now()>=end)return false;
                if(!slot.event){
                    slot.event.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
                    if(!slot.event)return false;
                    slot.buffer.reset(new BYTE[block]);
                }
                if(!ResetEvent(slot.event.value))return false;
                slot.operation={};
                slot.operation.hEvent=slot.event.value;
                slot.operation.Offset=DWORD(current.offset);
                slot.operation.OffsetHigh=DWORD(current.offset>>32);
                slot.bytes=DWORD(std::min<uint64_t>(block,current.length));
                slot.immediate=ReadFile(file,slot.buffer.get(),slot.bytes,nullptr,&slot.operation)!=FALSE;
                if(!slot.immediate){
                    if(GetLastError()!=ERROR_IO_PENDING)return false;
                    ++out.asynchronous;
                    out.pendingDepth=std::max(out.pendingDepth,++pending);
                }
                slot.active=true;
                ++out.submitted;
                out.depth=std::max(out.depth,++active);
                current.offset+=slot.bytes;
                current.length-=slot.bytes;
            }
            if(!active)return out.bytes==expected;
            std::array<HANDLE,4> events{};
            std::array<Request*,4> queued{};
            Request* ready=nullptr;
            unsigned n=0;
            for(auto& slot:slots)if(slot.active){
                if(slot.immediate){ready=&slot;break;}
                events[n]=slot.event.value;queued[n++]=&slot;
            }
            auto remaining=end-Clock::now();
            if(remaining<=Clock::duration::zero())return false;
            if(!ready){
                auto timeout=std::chrono::ceil<std::chrono::milliseconds>(remaining);
                auto which=WaitForMultipleObjects(n,events.data(),FALSE,DWORD(timeout.count()));
                if(which-WAIT_OBJECT_0>=n)return false;
                ready=queued[which-WAIT_OBJECT_0];
            }
            DWORD received=0;
            if(!GetOverlappedResult(file,&ready->operation,&received,FALSE))return false;
            ready->active=false;
            if(!ready->immediate)--pending;
            --active;
            if(received!=ready->bytes || Clock::now()>end)return false;
            auto at=(uint64_t(ready->operation.OffsetHigh)<<32)|ready->operation.Offset;
            receive(at,ready->buffer.get(),received);
            out.bytes+=received;
        }
    }
};

inline Reading warm(const Path& path,const W& module,uint64_t limit,Time deadline,bool map,
                    BYTE* scratch=nullptr,bool pipelined=false){
    Reading result;
    if((map && !local(path)) || !ordinary(path) || Clock::now()>=deadline)return result;
    const bool pipeline=map && pipelined;
    Handle f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|(pipeline?FILE_FLAG_OVERLAPPED:0),nullptr));
    BY_HANDLE_FILE_INFORMATION a{},b{};
    if(!f || !GetFileInformationByHandle(f.value,&a) || (a.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))return result;
    const auto size=(uint64_t(a.nFileSizeHigh)<<32)|a.nFileSizeLow;
    if(!size || (!map && size>limit))return result;
    std::vector<Span> spans;
    if(map && size>2*MiB){
        auto ranges=mpq(path,module,size,deadline);
        result.matched=ranges.matched;result.selected=ranges.selected;
        spans=std::move(ranges).merge();
    }else spans.push_back({0,size});
    result.regions=unsigned(spans.size());
    if(pipeline){
        MapReads reads(f.value);
        if(!reads.run(spans,size,limit,deadline,result,[](uint64_t,const BYTE*,DWORD){}))return result;
    }else{
        std::unique_ptr<BYTE[]> own;
        if(!scratch){own.reset(new BYTE[256*1024]);scratch=own.get();}
        for(auto span:spans){
            LARGE_INTEGER at{};at.QuadPart=LONGLONG(span.offset);
            if(map && !SetFilePointerEx(f.value,at,nullptr,FILE_BEGIN))return result;
            while(span.length){
                if(Clock::now()>=deadline)return result;
                DWORD got=0,n=DWORD(std::min<uint64_t>(256*1024,span.length));
                if(!ReadFile(f.value,scratch,n,&got,nullptr) || !got)return result;
                span.length-=got;result.bytes+=got;
            }
        }
    }
    // Only map spans rely on a separately opened archive. For a read-only
    // installation hint the original handle suffices, even across a rename.
    if(!map){
        result.complete=GetFileInformationByHandle(f.value,&b) && a.nFileSizeHigh==b.nFileSizeHigh &&
            a.nFileSizeLow==b.nFileSizeLow && CompareFileTime(&a.ftLastWriteTime,&b.ftLastWriteTime)==0;
        return result;
    }
    Handle current(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,7,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    result.complete=current && GetFileInformationByHandle(current.value,&b) &&
        a.dwVolumeSerialNumber==b.dwVolumeSerialNumber && a.nFileIndexLow==b.nFileIndexLow &&
        a.nFileIndexHigh==b.nFileIndexHigh && a.nFileSizeHigh==b.nFileSizeHigh &&
        a.nFileSizeLow==b.nFileSizeLow && CompareFileTime(&a.ftLastWriteTime,&b.ftLastWriteTime)==0;
    return result;
}
inline Reading installed(bool index){
    auto end=Clock::now()+1500ms;
    auto root=fs::canonical(game());
    if(!local(root))return {};
    auto folder=fs::canonical(index?root/L"SC2Data"/L"data":root/L"Support64");
    auto relative=folder.lexically_relative(root);
    if(relative.empty() || *relative.begin()==L"..")return {};
    std::vector<Path> paths;
    if(index){
        for(auto& f:fs::directory_iterator(folder)){
            auto n=f.path().filename().wstring();
            if(n.size()==14 && lower(n.substr(10))==L".idx")paths.push_back(f.path());
        }
        std::sort(paths.begin(),paths.end());
        if(paths.size()>32)paths.resize(32);
    }else for(auto n:{L"icuuc52.dll",L"icuin52.dll",L"icudt52.dll"})paths.push_back(folder/n);
    auto scratch=std::make_unique<BYTE[]>(256*1024);
    Reading total;
    for(auto& p:paths){
        if(Clock::now()>=end)return total;
        auto r=warm(p,L"",16*MiB-total.bytes,end,false,scratch.get());
        total.bytes+=r.bytes;
        total.regions+=r.regions;
        if(!r.complete)return total;
    }
    total.complete=total.bytes>0;return total;
}
struct Startup {
    std::array<Reading,3> results{};
    std::future<void> lanes[3];
    struct Timing {double queued=0,work=0;unsigned lane=0;};
    std::array<Timing,3> times{};
    Time began{};
    bool started=false;
    std::mutex assignment;
    unsigned next=0;
    std::vector<unsigned> jobs;
    Plan plan;
    explicit Startup(const Plan& p):plan(p){
        if(!p.map.empty() && p.has(L"map-open"))jobs.push_back(0);
        if(p.has(L"startup-index") && env(L"SC2_V13_PRELOAD",L"1")==L"1")jobs.insert(jobs.end(),{1,2});
    }
    // Give each launched lane a distinct first job. Only the tail is
    // claimed dynamically. If creating a lane fails, existing workers
    // still consume its unassigned work without running I/O on the UI.
    template<class Read,class Launch>
    void dispatch(Read read,Launch launch)noexcept{
        if(started || jobs.empty())return;
        started=true;
        began=Clock::now();
        const auto count=std::min({unsigned(jobs.size()),unsigned(plan.workers),plan.has(L"map-3")?3u:2u});
        try{
            std::lock_guard<std::mutex> assigning(assignment);
            for(unsigned i=0;i<count;++i){
                lanes[i]=launch([this,i,read]{
                    auto at=i;
                    for(;;){
                        auto job=jobs[at];
                        const auto begin=Clock::now();
                        times[job].queued=std::chrono::duration<double,std::milli>(begin-began).count();
                        times[job].lane=i+1;
                        try{results[job]=read(job);}catch(...){results[job]={};}
                        times[job].work=ms(begin);
                        if(at+1>=jobs.size())break;
                        std::lock_guard<std::mutex> claim(assignment);
                        if(next>=jobs.size())break;
                        at=next++;
                    }
                });
                if(!lanes[i].valid())break;
                ++next;
            }
        }catch(...){ /* any missing jobs remain incomplete in the report */ }
    }
    void start()noexcept{
        dispatch([this](unsigned job){
            return job?installed(job==1):warm(plan.map,plan.module,8*MiB,Clock::now()+2s,true,nullptr,plan.has(L"map-io"));
        },[](auto task){return std::async(std::launch::async,std::move(task));});
    }
    // A ready future synchronizes the lane's result and timing writes.
    // The launcher can start observing the frame even with reads in flight.
    bool ready()const{
        for(auto& worker:lanes)
            if(worker.valid() && worker.wait_for(0ms)!=std::future_status::ready)return false;
        return true;
    }
    void finish(){for(auto& worker:lanes)if(worker.valid())worker.wait();}
    void trialLog(std::ostream& out,Time launch)const{
        if(jobs.empty())return;
        require(ready(),"Incomplete startup observation");
        for(auto job:jobs){
            const auto& timing=times[job];
            const auto& data=results[job];
            const auto prefix=std::string("preload_")+(job==0?"map":job==1?"index":"runtime");
            auto end=std::chrono::duration<double,std::milli>(began-launch).count()+timing.queued+timing.work;
            if(job==0 && plan.has(L"map-io"))
                out<<prefix<<"_submitted,"<<data.submitted<<'\n'<<prefix<<"_depth,"<<data.depth<<'\n'
                   <<prefix<<"_pending,"<<data.asynchronous<<'\n'<<prefix<<"_pending_depth,"<<data.pendingDepth<<'\n';
            out<<prefix<<"_lane,"<<timing.lane<<'\n'<<prefix<<"_bytes,"<<data.bytes<<'\n'
               <<prefix<<"_complete,"<<data.complete<<'\n'<<prefix<<"_regions,"<<data.regions<<'\n'
               <<prefix<<"_end_ms,"<<(timing.lane?end:0)<<'\n';
        }
    }
    ~Startup(){finish();}
};
}
