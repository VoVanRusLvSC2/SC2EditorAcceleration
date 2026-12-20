#pragma once
#include "matrix018.hpp"
#include "catalog/routes019.h"

namespace reports019 {
using namespace app;
using namespace app::pilot;
inline const std::vector<std::string> more={"Startup","MapOpen","Cutscenes","Browse","Terrain","AI",
    "Text","Imports","Overview","Assets","Settings","Testing","Effects","Abilities","Behaviors","Weapons","Validators"};
inline bool primary(const std::string& scenario){
    return std::find(std::begin(windows),std::end(windows),scenario)!=std::end(windows);
}
inline bool relevant(std::string group,const std::string& scenario){
    return group==scenario || group=="Shared" ||
        ((scenario=="Data" || scenario=="Actors" || scenario=="Models") && (group=="Data" || group=="Category"));
}
inline int profile(const W& input,const Path& marks,std::ostream& out){
    std::string scenario;
    for(auto c:input){require(c<128,"Invalid scenario");scenario+=char(c);}
    require(primary(scenario) || std::find(more.begin(),more.end(),scenario)!=more.end(),"Unknown scenario");
    std::map<unsigned,size_t> counts;
    unsigned direct=0,deferred=0;
    if(!marks.empty()){
        std::ifstream stream(marks);
        std::string line;
        bool verified=false;
        while(std::getline(stream,line)){
            std::istringstream row(line);
            std::string tick,event,arg;
            require(std::getline(row,tick,',') && std::getline(row,event,',') && std::getline(row,arg,','),
                "Invalid session mark");
            require(event!="route19-mismatch","Different loaded image");
            if(event=="route19-verified" && arg=="95")verified=true;
            if(event=="route19"){
                size_t used=0;
                auto id=std::stoul(arg,&used);
                auto route=opening019::lookup(id);
                require(verified && used==arg.size() && route && route->first==id,"Unknown function");
                ++counts[id];
            }
            if(event=="data19-direct")++direct;
            if(event=="data19-deferred")++deferred;
        }
        require(stream.eof() && verified,"Missing 98745 identity mark");
    }
    out<<"# 98745 "<<scenario<<(marks.empty()?" static targets, no observations":" sampled message stacks, not elapsed times")<<"\n";
    out<<"target,rva,entry_end_exclusive,chained_ranges,stack_hits\n";
    for(auto& row:opening019::routes){
        std::string label=row.label;
        if(!relevant(label.substr(0,label.find('.')),scenario))continue;
        out<<label<<",0x"<<std::hex<<row.first<<",0x"<<row.end<<std::dec<<',';
        out<<std::count_if(std::begin(opening019::fragments),std::end(opening019::fragments),
            [&](const auto& fragment){return fragment.owner==row.first;})<<',';
        if(!marks.empty())out<<counts[row.first];
        out<<'\n';
    }
    if(!marks.empty())out<<"# session direct="<<direct<<" deferred="<<deferred<<"\n";
    return 0;
}
inline bool slower(const std::vector<double>& stock,const std::vector<double>& candidate){
    auto a=stats(stock),b=stats(candidate);
    return b.median>a.median || b.p95>a.p95;
}
inline void verifyReports(){
    std::vector<double> stock(20,100),test(20,50);
    require(!slower(stock,test),"Fast candidate rejected");
    test[19]=500;
    require(!slower(stock,test),"One outlier treated as p95");
    test[18]=101;
    require(slower(stock,test),"p95 regression");
    require(stats({1.8,2.0,2.5}).median==2.0,"Median of ratios");
    std::ostringstream s;
    profile(L"Models",{},s);
    require(s.str().find("Category.sort,0x51cf10")!=std::string::npos,"Missing category route");
    std::cout<<"reports: routes, median and nearest-rank p95 OK\n";
}
inline bool proof(const Log& r){
    for(auto k:{"cold","fresh_process","action_proof","rendered","content_verified","quality_ok",
                "edit_ok","xml_ok","undo_redo_ok","save_reopen_ok","no_hang"})
        if(!r.count(k) || r.at(k)!="1")return false;
    return true;
}
inline int evaluate(bool gate,const Path& fixtures,const Path& root,std::ostream& out){
    if(!fs::is_directory(root)){
        out<<"Preview: no first-open pairs. gate_eligible=0\n";return 5;
    }
    Maps maps;
    for(auto name:{"DustlineJunction","NightfallEvacuation","DangerZone"}){
        Handle file(readLock(fixtures/(std::string(name)+".SC2Map")));
        require(bool(file),"Missing fixture for digest verification");
        maps.emplace(digest(file.value),name);
    }
    require(maps.size()==3,"Missing distinct maps");
    auto pairs=readSeries(maps,root);
    std::vector<Pair> priority;
    std::map<std::pair<std::string,std::string>,std::vector<const Pair*>> groups;
    bool complete=true,regression=false;
    std::set<uint64_t> seen;
    const Log* candidate=nullptr;
    auto first=[](const Pair& p){return (std::min)(stamp(p[0]),stamp(p[1]));};
    std::sort(pairs.begin(),pairs.end(),[&](auto& a,auto& b){return first(a)<first(b);});
    uint64_t last=0;
    for(auto& p:pairs){
        auto& a=p[0];auto& b=p[1];
        const auto& s=a.at("scenario");
        require(primary(s) || std::find(more.begin(),more.end(),s)!=more.end(),"Unknown window");
        require(maps.count(a.at("map_sha256")) && a.at("mode")=="Original" && a.at("workers")=="0" &&
                a.at("extension")=="0" && a.at("features").empty() && b.at("mode")!="Original" &&
                b.at("extension")=="1" && sha(b.at("dll_sha256")) && sha(a.at("runner_sha256")) &&
                b.at("features").find("routes19")==std::string::npos &&
                b.at("features").find("opening19")==std::string::npos,"Unknown or diagnostic configuration");
        auto x=stamp(a),y=stamp(b);
        require(seen.insert(x).second && seen.insert(y).second && first(p)>last,"Repeated or overlapping pair");
        last=(std::max)(x,y);
        same(a,b);
        for(auto& run:p){
            require(run.at("editor_sha256")==supported && sha(run.at("sample_sha256")) &&
                    run.at("unchanged")=="1" && run.at("isolated")=="0" && run.at("diagnostic")=="0" &&
                    run.at("action_proof")=="1" && number(run,"action_ms")>0 &&
                    number(run,"workflow_ms")>=number(run,"action_ms"),"Incomplete primary evidence");
            checkBinding(run,run.at("mode")!="Original");
            if(run.count("no_hang"))require(run.at("no_hang")=="1","New hang");
        }
        if(a.at("load_ok")!="1" || b.at("load_ok")!="1" ||
           number(a,"load_peak_pct")>25 || number(b,"load_peak_pct")>25){
            out<<"# excluded "<<s<<" "<<x<<" external CPU\n";continue;
        }
        if(candidate)sameCandidate(*candidate,b);else candidate=&b;
        complete&=b.count("verified_routes") && b.at("verified_routes")=="95" &&
            b.count("acceleration_version") && b.at("acceleration_version")==releaseAscii && proof(a) && proof(b) && b.at("workers")=="8" && b.at("activated")=="1";
        if(primary(s)){priority.push_back(p);continue;}
        auto& group=groups[{s,a.at("map_sha256")}];
        if(!group.empty()){
            same(group.front()->at(0),a);
            require((stamp(group.back()->at(0))<stamp(group.back()->at(1)))!=(x<y),"Unbalanced pairs");
        }
        group.push_back(&p);
    }
    int result=priority.empty()?5:matrix(maps,std::move(priority),out);
    for(auto& scenario:more)for(auto& [hash,name]:maps){
        auto& group=groups[{scenario,hash}];
        if(group.size()<20)complete=false;
        if(group.empty()){out<<scenario<<','<<name<<",missing,0\n";continue;}
        for(auto key:{"action_ms","workflow_ms"}){
            std::vector<double> a,b;
            for(auto p:group){a.push_back(number(p->at(0),key));b.push_back(number(p->at(1),key));}
            auto x=stats(a),y=stats(b);
            bool worse=slower(a,b);
            regression|=worse;
            out<<scenario<<','<<name<<','<<key<<','<<group.size()<<','<<x.median<<','<<y.median
               <<','<<x.median/y.median<<','<<x.p95<<','<<y.p95<<','<<worse<<'\n';
        }
    }
    if(gate && complete && candidate){
        Handle dll(readLock(library())),runner(readLock(home()/liveRunner));
        require(dll && runner && digest(dll.value)==candidate->at("dll_sha256") &&
            digest(runner.value)==candidate->at("runner_sha256"),"Measured binaries differ");
    }
    const bool pass=gate && complete && !regression && result==0;
    out<<"# "<<releaseAscii<<" gate_eligible="<<pass<<" supplementary_regression="<<regression
       <<" missing_coverage_or_proof="<<!complete<<"\n";
    return regression?4:result?result:gate && !complete?5:0;
}
}
