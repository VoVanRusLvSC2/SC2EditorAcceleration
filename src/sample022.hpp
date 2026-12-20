#pragma once
#include "config.hpp"
#include <charconv>

// Only events inside the measured action may contribute. Do not treat
// allocation, a requested worker count, or a previous tab as an applied hit.
namespace trial {
struct Sample22 {
    std::string name;
    uint64_t armed=0,used=0,offered=0,peak=0,cycles=0,serial=0,late=0;
    uint64_t same=0,probes=0,reads=0,checks=0,packed=0,fonts=0,geometry=0;
    uint64_t advisory=0,captions=0,recent=0,lanes=0,submitted=0;
    uint64_t selection=0,selectionChecks=0;
    uint64_t tree=0,params=0,local=0,indexed=0,reused=0,stored=0;
    explicit Sample22(const std::string& scenario):name(scenario){}
    static bool failure(const std::string& event){
        return event=="grid22-fallback" || event=="grid22-mismatch" || event=="tree22-fallback";
    }
    static uint64_t value(std::string_view text){
        uint64_t n=0;
        auto r=std::from_chars(text.data(),text.data()+text.size(),n);
        app::require(r.ec==std::errc{} && r.ptr==text.data()+text.size() && n<=(1ULL<<52),"Bad 0.22 metric");
        return n;
    }
    void observe(const std::string& event,const std::string& values){
        app::require(!failure(event),"0.22 control failed");
        bool ui=name=="UI",trigger=name=="Triggers";
        const std::string prefix=ui?"layout":"trigger";
        if(ui || trigger){
            if(event!=prefix+"22-reads" && event!=prefix+"19-labels" && event!=prefix+"18-index" &&
               event!=prefix+"18-captions" && event!=prefix+"18-recent")return;
        }else if(event.rfind("grid22-",0) && event!="grid16-repeat" && event!="grid16-rect")return;
        auto sep=values.find(',');
        app::require(sep!=values.npos,"Missing 0.22 metric");
        auto a=value(std::string_view(values).substr(0,sep)),b=value(std::string_view(values).substr(sep+1));
        if(event=="grid22-validated")advisory+=a;
        if(event=="grid22-selection"){selection+=a;selectionChecks+=b;}
        if(event=="grid22-start")++armed;
        if(event=="grid22-workers"){used+=a;offered+=b;}
        if(event=="grid22-cycles"){peak=(std::max)(peak,a);cycles+=b;}
        if(event=="grid22-pages"){serial+=a;late+=b;}
        if(event=="grid22-same"){same+=a;probes+=b;}
        if(event=="grid22-reads"){reads+=a;checks+=b;}
        if(event=="grid22-used"){packed+=a;fonts+=b;}
        if(event=="grid16-repeat")geometry+=b;
        if(event=="grid16-rect")geometry+=a;
        if(event==prefix+"22-reads"){++tree;params+=a;local+=b;}
        if(event==prefix+"19-labels"){reused+=a;stored+=b;}
        if(event==prefix+"18-index"){indexed+=a;lanes=(std::max)(lanes,b);}
        if(event==prefix+"18-captions"){captions+=a;submitted+=b;}
        if(event==prefix+"18-recent")recent+=a;
    }
    bool applied(bool parallel,unsigned workers)const{
        // The fast literal table (19) and the async caption index (18)
        // are independent. Only recent + indexed partition caption hits.
        if(name=="UI")return tree && !local && indexed && stored && submitted &&
            lanes && lanes<=workers && captions>=recent && indexed==captions-recent;
        if(name=="Triggers")return tree && local && !indexed && reused && reused+stored==local;
        if(selection && selectionChecks<8)return false;
        if(name=="Data" && !armed)return selection && !used && !offered && !packed && !serial && !same && !reads;
        if(!armed || (!same && !reads && !advisory) || advisory>probes || (same && probes<32) || (reads && checks<32))return false;
        if(!parallel)return serial && !used && !offered && !packed && !peak && !cycles;
        return used && used<=offered && packed && packed<=same+reads+advisory &&
               peak && peak<=workers && cycles;
    }
    // Shared field list for live measurements and for validating saved logs.
    template<class F> void fields(F visit){
        visit("armed",armed);visit("used",used);visit("offered",offered);
        visit("peak",peak);visit("cycles",cycles);visit("serial",serial);visit("late",late);
        visit("same",same);visit("probes",probes);visit("reads",reads);visit("checks",checks);
        visit("packed",packed);visit("fonts",fonts);visit("geometry",geometry);
        visit("advisory",advisory);
        visit("captions",captions);visit("recent",recent);visit("lanes",lanes);visit("submitted",submitted);
        visit("selection",selection);visit("selectionChecks",selectionChecks);
        visit("tree",tree);visit("params",params);visit("local",local);visit("indexed",indexed);
        visit("reused",reused);visit("stored",stored);
    }
    void emit(std::ostream& out,const std::string& suffix={}){
        fields([&](const char* key,uint64_t n){out<<"open22_"<<key<<suffix<<','<<n<<'\n';});
    }
};
}
