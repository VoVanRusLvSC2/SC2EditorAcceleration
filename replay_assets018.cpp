// MSVC /std:c++17, portable offline input. Does not create windows or call the editor.
#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace accel17 {
static bool experiment=false;
static bool option(const std::wstring& name){
    return name==L"SC2_V17_ASSETS" || (experiment && name==L"SC2_V18_ASSET_GROUPS");
}
}
namespace assets14 {
#include "asset_rows14.h"
}
using namespace assets14;
static Label label(unsigned i){
    return std::make_shared<const std::wstring>(L"Assets\\Анимация_模型_"+std::to_wstring(i));
}
static Rows fixture(unsigned n,unsigned folders,bool ordered){
    Rows rows;
    for(unsigned i=0;i<n;++i){
        unsigned parent=i<folders || !folders ? 0 : (i%folders)+1;
        auto id=ordered?100000+i:((i*97)%113);
        rows.push_back({parent,label(id)});
    }
    return rows;
}
static void check(const Index& a,const Index& b) {
    if(a.rows!=b.rows || a.changed!=b.changed || a.order!=b.order ||
       a.order.size()!=a.rows.size() || a.paths.size()!=b.paths.size())
        throw std::runtime_error("row mismatch");
    for(unsigned i=0;i<a.rows.size();++i){
        if(!a.paths[i] || !b.paths[i] || *a.paths[i]!=*b.paths[i] ||
           (i && !a.less(a.order[i-1],a.order[i])))throw std::runtime_error("index mismatch");
    }
}
static void run(const char* name,const Rows& rows,const Index* old,bool disk,bool expect){
    for(int pair=1;pair<=20;++pair){
        Index data[2];
        double ms[2]{};
        for(int k=0;k<2;++k){
            int mode=k^(pair%2);
            auto& out=data[mode];
            accel17::experiment=mode!=0;
            out.rows=rows;
            if(disk)out.order=old->order;
            auto begin=std::chrono::steady_clock::now();
            out.build(disk?nullptr:old);
            ms[mode]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        }
        check(data[0],data[1]);
        if(data[0].groups || (data[1].groups!=0)!=expect)throw std::runtime_error("unexpected route");
        std::cout<<name<<','<<pair<<','<<rows.size()<<','<<data[0].changed<<','<<data[1].groups
                 <<','<<ms[0]<<','<<ms[1]<<'\n';
    }
}
int main(){
    std::cout<<"input,pair,rows,changed,groups,prior_ms,experiment_ms\n";
    auto rows=fixture(12182,313,false);
    Index old;old.rows=rows;old.build(nullptr);
    run("folders",rows,nullptr,false,true);
    run("sorted",fixture(12182,313,true),nullptr,false,true);
    run("duplicates",fixture(12182,5,false),nullptr,false,true);
    run("flat",fixture(12182,0,false),nullptr,false,true);
    run("small",fixture(272,8,false),nullptr,false,false);
    run("disk",rows,&old,true,false);
    rows[0].text=label(100000);
    rows[89].text=rows[90].text;
    rows[411].parent=399;
    run("edit",rows,&old,false,false);
    rows.erase(rows.begin()+600,rows.begin()+3000);
    run("deleted",rows,&old,false,false);
    for(unsigned i=0;i<rows.size();++i) {
        rows[i].parent=(i%21)?i:0;
        if(i%5==1)rows[i].text=rows[i-1].text;
    }
    run("nested",rows,nullptr,false,true);
    run("changed",rows,&old,false,false);
    run("unchanged",old.rows,&old,false,false);
}
