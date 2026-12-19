#pragma once
#include "captions018.h"

namespace opening019 {
// The previous value of a column or sibling group is usually a much better
// predictor than the previous item of a different column. Keep only the
// immutable text. The value in a control is never inferred from this cache.
class FillLabels19 {
    using Label=opening018::Captions::Label;
    struct Slot {Label first,second;};
    std::array<Slot,16> channels{};
public:
    unsigned reused=0,stored=0;
    void reset()noexcept{channels={};reused=stored=0;}
    Label intern(opening018::Captions& bank,accel17::Pool* workers,unsigned channel,std::wstring_view text){
        if(text.size()>510)return {};
        auto& current=channels[channel%channels.size()];
        if(current.first && *current.first==text){++reused;return current.first;}
        if(current.second && *current.second==text){
            ++reused;std::swap(current.first,current.second);return current.first;
        }
        // The directory examines the entire text after any hash hit.
        // On a miss, store once directly in the asynchronously indexed page.
        auto label=bank.find(text);
        if(!label){
            label=bank.pack(workers,text);
            if(!label)return {};
            ++stored;
        }
        current.second=std::move(current.first);
        current.first=label;
        return label;
    }
};
}
