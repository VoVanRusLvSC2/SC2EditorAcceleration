#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace app {
namespace fs=std::filesystem;
using Path=fs::path;
using W=std::wstring;
using Words=std::vector<W>;
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
using namespace std::chrono_literals;
inline double ms(Time t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
inline W env(const wchar_t* name,W fallback=L""){
    auto size=GetEnvironmentVariableW(name,nullptr,0);
    if(!size)return fallback;
    W value(size,0);
    auto n=GetEnvironmentVariableW(name,value.data(),size);
    if(n>=size)throw std::runtime_error("Environment changed");
    value.resize(n);
    return value;
}
inline Path executable(){
    W name(32768,0);
    auto n=GetModuleFileNameW(nullptr,name.data(),DWORD(name.size()));
    if(!n || n>=name.size())throw std::runtime_error("No executable path");
    return Path(name.substr(0,n));
}
inline Path binary(){return executable().parent_path();}
#ifdef SC2_V23
inline Path home(){return fs::absolute(env(L"SC2_V23_HOME",binary().wstring()));}
inline constexpr wchar_t release[]=L"0.23";
inline constexpr char releaseAscii[]="0.23";
inline constexpr wchar_t liveRunner[]=L"live023.exe";
#elif defined(SC2_V22)
inline Path home(){return fs::absolute(env(L"SC2_V22_HOME",binary().wstring()));}
inline constexpr wchar_t release[]=L"0.22";
inline constexpr char releaseAscii[]="0.22";
inline constexpr wchar_t liveRunner[]=L"live022.exe";
#elif defined(SC2_V21)
inline Path home(){return fs::absolute(env(L"SC2_V21_HOME",binary().wstring()));}
inline constexpr wchar_t release[]=L"0.21";
inline constexpr char releaseAscii[]="0.21";
inline constexpr wchar_t liveRunner[]=L"live021.exe";
#elif defined(SC2_V20)
inline Path home(){return fs::absolute(env(L"SC2_V20_HOME",binary().wstring()));}
inline constexpr wchar_t release[]=L"0.20";
inline constexpr char releaseAscii[]="0.20";
inline constexpr wchar_t liveRunner[]=L"live020.exe";
#elif defined(SC2_V19)
inline constexpr wchar_t liveRunner[]=L"live019.exe";
inline Path home(){return fs::absolute(env(L"SC2_V19_HOME",binary().wstring()));}
inline constexpr wchar_t release[]=L"0.19";
inline constexpr char releaseAscii[]="0.19";
#else
inline constexpr wchar_t release[]=L"0.18";
inline constexpr char releaseAscii[]="0.18";
inline Path home(){return fs::absolute(env(L"SC2_V18_HOME",binary().wstring()));}
#endif
inline Path game(){return fs::absolute(env(L"SC2_INSTALL",LR"(C:\Program Files (x86)\StarCraft II)"));}
inline Path editor(){return game()/L"Support64"/L"SC2Editor_x64.exe";}
#ifdef SC2_V23
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog023.dll";}
#elif defined(SC2_V22)
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog022.dll";}
#elif defined(SC2_V21)
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog021.dll";}
#elif defined(SC2_V20)
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog020.dll";}
#elif defined(SC2_V19)
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog019.dll";}
#else
inline Path library(){return home()/L"bin"/L"SC2EditorCatalog018.dll";}
#endif
inline W lower(W s){for(auto& c:s)if(c>=L'A' && c<=L'Z')c+=32;return s;}
inline W quote(const W& s){
    // Match the known direct-open command. The editor may parse the raw line
    // itself. Only paths/values containing whitespace or quotes need escaping.
    if(!s.empty() && s.find_first_of(L" \t\"")==W::npos)return s;
    W out=L"\"";
    unsigned slash=0;
    for(auto c:s){
        if(c==L'\\'){++slash;continue;}
        out.append(c==L'"'?2*slash+1:slash,L'\\');
        slash=0;out+=c;
    }
    out.append(2*slash,L'\\');
    return out+L'"';
}
inline W line(const Words& args){
    W out;
    for(auto& a:args){if(!out.empty())out+=L' ';out+=quote(a);}
    return out;
}
inline const Words modes={L"Auto",L"Original",L"Experimental",L"Performance",L"Maximum"};
inline const Words widths={L"1",L"2",L"4",L"8",L"12",L"16"};
struct Module { const wchar_t *name,*alias,*flag; };
inline constexpr Module modules[]={
    {L"Terrain",L"Рельеф",L"-modterrain"},{L"Triggers",L"Триггеры",L"-modtrigger"},
    {L"Data",L"Данные",L"-moddata"},{L"Text",L"Текст",L"-modtext"},
    {L"Import",L"Импорт",L"-modimport"},{L"AI",L"ИИ",L"-modai"},
    {L"UI",L"Интерфейс",L"-modui"},{L"Cutscenes",L"Кат-сцены",L"-modcutscene"},
    {L"Overview Manager",L"Обзор",L"-modoverview"}
};
struct Feature {const wchar_t *name,*title,*variable;};
inline constexpr Feature features[]={
#ifdef SC2_V23
    {L"fast23",L"0.23 · First open",L"SC2_V23_FAST"},
    {L"scene23",L"Cutscenes 0.23",L"SC2_V23_SCENE"},
    {L"grid23",L"Data 0.23",L"SC2_V23_GRID"},
#endif
#ifdef SC2_V22
    {L"open22",L"Data · точные повторы",L"SC2_V22_OPEN"},
    {L"pack22",L"Data · индекс в пуле",L"SC2_V22_PACK"},
    {L"tree22",L"UI и Triggers · 0.22",L"SC2_V22_TREE"},
#endif
#ifdef SC2_V21
    {L"cpu21",L"0.21 · CPU при открытии",L"SC2_V21_CPU"},
#endif
#ifdef SC2_V20
    {L"column20",L"Data · текст для ширины",L"SC2_V20_COLUMN"},
    {L"data-pages20",L"Data · потоки и пути",L"SC2_V20_DATA_PAGES"},
    {L"layout20",L"UI · параметры и связи",L"SC2_V20_LAYOUT"},
    {L"trigger20",L"Triggers · три дерева",L"SC2_V20_TRIGGER"},
    {L"apply20",L"0.20 · применять кэш",L"SC2_V20_APPLY"},
    {L"burst20",L"Data · резерв CPU до 60%",L"SC2_V20_BURST"},
#endif
#ifdef SC2_V19
    {L"data-flow19",L"Data · общие подписи",L"SC2_V19_DATA_FLOW"},
    {L"tree-flow19",L"UI / Triggers · подписи",L"SC2_V19_TREE_FLOW"},
    {L"data-width19",L"Data · ширина текста",L"SC2_V19_WIDTH"},
    {L"opening19",L"Data / UI / Triggers · сверка",L"SC2_V19_OPENING"},
    {L"routes19",L"P1005 · RVA",L"SC2_V19_ROUTES"},
#endif
    {L"assets",L"Пути ресурсов",L"SC2_V17_ASSETS"},
    {L"grid",L"Таблица Data",nullptr},
    {L"links",L"Связи UI и Triggers",L"SC2_V16_LINKS"},
    {L"jump",L"Переход в Data",nullptr},
    {L"scene",L"Каталог Cutscenes",nullptr},
    {L"priority",L"Приоритет команд",L"SC2_V16_COMMANDS"},
    {L"archive",L"Console → Browse",L"SC2_V17_ARCHIVE"},
    {L"layout-index",L"UI · сверка индекса",L"SC2_V17_LAYOUT_INDEX"},
    {L"trigger-index",L"Triggers · сверка индекса",L"SC2_V17_TRIGGER_INDEX"},
    {L"layout-tree",L"UI · ветви по запросу",L"SC2_V17_LAYOUT_TREE"},
    {L"trigger-tree",L"Triggers · ветви по запросу",L"SC2_V17_TRIGGER_TREE"},
    {L"data-index",L"Data · индекс",L"SC2_V17_DATA_INDEX"},
    {L"data-parallel",L"Data · потоки",L"SC2_V17_DATA_PARALLEL"},
    {L"data-labels",L"Data · подписи",L"SC2_V16_CELLS"},
    {L"data-visible",L"Data · видимые строки",L"SC2_V17_DATA_VISIBLE"},
    {L"map-open",L"Чтение карты",L"SC2_V17_MAP_OPEN"},
    {L"scene-reuse",L"Повтор каталога",L"SC2_V17_SCENE_REUSE"},
    {L"captions",L"Подписи деревьев",L"SC2_V18_CAPTIONS"},
    {L"reserve",L"Резерв памяти",L"SC2_V18_RESERVE"},
    {L"data-snapshot",L"Снимок Data",L"SC2_V18_SNAPSHOT"},
    {L"tree-pages",L"Страницы подписей",L"SC2_V18_TREE_PAGES"},
    {L"tree-params",L"Параметры узлов",L"SC2_V18_TREE_PARAMS"},
    {L"tree-inserts",L"Вставка в свёрнутые ветви",L"SC2_V18_TREE_INSERTS"},
    {L"asset-groups",L"Группы ресурсов",L"SC2_V18_ASSET_GROUPS"},
    {L"startup-index",L"Индексы при запуске",nullptr},
    {L"map-3",L"Карта · третий поток",nullptr},
    {L"tree-level",L"Сортировка одной ветви",L"SC2_V18_TREE_LEVEL"},
    {L"data-fill",L"Data · шрифт категории",L"SC2_V18_DATA_FILL"},
    {L"opening-pool",L"Потоки при заполнении окон",L"SC2_V18_OPENING_POOL"},
    {L"tree-local",L"UI и Triggers · локально",L"SC2_V18_TREE_LOCAL"},
    {L"data-local",L"Data · локально",L"SC2_V18_DATA_LOCAL"},
    {L"tree-compact",L"UI, Triggers · память",L"SC2_V18_TREE_COMPACT"},
    {L"data-reuse",L"Data · повтор строк",L"SC2_V18_DATA_REUSE"},
    {L"tree-prev",L"UI, Triggers · соседи",L"SC2_V18_TREE_PREV"},
    {L"trigger-height",L"Triggers · высота узла",L"SC2_V18_TRIGGER_HEIGHT"},
    {L"data-bands",L"Data · очистка в фоне",L"SC2_V18_DATA_BANDS"},
    {L"map-io",L"Карта · очередь чтения",nullptr},
    {L"data-runs",L"Data · границы строк",L"SC2_V18_DATA_RUNS"},
    {L"data-stage",L"Data · память таблицы",L"SC2_V18_DATA_STAGE"},
    {L"tree-stage",L"UI и Triggers · память строк",L"SC2_V18_TREE_STAGE"}
};
inline bool known(const W& text){
    for(auto& f:features)if(text==f.name)return true;
    return false;
}
inline void require(bool test,const char* why){if(!test)throw std::invalid_argument(why);}
struct Plan {
    W mode=L"Auto",module=L"Text";
    Path map;
    int workers=0;
    bool monitor=false,preview=false,preload=false,metrics=false;
    std::set<W> selected;
    bool has(const W& feature)const{return selected.count(feature)!=0;}
    bool extension()const{
        return selected.size()>size_t(has(L"map-io"))+size_t(has(L"map-3"))+size_t(has(L"startup-index"))+size_t(!map.empty() && has(L"map-open"));
    }
    const Module& target()const{
        for(auto& m:modules)if(module==m.name)return m;
        throw std::invalid_argument("Unknown initial module");
    }
    Words command()const{
        Words cmd={editor().wstring(),L"-product",L"SC2"};
        if(!map.empty())cmd.insert(cmd.end(),{L"-loadfile",map.wstring(),target().flag});
        return cmd;
    }
    void validate(){
        require(std::find(modes.begin(),modes.end(),mode)!=modes.end(),"Unknown mode");
        target();
        if(!map.empty()){
            auto ext=lower(map.extension().wstring());
            require((ext==L".sc2map" || ext==L".sc2mod") && fs::is_regular_file(map),"Expected an existing SC2Map or SC2Mod");
            map=fs::canonical(map);
        }
        if(mode==L"Experimental"){
            require(!selected.empty(),"Select at least one experiment");
            #ifdef SC2_V19
#ifdef SC2_V20
#ifdef SC2_V21
#ifdef SC2_V22
#ifdef SC2_V23
            if(has(L"fast23"))selected.insert({L"scene23",L"grid23",L"tree22",L"tree-inserts",L"tree-prev"});
            if(has(L"scene23"))selected.insert(L"scene");
            if(has(L"grid23"))selected.insert(L"pack22");
#endif
            if(has(L"tree22")){
                for(auto other:{L"cpu21",L"layout20",L"trigger20",L"tree-flow19",L"tree-stage",L"tree-compact",
                                L"tree-local",L"captions",L"opening19",L"tree-params",L"data-flow19"})
                    require(!has(other),"Select just one tree policy for 0.22");
                if(!has(L"layout-tree") && !has(L"trigger-tree"))
                    selected.insert({L"layout-tree",L"trigger-tree"});
                selected.insert({L"reserve",L"tree-pages"});
                monitor=true;
            }
            if(has(L"pack22"))selected.insert(L"open22");
            if(has(L"open22")){
                for(auto other:{L"cpu21",L"column20",L"data-pages20",L"burst20",L"opening19",
                                L"data-flow19",L"data-visible",L"data-labels",L"data-width19",
                                L"grid",L"data-index",L"data-parallel",L"jump",L"data-fill"})
                    require(!has(other),"Select just one Data table policy for 0.22");
                selected.insert(L"data-local");
                monitor=true;
            }
#endif
            if(has(L"cpu21")){
                require(!has(L"column20") && !has(L"data-pages20") && !has(L"burst20") &&
                        !has(L"layout20") && !has(L"trigger20") && !has(L"apply20") &&
                        !has(L"opening19"),"Choose either cpu21 or the alternative control observers");
                if(!has(L"data-flow19") && !has(L"tree-flow19"))
                    selected.insert({L"data-flow19",L"tree-flow19"});
                if(has(L"data-flow19"))
                    selected.insert({L"data-local",L"data-stage",L"data-bands"});
                if(has(L"tree-flow19"))selected.insert(L"reserve");
                monitor=true;
            }
#endif
            if(has(L"burst20"))selected.insert(L"data-pages20");
            if(has(L"data-pages20"))selected.insert(L"column20");
            if(has(L"column20")){
                require(!has(L"grid") && !has(L"data-visible") && !has(L"data-labels") &&
                        !has(L"data-flow19") && !has(L"data-width19") && !has(L"opening19") &&
                        !has(L"data-index") && !has(L"data-parallel") && !has(L"jump"),
                        "Use a single Data table policy");
                selected.insert(L"data-local");
                monitor=true;
            }
            if(has(L"layout20") || has(L"trigger20")){
                require(!has(L"layout-tree") && !has(L"trigger-tree") && !has(L"layout-index") &&
                        !has(L"trigger-index") && !has(L"links") && !has(L"tree-flow19") && !has(L"tree-local"),
                        "Use a single UI / Triggers tree policy");
                monitor=true;
            }
            require(!has(L"apply20") || has(L"column20") || has(L"layout20") || has(L"trigger20"),
                    "Choose a 0.20 read cache");
#endif
            if(has(L"data-flow19"))selected.insert({L"data-labels",L"opening-pool"});
            if(has(L"tree-flow19")){
                if(!has(L"layout-tree") && !has(L"trigger-tree"))
                    selected.insert({L"layout-tree",L"trigger-tree"});
                selected.insert({L"tree-pages",L"captions",L"opening-pool"});
                require(!has(L"tree-stage") && !has(L"tree-compact"),"tree-flow19 owns caption pages");
            }
            if(has(L"data-width19")){
                require(!has(L"opening19"),"Width experiment conflicts with the shadow control");
                selected.insert(L"data-visible");
            }
            if(!workers)workers=8;
#else
            if(!workers)workers=2;
#endif
        }else{
            require(selected.empty() && !workers,"Overrides require Experimental");
            #ifdef SC2_V19
            // No Auto work is started until at least one feature graduates.
            if(mode==L"Auto")workers=8;
#endif
            if(mode==L"Maximum" || mode==L"Performance"){
                selected={L"layout-tree",L"trigger-tree",L"data-visible",L"priority",L"tree-pages",
                          L"reserve",L"data-index",L"data-parallel"};
                if(mode==L"Maximum")selected.insert(L"data-snapshot");
                workers=mode==L"Maximum"?16:8;
            }
        }
        if(workers)require(std::find(widths.begin(),widths.end(),std::to_wstring(workers))!=widths.end(),"Invalid worker count");
        for(auto& f:selected)require(known(f),"Unknown experiment");
        require(!has(L"map-io") || (!map.empty() && has(L"map-open")),"map-io requires a map and map-open");
        require(!has(L"map-3") || (!map.empty() && workers>=4 && has(L"startup-index") && has(L"map-open")),
                "map-3 requires a map, map-open, startup-index and at least four workers");
        require(!has(L"asset-groups") || has(L"assets"),"asset-groups requires assets");
        require(!has(L"opening-pool") || has(L"captions") || has(L"data-labels"),
                "opening-pool requires captions or data-labels");
        require(!has(L"data-runs") || has(L"data-visible"),"data-runs requires data-visible");
        require(!has(L"data-stage") || has(L"data-labels"),"data-stage requires data-labels");
        require(!has(L"tree-stage") || has(L"tree-pages"),"tree-stage requires tree-pages");
        require(!(has(L"tree-stage") && has(L"tree-compact") && has(L"captions") && has(L"opening-pool")),
                "Packed captions own a different page format");
        require(!has(L"data-bands") || has(L"data-labels"),"data-bands requires data-labels");
        require(!has(L"data-fill") || has(L"data-visible"),"data-fill requires data-visible");
        require(!has(L"data-reuse") || has(L"data-snapshot"),"data-reuse requires data-snapshot");
        require(!has(L"data-snapshot") || (has(L"data-visible") && has(L"data-parallel")),
                "data-snapshot requires data-visible and data-parallel");
        require(!has(L"trigger-height") || has(L"trigger-tree"),"trigger-height requires trigger-tree");
        require(!(has(L"tree-prev") || has(L"captions") || has(L"reserve") || has(L"tree-pages") || has(L"tree-params") || has(L"tree-inserts") || has(L"tree-level") || has(L"tree-local") || has(L"tree-compact")) ||
                has(L"layout-tree") || has(L"trigger-tree"),"Choose layout-tree or trigger-tree");
        require(!has(L"tree-local") || (!has(L"layout-index") && !has(L"trigger-index")),
                "Local tree mode requires a single tree policy");
        for(W prefix:{L"layout",L"trigger"})
            require(has(L"links")+has(prefix+L"-tree")+has(prefix+L"-index")<=1,"Conflicting tree modes");
        #ifdef SC2_V19
        require(!has(L"opening19") || has(L"data-visible") || has(L"layout-index") || has(L"trigger-index"),
                "opening19 needs data-visible, layout-index or trigger-index");
        if(has(L"routes19") || has(L"opening19"))monitor=true;
#endif
        require(!metrics || (mode==L"Experimental" && extension()),"Metrics require an Experimental DLL feature");
        require(!preload || preview,"Offline reads require --dry-run");
    }
    std::map<W,W> flags()const{
        std::map<W,W> result;
        auto put=[&](const W& key,bool on){result[key]=on?L"1":L"0";};
        for(auto& f:features)if(f.variable)put(f.variable,has(f.name));
        bool jump=has(L"jump")||has(L"data-index")||has(L"data-parallel");
        bool first=(has(L"opening19") && has(L"data-visible"))||has(L"grid")||has(L"data-labels")||has(L"data-visible")||has(L"data-local");
        bool scene=has(L"scene")||has(L"scene-reuse");
        put(L"SC2_V17_JUMP",jump);put(L"SC2_V16_JUMP",jump);
        put(L"SC2_V16_FIRST_GRID",first);put(L"SC2_V16_GRID",first||jump);
        put(L"SC2_SCENE15",scene);put(L"SC2_V14_ASSETS",has(L"assets")||scene);
        put(L"SC2_V17_BROWSE",has(L"archive"));
        for(auto key:{L"SC2_ACCEL_CATALOG",L"SC2_V11_DISPATCH",L"SC2_V18_READS",L"SC2_V18_FONT"})put(key,true);
        for(auto key:{L"SC2_V16_TREE",L"SC2_V14_DISK",L"SC2_V17_DATA_AUDIT"})put(key,false);
        // Local experiments avoid legacy paths in unrelated modules. Keep
        // explicit host opt-outs and any requested tree observer intact.
        if(has(L"tree-local") || has(L"data-local") || has(L"tree22")){
            if(!has(L"layout20") && !has(L"layout-tree") && !has(L"layout-index") && !has(L"links"))put(L"SC2_V11_UI",false);
            if(!has(L"trigger20") && !has(L"trigger-tree") && !has(L"trigger-index") && !has(L"links"))put(L"SC2_V11_TRIGGERS",false);
            if(!jump && !first)put(L"SC2_V11_DATA",false);
            if(!has(L"assets") && !scene)put(L"SC2_V11_ASSETS",false);
        }
        #ifdef SC2_V19
        put(L"SC2_V19_POOL",extension() && (has(L"data-parallel") || has(L"opening-pool") ||
            has(L"tree-stage") || has(L"data-stage") || has(L"assets") || has(L"opening19") || has(L"data-pages20")));
#endif
#ifdef SC2_V22
        put(L"SC2_V22_LAYOUT_POOL",has(L"tree22") && has(L"layout-tree"));
#endif
        put(L"SC2_V18_METRICS",metrics);
        result[L"SC2_V17_WORKERS"]=std::to_wstring(workers);
        return result;
    }
};
inline Plan parse(const Words& args,const Path& fixture={}){
    // In trials the positional map is mandatory and supplied separately.
    // Validate it before map-3 dependencies. Reject any second positional map.
    Plan p;p.map=fixture;
    std::set<W> found;
    for(size_t i=0;i<args.size();++i){
        auto arg=args[i];
        if(arg.substr(0,2)!=L"--"){
            require(p.map.empty() && !arg.empty(),"Unexpected positional argument");
            p.map=arg;continue;
        }
        require(found.insert(arg).second,"Repeated option");
        if(arg==L"--metrics"){p.metrics=true;p.monitor=true;continue;}
        if(arg==L"--monitor"){p.monitor=true;continue;}
        if(arg==L"--dry-run"){p.preview=true;continue;}
        if(arg==L"--read-ahead"){p.preload=true;continue;}
        require(++i<args.size(),"Missing option value");
        if(arg==L"--module")p.module=args[i];
        else if(arg==L"--mode")p.mode=args[i];
        else if(arg==L"--workers"){
            require(std::find(widths.begin(),widths.end(),args[i])!=widths.end(),"Invalid workers");
            p.workers=std::stoi(args[i]);
        }else if(arg==L"--enable"){
            do{
                require(known(args[i]) && p.selected.insert(args[i]).second,"Unknown or repeated feature");
                if(i+1==args.size() || !known(args[i+1]))break;
                ++i;
            }while(true);
        }else throw std::invalid_argument("Unknown option");
    }
    p.validate();return p;
}
}
