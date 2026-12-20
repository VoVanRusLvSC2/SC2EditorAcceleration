#pragma once
#include "config.hpp"
#include "catalog/routes019.h"
#include <charconv>

// Private input format produced by the P1030 extractor: one UI-thread
// sample per line, hex sampled PC then zero or more image-relative frames.
// Never infer a PC from the first return address or add inclusive counts.
namespace reports020 {
using namespace app;
struct WindowProfile {
    uint64_t count=0,withFrames=0,fill=0,column=0,overlap=0,combined=0;
    uint64_t normalize=0,prefix=0,copy=0,compare=0,textUnderData=0;
    uint64_t free24=0,free48=0,layoutSlots=0,registrySettings=0;
    static uint32_t hex(std::string_view text){
        uint32_t result=0;
        auto end=text.data()+text.size();
        auto parsed=std::from_chars(text.data(),end,result,16);
        require(!text.empty() && parsed.ec==std::errc{} && parsed.ptr==end &&
            result<0x3500000,"Expected a 98745 image-relative offset");
        return result;
    }
    void sample(std::string_view row){
        auto comma=row.find(',');
        auto pc=hex(row.substr(0,comma));
        ++count;
        if(comma!=row.npos)++withFrames;
        auto inside=[&](uint32_t a,uint32_t b){return pc>=a && pc<b;};
        const bool n=inside(0x256440,0x256603),p=inside(0x2561B0,0x256229);
        const bool c=inside(0x24ECF0,0x24ED66),t=inside(0x221FB30,0x221FB64);
        const bool a=inside(0x7106B0,0x7106C4),b=inside(0x1F39EE0,0x1F39EF8);
        normalize+=n;prefix+=p;copy+=c;compare+=t;free24+=a;free48+=b;
        bool f=false,width=false,data=false,layout=false,settings=false;
        while(comma!=row.npos){
            row.remove_prefix(comma+1);
            comma=row.find(',');
            auto ip=hex(row.substr(0,comma));
            if(auto route=opening019::lookup(ip)){
                f|=route->first==0x51C950;
                data|=route->first==0x6A2240;
            }
            width|=ip==0x63A40F;
            layout|=ip==0x70F0DF;
            settings|=ip==0x2535B7 || ip==0x2536A2 || ip==0x2536B8;
        }
        fill+=f;column+=width;overlap+=f && width;combined+=f || width;
        textUnderData+=data && (n || p || c || t);
        layoutSlots+=layout && (a || b);registrySettings+=settings;
    }
};
inline int window(const W& name,const Path& source,std::ostream& out){
    require(name==L"Data" || name==L"Actors" || name==L"Models" || name==L"UI" || name==L"Triggers",
            "Window profile needs a priority scenario");
    std::string scenario;
    for(const auto ch:name)scenario.push_back(static_cast<char>(ch)); // ASCII whitelist above
    std::ifstream in(source);
    WindowProfile w;
    std::string line;
    while(std::getline(in,line))w.sample(line);
    require(in.eof() && w.count && w.withFrames,"No sampled image stacks");
    out<<"# 98745 archived offsets, caller-supplied scenario, diagnostic only\n"
       <<"scenario,ui_samples,with_frames,fill_stack,column_stack,overlap,union_stack,"
         "normalize_pc,prefix_pc,copy_pc,compare_pc,text_pc_in_data,free24_pc,free48_pc,layout_slots_pc,settings_stack\n"
       <<scenario<<','<<w.count<<','<<w.withFrames<<','<<w.fill<<','<<w.column
       <<','<<w.overlap<<','<<w.combined<<','<<w.normalize<<','<<w.prefix<<','<<w.copy<<','<<w.compare
       <<','<<w.textUnderData<<','<<w.free24<<','<<w.free48<<','<<w.layoutSlots<<','<<w.registrySettings<<'\n';
    return 0;
}

// P1031 case numbers are inferred from paired callees. They are not event
// arguments. Match the return site together with its actual parent.
struct Activation {
    unsigned preparation=0,loop=0,lookupOrVisit=0,registryUnion=0,progress=0;
    std::array<unsigned,4> branches{};
    void sample(const std::vector<uint32_t>& stack){
        bool preparing=false,running=false,lookup=false,other=false,updating=false;
        std::array<bool,4> hit{};
        constexpr uint32_t sites[]={0x2B6F65,0x2B7339,0x2B8FD9,0x2B9ACD};
        for(size_t i=0;i<stack.size();++i){
            auto ip=stack[i];
            preparing|=ip==0x2BF6AE;
            running|=ip==0x2BF6B7;
            updating|=ip==0x2BFF2E;
            lookup|=(ip>=0x422620 && ip<0x422708) || (ip>=0x5A85A0 && ip<0x5A86C9);
            other|=(ip>=0x21D5960 && ip<0x21D5A9E) || (ip>=0xBE0880 && ip<0xBE0917);
            if(i+1<stack.size() && stack[i+1]==0x2BFF14)
                for(unsigned j=0;j<hit.size();++j)hit[j]|=ip==sites[j];
        }
        preparation+=preparing;loop+=running;lookupOrVisit+=lookup;
        registryUnion+=lookup || other;progress+=updating;
        for(unsigned j=0;j<hit.size();++j)branches[j]+=hit[j];
    }
    void print(std::ostream& out)const{
        out<<"# main preparation="<<preparation<<" event_loop="<<loop<<" progress="<<progress
           <<" lookup_or_visit="<<lookupOrVisit<<" registry_union="<<registryUnion
           <<" case9="<<branches[0]<<" case23="<<branches[1]<<" case28="<<branches[2]<<" case43="<<branches[3]<<'\n';
    }
};
}
