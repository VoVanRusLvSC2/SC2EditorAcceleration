#pragma once
#include <atomic>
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
    struct Work { Ticket ticket; std::function<void()> invoke; };
    std::mutex lock;
    std::condition_variable changed;
    std::deque<Work> foreground,background;
    std::vector<std::thread> threads;
    const size_t limit;
    bool stop=false, busy=false;
    void run(unsigned id){
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
        for(;;){
            Work work;
            {
                std::unique_lock<std::mutex> guard(lock);
                changed.wait(guard,[&]{return stop || !foreground.empty() ||
                    (!background.empty() && (!busy || !id));});
                if(stop)return;
                auto& q=foreground.empty()?background:foreground;
                work=std::move(q.front());
                q.pop_front();
            }
            if(!work.ticket.stale())work.invoke();
        }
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
    explicit Pool(unsigned n=2,size_t capacity=8):limit(capacity){
        if(!n || n>8 || !limit)throw std::invalid_argument("worker bounds");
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
    template<class F>
    auto submit(Ticket ticket,bool urgent,F fn){
        using T=decltype(fn());
        auto task=std::make_shared<std::packaged_task<T()>>(std::move(fn));
        auto result=task->get_future();
        {
            std::lock_guard<std::mutex> guard(lock);
            auto prune=[](auto& q){
                q.erase(std::remove_if(q.begin(),q.end(),[](auto& w){return w.ticket.stale();}),q.end());
            };
            prune(foreground);prune(background);
            if(stop || ticket.stale() || foreground.size()+background.size()>=limit)
                return std::future<T>{};
            (urgent?foreground:background).push_back({ticket,[task]{(*task)();}});
        }
        changed.notify_all();
        return result;
    }
};
}
