// Short functional checks using one empty temporary fixture and two tiny CSV logs.
// No editor, map reader, installation access or disk preloads.
#include "matrix018.hpp"
using namespace app;
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void preloads(){
    const auto path=binary()/(L"fixture-mapcheck-"+std::to_wstring(GetCurrentProcessId())+L".SC2Map");
    Handle placeholder(CreateFileW(path.c_str(),GENERIC_READ|DELETE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                   nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr));
    check(bool(placeholder),"temporary fixture path");
    Words args={L"--mode",L"Experimental",L"--workers",L"4",L"--enable",L"map-open",L"startup-index",L"map-3"};
    auto candidate=parse(args,path);
    auto queued=parse({L"--mode",L"Experimental",L"--enable",L"map-open",L"map-io"},path);
    check(!queued.extension() && queued.has(L"map-io"),"queued mode requires no DLL");
    bool invalid=false;
    try{parse({L"--mode",L"Experimental",L"--enable",L"map-io"},path);}
    catch(const std::invalid_argument&){invalid=true;}
    check(invalid,"queue without map-open");
    check(candidate.has(L"map-3") && !candidate.extension() && candidate.map==fs::canonical(path),"fixture parse");
    args.push_back(path.wstring());
    bool refused=false;
    try{parse(args,path);}catch(const std::invalid_argument&){refused=true;}
    check(refused,"positional replacement");
    Startup tasks(candidate);
    tasks.jobs={0,1,2};
    tasks.began=Clock::now();
    for(unsigned i=0;i<3;++i){
        tasks.times[i]={0.1,0.2,i+1};
        tasks.results[i].complete=true;
        tasks.results[i].bytes=1024;
        tasks.results[i].regions=1;
    }
    std::ostringstream data;
    tasks.trialLog(data,tasks.began-1ms);
    pilot::Log log={{"complete","1"},{"unchanged","1"},{"editor_sha256",supported},
        {"scenario","Data"},{"map_sha256",std::string(64,'a')},{"sample_sha256",std::string(64,'b')},
        {"load_ok","1"},{"load_peak_pct","25"},{"reply_ms","1"},{"text_ms","10"},{"action_ms","2"},
        {"workflow_ms","14"},{"mode","Experimental"},{"extension","0"},{"features","map-open startup-index map-3 "},
        {"workers","4"},{"runner_sha256",std::string(64,'c')},{"activated","0"},{"extension_ready","0"}};
    std::istringstream input(data.str());
    std::string line;
    while(std::getline(input,line)){
        auto pos=line.find(',');
        log.emplace(line.substr(0,pos),line.substr(pos+1));
    }
    pilot::validate(log);
    auto reject=[&](const char* key,const char* value){
        auto bad=log;
        bad[key]=value;
        bool failed=false;
        try{pilot::validate(bad);}catch(const std::invalid_argument&){failed=true;}
        check(failed,"invalid startup evidence accepted");
    };
    reject("preload_map_complete","0");
    reject("preload_map_end_ms","12");
    reject("preload_runtime_lane","2");
    reject("preload_index_bytes","0");
    reject("features","map-open startup-index map-3 data-local ");
    reject("extension","1");
    reject("extension_ready","1");
    log["features"]+="map-io ";
    log["preload_map_submitted"]="5";log["preload_map_depth"]="4";
    log["preload_map_pending"]="3";log["preload_map_pending_depth"]="2";
    pilot::validate(log);
    reject("preload_map_pending_depth","1");
    reject("preload_map_pending","1");
    reject("preload_map_depth","5");
    log["features"]+="data-local ";
    log["dll_sha256"]=std::string(64,'d');
    log["activated"]=log["extension"]=log["extension_ready"]=log["local_grid"]="1";
    pilot::checkBinding(log,true);
    pilot::validate(log);
    reject("preload_map_regions","0");
    reject("local_grid","0");
}
void proof(){
    using namespace pilot;
    const auto key=std::string(64,'a');
    Log a={{"complete","1"},{"unchanged","1"},{"editor_sha256",supported},
        {"scenario","Triggers"},{"map_sha256",key},{"sample_sha256",std::string(64,'b')},
        {"load_ok","1"},{"load_peak_pct","25"},{"reply_ms","1"},{"text_ms","10"},{"action_ms","2"},
        {"workflow_ms","14"},{"mode","Original"},{"extension","0"},{"features",""},
        {"workers","0"},{"extension_ready","0"},{"runner_sha256",std::string(64,'c')},
        {"action_proof","1"},{"primary_rows","4"},{"panel_units","2"},{"expanded_levels","1"},
        {"trigger_active_panels","1"},{"isolated","0"},{"diagnostic","0"},{"start_utc","100"},
        {"module_begin_tick","4"},{"action_begin_tick","4"},{"action_end_tick","7"},
        {"selection_checkpoint_ms","1.75"},{"composition_ms","0.25"}};
    validate(a);
    for(auto field:{"panel_units","trigger_active_panels","expanded_levels","composition_ms","action_end_tick"}){
        auto bad=a;
        bad[field]="0";
        bool refused=false;
        try{validate(bad);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"incomplete action");
    }
    auto b=a;
    b["mode"]="Experimental";b["extension"]="1";b["extension_ready"]="1";
    b["activated"]="1";b["features"]="trigger-tree ";b["workers"]="2";
    b["dll_sha256"]=std::string(64,'d');b["start_utc"]="200";
    validate(b);
    auto root=binary()/(L"proof-mapcheck-"+std::to_wstring(GetCurrentProcessId()));
    check(fs::create_directory(root),"temporary proof folder");
    auto folder=root/"DustlineJunction"/"Triggers-1";
    auto save=[&](const char* arm,const Log& rows){
        check(fs::create_directories(folder/arm),"temporary arm");
        std::ofstream out(folder/arm/"trial.csv");
        out<<"key,value\n";
        for(auto& row:rows)out<<row.first<<','<<row.second<<'\n';
        out.close();
        check(bool(out),"temporary proof file");
    };
    save("original",a);save("candidate",b);
    Maps maps={{key,"DustlineJunction"},{std::string(64,'e'),"NightfallEvacuation"},
               {std::string(64,'f'),"DangerZone"}};
    auto pairs=readSeries(maps,root);
    check(pairs.size()==1 && readSeries(maps,folder.parent_path()).size()==1,"nested and flat matrix");
    std::ostringstream result;
    check(matrix(maps,pairs,result)==5,"one pair passed full matrix");
    bool refused=false;
    pairs[0][1].erase("action_proof");
    try{matrix(maps,pairs,result);}catch(const std::invalid_argument&){refused=true;}
    check(refused,"missing action proof");
    std::swap(maps.at(key),maps.at(std::string(64,'e')));
    refused=false;
    try{readSeries(maps,root);}catch(const std::invalid_argument&){refused=true;}
    check(refused,"misfiled trial");
    for(auto arm:{"original","candidate"}){
        fs::remove(folder/arm/"trial.csv");fs::remove(folder/arm);
    }
    fs::remove(folder);fs::remove(folder.parent_path());fs::remove(root);
}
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
        log["compact_rows"]="1024";
        log["features"]+="tree-pages captions opening-pool ";
        log["labels_queued"]="512";log["peak_index_workers"]="1";log["parallel_caption_hits"]="1";
        log["packed_labels"]="534";log["packed_queued"]="0";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"packed labels without dispatch");
        log["packed_queued"]="512";
        pilot::validate(log);
        log["features"]="layout-tree trigger-tree tree-prev trigger-height ";
        log["logical_hits"]="3";log["logical_reads"]="4";
        log["deferred_heights"]="0";log["height_writes"]="3";
        auto rejected=[&]{
            try{pilot::validate(log);}catch(const std::invalid_argument&){return true;}
            return false;
        };
        check(rejected()==(log["scenario"]=="Triggers"),"height scope");
        log["deferred_heights"]="2";
        pilot::validate(log);
        log["logical_hits"]="5";
        check(rejected(),"more hits than reads");
        log["logical_hits"]="0";
        check(rejected(),"no virtual neighbors");
        log["features"]="layout-tree trigger-tree tree-pages tree-stage ";
        log["staged_pages"]="2";log["taken_pages"]="0";
        check(rejected(),"no worker caption pages consumed");
        log["taken_pages"]="1";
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
        log["features"]="data-visible data-runs ";
        log["range_hits"]="0";log["range_checks"]="3";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"shadow reported as reuse");
        log["range_hits"]="2";log["range_checks"]="0";
        pilot::validate(log);
        log["features"]="data-labels data-stage ";
        log["staged_pages"]="2";log["taken_pages"]="3";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"excess pages consumed");
        log["taken_pages"]="2";
        pilot::validate(log);
        log["features"]="data-labels data-bands ";
        log["retired_bands"]="9";log["reused_bands"]="0";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"queued but never used");
        log["reused_bands"]="9";
        pilot::validate(log);
        log["features"]="data-snapshot data-visible data-parallel data-reuse ";
        log["display_queued_rows"]="1024";log["display_ready_rows"]="0";
        log["display_partial_rows"]="1023";log["display_reused_rows"]="0";
        log["display_indexed_reused_rows"]="0";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"partial match accepted as complete reuse");
        log["display_reused_rows"]="1024";
        pilot::validate(log);
        log["display_indexed_reused_rows"]="1024";
        pilot::validate(log);
        log["display_queued_rows"]="0";
        refused=false;
        try{pilot::validate(log);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"reuse outside scenario");
        log["features"]="data-local ";
    }
}
void scope(){
    auto recycle=parse({L"--mode",L"Experimental",L"--enable",L"data-labels",L"data-bands"});
    check(recycle.flags().at(L"SC2_V18_DATA_BANDS")==L"1" &&
          Plan{}.flags().at(L"SC2_V18_DATA_BANDS")==L"0","bands opt in");
    auto stage=parse({L"--mode",L"Experimental",L"--enable",L"data-labels",L"data-stage",L"tree-pages",
                     L"tree-stage",L"trigger-tree",L"layout-tree"});
    for(auto key:{L"SC2_V18_TREE_STAGE",L"SC2_V18_DATA_STAGE"})
        check(stage.flags().at(key)==L"1" && Plan{}.flags().at(key)==L"0","page staging opt in");
    for(auto option:{L"tree-prev",L"trigger-height",L"data-bands",L"data-runs",L"data-stage",L"tree-stage"}){
        bool failed=false;
        try{parse({L"--mode",L"Experimental",L"--enable",option});}
        catch(const std::invalid_argument&){failed=true;}
        check(failed,"missing mode prerequisite");
    }
    auto hidden=parse({L"--mode",L"Experimental",L"--enable",L"tree-prev",L"trigger-height",L"trigger-tree"});
    check(hidden.flags().at(L"SC2_V18_TRIGGER_HEIGHT")==L"1" &&
          hidden.flags().at(L"SC2_V18_TREE_PREV")==L"1" &&
          Plan{}.flags().at(L"SC2_V18_TRIGGER_HEIGHT")==L"0","tree experiments opt in");
    auto compact=parse({L"--mode",L"Experimental",L"--enable",L"tree-compact",L"trigger-tree"});
    check(compact.flags().at(L"SC2_V18_TREE_COMPACT")==L"1","compact flag");
    bool refused=false;
    try{parse({L"--mode",L"Experimental",L"--enable",L"tree-compact"});}
    catch(const std::invalid_argument&){refused=true;}
    check(refused,"compact tree without tree");
    refused=false;
    try{parse({L"--mode",L"Experimental",L"--enable",L"data-reuse"});}
    catch(const std::invalid_argument&){refused=true;}
    check(refused,"reuse without snapshot");
    auto reuse=parse({L"--mode",L"Experimental",L"--enable",L"data-snapshot",L"data-visible",
                      L"data-parallel",L"data-reuse"});
    check(reuse.flags().at(L"SC2_V18_DATA_REUSE")==L"1" &&
          Plan{}.flags().at(L"SC2_V18_DATA_REUSE")==L"0","reuse opt in");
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
void mapQueue(){
    const auto path=binary()/(L"read-mapcheck-"+std::to_wstring(GetCurrentProcessId())+L".txt");
    Handle seed(CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,FILE_SHARE_READ|FILE_SHARE_DELETE,
                            nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr));
    const std::string text="0123456789abcdef";
    DWORD bytes=0;
    check(seed && WriteFile(seed.value,text.data(),16,&bytes,nullptr) && bytes==16,"queue fixture");
    Handle source(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));
    check(bool(source),"read handle");
    auto read=[&](std::vector<Span> spans,unsigned length,unsigned budget,bool valid,Time end){
        MapReads reads(source.value);
        Reading result;
        unsigned mask=0;
        auto good=reads.run(spans,length,budget,end,result,[&](uint64_t offset,const BYTE* data,DWORD got){
            check(offset+got<=text.size() && !memcmp(data,text.data()+offset,got),"wrong range");
            for(unsigned i=0;i<got;++i){
                auto bit=1u<<unsigned(offset+i);
                check(!(mask&bit),"duplicate read");
                mask|=bit;
            }
        });
        check(good==valid,"incorrect read completion");
        if(valid)check(result.submitted==5 && result.depth==4 && result.bytes==8 && mask==0xc639,
                       "request accounting");
    };
    read({{0,1},{3,3},{9,2},{10,1}},16,16,false,Clock::now()+2s);
    read({{0,17}},16,20,false,Clock::now()+2s);
    read({{0,16}},16,15,false,Clock::now()+2s);
    read({{0,1}},16,16,false,Clock::now()-1ms);
    read({{0,1},{6,2},{14,4}},18,18,false,Clock::now()+2s);
    read({{0,1},{3,3},{9,1},{10,1},{14,2}},16,8,true,Clock::now()+2s);
}
void fileCheck(){
    const auto path=binary()/(L"identity-mapcheck-"+std::to_wstring(GetCurrentProcessId())+L".txt");
    {
        Handle f(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr));
        DWORD n=0;
        check(f && WriteFile(f.value,"SC2",3,&n,nullptr) && n==3,"temporary identity");
    }
    {
        std::atomic<bool> stop{true};
        Identity cancelled(path,&stop);
        check(cancelled.lock && !cancelled.valid && cancelled.cost.bytes==0,"cancelled identity read");
        Preflight preparation;
        check(preparation.start(path.wstring()+L".missing") && preparation.start(path),"different selection");
        auto fresh=preparation.claim();
        check(fresh && !fresh->valid && fresh->cost.bytes==3,"wrong file identity");
    }
    check(fs::remove(path),"preflight release");
}
void lanes(){
    auto plan=Plan{};
    plan.workers=4;
    plan.selected.insert(L"map-3");
    auto verify=[&](unsigned limit){
        Startup tasks(plan);
        tasks.jobs={0,1,2};
        std::array<std::atomic<unsigned>,3> reads;
        for(auto& n:reads)n=0;
        unsigned created=0;
        tasks.dispatch([&](unsigned job){
            ++reads[job];
            Reading result;
            result.bytes=job+1;result.complete=true;
            return result;
        },[&](auto task){
            if(created==limit)throw std::runtime_error("test: no more threads");
            ++created;
            return std::async(std::launch::async,std::move(task));
        });
        tasks.finish();
        for(unsigned i=0;i<3;++i){
            check(reads[i]==unsigned(limit!=0),"startup duplicate or missing");
            check(tasks.results[i].complete==bool(limit),"invalid lane status");
            if(i<limit)check(tasks.times[i].lane==i+1,"first lane lost its job");
            else check(tasks.times[i].lane<=limit,"invalid fallback");
        }
    };
    verify(3);verify(1);verify(0);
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
    try{preloads();proof();binding();scope();mapQueue();fileCheck();lanes();startupPoll();manifest();ranges();std::cout<<"OK offline map checks\n";return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
