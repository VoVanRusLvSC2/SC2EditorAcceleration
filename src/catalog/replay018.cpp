#define NOMINMAX
#include <windows.h>
#include "snapshot018.h"
#include "captions018.h"
#include "display018.h"
#include "objects594.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <cassert>
#include <cstring>
#include <random>
namespace recovered {
#include "data_path.cpp"
}
using namespace opening018;
using Clock=std::chrono::steady_clock;
static double elapsed(Clock::time_point a){
    return std::chrono::duration<double,std::milli>(Clock::now()-a).count();
}
static void scheduler(Pool& pool){
    const auto n=pool.metrics().lanes;
    pool.adapt(0,51,false,false);
    assert(pool.metrics().lanes==(std::max)(1u,n/2));
    for(unsigned i=0;i<n;++i)pool.adapt(0,0,false,false);
    assert(pool.metrics().lanes==n);
    auto owner=std::make_shared<std::atomic<uint64_t>>(7);
    auto sum=[](std::vector<size_t> v){return v.back();};
    auto map=[](size_t,size_t b){return b;};
    assert(!pool.blocks({owner,6},true,1024,128,map,sum).valid());
    try{pool.blocks({},true,10,127,map,sum);assert(false);}catch(const std::invalid_argument&){}
    auto fail=pool.blocks({},true,2000,256,[](size_t a,size_t b){
        if(a==256)throw std::logic_error("test");
        return b;
    },sum);
    try{fail.get();assert(false);}catch(const std::logic_error&){}
    auto cancel=pool.blocks({owner,7},true,1024,128,[owner](size_t,size_t b){++*owner;return b;},sum);
    try{cancel.get();assert(false);}catch(const std::future_error&){}
    assert(pool.blocks({},true,1025,128,map,sum).get()==1025);
    Pool single(1);
    std::promise<void> running,go;
    auto hold=single.submit({},false,[&]{running.set_value();go.get_future().wait();});
    running.get_future().wait();
    for(unsigned i=0;i<28;++i)assert(single.submit({},false,[]{}).valid());
    assert(!single.submit({},false,[]{}).valid());
    for(unsigned i=0;i<4;++i)assert(single.submit({},true,[]{}).valid());
    assert(!single.submit({},true,[]{}).valid());
    go.set_value();hold.get();
}
static bool trialFirst=false;
static void check(Pool& pool,Index::Source s,const char* label){
    std::optional<Index> arm[2];
    double msByArm[2]{};
    for(unsigned i=0;i<2;++i){
        auto which=i^unsigned(trialFirst);
        auto t=Clock::now();
        // Never run this blocking collector from a window procedure.
        if(which && s->objects.size()>=1024)arm[which].emplace(Index::parallel(pool,s,{}).get());
        else{
            std::vector<Index::Part> parts;
            parts.push_back(Index::prepare(*s,0,s->objects.size(),{}));
            arm[which].emplace(s,std::move(parts),accel17::Ticket{});
        }
        msByArm[which]=elapsed(t);
    }
    auto& serial=*arm[0];auto& parallel=*arm[1];
    double scalar=msByArm[0],ms=msByArm[1];
    assert(serial.byId==parallel.byId && serial.byType==parallel.byType && serial.byName==parallel.byName);
    assert(serial.children==parallel.children && serial.reverse==parallel.reverse);
    assert(serial.fieldIndex==parallel.fieldIndex && !parallel.affected({0},s->revision));
    for(auto& [kind,fields]:s->fields)for(auto& f:fields){
        auto p=parallel.property(kind,f.name);
        assert(p && p->owner==f.owner && p->width==f.width && p->offset==f.offset);
    }
    std::cout<<"catalog,"<<label<<","<<s->objects.size()<<","<<scalar<<","<<ms<<"\n";
}
static void pathTest(Pool& pool,unsigned n){
    assert(prefixLength("C:") == 2 && prefixLength("1:/a")==3 && prefixLength("/a")==0);
    assert(prefixLength("\\/a/b/leaf")==6 && prefixLength("//one")==5);
    assert(bytesCompare("\xFF","\x01")==254 && bytesCompare("x","xy")==-1);
    assert(bytesCompare({"x\0a",3},{"x\0b",3})==0 && bytesCompare({"x\0a",3},{"x\0",2})==1);
    Rows data;
    std::mt19937 rnd(98745);
    const char* part[]={"UI/","a\\","./","../","//","Models\\","ACTORS/","a.b/","B/"};
    for(unsigned i=0;i<n;++i){
        KeyRow row;
        for(int j=0;j<4;++j)row.path+=part[rnd()%9];
        row.path+="unit.sc2";
        row.caption=std::to_string(i%641);
        if(i%71==0)row.overrideName="special";
        data.push_back(std::move(row));
    }
    for(auto root:{"","C:/","\\\\host\\share\\"}){
        for(auto tail:{"a/../..","../a/./..//a.b.c","x/../../a/","a//b/../.././","./..//"}){
            auto path=std::string(root)+tail;
            assert(pathKey(path,strlen(root)).bytes==recovered::normalize(path).full);
        }
    }
    auto path=pathKey("a/b/../a.b",0);
    assert(path.bytes=="a\\a.b" && path.leaf==2 && path.extension==3);
    auto input=std::make_shared<const Rows>(std::move(data));
    auto& rows=*input;
    const unsigned count=n*10;
    std::vector<std::pair<unsigned,unsigned>> queries;
    for(unsigned i=0;i<count;++i)queries.emplace_back(rnd()%n,rnd()%n);
    std::vector<int> reference(count);
    for(unsigned i=0;i<count;++i){
        auto& a=rows[queries[i].first];auto& b=rows[queries[i].second];
        const char* args[]={a.path.c_str(),a.caption.c_str(),a.overrideName.c_str(),
                            b.path.c_str(),b.caption.c_str(),b.overrideName.c_str()};
        char log[8*192];unsigned calls=0;
        reference[i]=recovered::comparePaths(args,log,&calls);
        assert(calls<=5 && reference[i]!=-999);
    }
    auto cmp=[](std::string_view a,std::string_view b){
        int delta=bytesCompare(a,b);
        return (delta>0)-(delta<0);
    };
    double scalar=0,build=0,total=0;
    std::shared_ptr<const Keys> prepared;
    for(unsigned arm=0;arm<2;++arm){
        bool cached=(arm!=0)!=trialFirst;
        auto t=Clock::now();
        if(cached){
            prepared=keys(pool,input,{}).get();
            build=elapsed(t);
        }
        for(unsigned i=0;i<count;++i){
            auto [a,b]=queries[i];
            auto& x=rows[a];auto& y=rows[b];
            int result;
            if(cached)result=compare(x,prepared->at(a),y,prepared->at(b),cmp);
            else if(!x.overrideName.empty() || !y.overrideName.empty())
                result=cmp(x.overrideName.empty()?x.path+x.caption:x.overrideName,
                           y.overrideName.empty()?y.path+y.caption:y.overrideName);
            else result=compare(x,prepare(x),y,prepare(y),cmp);
            if(result!=reference[i])throw std::logic_error("comparison mismatch");
        }
        (cached?total:scalar)=elapsed(t);
    }
    for(unsigned i=0;i<n;++i)assert(prepared->at(i).path.bytes==recovered::normalize(rows[i].path).full);
    std::cout<<"paths,"<<n<<","<<count<<","<<scalar<<","<<build<<","<<total<<"\n";
}
static std::wstring wide(const std::string& value){
    if(value.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    if(!n)throw std::invalid_argument("encoding");
    std::wstring text(n,0);
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),text.data(),n))
        throw std::invalid_argument("encoding");
    return text;
}
static void fixture(Pool& pool,const char* file){
    std::ifstream in(file);
    Index::Snapshot s;
    std::string line;
    while(std::getline(in,line)){
        std::istringstream row(line);
        std::string id,kind,name,parent,ref;
        std::getline(row,id,'\t');std::getline(row,kind,'\t');std::getline(row,name,'\t');std::getline(row,parent,'\t');
        Index::Object item{std::stoull(id),kind,wide(name),{},{}};
        if(!parent.empty())item.parent=std::stoul(parent);
        while(std::getline(row,ref,'\t'))item.references.push_back(std::stoul(ref));
        s.objects.push_back(std::move(item));
    }
    assert(!s.objects.empty());
    check(pool,std::make_shared<const Index::Snapshot>(std::move(s)),"map");
}
int main(int argc,char** argv){
    if(argc<3)return 2;
    wchar_t stable[2]{};
    unsigned n=std::stoul(argv[1]);
    if(n!=1 && n!=2 && n!=4 && n!=8 && !((n==12 || n==16) && GetEnvironmentVariableW(L"SC2_V18_STABLE_HOST",stable,2)==1 && stable[0]==L'1'))return 2;
    trialFirst=GetEnvironmentVariableW(L"SC2_REPLAY_TRIAL_FIRST",nullptr,0)>0;
    Pool pool(n);
    scheduler(pool);
    {
        opening018::Captions bank;
        for(unsigned i=0;i<opening018::Captions::batchSize;++i)
            bank.add(pool,std::make_shared<const std::wstring>(std::to_wstring(i%137)));
        assert(bank.submitted==1);
        for(unsigned i=0;i<1000 && !bank.find(L"1");++i)Sleep(1);
        assert(bank.hits && !bank.find(L"absent"));
        auto label=bank.find(L"1");
        assert(label && *label==L"1");
        bank.clear();
        assert(!bank.find(L"1") && *label==L"1");
    }
    {
        opening018::Display display;
        DisplayIndex::Names rows(1024);
        for(unsigned test=0;test<3;++test){
            display.begin();
            for(unsigned i=0;i<rows.size();++i){
                rows[i]=std::to_wstring(i%17);
                display.capture(int(i),rows[i].c_str());
                display.capture(int(i),rows[i].c_str());
            }
            assert(display.finish(&pool)==1024 && display.repeats==1024);
            if(test==1){
                std::swap(rows[0],rows[1]);
                for(unsigned i=0;i<100 && !display.ready();++i)Sleep(1);
                assert(display.ready());
            }
            if(test==2)display.begin();
            std::shared_ptr<const DisplayIndex> verified;
            for(unsigned i=0;i<(test?1u:100u) && !verified;++i){
                verified=display.verified(rows);
                if(!verified)Sleep(1);
            }
            assert(bool(verified)==(test==0));
            if(verified){
                assert(verified->first.size()==17);
                auto hits=verified->matches({},[](auto& label){return label==L"1";});
                assert(hits.size()==61);
                for(unsigned j=0;j<hits.size();++j)assert(hits[j]==int(j*17+1));
            }
        }
    }
    Index::Snapshot input;
    size_t fields=0;
    for(auto& type:data594::types){
        auto& dst=input.fields[std::string(type.name)];
        for(unsigned i=0;i<type.count;++i){
            auto p=data594::at98745(type.name,i);
            assert(p && data594::inherited(type.name,p->name)==p);
            dst.push_back({std::string(p->owner),std::string(p->name),p->offset,p->width});
            ++fields;
        }
    }
    assert(fields==14431 && input.fields.size()==1427);
    std::ifstream in(argv[2]);
    std::string line;
    std::getline(in,line);
    while(std::getline(in,line)){
        auto type=line.substr(0,line.find(','));
        assert(input.fields.count(type));
        auto count=std::stoul(line.substr(line.rfind(',')+1));
        for(unsigned i=0;i<count;++i)
            input.objects.push_back({i%80,type,L"Имя "+std::to_wstring(i%391),{},{}});
    }
    assert(input.objects.size()==51304);
    check(pool,std::make_shared<const Index::Snapshot>(std::move(input)),"P597");
    for(int i=3;i<argc;++i)fixture(pool,argv[i]);
    for(unsigned rows:{6720u,10142u})pathTest(pool,rows);
    auto m=pool.metrics();
    std::cout<<"pool,"<<n<<","<<m.high<<","<<m.completed<<","<<m.waitUs<<","<<m.cpu<<","<<m.cycles<<"\n";
}
