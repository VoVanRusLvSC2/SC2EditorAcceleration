#pragma once
#include "catalog/data_shadow019.h"
namespace opening019 {
using app::require;
inline void checkData(Pool& pool){
    using namespace data98745;
    View19 view;
    view.document=1;view.revision=7;view.columns={1};view.category="Actors";
    unsigned cases=0;
    for(unsigned pattern=0;pattern<4;++pattern)for(bool ascending:{true,false}){
        view.ascending=ascending;
        using Input=std::vector<uint32_t>;
        auto rows=std::make_shared<Input>();
        for(uint32_t i=0;i<256;++i)rows->push_back(pattern==0?i:pattern==1?255-i:pattern==2?i%4:(i*191)%256);
        // Binary sort keys can contain embedded NULs. Use an owned copy.
        auto format=[](uint32_t key){
            return FrozenRow{std::string("\0",1)+char(key),{},0,0};
        };
        DataPopulationTransaction19 transaction;
        auto ticket=transaction.enter(view);
        std::atomic<unsigned> calls{0};
        auto pending=DataSortCache19::prepare<uint32_t>(pool,ticket,view,rows,[&](auto v){
            ++calls;return format(v);
        });
        require(pending.valid() && transaction.publish(ticket,pending.get()),"Failed Data preparation");
        auto again=transaction.enter(view);
        auto keys=transaction.lookup(again);
        require(keys && calls==256,"Repeated key generation");
        std::vector<std::pair<Ordinal,Ordinal>> original,reference;
        auto expected=sortOrdinals(256,[&](auto a,auto b){
            original.emplace_back(a,b);
            int cmp=int(rows->at(a))-int(rows->at(b));
            return ascending?cmp:-cmp;
        });
        SortPlan plan(*keys);
        auto result=sortOrdinals(256,[&](auto a,auto b){
            reference.emplace_back(a,b);
            return plan.compare(keys->at(a),keys->at(b));
        });
        auto order=prepareOrder(pool,ticket,keys).get().get();
        require(expected==result && reference==original && order.order==expected &&
                order.comparisons==original.size(),"Changed Data order");
        if(pattern<3 && ascending){
            const unsigned golden[]={1964,1974,5897};
            require(original.size()==golden[pattern],"P1005 comparison drift");
            std::cout<<"Data model "<<pattern<<": "<<original.size()*2<<" -> "<<calls.load()
                     <<" key builds, identical comparisons and permutation\n";
        }
        auto changed=view;changed.selection++;
        require(!transaction.lookup(transaction.enter(changed)) && ticket.stale(),"Selection cached");
        require(!transaction.publish(ticket,keys),"Stale publication");
        auto reentered=transaction.enter(view,true);
        require(!reentered.owner && !transaction.lookup(reentered),"Re-entry reused state");
        for(unsigned i=0;i<9;++i){
            auto t=transaction.enter(view);
            require(transaction.publish(t,keys),"Key ownership");
            auto v=view;
            switch(i){
            case 0:++v.document;break;case 1:++v.revision;break;case 2:++v.locale;break;
            case 3:++v.dependencies;break;case 4:++v.settings;break;case 5:v.columns={3,1};break;
            case 6:v.filter="Units";break;case 7:v.category="Models";break;default:v.ascending=!v.ascending;
            }
            require(!transaction.lookup(transaction.enter(v)) && t.stale(),"Invalid view reused");
        }
        ++cases;
    }
    LiteralCheck19 literals;
    literals.begin();
    for(int i=0;i<513;++i)literals.observe(i,L"captured",&pool);
    literals.observe(512,L"captured",&pool);
    literals.observe(512,L"changed",&pool);
    literals.observe(512,L"captured",&pool);
    require(literals.queued==512 && literals.matched==1 && literals.different==1,"Literal mismatch reused");
    literals.begin();
    literals.observe(5,L"gap",&pool);
    literals.observe(0,L"other",&pool);
    require(!literals.matched && !literals.queued,"Sparse display accepted");
    TextMetrics19 widths;
    auto revision=widths.generation();
    widths.remember(L"Models",142,revision);
    require(widths.lookup(L"Models")==142,"Metric miss");
    widths.invalidate();
    widths.remember(L"Models",142,revision);
    require(!widths.lookup(L"Models"),"Metric survived font change");
    std::cout<<"Data: "<<cases<<" cases, cancellation, re-entry and font changes OK\n";
}
inline void checkSchema(Pool& pool,const app::Path& path){
    using Index=accel17::DataCatalogIndex17;
    auto data=std::make_shared<Index::Snapshot>();
    std::ifstream in(path);
    std::string line;
    require(std::getline(in,line) && line.find("owner,size,field,type_name,offset,width,")==0,"Missing P1005 schema");
    unsigned total=0,external=0;
    while(std::getline(in,line)){
        std::istringstream input(line);
        std::vector<std::string> f;
        for(std::string item;std::getline(input,item,',');)f.push_back(item);
        require(f.size()==21 && f[19]=="1" && f[20]=="1" && !f[0].empty() && !f[2].empty(),"Unconfirmed field");
        auto number=[&](size_t i){
            size_t end=0;
            auto v=std::stoull(f.at(i),&end);
            require(v<=UINT32_MAX && end==f[i].size(),"Field bounds");
            return uint32_t(v);
        };
        const auto offset=number(4),width=number(5);
        // Width describes schema metadata. It is not a span in the owner.
        if(uint64_t(offset)+width>number(1))++external;
        data->fields[f[0]].push_back({f[0],f[2],offset,width});
        ++total;
    }
    require(in.eof() && ((total==5442 && data->fields.size()==1141) || (total==6316 && data->fields.size()==1303)),"Different P1005 revision");
    data->revision=1;data->complete=true;
    data->objects={{8,"SAbilCmdButton",L"same",{},{}},{8,"SAbilCmdButton",L"same",0,{0,0}},
                   {15,"SAbilCmdButton",L"other",{}, {1}}};
    Ticket t{std::make_shared<std::atomic<uint64_t>>(1),1};
    auto index=Index::parallel(pool,data,t).get();
    for(auto& [owner,list]:data->fields)for(auto& f:list)
        require(index.property(owner,f.name)==&f,"Schema lookup drift");
    require(index.byId.at(8)==Index::Positions({0,1}) && index.affected({0},1)==Index::Positions({0,1,2}) &&
        !index.affected({0},2),"Dependency invalidation");
    std::cout<<"schema: "<<total<<" fields, "<<data->fields.size()<<" owners, "<<external
             <<" non-inline candidates (metadata only), ordered references OK\n";
}
}
