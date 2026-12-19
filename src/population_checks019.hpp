#pragma once
#include "catalog/population019.h"
namespace opening019 {
struct PopulationReplay19 {
    using Table=TablePopulation19;
    using Snapshot=TableSnapshot19;
    static auto collect(Table& table){
        if(table.pending.valid())table.pending.wait();
        return table.poll();
    }
    struct Sink {
        std::vector<uint32_t> events;
        std::vector<std::string> strings;
        void begin(Ordinal i){events.insert(events.end(),{50,i});}
        void format(Ordinal i,Ordinal j){events.insert(events.end(),{46,i,j});}
        void text(Ordinal i,int col,std::string_view s){
            events.insert(events.end(),{0x1F2FCC0,i,unsigned(col)});
            strings.emplace_back(s);
        }
        void attribute(Ordinal i,int col,int which,uint32_t v){
            events.insert(events.end(),{which?0x1F2FC20u:0x1F2FD70u,i,unsigned(col),v});
        }
        void end(){events.push_back(51);}
    };
    static std::string reference(const Snapshot::Object& row,unsigned mask){
        return mask&2?row.primary+" ("+row.secondary+")":row.display;
    }
    static void run(Pool& pool){
        using app::require;
        auto data=std::make_shared<Snapshot>();
        data->knownNameProvider=true;
        data->view.document=19;data->view.revision=1;data->view.category="Models";
        data->flags=2;
        data->view.columns={1,0,3,1};
        data->destinations={0,-1,2,3};
        for(unsigned i=0;i<257;++i){
            Snapshot::Object row;
            row.primary=i%7?"Unit"+std::to_string(i%19):"";
            row.secondary=i%5?std::string("\0id",3):"";
            row.display=i%3?"Имя":"";
            for(unsigned j=0;j<4;++j)row.fields.push_back({"type",i+j,i-j});
            data->objects.push_back(std::move(row));
        }
        Table table;
        unsigned cases=0;
        for(auto scenario:{"Data","Actors","Models"})for(unsigned mask:{0u,2u,4u,6u})
        for(unsigned filter:{0u,1u,2u}){
            auto s=std::make_shared<Snapshot>(*data);
            s->view.category=scenario;
            s->flags=mask;
            if(filter==1)s->matches={4};
            if(filter==2)s->matches={1,256,1,7,0};
            table.start(pool,s);
            auto prepared=collect(table);
            const auto unique=filter==2?4u:unsigned(s->count());
            require(prepared && prepared->namesBuilt==(mask&2?unique:0),"Unexpected number of NAME builds");
            auto order=prepared->sorted([](const auto& cells,Ordinal a,Ordinal b){
                return cells.text(a,0).compare(cells.text(b,0));
            });
            auto expected=data98745::sortOrdinals(s->count(),[&](Ordinal a,Ordinal b){
                return reference(s->objects.at(s->source(a)),mask).compare(reference(s->objects.at(s->source(b)),mask));
            });
            require(order==expected,"Table permutation drift");
            for(int wave=0;wave<2;++wave){
                if(wave)std::reverse(order.begin(),order.end());
                table.start(pool,s);
                require(table.poll()==prepared,"Duplicate preparation on redisplay");
                Sink actual,stock;
                auto pass=table.pass(order);
                require(bool(pass),"Missing table");
                while(!pass->done())require(pass->emit(17,actual),"Interrupted table");
                for(unsigned pos=0;pos<order.size();++pos){
                    auto src=s->matches.empty()?order[pos]:s->matches.at(order[pos]);
                    auto& row=s->objects.at(src);
                    stock.begin(order[pos]);
                    for(Ordinal j:{0u,2u,3u}){
                        auto& cell=row.fields[j];
                        stock.format(src,j);
                        stock.text(pos,int(j),j==2?cell.literal:reference(row,mask));
                        stock.attribute(pos,int(j),0,cell.first);
                        stock.attribute(pos,int(j),1,cell.second);
                    }
                    stock.end();
                }
                require(actual.events==stock.events && actual.strings==stock.strings,"Changed cell data or notifications");
                ++cases;
            }
        }
        auto small=std::make_shared<Snapshot>(*data);
        small->matches={0,1};
        table.start(pool,small);
        require(bool(collect(table)),"Missing small table");
        auto before=table.pass({0,1});Sink sink;
        require(before->emit(1,sink),"First slice");
        auto replaced=std::make_shared<Snapshot>(*small);
        replaced->objects[0].primary="new";
        table.start(pool,replaced);
        auto count=sink.events.size();
        require(!before->emit(1,sink) && sink.events.size()==count,"Old data after replacement");
        require(collect(table)->text(0,0)=="new ()","Stale same-revision row");
        auto bad=std::make_shared<Snapshot>(*data);
        bad->matches={257};
        bool rejected=false;
        try{table.start(pool,bad);}catch(const std::invalid_argument&){rejected=true;}
        require(rejected && !table.poll(),"Bad filter published");
        auto off=std::make_shared<Snapshot>(*data);off->attached=false;
        table.start(pool,off);
        require(table.pass({})->done(),"Detached source produced rows");
        std::cout<<"fill: "<<cases<<" passes, identical bytes and callback order, 257 expanded names for "
                    "1028 NAME writes in the two-pass model, stale snapshots rejected\n";
    }
};
}
