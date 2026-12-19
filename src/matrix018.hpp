#pragma once
#include "compare.hpp"
#include <sstream>
#include <iomanip>

namespace app::pilot {
using Pair=std::array<Log,2>;
using Maps=std::map<std::string,std::string>;
inline constexpr const char* windows[]={"Data","Actors","Models","UI","Triggers"};
inline uint64_t stamp(const Log& r){
    const auto& s=r.at("start_utc");
    require(!s.empty() && s[0]!='0' && s.find_first_not_of("0123456789")==s.npos,"Bad launch time");
    return std::stoull(s);
}
inline bool sha(const std::string& s){
    return s.size()==64 && s.find_first_not_of("0123456789abcdef")==s.npos;
}
inline void windowPair(const Pair& p){
    auto& a=p[0];auto& b=p[1];
    for(auto& log:p){
        require(log.count("action_proof"),"Missing first-action proof in matrix");
        validate(log);
        require(sha(log.at("sample_sha256")) && sha(log.at("map_sha256")),"Unknown fixture or digest");
        auto category=log.at("scenario")=="Models" || log.at("scenario")=="Actors";
        if(category)require(sha(log.at("initial_sha256")),"Bad initial digest");
        double expected=number(log,"text_ms")+number(log,"action_ms")+(category?number(log,"data_before_ms"):0);
        require(number(log,"workflow_ms")+0.01>=expected,"Workflow excludes a phase");
    }
    require(a.at("mode")=="Original" && b.at("mode")!="Original" && b.at("extension")=="1" &&
            b.count("dll_sha256") && sha(b.at("dll_sha256")),"Window matrix requires a DLL candidate");
    require(b.at("workers")=="1" || b.at("workers")=="2" || b.at("workers")=="4" ||
            b.at("workers")=="8" || b.at("workers")=="12" || b.at("workers")=="16","Unverified worker count");
    same(a,b);
}
inline void phaseRows(const Pair& pair,std::ostream& out){
    // Unlike pair-report, rows here are disjoint elapsed intervals. CPU is
    // reported separately and never added to elapsed time.
    struct Split {
        double before,creation,registration,document,paint,units,other,reply,selection,composition,cpu;
    };
    auto split=[](const Log& r){
        const double before=number(r,"create_begin_ms"),created=number(r,"created_ms"),
                     observe=number(r,"observer_ms"),doc=number(r,"text_confirmed_ms"),
                     text=number(r,"text_ms"),reply=number(r,"reply_ms"),
                     selected=number(r,"selection_checkpoint_ms"),draw=number(r,"composition_ms"),
                     action=number(r,"action_ms"),workflow=number(r,"workflow_ms"),
                     from=number(r,"command_process_cpu_ms"),to=number(r,"action_process_cpu_ms");
        const bool category=r.at("scenario")=="Models" || r.at("scenario")=="Actors";
        const double units=category?number(r,"data_before_ms"):0;
        require(before<=created && created<=observe && observe<=doc && doc<=text &&
                reply<=selected && selected<=action && to>=from,"Unordered phase boundaries");
        const auto other=workflow-text-units-action;
        require(other>=-0.01 && std::abs(selected+draw-action)<0.01,"Unbalanced phase times");
        return Split{before,created-before,observe-created,doc-observe,text-doc,units,
                     (std::max)(0.,other),reply,selected-reply,draw,to-from};
    };
    auto a=split(pair[0]),b=split(pair[1]);
    auto row=[&](const char* name,double x,double y){
        out<<pair[0].at("scenario")<<','<<name<<','<<x<<','<<y<<','<<y-x<<'\n';
    };
    row("launcher",a.before,b.before);
    row("create_process",a.creation,b.creation);
    row("until_observer",a.registration,b.registration);
    row("observer_to_document",a.document,b.document);
    row("document_to_text_paint",a.paint,b.paint);
    if(a.units)row("units",a.units,b.units);
    row("between_commands",a.other,b.other);
    row("to_control",a.reply,b.reply);
    row("selection_and_panel",a.selection,b.selection);
    row("composition",a.composition,b.composition);
    row("process_cpu_separate",a.cpu,b.cpu);
}
// A single pass is descriptive. Validate raw logs before emitting any timings.
inline int pairReport(const std::string& map,const std::vector<Pair>& pairs,std::ostream& out,bool phases=false){
    require(sha(map) && pairs.size()==std::size(windows),"Expected exactly five window pairs");
    std::ostringstream rows;
    rows<<std::fixed<<std::setprecision(4);
    uint64_t last=0;
    bool slower=false;
    for(size_t i=0;i<pairs.size();++i){
        auto& p=pairs[i];
        auto& a=p[0];auto& b=p[1];
        windowPair(p);
        require(a.at("scenario")==windows[i] && a.at("map_sha256")==map,"Wrong window or map");
        sameCandidate(pairs.front()[1],b);
        auto x=stamp(a),y=stamp(b);
        require((std::min)(x,y)>last && (i%2?y<x:x<y),"Unexpected launch order or repeated run");
        last=(std::max)(x,y);
        const auto category=i==1 || i==2;
        if(phases)phaseRows(p,rows);
        auto phase=[&](const char* key){
            double orig=number(a,key),cand=number(b,key);
            require(orig>0 && cand>0,"Empty phase");
            if(!phases)rows<<windows[i]<<','<<(x<y?"Original":releaseAscii)<<','<<key<<','<<orig<<','<<cand<<','
                <<cand-orig<<','<<(cand/orig-1)*100<<','<<orig/cand<<'\n';
            slower|=cand>orig;
        };
        phase("text_ms");
        if(category)phase("data_before_ms");
        phase("action_ms");
        phase("workflow_ms");
    }
    out<<"# "<<releaseAscii<<" pilot only, one pair per window, gate_eligible=0\n"
       <<"# map_sha256="<<map<<" workers="<<pairs.front()[1].at("workers")
       <<" dll_sha256="<<pairs.front()[1].at("dll_sha256")<<"\n"
       <<(phases?"scenario,phase,original_ms,candidate_ms,delta_ms\n":
          "scenario,first,phase,original_ms,candidate_ms,delta_ms,change_pct,speedup\n")
       <<rows.str();
    return slower?4:0;
}
inline int pairFolders(const Path& map,const Path& root,bool phases=false){
    Handle lock(readLock(map));
    require(bool(lock),"Unreadable fixture");
    std::vector<Pair> pairs;
    for(const auto& item:fs::directory_iterator(root))
        require(!item.is_directory() || std::any_of(std::begin(windows),std::end(windows),[&](const char* w){
            return item.path().filename()==Path(std::string(w)+"-1");
        }),"Unexpected folder in single-pair suite");
    for(auto window:windows){
        auto path=root/(std::string(window)+"-1");
        pairs.push_back({read(path/L"original"),read(path/L"candidate")});
    }
    return pairReport(digest(lock.value),pairs,std::cout,phases);
}
inline int matrix(const Maps& maps,std::vector<Pair> pairs,std::ostream& out){
    require(maps.size()==3 && !pairs.empty(),"Three distinct fixtures and paired trials required");
    using Cell=std::vector<const Pair*>;
    std::map<std::string,std::map<std::string,Cell>> cells;
    auto first=[](const Pair& p){return (std::min)(stamp(p[0]),stamp(p[1]));};
    std::sort(pairs.begin(),pairs.end(),[&](const auto& a,const auto& b){return first(a)<first(b);});
    uint64_t last=0;
    for(const auto& p:pairs){
        auto& a=p[0];auto& b=p[1];
        windowPair(p);
        require(maps.count(a.at("map_sha256"))!=0,"Unknown fixture");
        sameCandidate(pairs.front()[1],b);
        auto x=stamp(a),y=stamp(b);
        require(x!=y && first(p)>last,"Interleaved or reused trials");
        last=(std::max)(x,y);
        auto& cell=cells[a.at("scenario")][a.at("map_sha256")];
        if(!cell.empty()){
            same(cell.front()->at(0),a);
            require((stamp(cell.back()->at(0))<stamp(cell.back()->at(1)))!=(x<y),"Pairs do not alternate");
        }
        cell.push_back(&p);
    }
    bool incomplete=false,regression=false,miss=false;
    out<<"scenario,map,phase,pairs,stock_median,test_median,speedup,stock_p95,test_p95,worse\n";
    for(auto window:windows){
        std::vector<double> ratios;
        for(auto& [sha256,name]:maps){
            const auto& group=cells[window][sha256];
            incomplete|=group.size()<20;
            if(group.empty()){
                out<<window<<","<<name<<",missing,0,,,,,,\n";continue;
            }
            for(auto key:{"text_ms","data_before_ms","action_ms","workflow_ms"}){
                if(!group.front()->at(0).count(key))continue;
                std::vector<double> a,b;
                for(auto p:group){a.push_back(number(p->at(0),key));b.push_back(number(p->at(1),key));}
                auto x=stats(a),y=stats(b);
                bool worse=y.median>x.median || y.p95>x.p95;
                regression|=worse;
                double ratio=x.median/y.median;
                require(std::isfinite(ratio),"Invalid ratio");
                if(std::string(key)=="action_ms")ratios.push_back(ratio);
                out<<window<<","<<name<<","<<key<<","<<group.size()<<","<<x.median<<","<<y.median
                   <<","<<ratio<<","<<x.p95<<","<<y.p95<<","<<worse<<"\n";
            }
        }
        if(ratios.size()==3){
            double ratio=stats(ratios).median;
            miss|=ratio<2;
            out<<window<<",all,median_of_ratios,,,,"<<ratio<<",,,\n";
        }
    }
    out<<"PILOT ONLY. incomplete="<<incomplete<<" regression="<<regression
       <<" target_missed="<<miss<<" gate_eligible=0\n";
    return regression?4:incomplete?5:miss?6:0;
}
inline std::vector<Pair> readSeries(const Maps& maps,const Path& root){
    std::vector<Pair> pairs;
    auto add=[&](const Path& folder,const std::string& expected){
        Pair pair{read(folder/L"original"),read(folder/L"candidate")};
        if(!expected.empty())for(auto& arm:pair)
            require(arm.at("map_sha256")==expected,"Wrong fixture in suite");
        pairs.push_back(std::move(pair));
    };
    for(const auto& entry:fs::directory_iterator(root)){
        if(!entry.is_directory())continue;
        auto map=std::find_if(maps.begin(),maps.end(),[&](const auto& m){
            return entry.path().filename()==Path(m.second);
        });
        if(map==maps.end())add(entry.path(),{});
        else{
            const auto before=pairs.size();
            for(auto& child:fs::directory_iterator(entry.path()))
                if(child.is_directory())add(child.path(),map->first);
            require(before!=pairs.size(),"Empty fixture suite");
        }
    }
    return pairs;
}
inline int matrixFolders(const Path& fixtures,const Path& root){
    Maps maps;
    for(auto name:{"DustlineJunction","NightfallEvacuation","DangerZone"}){
        auto file=fixtures/(std::string(name)+".SC2Map");
        Handle lock(readLock(file));
        require(bool(lock),"Unreadable fixture");
        maps.emplace(digest(lock.value),name);
    }
    return matrix(maps,readSeries(maps,root),std::cout);
}
}
