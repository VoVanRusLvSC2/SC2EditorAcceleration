// Compare the previous display capture with the compact projection on the same pool.
#define NOMINMAX
#include <windows.h>
#include "data_index17.h"
#include "display018.h"
#define Display BaselineDisplay
#include "display_baseline.h"
#undef Display
#include <fstream>
#include <sstream>
#include <cstdio>
using namespace opening018;
using Clock=std::chrono::steady_clock;
struct Row {std::wstring name;};
using Rows=std::vector<Row>;
static void check(bool b){if(!b)throw std::runtime_error("bad display index");}
static Rows load(const char* path){
    std::ifstream in(path);
    Rows rows;
    std::string line;
    while(std::getline(in,line)){
        std::istringstream row(line);
        std::string id,kind,label;
        std::getline(row,id,'\t');std::getline(row,kind,'\t');std::getline(row,label,'\t');
        wchar_t value[512]{};
        check(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,label.c_str(),-1,value,512)>0);
        rows.push_back({value});
    }
    check(rows.size()>=1024);
    return rows;
}
template<class Capture>
static auto collect(Capture& c,accel17::Pool& pool,const Rows& rows,double& capture,double& total){
    auto start=Clock::now();
    c.begin();
    for(unsigned i=0;i<rows.size();++i){
        c.capture(int(i),rows[i].name.c_str());
        c.capture(int(i),rows[i].name.c_str());
    }
    check(c.finish(&pool)==rows.size() && c.repeats==rows.size());
    capture=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
    // A standalone collector can yield, the actual editor never waits.
    while(!c.ready()){
        if(Clock::now()-start>std::chrono::seconds(5))throw std::runtime_error("timeout");
        std::this_thread::yield();
    }
    auto r=c.verified(rows);
    total=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
    return r;
}
static void run(const char* label,const Rows& rows,accel17::Pool& pool){
    for(int trial=0;trial<10;++trial){
        double capture[2]{},total[2]{};
        BaselineDisplay old;
        Display now;
        std::shared_ptr<const accel17::DataCatalogIndex17> a;
        std::shared_ptr<const DisplayIndex> b;
        for(int i=0;i<2;++i){
            if((trial+i)%2)a=collect(old,pool,rows,capture[0],total[0]);
            else b=collect(now,pool,rows,capture[1],total[1]);
        }
        check(a && (bool(b)==(a->byName.size()*2<=rows.size())));
        if(b){
            check(b->first.size()==a->byName.size());
            for(unsigned i=0;i<rows.size();++i)
                check(rows[i].name==rows[b->first[b->group[i]]].name);
            for(auto query:{L"a",L"1",L"\u0410",L"xyz",L"!"}){
                auto match=[&](auto& t){
                    return FindStringOrdinal(FIND_FROMSTART,t.c_str(),-1,query,-1,TRUE)>=0;
                };
                std::vector<int> expected;
                for(auto& [key,ids]:a->byName)
                    if(!key.empty() && match(key))for(auto j:ids)expected.push_back(int(j));
                std::sort(expected.begin(),expected.end());
                check(expected==b->matches({},match));
            }
        }
        printf("%s,%zu,%zu,%d,%s,%.3f,%.3f,%.3f,%.3f\n",label,rows.size(),a->byName.size(),
               trial+1,trial%2?"old":"new",capture[0],capture[1],total[0],total[1]);
    }
}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    accel17::Pool pool(2);
    puts("input,rows,unique,pair,first,old_capture_us,new_capture_us,old_ready_us,new_ready_us");
    run("Nightfall",load(argv[1]),pool);
    run("DangerZone",load(argv[2]),pool);
    for(unsigned n:{6720u,10142u}){
        Rows rows(n);
        for(unsigned i=0;i<n;++i)if(i%83)
            rows[i].name=L"\u0410ctor "+std::to_wstring(i%(n/4));
        run("generated",rows,pool);
    }
    Display d;
    d.begin();
    for(int i=1;i<=1024;++i)d.capture(i,L"name");
    check(!d.finish(&pool));
    d.begin();d.capture(-1,L"invalid");check(!d.finish(&pool));
}
