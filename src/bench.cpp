// Standalone CPU checks. No editor or UI callbacks are started by this tool.
#include "session.hpp"
#include <cmath>
#include "matrix018.hpp"
#include "catalog/data_rows98745.h"
#include "catalog/jump_rows018.h"

using namespace app;
namespace {
int checked=0;
void check(bool ok,const char* why){require(ok,why);++checked;}
void reject(const Words& args){
    try{parse(args);}catch(const std::invalid_argument&){++checked;return;}
    throw std::runtime_error("Invalid option accepted");
}
const Words names={L"DustlineJunction",L"NightfallEvacuation",L"DangerZone"};
Path fixture(const Path& root,int i){return root/(names.at(i)+L".SC2Map");}
void verifyRows(){
    using namespace data98745;
    struct Sink {
        struct Cell{Ordinal text,a,b;};
        std::vector<Ordinal> events;
        void begin(Ordinal src){events.insert(events.end(),{50,src});}
        Cell format(Ordinal src,Ordinal field){
            events.insert(events.end(),{46,src,field});
            return {src%2,field,src};
        }
        void text(Ordinal row,int col,Ordinal label){
            events.insert(events.end(),{0x1f2fcc0,row,Ordinal(col),label});
        }
        void attribute(Ordinal row,int col,int which,Ordinal value){
            events.insert(events.end(),{which?0x1f2fc20u:0x1f2fd70u,row,Ordinal(col),value});
        }
        void end(){events.push_back(51);}
    };
    std::vector<Column> columns(4);
    columns[0].destination=2;columns[1].destination=-1;
    columns[2].destination=0;columns[3].destination=2;
    std::vector<Ordinal> order{3,1,0,2};
    Projection p(order,columns,11);
    check(p.rowBySource==std::vector<Ordinal>({2,1,3,0}),"Inverse row table");
    Sink fast,ref;
    check(!p.visit(12,fast) && fast.events.empty(),"Old order used");
    for(unsigned pass=0;pass<2;++pass){
        for(Ordinal row=0;row<order.size();++row){
            auto src=order[row];ref.begin(src);
            for(Ordinal column=0;column<columns.size();++column){
                auto dest=columns[column].destination;
                if(dest==-1)continue;
                auto cell=ref.format(src,column);
                ref.text(row,dest,cell.text);
                ref.attribute(row,dest,0,cell.a);ref.attribute(row,dest,1,cell.b);
            }
            ref.end();
        }
        check(p.visit(11,fast) && fast.events==ref.events,"Row event order");
    }
    for(std::vector<Ordinal> bad: {std::vector<Ordinal>{1,1},std::vector<Ordinal>{0,4}}){
        bool failed=false;
        try{Projection candidate(bad,columns,12);}catch(const std::invalid_argument&){failed=true;}
        check(failed,"Invalid row order");
    }
    Sink blank;
    check(Projection({0},{},77).visit(77,blank) &&
          blank.events==std::vector<Ordinal>({50,0,51}),"Empty row callbacks");
}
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
    // The single-pair report uses exactly the order of live018 --suite ... 1.
    std::vector<Pair> one;
    for(size_t i=0;i<std::size(windows);++i)one.push_back(pairs.at(i*60+20+i%2));
    auto map=one.front()[0].at("map_sha256");
    std::ostringstream report;
    check(pairReport(map,one,report)==0 && report.str().find("gate_eligible=0")!=std::string::npos &&
          report.str().find("Actors,0.18,data_before_ms")!=std::string::npos &&
          report.str().find("UI,0.18,action_ms,20.0000,10.0000,-10.0000,-50.0000,2.0000")!=std::string::npos &&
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
void verify(const Path& root){
    verifyMatrix();
    verifyRows();
    auto stats=pilot::stats({2,1,7,3});
    check(stats.median==2.5 && stats.p95==7,"Even median");
    std::vector<double> tail(20,1);tail[0]=100;tail[1]=7;
    check(pilot::stats(tail).p95==7,"p95 nearest rank");
    pilot::Log log={{"complete","1"},{"unchanged","1"},{"editor_sha256",supported},
        {"scenario","Data"},{"map_sha256",std::string(64,'a')},{"sample_sha256",std::string(64,'b')},
        {"load_ok","1"},{"load_peak_pct","25"},{"reply_ms","1"},{"text_ms","10"},{"action_ms","2"},
        {"workflow_ms","12"},{"mode","Original"},{"extension","0"},{"features",""},{"workers","0"}};
    pilot::validate(log);
    for(auto invalid:{"complete","load_peak_pct","workflow_ms","action_ms","sample_sha256","extension"}){
        auto bad=log;
        bad[invalid]="999";
        if(std::string(invalid)=="workflow_ms")bad[invalid]="3";
        bool refused=false;
        try{pilot::validate(bad);}catch(const std::invalid_argument&){refused=true;}
        check(refused,"Invalid trial accepted");
    }
    auto ui=parse({L"--mode",L"Experimental",L"--enable",L"tree-local",L"layout-tree"}).flags();
    check(ui.at(L"SC2_V11_TRIGGERS")==L"0" && ui.at(L"SC2_V11_ASSETS")==L"0" &&
          ui.at(L"SC2_V11_DATA")==L"0" && !ui.count(L"SC2_V11_UI"),"UI scope leaked");
    auto tr=parse({L"--mode",L"Experimental",L"--enable",L"tree-local",L"trigger-tree",L"data-visible"}).flags();
    check(tr.at(L"SC2_V11_UI")==L"0" && !tr.count(L"SC2_V11_TRIGGERS") && !tr.count(L"SC2_V11_DATA"),"Trigger scope");
    auto local=log;
    local["mode"]="Experimental";local["features"]="layout-tree tree-local ";local["workers"]="2";
    local["scenario"]="UI";local["activated"]="1";local["extension"]="1";local["dll_sha256"]=std::string(64,'c');
    local["local_tree"]="0";
    bool inactive=false;
    try{pilot::validate(local);}catch(const std::invalid_argument&){inactive=true;}
    check(inactive,"Local observer not active");
    local["local_tree"]="1";pilot::validate(local);
    auto accelerated=local;
    auto inactiveJob=[&]{
        bool failed=false;
        try{pilot::validate(accelerated);}catch(const std::invalid_argument&){failed=true;}
        check(failed,"Unconfirmed parallel job accepted");
    };
    accelerated["features"]="layout-tree tree-level ";
    accelerated["remaining_virtual"]="0";inactiveJob();
    accelerated["remaining_virtual"]="100";pilot::validate(accelerated);
    accelerated["scenario"]="Models";accelerated["data_before_ms"]="1";
    accelerated["initial_sha256"]=std::string(64,'a');
    accelerated["features"]="data-fill data-visible ";
    accelerated["category_font_hits"]="0";inactiveJob();
    accelerated["category_font_hits"]="50";pilot::validate(accelerated);
    accelerated["features"]="data-labels opening-pool ";
    accelerated["peak_index_workers"]="0";accelerated["pool_cell_hits"]="2";inactiveJob();
    accelerated["peak_index_workers"]="2";accelerated["pool_cell_hits"]="0";inactiveJob();
    accelerated["pool_cell_hits"]="200";pilot::validate(accelerated);
    accelerated["scenario"]="UI";
    accelerated["features"]="layout-tree captions ";
    accelerated["parallel_caption_hits"]="0";inactiveJob();
    accelerated["parallel_caption_hits"]="10";pilot::validate(accelerated);
    accelerated["scenario"]="Data";accelerated["features"]="data-parallel data-visible data-snapshot ";
    accelerated["display_queued_rows"]="6720";accelerated["display_ready_rows"]="0";inactiveJob();
    accelerated["display_ready_rows"]="6720";pilot::validate(accelerated);
    auto warnings=local;
    warnings["ui_messages"]="1";warnings["ui_message_count"]="3";warnings["ui_message_sha256"]=std::string(64,'a');
    pilot::validate(warnings);
    pilot::same(warnings,warnings);
    bool different=false;
    try{pilot::same(local,warnings);}catch(const std::invalid_argument&){different=true;}
    check(different,"Missing editor warnings accepted");
    auto changed=warnings;
    changed["ui_message_sha256"]=std::string(64,'b');
    different=false;
    try{pilot::same(changed,warnings);}catch(const std::invalid_argument&){different=true;}
    check(different,"Different editor warnings accepted");
    auto diagnostic=parse({L"--mode",L"Experimental",L"--metrics",L"--enable",L"data-visible"});
    check(diagnostic.monitor && diagnostic.flags().at(L"SC2_V18_METRICS")==L"1","No metrics");
    check(parse({L"--mode",L"Performance"}).flags().at(L"SC2_V18_METRICS")==L"0","Metrics by default");
    reject({L"--metrics"});reject({L"--metrics",L"--mode",L"Experimental",L"--enable",L"startup-index"});
    log["diagnostic"]="1";
    bool excluded=false;
    try{pilot::validate(log);}catch(const std::invalid_argument&){excluded=true;}
    check(excluded,"Diagnostic included");
    check(!parse({}).extension(),"Auto must stay stock");
    check(parse({L"--mode",L"Original"}).workers==0,"Stock workers");
    check(parse({L"--mode",L"Performance"}).workers==8,"Performance workers");
    check(parse({L"--mode",L"Maximum"}).workers==16,"Maximum workers");
    for(auto count:{L"12",L"16"}){
        auto wide=parse({L"--mode",L"Experimental",L"--workers",count,L"--enable",L"data-parallel"});
        check(wide.flags().at(L"SC2_V17_WORKERS")==count,"Wide worker count");
    }
    for(auto count:{L"0",L"15",L"17",L"016"})
        reject({L"--mode",L"Experimental",L"--workers",count,L"--enable",L"data-parallel"});
    for(auto mode:{L"Performance",L"Maximum"}){
        auto p=parse({L"--mode",mode});
        check(!p.has(L"captions") && p.has(L"tree-pages"),"Unverified parallel captions in preset");
        check(!p.has(L"tree-inserts"),"Unverified tree path in preset");
        check(p.flags().at(L"SC2_V18_SNAPSHOT")== (p.workers==16?L"1":L"0") && p.has(L"data-parallel"),"Snapshot profile");
    }
    jump16::DialogRows state;
    auto read=[](int i,W& label,LPARAM& key){
        key=9000+i;label=i==2?L"":L"имя объекта 🐉";return true;
    };
    check(state.load(10142,read) && state.size()==10142,"Models size");
    auto retained=state.names;
    check(state.matches(0,(*retained)[1],9000) && !state.matches(1,(*retained)[0],9000) &&
          state.matches(2,L"",9002) && !state.matches(10142,L"",0),"Ambiguous names");
    check(!state.load(100,[](int i,W&,LPARAM&){return i<99;}) && state.names==retained,"Partial read");
    check(!state.load(50001,read) && !state.load(0,read),"Jump bounds");
    check(state.load(6720,read) && state.size()==6720 && retained->size()==10142 &&
          state.names!=retained && !state.matches(0,L"changed",9000),"Immutable search");
    check(state.load(2047,read) && !state.names && state.matches(0,L"имя объекта 🐉",9000) &&
          state.load(2048,read) && state.names && state.local.empty(),"Jump threshold");
    reject({L"--workers",L"2"});reject({L"--mode",L"Experimental"});
    reject({L"--mode",L"Experimental",L"--enable",L"asset-groups"});
    reject({L"--mode",L"Experimental",L"--enable",L"data-snapshot",L"data-visible"});
    reject({L"--mode",L"Experimental",L"--enable",L"layout-tree",L"layout-index"});
    reject({L"--mode",L"Experimental",L"--enable",L"links",L"trigger-tree"});
    reject({L"--mode",L"Experimental",L"--enable",L"tree-local",L"trigger-index",L"layout-tree"});
    reject({L"--mode",L"Experimental",L"--enable",L"tree-pages"});
    reject({L"--mode",L"Experimental",L"--enable",L"grid",L"grid"});
    reject({L"--mode",L"Experimental",L"--enable",L"test"});
    reject({L"--module",L"Fake"});reject({L"--read-ahead"});
    reject({L"--mode",L"Experimental",L"--workers",L"3",L"--enable",L"jump"});
    for(auto& f:features){
        Words args={L"--mode",L"Experimental",L"--enable",f.name};
        W k=f.name;
        if(k==L"map-io"){
            reject(args);
            args.push_back(L"map-open");reject(args);
            args.push_back(fixture(root,0).wstring());
            check(!parse(args).extension(),"Map queue without DLL");
            continue;
        }
        if(k==L"map-3"){
            reject(args);
            args.insert(args.end(),{L"map-open",L"startup-index",L"--workers",L"4",fixture(root,0).wstring()});
            check(!parse(args).extension(),"Map-only configuration requires no DLL");
            continue;
        }
        if(k==L"asset-groups")args.push_back(L"assets");
        if(k==L"opening-pool"){reject(args);args.push_back(L"data-labels");}
        if(k==L"trigger-height"){reject(args);args.push_back(L"trigger-tree");}
        if(k==L"tree-prev"){reject(args);args.push_back(L"layout-tree");}
        if(k==L"data-bands"){reject(args);args.push_back(L"data-labels");}
        if(k==L"data-fill" || k==L"data-runs"){reject(args);args.push_back(L"data-visible");}
        if(k==L"data-reuse"){reject(args);args.push_back(L"data-snapshot");}
        if(k==L"data-snapshot" || k==L"data-reuse"){args.push_back(L"data-parallel");args.push_back(L"data-visible");}
        if(k==L"tree-inserts" || k==L"tree-level" || k==L"tree-local" || k==L"tree-compact")reject(args);
        if(k==L"tree-inserts" || k==L"tree-level" || k==L"tree-local" || k==L"tree-compact" || k==L"tree-params" || k==L"reserve" || k==L"captions" || k==L"tree-pages")args.push_back(L"layout-tree");
        auto p=parse(args);
        check(p.has(k) && p.extension()==(k!=L"startup-index"),"Incorrect extension policy");
        if(f.variable)check(p.flags().at(f.variable)==L"1","Missing switch");
    }
    Words quoted={L"app.exe",L"C:\\Моя карта\\a.SC2Map",L"",L"with \"quotes\"",L"end\\"};
    check(line({LR"(C:\Program Files (x86)\SC2.exe)",L"-product",L"SC2",L"-loadfile",
                LR"(L:\trial\Seed.SC2Map)",L"-modtext"})==
            LR"("C:\Program Files (x86)\SC2.exe" -product SC2 -loadfile L:\trial\Seed.SC2Map -modtext)",
            "Quoted editor switch");
    check(line({L"-loadfile",LR"(L:\карта 1\Seed.SC2Map)",L"-moddata"})==
            LR"(-loadfile "L:\карта 1\Seed.SC2Map" -moddata)","Document quoting");
    int argc=0;
    auto argv=CommandLineToArgvW(line(quoted).c_str(),&argc);
    check(argv && Words(argv,argv+argc)==quoted,"Command line roundtrip");
    LocalFree(argv);
    check(label(L"Триггеры - Пример - StarCraft II Editor")==L"Triggers","Russian module");
    check(label(L"Archive Browser")==L"Browse","Browser title");
    check(label(L"Unknown").empty(),"Unexpected title");
    Ranges r(8200);
    r.add(0,1);r.add(2,1);r.add(4090,12);r.add(8199,1);
    check(r.merge().size()==1 && r.used==8200 && r.selected==4,"Page merge");
    Ranges cap(12*MiB);
    cap.add(0,8*MiB);cap.add(8*MiB,1);cap.add(0,4096);
    check(cap.used==8*MiB && cap.selected==2,"Read cap");
    bool thrown=false;
    try{r.add(8199,2);}catch(const std::runtime_error&){thrown=true;}
    check(thrown,"Bounds");
    check(Identity(editor()).valid,"Unknown editor digest");
    check(!Identity(library()).valid,"Wrong image accepted");
    {
        Preflight checkFile;
        check(checkFile.start(library(),40ms),"No verification task");
        auto end=Clock::now()+3s;
        while(!checkFile.ready() && Clock::now()<end)std::this_thread::yield();
        check(checkFile.ready(),"No result before expiry");
        std::this_thread::sleep_for(70ms);
        check(!checkFile.claim(),"Expired verification accepted");
        check(checkFile.start(library()),"Restart failed");
        checkFile.cancel();
        check(!checkFile.claim(),"Cancelled task returned a result");
        check(checkFile.start(library()),"Retry failed");
        auto result=checkFile.claim();
        check(result && !result->valid,"Unknown image accepted");
    }
    Library dll(library());
    check(dll.get<HOOKPROC>("EditorLayoutTest") && dll.get<HOOKPROC>("EditorCommands16"),"Missing exports");
    for(int i=0;i<3;++i){
        auto path=fixture(root,i);
        Handle input(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
        check(bool(input),"Missing map");
        auto before=digest(input.value);
        for(auto& m:modules){
            auto p=parse({path,L"--module",m.name,L"--mode",L"Experimental",L"--enable",L"map-open"});
            check(!p.extension() && p.command().back()==m.flag,"Direct map launch");
            auto data=warm(path,m.name,8*MiB,Clock::now()+2s,true);
            check(data.complete && data.bytes<=8*MiB && data.selected==data.matched,"Short read");
            std::wcout<<names[i]<<L","<<m.name<<L","<<data.bytes<<L","<<data.regions<<L","<<data.matched<<L","<<data.selected<<L"\n";
        }
        check(SetFilePointerEx(input.value,{},nullptr,FILE_BEGIN) && before==digest(input.value),"Map changed");
    }
    std::wcout<<L"OK "<<checked<<L"\n";
}
void identityBench(int pairs){
    auto path=editor();
    std::wcout<<L"pair,arm,open_ms,read_ms,hash_ms,full_ms,click_ms,bytes\n";
    for(int pair=1;pair<=pairs;++pair){
        for(int k=0;k<2;++k){
            bool eager=(pair+k)%2==0;
            Preflight checkFile;
            if(eager){
                check(checkFile.start(path),"Verification task unavailable");
                auto deadline=Clock::now()+8s;
                while(!checkFile.ready() && Clock::now()<deadline)std::this_thread::sleep_for(1ms);
                check(checkFile.ready(),"Verification timeout");
            }
            auto clicked=Clock::now();
            Handle guard(readLock(path));
            auto result=eager?checkFile.claim():std::make_unique<Identity>(path);
            check(result && result->matches(guard.value),"Missing verified identity");
            double elapsed=ms(clicked);
            auto& t=result->cost;
            std::wcout<<pair<<L","<<(eager?L"prepared":L"serial")<<L","<<t.open<<L","<<t.read<<L","
                      <<t.hash<<L","<<t.total<<L","<<elapsed<<L","<<t.bytes<<L"\n";
            Handle other(readLock(library()));
            check(!result->matches(other.value),"Replaced image matched");
        }
    }
}
void labelsBench(int pairs){
    std::wcout<<L"rows,pair,mode,ms\n";
    for(auto count:{1097,6720,10142}){
        Words source;
        for(int i=0;i<count;++i)source.push_back(L"Объект / "+std::to_wstring(i%2536));
        for(int pair=1;pair<=pairs;++pair)for(int j=0;j<2;++j){
            bool shared=(pair+j)%2==0;
            struct Prior{W label;LPARAM id;};
            std::vector<Prior> old;
            jump16::DialogRows rows;
            std::shared_ptr<const Words> snapshot;
            auto begin=Clock::now();
            if(shared){
                require(rows.load(count,[&](int i,W& label,LPARAM& id){
                    label.assign(source[i]);id=i+1;return true;
                }),"Snapshot failed");
                snapshot=rows.names;
            }else{
                old.resize(count);
                for(int i=0;i<count;++i){
                    old[i].label.assign(source[i]);old[i].id=i+1;
                }
                if(count>=2048){
                    auto copy=std::make_shared<Words>();
                    copy->reserve(count);
                    for(auto& row:old)copy->push_back(row.label);
                    snapshot=copy;
                }
            }
            auto elapsed=ms(begin);
            if(snapshot)require(*snapshot==source,"Wrong labels");
            for(int i=0;i<count;++i)require(shared?rows.matches(i,source[i],i+1):
                old[i].label==source[i] && old[i].id==i+1,"Wrong order");
            std::wcout<<count<<L","<<pair<<L","<<(shared?L"shared":L"prior")<<L","<<elapsed<<L"\n";
        }
    }
}
void mapJobs(const Path& root,int pairs){
    std::wcout<<L"map,pair,workers,ms,map_ms,index_ms,runtime_ms,bytes\n";
    for(int i=0;i<3;++i)for(int pair=1;pair<=pairs;++pair){
        uint64_t expected=0;
        for(int k=0;k<2;++k){
            auto workers=(pair+k)%2?L"2":L"4";
            Words args={fixture(root,i),L"--mode",L"Experimental",L"--workers",workers,L"--enable",L"startup-index",L"map-open"};
            if(W(workers)==L"4")args.push_back(L"map-3");
            auto p=parse(args);
            Startup tasks(p);
            auto begin=Clock::now();
            tasks.start();tasks.start();tasks.finish();
            auto elapsed=ms(begin);
            uint64_t bytes=0;
            for(auto job:tasks.jobs){
                require(tasks.results[job].complete && tasks.times[job].lane && tasks.times[job].work>0,"Incomplete job");
                bytes+=tasks.results[job].bytes;
            }
            require(tasks.jobs.size()==3 && (!expected || expected==bytes),"Mismatched map read");
            expected=bytes;
            std::wcout<<names[i]<<L","<<pair<<L","<<workers<<L","<<elapsed;
            for(auto& timing:tasks.times)std::wcout<<L","<<timing.work;
            std::wcout<<L","<<bytes<<L"\n";
        }
    }
}
void startup(const Path& root,int pairs,bool cold){
    std::wcout<<L"mode,pair,workers,ms,index,runtime,archive\n";
    for(int pair=1;pair<=pairs;++pair){
        for(int k=0;k<(cold?1:2);++k)for(bool map:{false,true}){
            if(cold && !map)continue;
            int lanes=cold?2:(pair%2==1)?k+1:2-k;
            Plan p;
            p.mode=L"Experimental";p.selected={L"startup-index",L"map-open"};p.workers=lanes;
            if(map)p.map=fixture(root,2);
            p.validate();
            auto begin=Clock::now();
            Startup tasks(p);
            tasks.start();tasks.finish();
            auto elapsed=ms(begin);
            auto& out=tasks.results;
            require(out[1].complete && out[2].complete && (!map || out[0].complete),"Incomplete startup job");
            std::wcout<<(map?L"map":L"install")<<L","<<pair<<L","<<lanes<<L","<<elapsed<<L","
                      <<out[1].bytes<<L","<<out[2].bytes<<L","<<out[0].bytes<<L"\n";
        }
    }
}
}
int wmain(int argc,wchar_t** argv){
    try{
        if(argc==2 && W(argv[1])==L"verify-reports"){
            verifyMatrix();
            std::cout<<"Report checks passed: "<<checked<<"\n";
            return 0;
        }
        if(argc==4 && W(argv[1])==L"pair-phases")return pilot::pairFolders(argv[2],argv[3],true);
        if(argc==4 && W(argv[1])==L"pair-report")return pilot::pairFolders(argv[2],argv[3]);
        if(argc==4 && W(argv[1])==L"matrix")return pilot::matrixFolders(argv[2],argv[3]);
        if(argc>=4 && W(argv[1])==L"compare")return pilot::compare(Words(argv+2,argv+argc));
        require(argc==3 || argc==4,"bench018 pair-report|pair-phases MAP SERIES | verify-reports | matrix FIXTURES SERIES | verify FIXTURES | startup FIXTURES [PAIRS] | cold-map FIXTURES");
        W cmd=argv[1];
        if(cmd==L"labels" && argc==3){
            int pairs=std::stoi(argv[2]);
            require(pairs>=1 && pairs<=100,"Invalid label pairs");
            labelsBench(pairs);
        }else if(cmd==L"map-jobs" && argc==4){
            int pairs=std::stoi(argv[3]);
            require(pairs>=1 && pairs<=100,"Invalid map pairs");
            mapJobs(argv[2],pairs);
        }else if(cmd==L"identity" && argc==3){
            int pairs=std::stoi(argv[2]);
            require(pairs>=1 && pairs<=100,"Invalid verification pairs");
            identityBench(pairs);
        }else if(cmd==L"verify" && argc==3)verify(argv[2]);
        else if(cmd==L"startup" || (cmd==L"cold-map" && argc==3)){
            int pairs=argc==4?std::stoi(argv[3]):20;
            require(pairs>=1 && pairs<=1000,"Invalid pairs");
            startup(argv[2],cmd==L"cold-map"?1:pairs,cmd==L"cold-map");
        }else throw std::invalid_argument("Unknown CPU test");
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
