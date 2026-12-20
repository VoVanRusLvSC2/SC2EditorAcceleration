#pragma once
#include "config.hpp"

namespace trial {
struct Sample21 {
    std::string prefix;
    uint64_t taken=0,offered=0,strings=0,built=0,peak=0,requested=0,cycles=0;
    explicit Sample21(const app::W& name):prefix(
        name==L"UI"?"layout21-":name==L"Triggers"?"trigger21-":"data21-"){}
    void observe(const std::string& event,const std::string& values){
        if(event.compare(0,prefix.size(),prefix)!=0)return;
        auto at=values.find(',');
        app::require(at!=values.npos && at>0 && at+1<values.size() &&
            values.find(',',at+1)==values.npos && values.find_first_not_of("0123456789,")==values.npos,
            "Missing CPU page counters");
        auto first=std::stoull(values.substr(0,at)),second=std::stoull(values.substr(at+1));
        if(event==prefix+"pages"){taken+=first;offered+=second;}
        if(event==prefix+"storage"){strings+=first;built+=second;}
        if(event==prefix+"peak"){
            peak=(std::max)(peak,first);requested=(std::max)(requested,second);
        }
        if(event==prefix+"cycles")cycles+=second;
    }
    bool consumed(unsigned workers)const{
        return taken && taken<=built && built<=offered && peak && peak<=workers &&
            requested && requested<=workers && strings<=taken*256 && cycles;
    }
    void emit(std::ostream& out,const std::string& suffix={})const{
        auto value=[&](const char* name,uint64_t n){out<<"cpu21_"<<name<<suffix<<','<<n<<'\n';};
        value("pages_used",taken);value("pages_built",built);value("pages_offered",offered);
        value("capacity_used",strings);value("peak",peak);value("requested",requested);value("cycles",cycles);
    }
};
}
