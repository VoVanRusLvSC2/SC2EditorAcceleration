#pragma once
#include "matrix018.hpp"

// Sequential pilot only. Never feed walk.csv into the independent cold gate.
// A later failure must not erase already checked samples, or mark them valid
// for release. Report only the identical prefix of the requested route.
namespace walkReport19 {
using namespace app;
using namespace app::pilot;
using Strings=std::vector<std::string>;
inline const Strings route={"Text","Triggers","UI","Data","Actors","Effects","Abilities","Behaviors",
    "Models","Weapons","Validators","Units","search","clear","fields","XML View","Table View","Import",
    "AI","Overview Manager","Cutscenes","Terrain","Console","Browse"};
inline const std::string header="action,seconds,elapsed_s,begin_tick,end_tick,sample_sha256,proof,rows,panel,expanded,external_pct,cpu_s,load_ok,gate_eligible";
inline Strings fields(const std::string& line){
    std::istringstream input(line);
    Strings r;
    for(std::string value;std::getline(input,value,',');)r.push_back(value);
    return r;
}
inline Log sample(const std::string& line){
    static const auto keys=fields(header);
    auto values=fields(line);
    require(values.size()==keys.size() && line.back()!=',',"Malformed action");
    Log row;
    for(size_t i=0;i<keys.size();++i)row.emplace(keys[i],values[i]);
    require(sha(row.at("sample_sha256")) && row.at("gate_eligible")=="0" &&
            number(row,"seconds")>0 && number(row,"elapsed_s")>=number(row,"seconds") &&
            number(row,"end_tick")>=number(row,"begin_tick") && !row.at("proof").empty(),"Invalid walk evidence");
    for(auto k:{"rows","panel","expanded","begin_tick","end_tick"})
        require(row.at(k).find_first_not_of("0123456789")==std::string::npos,"Invalid count");
    number(row,"cpu_s");
    require(row.at("load_ok")==(number(row,"external_pct")<=25.?"1":"0"),"Inconsistent background flag");
    return row;
}
struct Run {
    Log info;
    std::vector<Log> rows;
    Strings steps;
    std::string missing;
    bool complete=false;
};
inline Run readWalk(const Path& dir,bool candidate){
    Run result;
    auto& r=result.info;
    std::ifstream in(dir/L"session.csv");
    std::string line;
    require(std::getline(in,line) && line=="key,value","Missing walk session");
    while(std::getline(in,line)){
        auto n=line.find(',');
        require(n!=line.npos && n!=0,"Malformed session");
        auto key=line.substr(0,n),value=line.substr(n+1);
        if(key=="walk_step"){result.steps.push_back(value);continue;}
        if(key=="menu_matches"){require(value=="1","Ambiguous command");continue;}
        if(key=="missing"){require(result.missing.empty(),"Multiple missing actions");result.missing=value;continue;}
        require(r.emplace(key,value).second,"Duplicate walk field");
    }
    require(in.eof() && r.at("version")==releaseAscii && r.at("editor_sha256")==supported &&
        sha(r.at("runner_sha256")) && sha(r.at("map_sha256")) && r.at("gate_eligible")=="0" &&
        (r.at("complete")=="0" || r.at("complete")=="1") &&
        (r.at("isolated")=="0" || r.at("isolated")=="1"),"Unverified walk");
    r.emplace("tail_only","0");
    require(r.at("tail_only")=="0" || r.at("tail_only")=="1","Unknown route");
    result.complete=r.at("complete")=="1";
    if(result.complete)require(!r.count("error") && result.missing.empty() && r.at("unchanged")=="1","Conflicting session status");
    else require(r.count("error") || !result.missing.empty(),"No interruption reason");
    Handle lock(readLock(dir/L"Seed.SC2Map"));
    require(lock && digest(lock.value)==r.at("map_sha256"),"Map copy changed");
    if(candidate){
        require(r.at("extension")=="1" && r.at("binding_on_frame")=="1" && sha(r.at("dll_sha256")) &&
            !r.at("features").empty() && number(r,"workers")>=1 && number(r,"workers")<=8,"Unconfirmed candidate");
        std::ifstream marks(dir/L"events.csv");
        bool image=false,active=false;
        while(std::getline(marks,line)){
            auto mark=fields(line);
            require(mark.size()==4 && mark[1].find("mismatch")==line.npos && mark[1]!="scene-failure","Bad DLL event");
#ifdef SC2_V22
            require(!trial::Sample22::failure(mark[1]),"Failed 0.22 optimization");
#endif
            if(mark[1]=="route19-verified" && mark[2]=="95" && mark[3]=="0")image=true;
            if(mark[1]=="extension18-ready" && image)active=true;
            if(mark[1]=="layout19-check" || mark[1]=="trigger19-18" || mark[1]=="trigger19-28" ||
               mark[1]=="trigger19-38")require(mark[3]=="0","Tree result mismatch");
        }
        require(marks.eof() && active,"Missing 98745 activation");
    }else require(r.at("extension")=="0" && r.at("workers")=="0" && r.at("features").empty() &&
        !r.count("dll_sha256"),"Expected original");
    const bool tail=r.at("tail_only")=="1";
    auto first=tail?route.size()-5:0;
    Strings expected(route.begin()+first,route.end());
#ifdef SC2_V22
    // Also accept the isolated 0.22 route with Terrain last. The exact
    // command prefix below still rejects reordering, duplicates and gaps.
    if(r.at("isolated")=="1" && std::find(result.steps.begin(),result.steps.end(),"Console")!=result.steps.end() &&
       std::find(result.steps.begin(),result.steps.end(),"Console") <
       std::find(result.steps.begin(),result.steps.end(),"Terrain"))
        std::rotate(expected.end()-3,expected.end()-2,expected.end());
#endif
#ifdef SC2_V23
    const bool maps=r.count("route") && r.at("route")=="Data Actors Models UI Triggers Cutscenes Terrain";
    if(r.count("route") && r.at("route")=="Data Actors Models UI Triggers"){
        require(!tail && r.at("isolated")=="1","Expected private five-window lab");
        expected={"Text","Data","Actors","Models","UI","Triggers"};
    }
    if(r.count("route") && r.at("route")=="Terrain"){
        require(!tail && r.at("isolated")=="1","Expected private Terrain lab");
        expected={"Text","Terrain"};
    }
    if(maps){
        require(!tail && r.at("isolated")=="1","Expected private maps lab");
        expected={"Text","Data","Actors","Models","UI","Triggers","Cutscenes","Terrain"};
    }
#endif
    const auto totalExpected=expected.size();
    auto commands=expected.begin()+(tail?0:1);
    require(result.steps.size()<=size_t(expected.end()-commands) &&
        std::equal(result.steps.begin(),result.steps.end(),commands),"Wrong opening order");
    expected.resize(result.steps.size()+(tail?0:1));
    if(!result.missing.empty()){
        auto pos=std::find(expected.begin(),expected.end(),result.missing);
        require(pos!=expected.end(),"Missing action outside route");
        expected.erase(pos);
    }
    std::ifstream table(dir/L"walk.csv");
    require(std::getline(table,line) && line==header,"Missing walk samples");
    double end=0;
    while(std::getline(table,line)){
        auto row=sample(line);
        require(result.rows.size()<expected.size() && row.at("action")==expected[result.rows.size()] &&
            number(row,"begin_tick")>=end,"Unordered or overlapping pilot");
        end=number(row,"end_tick");
        result.rows.push_back(std::move(row));
    }
    require(table.eof() && !result.rows.empty() && (!result.complete || result.rows.size()==totalExpected),
        "No observations or inconsistent route length");
    return result;
}
inline bool same(const Log& x,const Log& y){
    for(auto key:{"action","proof","rows","panel","expanded","sample_sha256"})
        if(x.at(key)!=y.at(key))return false;
    return true;
}
inline std::string status(const Log& x,const Log& y,bool equal){
    if(!equal)return "different_sample";
    if(x.at("action")=="Text")return "partial_cpu";
    if(x.at("proof")=="terrain_controls_hidden_palette")return "hidden_palette";
    if(x.at("proof")=="asset_tree_hidden_list")return "hidden_file_list";
    if(x.at("load_ok")!="1" || y.at("load_ok")!="1")return "background";
    return "diagnostic";
}
inline int report(const Path& root,std::ostream& out){
    auto a=readWalk(root/L"original",false),b=readWalk(root/L"candidate",true);
    for(auto key:{"map_sha256","runner_sha256","isolated","tail_only"})
        require(a.info.at(key)==b.info.at(key),"Different fixtures or runner");
#ifdef SC2_V23
    require(a.info.count("route")==b.info.count("route") &&
            (!a.info.count("route") || a.info.at("route")==b.info.at("route")),"Different test routes");
#endif
    bool partial=!a.complete || !b.complete;
    out<<"action,original_s,preview_s,change_s,change_pct,factor,original_external_pct,preview_external_pct,"
          "sample_match,proof,rows,panel,expanded,original_sample_sha256,preview_sample_sha256,"
          "original_cpu_s,preview_cpu_s,original_elapsed_s,preview_elapsed_s,status,route_complete,gate_eligible\n";
    size_t pairs=0;
    bool different=false;
    for(size_t i=0;i<std::min(a.rows.size(),b.rows.size());++i){
        auto& x=a.rows[i];auto& y=b.rows[i];
        if(x.at("action")!=y.at("action"))break;
        bool equal=same(x,y);
        if(x.at("action")=="UI"){
            for(auto key:{"ui_message_count","ui_message_sha256"})
                if(a.info.count(key)!=b.info.count(key) || (a.info.count(key) && a.info.at(key)!=b.info.at(key)))equal=false;
        }
        different|=!equal;
        const double left=number(x,"seconds"),right=number(y,"seconds");
        out<<x.at("action")<<','<<x.at("seconds")<<','<<y.at("seconds")<<','
           <<std::fixed<<std::setprecision(7)<<right-left<<','<<std::setprecision(3)
           <<(right/left-1)*100<<','<<std::setprecision(5)<<left/right<<','
           <<x.at("external_pct")<<','<<y.at("external_pct")<<','<<int(equal)<<','<<x.at("proof")<<','
           <<x.at("rows")<<','<<x.at("panel")<<','<<x.at("expanded")<<','
           <<x.at("sample_sha256")<<','<<y.at("sample_sha256")<<',';
        if(x.at("action")=="Text")out<<",,";
        else out<<x.at("cpu_s")<<','<<y.at("cpu_s")<<',';
        out<<x.at("elapsed_s")<<','<<y.at("elapsed_s")<<','<<status(x,y,equal)<<','<<int(!partial)<<",0\n";
        ++pairs;
    }
    require(pairs && out,"No common measurements");
    if(partial || different){
        std::cerr<<pairs<<" paired steps. "<<(partial?"Interrupted route. ":"")
                 <<(different?"Different samples. ":"")<<"Diagnostic only.\n";
        return 5;
    }
    return 0;
}
inline void verify(){
    const std::string row="Data,3.8,56.8,100,3900,"+std::string(64,'a')+",object_fields,1097,198,0,25,1.5,1,0";
    auto x=sample(row),y=x;
    require(same(x,y) && status(x,y,true)=="diagnostic","25 percent boundary");
    auto hidden=x;
    hidden.at("action")="Browse";hidden.at("proof")="asset_tree_hidden_list";
    require(status(hidden,hidden,true)=="hidden_file_list","Hidden list marked visible");
    auto visible=hidden;
    visible.at("proof")="asset_tree_and_list";
    require(!same(hidden,visible),"Visibility changed during comparison");
    y.at("load_ok")="0";
    require(status(x,y,true)=="background","Unfiltered load");
    y.at("panel")="199";
    require(!same(x,y) && status(x,y,false)=="different_sample","Panel mismatch");
    for(auto wrong:{row+"x",row.substr(0,row.size()-1)+"1",row.substr(0,row.size()-3)+"0,0"}){
        bool failed=false;
        try{sample(wrong);}catch(const std::invalid_argument&){failed=true;}
        require(failed,"Bad walk sample accepted");
    }
    std::cout<<"walk: panel equality, load boundary, malformed and ineligible evidence OK\n";
}
}
