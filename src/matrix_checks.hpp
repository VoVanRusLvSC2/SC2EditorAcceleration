// Shared offline proof checks for the 0.18 and 0.19 harnesses.
void verifyMatrix(){
    using namespace pilot;
    Maps maps;
    for(char c='a';c<='c';++c)maps.emplace(std::string(64,c),std::string(1,c));
    std::vector<Pair> pairs;
    unsigned stampId=1000;
    for(auto w:windows)for(auto& [sha256,name]:maps)for(int i=0;i<20;++i){
        Log a={{"complete","1"},{"unchanged","1"},{"editor_sha256",supported},{"scenario",w},
               {"map_sha256",sha256},{"sample_sha256",std::string(64,'b')},{"load_ok","1"},
               {"load_peak_pct","25"},{"reply_ms","1"},{"text_ms","10"},{"action_ms","20"},
               {"workflow_ms","34"},{"mode","Original"},{"extension","0"},{"features",""},{"workers","0"}};
        if(a["scenario"]=="Actors" || a["scenario"]=="Models"){
            a["initial_sha256"]=std::string(64,'f');a["data_before_ms"]="4";
        }
        a["action_proof"]="1";a["diagnostic"]="0";a["isolated"]="0";
        a["runner_sha256"]=std::string(64,'e');a["extension_ready"]="0";
        a["primary_rows"]="10";a["panel_units"]="5";
        a["expanded_levels"]=a["scenario"]=="Triggers" || a["scenario"]=="UI"?"1":"0";
        a["trigger_active_panels"]="1";a["module_begin_tick"]="1";
        a["action_begin_tick"]="2";a["action_end_tick"]="3";
        a["selection_checkpoint_ms"]="19";a["composition_ms"]="1";
        auto b=a;
        b["extension_ready"]="1";
        b["features"]="test";b["workers"]="2";b["dll_sha256"]=std::string(64,'d');
        b["mode"]="Experimental";b["extension"]="1";b["activated"]="1";
        b["action_ms"]=name=="a"?"20":name=="b"?"10":"5";
        b["selection_checkpoint_ms"]=std::to_string(std::stoi(b["action_ms"])-1);
        a["start_utc"]=std::to_string(stampId+i%2);b["start_utc"]=std::to_string(stampId+1-i%2);
        stampId+=2;
        pairs.push_back({a,b});
    }
#ifdef SC2_V19
    // A worker merely submitting work, or an immediate UI hit, is not
    // evidence that the parallel index helped the measured operation.
    for(const std::string scene:{"Models","UI","Triggers"}){
        auto it=std::find_if(pairs.begin(),pairs.end(),[&](const auto& pair){
            return pair[1].at("scenario")==scene;
        });
        check(it!=pairs.end(),"Missing synthetic target");
        auto candidate=(*it)[1];
        const bool tree=scene!="Models";
        candidate["features"]=tree?"captions opening-pool tree-flow19 tree-pages":
            "data-labels data-visible data-width19 data-flow19 opening-pool";
        candidate["flow_hits"]="3";candidate["flow_stored"]="256";
        candidate["width_served"]="1";candidate["width_requests"]="18";
        candidate["peak_index_workers"]="2";
        candidate["labels_staged"]="256";candidate["labels_queued"]="256";
        candidate["labels_carried"]=tree?"0":"1";
        candidate["pool_cell_hits"]="0";candidate["parallel_caption_hits"]="1";
        validate(candidate);
        auto refuse=[&](const char* key,const char* value){
            auto altered=candidate;altered[key]=value;
            bool failed=false;
            try{validate(altered);}catch(const std::invalid_argument&){failed=true;}
            check(failed,"Unverified fill passed");
        };
        refuse(tree?"parallel_caption_hits":"labels_carried","0");
        refuse("labels_queued","257");refuse("flow_stored","255");
        refuse("peak_index_workers","3");refuse("flow_hits","0.1");
        if(!tree){refuse("width_requests","17");refuse("width_served","0");}
    }
#endif
    // The single-pair report uses exactly the order of live018 --suite ... 1.
    std::vector<Pair> one;
    for(size_t i=0;i<std::size(windows);++i)one.push_back(pairs.at(i*60+20+i%2));
    auto map=one.front()[0].at("map_sha256");
    std::ostringstream report;
    check(pairReport(map,one,report)==0 && report.str().find("gate_eligible=0")!=std::string::npos &&
          report.str().find("Actors,"+std::string(releaseAscii)+",data_before_ms")!=std::string::npos &&
          report.str().find("UI,"+std::string(releaseAscii)+",action_ms,20.0000,10.0000,-10.0000,-50.0000,2.0000")!=std::string::npos &&
          report.str().find("p95")==std::string::npos,"Incorrect one-pair report");
    auto phases=one;
    for(auto& pair:phases)for(auto& r:pair){
        r["create_begin_ms"]="1";r["created_ms"]="3";r["observer_ms"]="4";
        r["text_confirmed_ms"]="9";r["command_process_cpu_ms"]="20";
        r["action_process_cpu_ms"]=r["mode"]=="Original"?"24":"26";
    }
    std::ostringstream timing;
    check(pairReport(map,phases,timing,true)==0 &&
          timing.str().find("UI,selection_and_panel,18.0000,8.0000,-10.0000")!=std::string::npos &&
          timing.str().find("Actors,units,4.0000,4.0000,0.0000")!=std::string::npos &&
          timing.str().find("Models,process_cpu_separate,4.0000,6.0000,2.0000")!=std::string::npos &&
          timing.str().find("Data,units,")==std::string::npos,"Wrong opening breakdown");
    for(auto key:{"created_ms","text_confirmed_ms","command_process_cpu_ms"}){
        auto badPhases=phases;
        badPhases.back()[1][key]="30";
        std::ostringstream partial;
        bool rejected=false;
        try{pairReport(map,badPhases,partial,true);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected && partial.str().empty(),"Published malformed opening phases");
    }
    auto slowPair=one;
    slowPair.back()[1]["workflow_ms"]="35";
    check(pairReport(map,slowPair,report)==4,"Lost workflow slowdown");
    auto rejectPair=[&](std::vector<Pair> copy){
        std::ostringstream partial;
        try{pairReport(map,copy,partial);}
        catch(const std::exception&){check(partial.str().empty(),"Published partial result");return;}
        throw std::runtime_error("Invalid single-pair report");
    };
    auto altered=one;altered.pop_back();rejectPair(altered);
    altered=one;altered.back()[1]["load_peak_pct"]="25.1";rejectPair(altered);
    altered=one;altered[3][1]["workers"]="4";rejectPair(altered);
    altered=one;altered[4][1]["action_proof"]="0";rejectPair(altered);
    altered=one;altered[1][1]["initial_sha256"]=std::string(64,'a');rejectPair(altered);
    altered=one;std::swap(altered[1][0]["start_utc"],altered[1][1]["start_utc"]);rejectPair(altered);
    altered=one;altered[0][0]["start_utc"]=altered[1][1]["start_utc"];rejectPair(altered);
    altered=one;altered[2][1]["workflow_ms"]="21";rejectPair(altered);
    std::ostringstream result;
    std::reverse(pairs.begin(),pairs.end());
    check(matrix(maps,pairs,result)==0 && result.str().find("gate_eligible=0")!=std::string::npos,"Pilot matrix");
    auto bad=[&](size_t i,int arm,const char* key,const char* val){
        auto copy=pairs;copy[i].at(arm)[key]=val;
        try{matrix(maps,std::move(copy),result);}catch(const std::exception&){++checked;return;}
        throw std::runtime_error(std::string("Matrix accepted invalid field: ")+key);
    };
    bad(0,0,"start_utc","1000");bad(0,0,"start_utc","1597bad");
    bad(0,1,"workers","4");bad(0,1,"map_sha256","dead");
    bad(0,1,"load_peak_pct","25.001");bad(0,1,"activated","0");
    bad(120,0,"workflow_ms","32");bad(0,1,"sample_sha256","bad");
    auto wide=pairs;
    for(auto& row:wide){row[1]["mode"]="Maximum";row[1]["workers"]="16";}
    check(matrix(maps,wide,result)==0,"Maximum matrix");
    auto outlier=pairs;
    for(int i:{0,1})outlier[i][1]["workflow_ms"]="35";
    check(matrix(maps,outlier,result)==4,"p95 regression");
    auto mixed=pairs;
    std::swap(mixed[0][0]["start_utc"],mixed[0][1]["start_utc"]);
    bool refused=false;
    try{matrix(maps,mixed,result);}catch(const std::invalid_argument&){refused=true;}
    check(refused,"Non-alternating matrix");
    auto slow=pairs;
    for(auto& p:slow)if(p[1].at("action_ms")=="10"){p[1]["action_ms"]="11";p[1]["selection_checkpoint_ms"]="10";}
    check(matrix(maps,slow,result)==6,"Missed individual target");
    pairs.pop_back();
    check(matrix(maps,pairs,result)==5,"Missing pair");
}
