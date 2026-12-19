// Short in-memory checks. No editor, archives, installation or disk preloads.
#include "compare.hpp"
using namespace app;
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void binding(){
    pilot::Log log={{"complete","1"},{"unchanged","1"},{"editor_sha256",supported},
        {"scenario","Data"},{"map_sha256",std::string(64,'a')},{"sample_sha256",std::string(64,'b')},
        {"load_ok","1"},{"load_peak_pct","25"},{"reply_ms","1"},{"text_ms","10"},{"action_ms","2"},
        {"workflow_ms","14"},{"mode","Experimental"},{"extension","1"},{"features","data-local "},
        {"workers","2"},{"dll_sha256",std::string(64,'c')},{"activated","1"}};
    for(auto window:{"UI","Triggers"}){
        log["features"]="tree-compact layout-tree trigger-tree ";
        log["scenario"]=window;
        log["compact_rows"]="0";log["compact_reused"]="0";
        bool refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"unconfirmed compact tree");
        log["compact_rows"]="32";
        pilot::validate(log);
    }
    log["features"]="data-local ";
    for(auto window:{"Data","Actors","Models"}){
        log["scenario"]=window;
        if(log["scenario"]!="Data"){
            log["initial_sha256"]=std::string(64,'d');
            log["data_before_ms"]="1";
        }
        log["local_grid"]="0";
        bool refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"unconfirmed Data binding");
        log["local_grid"]="1";
        pilot::validate(log);
    }
}
void scope(){
    auto compact=parse({L"--mode",L"Experimental",L"--enable",L"tree-compact",L"trigger-tree"});
    check(compact.flags().at(L"SC2_V18_TREE_COMPACT")==L"1","compact flag");
    bool refused=false;
    try{parse({L"--mode",L"Experimental",L"--enable",L"tree-compact"});}
    catch(const std::invalid_argument&){refused=true;}
    check(refused,"compact tree without tree");
    auto plan=parse({L"--mode",L"Experimental",L"--enable",L"data-local",L"data-labels"});
    auto flags=plan.flags();
    check(plan.extension() && flags.at(L"SC2_V18_DATA_LOCAL")==L"1" &&
          flags.at(L"SC2_V16_FIRST_GRID")==L"1" && flags.at(L"SC2_V11_UI")==L"0" &&
          flags.at(L"SC2_V11_TRIGGERS")==L"0" && flags.at(L"SC2_V11_ASSETS")==L"0" &&
          !flags.count(L"SC2_V11_DATA"),"isolated Data");
    plan.selected.insert(L"layout-index");
    plan.validate();
    check(!plan.flags().count(L"SC2_V11_UI"),"preserve explicit layout observer");
    plan.selected.insert(L"trigger-tree");
    plan.validate();
    check(!plan.flags().count(L"SC2_V11_TRIGGERS"),"preserve Trigger tree");
    check(Plan{}.flags().at(L"SC2_V18_DATA_LOCAL")==L"0","local opt-in only");
}
void startupPoll(){
    Plan p;
    Startup tasks(p);
    check(tasks.ready(),"idle");
    std::promise<void> pending,other;
    tasks.lanes[0]=pending.get_future();
    tasks.lanes[2]=other.get_future();
    check(!tasks.ready(),"pending");
    other.set_value();
    check(!tasks.ready(),"first worker outstanding");
    pending.set_value();
    check(tasks.ready(),"results published");
    tasks.finish();
}
void manifest(){
    std::string data="b.TXT\r\nA/Units.Xml\nA\\units.xml\r\nx.SC2Layout\nm.MP3\nlast.XML";
    std::vector<std::string> names;
    auto collect=[&](const std::string& n){names.push_back(n);};
    mapFiles(data,L"Data",collect);
    check(names.size()==14 && names[10]=="A\\Units.Xml" && names[11]=="last.XML" &&
          names[12]=="b.TXT" && names[13]=="x.SC2Layout","data order and aliases");
    names.clear();
    mapFiles(data,L"UI",collect);
    check(names.size()==14 && names[10]=="x.SC2Layout" && names.back()=="last.XML","layout order");
    names.clear();
    std::string bad="part";
    bad.push_back(0);
    mapFiles(bad+".xml\n"+std::string(259,'x')+".txt\nMAPSCRIPT.galaxy\n",L"Triggers",collect);
    check(names.size()==10 && names.front()=="Triggers" && names[1]=="MapScript.galaxy","triggers and invalid");
    check(priority("T3s.bin",L"Terrain")==0 && priority("a.GALAXY",L"AI")==0 &&
          priority("x.sc2cutscene",L"Cutscenes")==0 && priority("a.xml.bak",L"Data")==2,"priorities");
}
void ranges(){
    Ranges r(5*4096+9);
    r.add(5*4096,1);
    r.add(4096,1);
    r.add(4096,0);
    r.add(0,1);
    r.add(4*4096,5);
    r.add(4097,3);
    check(r.used==3*4096+9 && r.matched==5 && r.selected==5,"overlap accounting");
    check(r.merge().size()==2 && r.merge()[0].offset==0 && r.merge()[0].length==8192 &&
          r.merge()[1].offset==4*4096 && r.merge()[1].length==4105,"out of order or partial page");
    r.add(8191,8194);
    check(r.used==r.size && r.merge().size()==1 && r.merge().front().length==r.size,"bridge");
    bool caught=false;
    try{r.add(r.size,1);}catch(const std::runtime_error&){caught=true;}
    check(caught,"EOF");
    Ranges capped(12*MiB);
    capped.add(0,4*MiB);
    capped.add(5*MiB,4*MiB);
    capped.add(0,8*MiB+1);
    capped.add(4*MiB,1);
    capped.add(3*MiB,1);
    check(capped.matched==5 && capped.selected==3 && capped.used==8*MiB &&
          capped.merge().size()==2 && capped.merge().back().offset==5*MiB,"non-destructive cap");
    Ranges boundary(UINT64_MAX);
    boundary.add(UINT64_MAX-1,1);
    auto tail=std::move(boundary).merge();
    check(tail.size()==1 && tail[0].length==4095 && tail[0].offset==UINT64_MAX-4095,"end overflow");
}
}
int main(){
    try{binding();scope();startupPoll();manifest();ranges();std::cout<<"OK offline map checks\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
