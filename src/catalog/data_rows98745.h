#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

// Partial reconstruction of the 98745 table builder at 0x51C950. Offsets
// describe the archived image. Never reinterpret an editor pointer as this type.
namespace data98745 {
using Ordinal=std::uint32_t;
struct Column {
    std::int32_t destination;
    std::byte unknown[276];
};
struct IndexArray {
    Ordinal count;
    std::byte unknown[4];
    Ordinal capacity;
    std::int32_t flags;
    std::uint64_t address;
};
struct ViewPrefix {
    std::byte unknown00[32];
    std::uint64_t grid;
    Ordinal columnCount;
    std::byte unknown2c[12];
    std::uint64_t columns;
    std::uint8_t keepSelection,sortEnabled;
    std::byte unknown42[2];
    Ordinal primary;
    std::uint8_t forward;
    std::byte unknown49[7];
    IndexArray sourceByRow,rowBySource;
};
static_assert(sizeof(Column)==0x118 && sizeof(IndexArray)==24);
static_assert(offsetof(ViewPrefix,grid)==32 && offsetof(ViewPrefix,columnCount)==40);
static_assert(offsetof(ViewPrefix,columns)==56 && offsetof(ViewPrefix,keepSelection)==64);
static_assert(offsetof(ViewPrefix,sortEnabled)==65 && offsetof(ViewPrefix,primary)==68 &&
              offsetof(ViewPrefix,forward)==72);
static_assert(offsetof(ViewPrefix,sourceByRow)+offsetof(IndexArray,address)==96);
static_assert(offsetof(ViewPrefix,rowBySource)+offsetof(IndexArray,address)==120);
static_assert(sizeof(ViewPrefix)==128);

// Build the inverse after the sort without assuming stability or unique labels.
// Only valid for a frozen order and column map. Generation comes from the caller.
struct Projection {
    struct Field {Ordinal index;std::int32_t destination;};
    std::vector<Ordinal> sourceByRow,rowBySource;
    std::vector<Field> visible;
    std::uint64_t generation;
    Projection(std::vector<Ordinal> order,const std::vector<Column>& columns,std::uint64_t version)
        :sourceByRow(std::move(order)),generation(version){
        if(sourceByRow.size()>INT32_MAX || columns.size()>INT32_MAX)
            throw std::length_error("table bounds");
        rowBySource.assign(sourceByRow.size(),UINT32_MAX);
        for(Ordinal row=0;row<sourceByRow.size();++row){
            auto source=sourceByRow[row];
            if(source>=rowBySource.size() || rowBySource[source]!=UINT32_MAX)
                throw std::invalid_argument("not a permutation");
            rowBySource[source]=row;
        }
        for(Ordinal k=0;k<columns.size();++k){
            auto target=columns[k].destination;
            if(target < -1)throw std::invalid_argument("unverified column");
            if(target!=-1)visible.push_back({k,target});
        }
    }
    // Snapshot-only model. A production adapter must preserve side effects
    // of slots 50, 46 and 51 even for two consecutive equal display labels.
    template<class Sink>
    bool visit(std::uint64_t revision,Sink& sink)const{
        if(generation!=revision)return false;
        for(Ordinal row=0;row<sourceByRow.size();++row){
            auto src=sourceByRow[row];
            sink.begin(src);
            for(auto field:visible){
                auto cell=sink.format(src,field.index);
                sink.text(row,field.destination,cell.text);
                sink.attribute(row,field.destination,0,cell.a);
                sink.attribute(row,field.destination,1,cell.b);
            }
            sink.end();
        }
        return true;
    }
};
}
