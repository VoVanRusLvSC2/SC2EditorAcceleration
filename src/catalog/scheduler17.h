#pragma once
#include <atomic>
#include <chrono>
#include <exception>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <stdexcept>
#include <algorithm>
#include <cstdint>

// Snapshot jobs never own HWNDs or access the Editor. Destruction of their
// futures must not wait on a worker (in particular during window teardown).
namespace accel17 {
using Epoch = std::shared_ptr<std::atomic<uint64_t>>;
struct Ticket {
    Epoch owner;
    uint64_t value=0;
    bool stale() const noexcept { return owner && owner->load()!=value; }
};
class Pool {
    using Clock=std::chrono::steady_clock;
    struct Work { Ticket ticket; std::function<void()> invoke; Clock::time_point queued=Clock::now(); };
    std::atomic<unsigned> active{0},peak{0},allowed;
    std::atomic<uint64_t> queueUs{0},cpu100ns{0},jobs{0},workerCycles{0};
    static uint64_t cycles(){
#ifdef _WIN32
        ULONG64 value=0;
        if(QueryThreadCycleTime(GetCurrentThread(),&value))return value;
#endif
        return 0;
    }
    static uint64_t ticks(){
#ifdef _WIN32
        FILETIME a{},b{},k{},u{};
        if(GetThreadTimes(GetCurrentThread(),&a,&b,&k,&u))
            return ((uint64_t(k.dwHighDateTime)<<32)|k.dwLowDateTime)+
                   ((uint64_t(u.dwHighDateTime)<<32)|u.dwLowDateTime);
#endif
        return 0;
    }
    void prune(){
        for(auto q:{&foreground,&background})
            q->erase(std::remove_if(q->begin(),q->end(),[](auto& w){return w.ticket.stale();}),q->end());
    }
    std::mutex lock;
    std::condition_variable changed;
    std::deque<Work> foreground,background;
    std::vector<std::thread> threads;
    const size_t limit;
    const bool fixed;
    bool stop=false, busy=false;
    void run(unsigned id){
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
        for(;;){
            Work work;
            bool urgent=false;
            {
                std::unique_lock<std::mutex> guard(lock);
                changed.wait(guard,[&]{return stop || (id<allowed && (!foreground.empty() ||
                    (!background.empty() && (!busy || !id))));});
                if(stop)return;
                urgent=!foreground.empty();
                auto& q=urgent?foreground:background;
                work=std::move(q.front());
                q.pop_front();
            }
            if(work.ticket.stale())continue;
#ifdef _WIN32
            if(urgent)SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_NORMAL);
#endif
            const auto running=++active;
            unsigned old=peak;
            while(old<running && !peak.compare_exchange_weak(old,running)){}
            queueUs+=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-work.queued).count();
            auto first=cycles();
            auto start=ticks();
            work.invoke();
            auto end=ticks();
            if(end>=start)cpu100ns+=end-start;
            auto last=cycles();
            if(last>=first)workerCycles+=last-first;
            ++jobs;
            --active;
#ifdef _WIN32
            if(urgent)SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
        }
    }
    // Every worker can service an urgent block when unrestricted. When
    // throttled or when posting optional work, a random waiter may be
    // ineligible. In those cases re-evaluate all predicates as before.
    void signalWork(bool urgent,size_t count){
        if(!urgent || allowed.load()!=threads.size() || count>=threads.size()){
            changed.notify_all();
            return;
        }
        for(size_t i=0;i<count;++i)changed.notify_one();
    }
    void close(){
        {
            std::lock_guard<std::mutex> guard(lock);
            stop=true;
        }
        changed.notify_all();
        for(auto& t:threads)t.join();
    }
public:
    explicit Pool(unsigned n=2,size_t capacity=32,bool fixedWidth=false):allowed(n),limit(capacity),fixed(fixedWidth){
        if(!n || n>16 || !limit || limit>32)throw std::invalid_argument("worker bounds");
        try{
            threads.reserve(n);
            for(unsigned i=0;i<n;++i)threads.emplace_back([this,i]{run(i);});
        }catch(...){close();throw;}
    }
    ~Pool(){close();}
    void pressure(bool high){
        {std::lock_guard<std::mutex> guard(lock);busy=high;}
        changed.notify_all();
    }
    size_t capacity(bool urgent)const{return limit-(!urgent && limit>=16?4:0);}
    struct Metrics {unsigned running,high,lanes;uint64_t completed,waitUs,cpu,cycles;};
    Metrics metrics()const{return {active,peak,allowed,jobs,queueUs,cpu100ns,workerCycles};}
    void adapt(unsigned external,unsigned lagMs,bool limited,bool slower){
        {
            std::lock_guard<std::mutex> guard(lock);
            busy=external>25;
            unsigned n=allowed;
            if(fixed)n=unsigned(threads.size());
            else if(limited || slower || lagMs>50 || external>50)n=(std::max)(1u,n/2);
            else if(!busy && lagMs<20 && n<threads.size())++n;
            allowed=n;
        }
        changed.notify_all();
    }
    // A lane claims the next available block. The last lane reduces in
    // snapshot order. No worker waits on another job, including at width 1.
    template<class Map,class Reduce>
    auto blocks(Ticket ticket,bool urgent,size_t count,size_t width,Map map,Reduce reduce){
        if(width<128 || width>512 || !count || count>500000)throw std::invalid_argument("block bounds");
        return dispatch(ticket,urgent,count,width,std::move(map),std::move(reduce));
    }
    template<class Map,class Reduce>
    auto independent(Ticket ticket,bool urgent,size_t count,Map map,Reduce reduce){
        if(!count || count>32)throw std::invalid_argument("phase count");
        return dispatch(ticket,urgent,count,1,std::move(map),std::move(reduce));
    }
private:
    template<class Map,class Reduce>
    auto dispatch(Ticket ticket,bool urgent,size_t count,size_t width,Map map,Reduce reduce){
        using Part=decltype(map(size_t{},size_t{}));
        using Parts=std::vector<Part>;
        using Result=decltype(reduce(Parts{}));
        size_t chunks=(count+width-1)/width;
        size_t lanes=(std::min)(chunks,size_t(allowed.load()));
        struct Group {
            Parts parts;
            std::promise<Result> result;
            std::atomic<size_t> next{0},left{0};
            std::atomic<bool> failed{false};
        };
        auto group=std::make_shared<Group>();
        group->parts.resize(chunks);
        auto future=group->result.get_future();
        auto lane=[=]{
            try{
                while(!group->failed && !ticket.stale()){
                    size_t i=group->next++;
                    if(i>=chunks)break;
                    group->parts[i]=map(i*width,(std::min)(count,(i+1)*width));
                }
                if(--group->left==0 && !group->failed && !ticket.stale()){
                    auto merged=reduce(std::move(group->parts));
                    if(!ticket.stale())group->result.set_value(std::move(merged));
                }
            }catch(...){
                if(!group->failed.exchange(true))group->result.set_exception(std::current_exception());
            }
        };
        {
            std::lock_guard<std::mutex> guard(lock);
            prune();
            const auto used=foreground.size()+background.size();
            const auto room=capacity(urgent);
            if(stop || ticket.stale() || used>=room)return std::future<Result>{};
            // Each lane claims chunks until the whole request is complete.
            // Admit fewer lanes under contention without dropping a single
            // chunk. Publish the exact reducer count before unlocking.
            lanes=(std::min)({lanes,room-used,size_t(allowed.load())});
            group->left=lanes;
            auto& q=urgent?foreground:background;
            auto size=q.size();
            try{for(size_t i=0;i<lanes;++i)q.push_back({ticket,lane});}
            catch(...){while(q.size()>size)q.pop_back();throw;}
        }
        signalWork(urgent,lanes);
        return future;
    }
public:
    template<class F>
    auto submit(Ticket ticket,bool urgent,F fn){
        using T=decltype(fn());
        auto task=std::make_shared<std::packaged_task<T()>>(std::move(fn));
        auto result=task->get_future();
        {
            std::lock_guard<std::mutex> guard(lock);
            prune();
            if(stop || ticket.stale() || foreground.size()+background.size()>=capacity(urgent))
                return std::future<T>{};
            (urgent?foreground:background).push_back({ticket,[task]{(*task)();}});
        }
        signalWork(urgent,1);
        return result;
    }
};
}
