#pragma once
#include "config.hpp"
#include "catalog/routes019.h"
#ifdef SC2_V20
#include "profile020.hpp"
#endif
namespace reports019 {
using namespace app;
inline std::string asciiScenario(const W& input){
    std::string result;
    for(auto c:input){require(c<128,"Invalid scenario");result+=char(c);}
    return result;
}
// These are aggregate exports. Different unwind fragments can be present in
// one stack, so never sum their inclusive counts or extrapolate wall times.
inline int historical(const W& name,const Path& source,std::ostream& out){
    std::ifstream in(source);
    std::string line,scenario=asciiScenario(name);
    require(std::getline(in,line) && line=="scenario,rva,total,image_stacks,inclusive,self,innermost",
        "Missing 98745 hot.csv");
    out<<"# archived profile only, inclusive counts overlap\nscenario,fragment,owner,target,total,inclusive,self,innermost\n";
    unsigned count=0;
    while(std::getline(in,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        unsigned frag,total,stacks,inclusive,self,inner;
        std::string label,extra;
        require((row>>label>>std::hex>>frag>>std::dec>>total>>stacks>>inclusive>>self>>inner) &&
            !(row>>extra) && scenario==label && total && stacks<=total && inclusive<=total &&
            self<=total && inner<=total,"Malformed or different archived scenario");
        auto target=opening019::lookup(frag);
        if(!target)continue;
        out<<scenario<<",0x"<<std::hex<<frag<<",0x"<<target->first<<std::dec<<','<<target->label<<','
           <<total<<','<<inclusive<<','<<self<<','<<inner<<'\n';
        ++count;
    }
    require(in.eof() && count,"No matching opening sites");
    return 0;
}
inline int stacks(const W& name,const Path& source,std::ostream& out){
    auto scenario=asciiScenario(name);
    require(scenario=="Startup" || scenario=="MapOpen","Trace20 requires Startup or MapOpen");
    std::ifstream in(source);
    std::string line;
    unsigned samples=0,main=0;
#ifdef SC2_V20
    reports020::Activation paths;
    std::vector<uint32_t> frames;
#endif
    std::map<uint32_t,std::pair<unsigned,unsigned>> counts;
    while(std::getline(in,line)){
        std::istringstream row(line);
        std::string phase;
        unsigned ui=0;
        require((row>>phase>>ui) && ui<=1 && (phase=="Startup" || phase=="MapOpen"),"Bad stack");
        if(phase!=scenario)continue;
        ++samples;main+=ui;
#ifdef SC2_V20
        frames.clear();
#endif
        std::set<uint32_t> seen;
        for(std::string token;row>>token;){
            size_t end=0;
            auto rva=std::stoul(token,&end,16);
            require(end==token.size() && rva && rva<0x34e3000,"Invalid image RVA");
#ifdef SC2_V20
            if(ui)frames.push_back(rva);
#endif
            if(auto r=opening019::lookup(rva))seen.insert(r->first);
        }
#ifdef SC2_V20
        if(ui)paths.sample(frames);
#endif
        for(auto id:seen){++counts[id].first;counts[id].second+=ui;}
    }
    require(samples && in.eof(),"Missing archived stacks");
#ifdef SC2_V20
    paths.print(out);
#endif
    out<<"# archived "<<scenario<<" samples="<<samples<<" main="<<main<<", inclusive counts overlap\n"
       <<"target,rva,all_threads,main_thread\n";
    for(auto& [id,c]:counts)
        out<<opening019::lookup(id)->label<<",0x"<<std::hex<<id<<std::dec<<','<<c.first<<','<<c.second<<'\n';
    return 0;
}
}
