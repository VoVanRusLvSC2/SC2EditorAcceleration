#pragma once
#include "files.hpp"
#include <cmath>
#ifdef SC2_V22
#include "sample022.hpp"
#endif

namespace app::pilot {
using Log=std::map<std::string,std::string>;
inline Log read(const Path& folder){
    std::ifstream in(folder/L"trial.csv");
    std::string line;
    require(std::getline(in,line) && line=="key,value","Missing trial log");
    Log r;
    while(std::getline(in,line)){
        auto n=line.find(',');
        require(n!=line.npos && n!=0,"Malformed trial log");
        auto key=line.substr(0,n);
        if(key=="menu_matches"){require(line.substr(n+1)=="1","Ambiguous command");continue;}
        require(r.emplace(key,line.substr(n+1)).second,"Duplicate field");
    }
    require(in.eof() && r["complete"]=="1" && !r.count("error"),"Interrupted trial");
    return r;
}
inline double number(const Log& r,const char* key){
    size_t n=0;
    auto& s=r.at(key);
    auto v=std::stod(s,&n);
    require(n==s.size() && std::isfinite(v) && v>=0,"Bad sample");
    return v;
}
inline bool launcherOnly(const Log& r){
    bool map=false,index=false,third=false,queued=false,other=false;
    std::istringstream input(r.at("features"));
    std::string option;
    while(input>>option){
        if(option=="map-open")map=true;
        else if(option=="startup-index")index=true;
        else if(option=="map-3")third=true;
        else if(option=="map-io")queued=true;
        else other=true;
    }
    require(!queued || map,"Queued reads without map-open");
    if(!map && !index && !third)return false;
    const auto workers=number(r,"workers");
    require(workers==1 || workers==2 || workers==4 || workers==8 || workers==12 || workers==16,
            "Unsupported startup worker count");
    require(!third || (map && index && workers>=4),"Invalid third-lane candidate");
    require(r.count("runner_sha256") && r.at("runner_sha256").size()==64 &&
            r.at("runner_sha256").find_first_not_of("0123456789abcdef")==std::string::npos,"Unidentified runner");
    std::set<unsigned> lanes;
    auto read=[&](const std::string& prefix,double limit){
        auto field=[&](const char* suffix){
            auto key=prefix+suffix;
            require(r.count(key)!=0,"Missing preload evidence");
            return number(r,key.c_str());
        };
        auto bytes=field("_bytes"),lane=field("_lane"),end=field("_end_ms");
        require(field("_complete")==1 && bytes>0 && bytes<=limit && field("_regions")>0 &&
                lane>=1 && lane<=workers && lane<=(third?3:2) && lane==std::floor(lane) &&
                end>0 && end<=number(r,"text_ms"),"Incomplete or late startup job");
        if(queued && prefix=="preload_map"){
            auto requests=field("_submitted"),depth=field("_depth"),pending=field("_pending");
            auto peak=field("_pending_depth");
            for(auto value:{requests,depth,pending,peak})require(std::floor(value)==value,"Invalid request count");
            require(requests>=field("_regions") && requests<=bytes && depth==std::min(4.0,requests) &&
                    pending<=requests && peak>=2 && peak<=pending && peak<=depth,
                    "No overlapping pending map requests");
        }
        lanes.insert(unsigned(lane));
    };
    if(map)read("preload_map",8*MiB);
    if(index){
        read("preload_index",16*MiB);
        read("preload_runtime",16*MiB);
    }
    require(!third || lanes.size()==3,"Third lane not observed");
    return !other;
}
inline void checkBinding(const Log& r,bool expected){
    const auto flag=expected?"1":"0";
    require(r.at("extension")==flag && r.at("extension_ready")==flag,"Unexpected DLL state");
}
inline void sameCandidate(const Log& a,const Log& b){
    for(auto key:{"runner_sha256","dll_sha256","extension","workers","mode","features"})
        require(a.count(key)==b.count(key) && (!a.count(key) || a.at(key)==b.at(key)),"Mixed candidates");
}
// Only primary trials can supply evidence for the three-map window matrix.
// The ordinary pilot reader remains available for archived, older logs.
inline void openingProof(const Log& r){
    require(r.count("action_proof") && r.at("action_proof")=="1" &&
            r.at("isolated")=="0" && r.at("diagnostic")=="0","No primary action proof");
    checkBinding(r,r.at("mode")!="Original" && !launcherOnly(r));
    require(r.count("runner_sha256") && r.at("runner_sha256").size()==64 &&
            r.at("runner_sha256").find_first_not_of("0123456789abcdef")==std::string::npos,"Invalid runner");
    auto integral=[&](const char* key,double limit){
        auto v=number(r,key);
        require(v==std::floor(v) && v<=limit,"Bad count");
        return v;
    };
    auto tree=r.at("scenario")=="UI" || r.at("scenario")=="Triggers";
    auto levels=integral("expanded_levels",4);
    require(tree?levels>0:levels==0,"Invalid branch evidence");
    require(integral("primary_rows",500000)>levels && integral("panel_units",4294967295.0)>0,
            "Missing selected content or panel");
    if(r.at("scenario")=="Triggers")
        require(integral("trigger_active_panels",2)>0,"No active Trigger panel");
    const auto selected=number(r,"selection_checkpoint_ms"),draw=number(r,"composition_ms");
    require(number(r,"reply_ms")<=selected && std::abs(selected+draw-number(r,"action_ms"))<0.01,
            "Missing selection or composition time");
    require(number(r,"module_begin_tick")>0 &&
            number(r,"module_begin_tick")<=number(r,"action_begin_tick") &&
            number(r,"action_begin_tick")<=number(r,"action_end_tick"),"Invalid command interval");
}
inline void validate(const Log& r){
    if(r.count("action_proof"))openingProof(r);
    require(!r.count("diagnostic") || r.at("diagnostic")=="0","Diagnostic timings excluded");
    if(r.count("ui_messages")){
        auto warnings=r.at("ui_messages");
        require((warnings=="0" && !r.count("ui_message_count") && !r.count("ui_message_sha256")) ||
                (warnings=="1" && r.at("scenario")=="UI" && number(r,"ui_message_count")>0 &&
                 r.at("ui_message_sha256").size()==64),"Invalid UI warning evidence");
    }
    require(r.at("complete")=="1" && r.at("unchanged")=="1","Unconfirmed map");
    require(r.at("editor_sha256")==supported && r.at("map_sha256").size()==64 &&
            r.at("sample_sha256").size()==64,"Missing content check");
    require(r.at("load_ok")=="1" && number(r,"load_peak_pct")<=25,"External CPU >25%");
    require(number(r,"reply_ms")>0 && number(r,"text_ms")>0 &&
            number(r,"action_ms")>=number(r,"reply_ms") &&
            number(r,"workflow_ms")+1>=number(r,"text_ms")+number(r,"action_ms"),"Incomplete times");
    auto& scenario=r.at("scenario");
    require(scenario=="UI" || scenario=="Triggers" || scenario=="Data" ||
            scenario=="Actors" || scenario=="Models","Wrong target");
    if(scenario=="Actors" || scenario=="Models")
        require(r.at("initial_sha256").size()==64 && number(r,"data_before_ms")>0,"Missing Units");
    if(r.at("mode")=="Original"){
        require(r.at("extension")=="0" && r.at("workers")=="0" && r.at("features").empty(),"Non-stock original");
        for(const auto& item:r)require(item.first.rfind("preload_",0)!=0,"Preload on original");
    }else{
        if(launcherOnly(r)){
            checkBinding(r,false);
            // These arms measure launch/workflow only. They are never DLL
            // activation evidence and cannot enter the five-window gate.
            require(r.at("mode")=="Experimental" && r.at("extension")=="0" &&
                    !r.count("dll_sha256") && r.at("activated")=="0","Invalid launcher-only arm");
            return;
        }
        require((r.at("mode")=="Performance" || r.at("mode")=="Maximum" || r.at("mode")=="Experimental") &&
            !r.at("features").empty() && r.at("extension")=="1" &&
            r.at("dll_sha256").size()==64 && r.at("activated")=="1","No module activation evidence");
        const bool tree=scenario=="UI" || scenario=="Triggers";
        bool priorIndexUsed=false;
#ifdef SC2_V22
        const auto& flags22=r.at("features");
        if(flags22.find(tree?"tree22":"open22")!=std::string::npos){
            trial::Sample22 sample(scenario);
            sample.fields([&](const char* key,uint64_t& n){
                n=trial::Sample22::value(r.at(std::string("open22_")+key));
            });
            const auto workers=number(r,"workers");
            require(workers>=1 && workers<=16 && std::floor(workers)==workers &&
                r.at("acceleration_version")==releaseAscii && r.at("image22")=="1" &&
                sample.applied(flags22.find("pack22")!=std::string::npos,unsigned(workers)),
                "Missing checked 0.22 operations for this window");
        }
#endif
#ifdef SC2_V21
        if(r.at("features").find("cpu21")!=std::string::npos){
            auto used=number(r,"cpu21_pages_used"),built=number(r,"cpu21_pages_built");
            auto offered=number(r,"cpu21_pages_offered"),capacity=number(r,"cpu21_capacity_used");
            auto peak=number(r,"cpu21_peak"),requested=number(r,"cpu21_requested"),cycles=number(r,"cpu21_cycles");
            for(auto n:{used,built,offered,capacity,peak,requested,cycles})
                require(n>=0 && std::isfinite(n) && n==std::floor(n),"Invalid CPU page metric");
            require(r.at("acceleration_version")==releaseAscii &&
                r.at("features").find(tree?"tree-flow19":"data-flow19")!=std::string::npos &&
                used>0 && used<=built && built<=offered && capacity<=used*256 &&
                peak>0 && peak<=number(r,"workers") && requested>0 && requested<=number(r,"workers") &&
                cycles>0,"No consumed CPU pages during the opening");
        }
#endif
#ifdef SC2_V20
        const auto& enabled20=r.at("features");
        const auto target20=scenario=="Triggers"?"trigger20":scenario=="UI"?"layout20":"column20";
        if(enabled20.find(target20)!=std::string::npos){
            require(enabled20.find("apply20")!=std::string::npos && r.at("image20")=="1" &&
                    r.at("acceleration_version")==releaseAscii,"Unverified 0.20 candidate");
            const auto checked=number(r,"checked20"),served=number(r,"served20");
            require(checked>0 && served>0 && checked==std::floor(checked) && served==std::floor(served),
                    "No checked and applied 0.20 reads");
            if(!tree){
                require(number(r,"requests20")>=checked+served,"Unaccounted column reads");
                if(enabled20.find("data-pages20")!=std::string::npos)
                    require(number(r,"ready20")>0 && number(r,"packed20")>0 && number(r,"packed20")<=served,
                            "No packed page consumed for an applied read");
            }
        }
#endif
#ifdef SC2_V19
        if(!tree && r.at("features").find("data-width19")!=std::string::npos){
            auto hits=number(r,"width_served"),requests=number(r,"width_requests");
            require(hits>0 && std::floor(hits)==hits && std::floor(requests)==requests &&
                    requests>=hits+17,"No confirmed width reuse during opening");
        }
        if(r.at("features").find(tree?"tree-flow19":"data-flow19")!=std::string::npos){
            auto hits=number(r,"flow_hits"),stored=number(r,"flow_stored");
            auto queued=number(r,"labels_queued"),staged=number(r,"labels_staged");
            auto carried=number(r,"labels_carried");
            auto indexed=number(r,tree?"parallel_caption_hits":"pool_cell_hits");
            auto peak=number(r,"peak_index_workers");
            for(auto n:{hits,stored,queued,staged,carried,indexed,peak})
                require(std::floor(n)==n,"Invalid label counter");
            require(r.at("features").find("opening-pool")!=std::string::npos &&
                    peak>0 && peak<=number(r,"workers") && queued>=256 && queued<=staged &&
                    staged==stored && (tree?carried==0:true),"No verified opening batch");
            priorIndexUsed=!tree && carried>0;
            require(indexed>0 || priorIndexUsed,"No worker-prepared labels consumed");
        }
#endif
        if(!tree && r.at("features").find("data-local")!=std::string::npos)
            require(r.count("local_grid") && r.at("local_grid")=="1","Missing early local Data binding");
        if(tree && r.at("features").find("tree-compact")!=std::string::npos)
            require(r.count("compact_rows") && r.count("compact_reused") && number(r,"compact_rows")>0 &&
                    number(r,"compact_rows")>=number(r,"compact_reused"),"Inactive compact tree");
        if(tree && r.at("features").find("tree-compact")!=std::string::npos &&
           r.at("features").find("tree-pages")!=std::string::npos &&
           r.at("features").find("captions")!=std::string::npos &&
           r.at("features").find("opening-pool")!=std::string::npos)
            require(r.count("packed_labels") && r.count("packed_queued") &&
                    number(r,"packed_queued")>=512 && number(r,"packed_labels")>=number(r,"packed_queued") &&
                    number(r,"packed_queued")<=number(r,"labels_queued"),"No packed tree batch");
        if(tree && r.at("features").find("tree-prev")!=std::string::npos)
            require(r.count("logical_hits") && r.count("logical_reads") &&
                    number(r,"logical_hits")>0 && number(r,"logical_hits")<=number(r,"logical_reads"),
                    "No virtual previous sibling during opening");
        if(scenario=="Triggers" && r.at("features").find("trigger-height")!=std::string::npos)
            require(r.count("deferred_heights") && r.count("height_writes") &&
                    number(r,"deferred_heights")>0 && number(r,"deferred_heights")<=number(r,"height_writes"),
                    "No hidden height at first submission");
        if(tree && r.at("features").find("tree-level")!=std::string::npos)
            require(number(r,"remaining_virtual")>0,"No selective tree sort");
        if((scenario=="Actors" || scenario=="Models") && r.at("features").find("data-fill")!=std::string::npos)
            require(number(r,"category_font_hits")>0,"No font reuse during category fill");
        if(r.at("features").find("opening-pool")!=std::string::npos){
            require(number(r,"peak_index_workers")>0,"No index workers during opening");
            require(priorIndexUsed || number(r,tree?"parallel_caption_hits":"pool_cell_hits")>0,"No opening index reuse");
        }
        if(tree && r.at("features").find("captions")!=std::string::npos)
            require(number(r,"parallel_caption_hits")>0,"No parallel caption reuse");
        if(!tree && r.at("features").find("data-runs")!=std::string::npos)
            require(r.count("range_hits") && r.count("range_checks") &&
                    number(r,"range_hits")>0 && number(r,"range_checks")==0,
                    "No additional offscreen rectangle reuse");
        if(r.at("features").find(tree?"tree-stage":"data-stage")!=std::string::npos){
            const auto used=number(r,"taken_pages"),offered=number(r,"staged_pages");
            require(used>0 && used<=offered && std::floor(used)==used && std::floor(offered)==offered,
                    "No worker page consumed during opening");
        }
        if(!tree && r.at("features").find("data-bands")!=std::string::npos)
            require(r.count("retired_bands") && r.count("reused_bands") &&
                    number(r,"retired_bands")>=8 && number(r,"reused_bands")>0 &&
                    number(r,"reused_bands")<=number(r,"retired_bands"),
                    "No confirmed background grid recycling within the action");
        if(!tree && r.at("features").find("data-reuse")!=std::string::npos){
            // Exact text alone can avoid a second job for a mostly unique
            // catalog. Never count partial reuse as a completed pass.
            require(r.at("features").find("data-snapshot")!=std::string::npos &&
                    r.count("display_reused_rows") && r.count("display_indexed_reused_rows") &&
                    number(r,"display_queued_rows")>=1024 &&
                    number(r,"display_ready_rows")<=number(r,"display_queued_rows") &&
                    number(r,"display_reused_rows")>=1024 &&
                    number(r,"display_indexed_reused_rows")<=number(r,"display_reused_rows"),
                    "No complete display reuse in this action");
        }else if(!tree && r.at("features").find("data-snapshot")!=std::string::npos)
            require(number(r,"display_queued_rows")>=number(r,"display_ready_rows") &&
                    number(r,"display_ready_rows")>0,"No prepared display index");
        if((scenario=="UI" || scenario=="Triggers") && r.at("features").find("tree-local")!=std::string::npos)
            require(r.at("local_tree")=="1","Inactive local tree observer");
        if((scenario=="UI" || scenario=="Triggers") && r.at("features").find("tree-inserts")!=std::string::npos)
            require(number(r,"virtual_inserts")>0,"Inactive tree experiment");
    }
}
inline void same(const Log& a,const Log& b){
    for(auto key:{"scenario","map_sha256","sample_sha256","editor_sha256"})
        require(a.at(key)==b.at(key),"Different document, scenario or result");
    for(auto key:{"runner_sha256","ui_messages","ui_message_count","ui_message_sha256",
                  "action_proof","primary_rows","panel_units","expanded_levels"})
        require(a.count(key)==b.count(key) && (!a.count(key) || a.at(key)==b.at(key)),"Different runner, warnings or selected content");
    if(a.at("scenario")=="Models" || a.at("scenario")=="Actors")
        require(a.at("initial_sha256")==b.at("initial_sha256"),"Units mismatch");
}
struct Stats {double median,p95;};
inline Stats stats(std::vector<double> v){
    require(!v.empty(),"Missing times");
    std::sort(v.begin(),v.end());
    auto n=v.size();
    return {(v[(n-1)/2]+v[n/2])/2,v[(95*n+99)/100-1]};
}
// Input order is original, candidate for every pair, regardless of launch order.
// A pilot samples UI labels. It can disqualify an arm but never certify a release.
inline int compare(const Words& folders){
    require(!folders.empty() && folders.size()%2==0,"Pass pairs of Original and candidate folders");
    std::vector<std::array<Log,2>> pairs;
    std::set<std::string> runs;
    bool alternating=true,first=false;
    for(size_t i=0;i<folders.size();i+=2){
        std::array<Log,2> pair{read(folders[i]),read(folders[i+1])};
        for(auto& log:pair){
            validate(log);
            require(runs.insert(log.at("start_utc")).second,"Duplicate launch");
        }
        auto& a=pair[0];auto& b=pair[1];
        require(a.at("mode")=="Original" && b.at("mode")!="Original","Wrong arm order");
        same(a,b);
        auto order=std::stoull(a.at("start_utc"))<std::stoull(b.at("start_utc"));
        if(!pairs.empty()){
            same(pairs.front()[0],a);
            sameCandidate(pairs.front()[1],b);
            if(order==first)alternating=false;
        }
        first=order;
        pairs.push_back(std::move(pair));
    }
    std::cout<<"phase,pairs,original_median,candidate_median,speedup,original_p95,candidate_p95\n";
    bool worse=false;
    for(auto key:{"text_ms","data_before_ms","action_ms","workflow_ms"}){
        if(!pairs.front()[0].count(key))continue;
        std::vector<double> a,b;
        for(auto& pair:pairs){a.push_back(number(pair[0],key));b.push_back(number(pair[1],key));}
        auto x=stats(a),y=stats(b);
        worse|=y.median>x.median || y.p95>x.p95;
        std::cout<<key<<","<<a.size()<<","<<x.median<<","<<y.median<<","<<x.median/y.median
                 <<","<<x.p95<<","<<y.p95<<"\n";
    }
    std::cout<<"PILOT ONLY. alternating="<<alternating<<" worse="<<worse<<" gate_eligible=0\n";
    return worse?4:0;
}
}
