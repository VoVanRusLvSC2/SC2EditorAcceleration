#pragma once
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

namespace opening018 {
// The native control owns the row. The cache owns only literal text or an
// immutable caption reference. A zero generation never authorizes a skip.
struct RowCell {
    using Label=std::shared_ptr<const std::wstring>;
    unsigned long long generation=0;
    std::variant<std::monostate,std::wstring,Label> value;
    bool matches(std::wstring_view key)const{
        if(auto p=std::get_if<Label>(&value))return key==**p;
        if(auto p=std::get_if<std::wstring>(&value))return key==*p;
        return false;
    }
    void assign(std::wstring_view text,Label pooled){
        if(pooled)value=std::move(pooled);
        else if(auto p=std::get_if<std::wstring>(&value))p->assign(text);
        else value.emplace<std::wstring>(text);
    }
};

// A band covers 128 rows. Native column zero is excluded even if empty.
// Allocating another column must never move a cell used by a nested message.
class RowBand {
    using Column=std::array<RowCell,128>;
    std::array<std::unique_ptr<Column>,6> columns{};
public:
    RowCell* slot(unsigned offset,unsigned subitem,bool create){
        if(offset>=128 || !subitem || subitem>columns.size())return nullptr;
        auto& column=columns[subitem-1];
        if(!column && create)column=std::make_unique<Column>();
        return column?&(*column)[offset]:nullptr;
    }
};
}
