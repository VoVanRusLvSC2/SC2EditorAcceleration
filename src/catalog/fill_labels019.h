#pragma once
#include "captions018.h"
#include <cwchar>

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
    unsigned virtualReads=0,virtualSame=0,virtualWrites=0;
    void reset()noexcept{channels={};reused=stored=virtualReads=virtualSame=virtualWrites=0;}
    // Only hidden, unmaterialized rows with literal, NUL-terminated text.
    // The string length is already known. Do not copy past the terminator.
    bool readVirtual(const Label& label,wchar_t* out,int capacity)noexcept{
        if(!label || !out || capacity<=0 || label->size()>510)return false;
        auto n=(std::min)(label->size(),size_t(capacity-1));
        if(n)std::wmemmove(out,label->data(),n);
        out[n]=0;++virtualReads;
        return true;
    }
    template<class Make>
    bool writeVirtual(Label& label,const wchar_t* text,Make prepare){
        if(!text || !label)return false;
        auto n=wcsnlen_s(text,511);
        if(n>510)return false;
        const std::wstring_view incoming(text,n);
        if(*label==incoming){++virtualSame;return true;}
        auto next=prepare(incoming);
        if(!next)return false;
        label=std::move(next);++virtualWrites;
        return true;
    }
#ifdef SC2_V22
    // Trigger trees have many consecutive placeholders but few cross-page
    // matches. Only hold the two most recent labels of each sibling channel.
    template<class Make>
    Label local(unsigned channel,std::wstring_view text,Make make){
        auto& current=channels[channel%channels.size()];
        if(current.first && *current.first==text){++reused;return current.first;}
        if(current.second && *current.second==text){
            ++reused;std::swap(current.first,current.second);return current.first;
        }
        auto label=make(text);
        current.second=std::move(current.first);
        current.first=label;
        ++stored;
        return label;
    }
#endif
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
