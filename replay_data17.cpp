#define NOMINMAX
#include <windows.h>
#include "data_index17.h"
#include "objects594.hpp"
#include <fstream>
#include <iostream>
#include <chrono>
#include <sstream>
#include <cassert>
using Index=accel17::DataCatalogIndex17;
using Clock=std::chrono::steady_clock;

int main(int argc,char** argv){
    if(argc!=2)return 2;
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
    std::ifstream file(argv[1]);
    std::string line;
    std::getline(file,line);
    unsigned owners=0;
    while(std::getline(file,line)){
        auto name=line.substr(0,line.find(','));
        assert(input.fields.count(name));
        auto count=std::stoul(line.substr(line.rfind(',')+1));
        for(unsigned i=0;i<count;++i){
            auto position=unsigned(input.objects.size());
            // Only the type/count distribution comes from P597. Labels,
            // nonunique IDs, parents and references are synthetic.
            Index::Object row{i%80,name,L"Имя "+std::to_wstring(i%391),{},{}};
            if(i)row.parent=position-1;
            if(position>3 && i%4==0)row.references={position-3,position-1};
            input.objects.push_back(std::move(row));
        }
        ++owners;
    }
    assert(owners==556 && input.objects.size()==51304);
    auto src=std::make_shared<const Index::Snapshot>(std::move(input));
    Index serial(src,{Index::prepare(*src,0,src->objects.size(),{})},{});
    assert(!serial.affected({0},0));
    // Independent vector-of-vectors oracle, including empty and duplicate edges.
    auto checkGraph=[](const Index& idx){
        auto& rows=idx.source->objects;
        std::vector<Index::Positions> parents(rows.size()),references(rows.size());
        for(unsigned i=0;i<rows.size();++i){
            if(rows[i].parent)parents.at(*rows[i].parent).push_back(i);
            for(auto target:rows[i].references)references.at(target).push_back(i);
        }
        for(unsigned i=0;i<rows.size();++i){
            auto p=idx.children[i],r=idx.reverse[i];
            assert(std::equal(p.begin(),p.end(),parents[i].begin(),parents[i].end()));
            assert(std::equal(r.begin(),r.end(),references[i].begin(),references[i].end()));
        }
    };
    checkGraph(serial);
    for(auto& [type,props]:src->fields){
        for(auto& field:props){
            auto v=serial.property(type,field.name);
            auto original=data594::inherited(type,field.name);
            assert(v && original && v->owner==original->owner && v->offset==original->offset && v->width==original->width);
        }
        assert(!serial.property(type,"<absent>"));
    }
    std::cout<<"fields,"<<fields<<",owners,"<<owners<<",rows,"<<src->objects.size()<<"\n";
    for(unsigned workers:{1u,2u,4u,8u}){
        accel17::Pool pool(workers);
        for(unsigned sample=0;sample<5;++sample){
            auto a=Clock::now();
            std::vector<std::future<Index::Part>> jobs;
            for(unsigned k=0;k<workers;++k)
                jobs.push_back(pool.submit({},false,[src,k,workers]{
                    return Index::prepare(*src,src->objects.size()*k/workers,src->objects.size()*(k+1)/workers,{});
                }));
            std::vector<Index::Part> parts;
            for(auto& job:jobs)parts.push_back(job.get());
            auto b=Clock::now();
            Index index(src,std::move(parts),{});
            auto c=Clock::now();
            assert(index.byId==serial.byId && index.byType==serial.byType && index.byName==serial.byName);
            assert(index.children==serial.children && index.reverse==serial.reverse);
            for(auto& [key,v]:index.byId)for(auto i:v)assert(src->objects.at(i).id==key);
            using Ms=std::chrono::duration<double,std::milli>;
            std::cout<<"workers,"<<workers<<","<<Ms(b-a).count()<<","<<Ms(c-a).count()<<"\n";
        }
    }
    Index::Snapshot fixture;
    fixture.objects={{3,"a",L"x",{},{2,2}},{3,"b",L"x",0,{}},{4,"a",L"y",{},{1}},{5,"b",L"z",{},{}}};
    fixture.complete=true;
    auto s=std::make_shared<const Index::Snapshot>(fixture);
    Index test(s,{Index::prepare(*s,0,4,{})},{});
    checkGraph(test);
    assert(test.affected({2,2},0).value()==Index::Positions({0,1,2}));
    assert(!test.affected({4},0) && !test.affected({0},1));
    fixture.objects[0].references.push_back(4);
    try{Index::prepare(fixture,0,4,{});return 3;}catch(const std::invalid_argument&){}
    accel17::Ticket ticket{std::make_shared<std::atomic<uint64_t>>(7),6};
    try{Index::prepare(*s,0,4,ticket);return 4;}catch(const std::runtime_error&){}
    return 0;
}
