// Logical indices exposed to a hidden two-column list. The underlying
// control still owns focus, edits and all state once it is materialized.
struct Row {
    LPARAM data=0;
    using Cell=std::conditional_t<gridOption(BlockCells),BlockText,std::wstring>;
    Cell cells[2];
};

struct HiddenRows {
    std::vector<Row> storage;
    std::vector<size_t> order, reusable;
    size_t beginGap=0, gap=0;
    bool mapped=false;
    bool indexed() const {return gridOption(IndexRows) && (!gridOption(LazyRows) || mapped);}
    void activateIndex() {
        order.resize(storage.size());
        for(size_t i=0;i<order.size();++i) order[i]=i;
        if(gridOption(ScatteredRows)) {
            reusable.reserve(gap);
            for(size_t i=0;i<gap;++i) reusable.push_back(beginGap+i);
        }
        mapped=true;
    }
    LabelBlocks labels;
    size_t size() const {
        return (indexed()?order.size():storage.size())-gap;
    }
    bool empty() const {return size()==0;}
    size_t capacity() const {return storage.capacity();}
    void reserve(size_t n) {
        storage.reserve(n);
        if(indexed()) order.reserve(n);
    }
    Row& operator[](size_t i) {
        const size_t physical=i+(i>=beginGap?gap:0);
        return storage[indexed()?order[physical]:physical];
    }
    template<class Item>
    void moveGap(Item* base,size_t to) {
        if(gap && to!=beginGap) {
            if(to<beginGap) {
                std::move_backward(base+to,base+beginGap,base+beginGap+gap);
            } else {
                std::move(base+beginGap+gap,base+to+gap,base+beginGap);
            }
        }
        beginGap=to;
    }
    void insert(size_t index,LPARAM value) {
        if(gridOption(IndexRows) && !indexed() && index!=storage.size()) activateIndex();
        if(indexed()) {
            size_t slot=storage.size();
            if(!reusable.empty()) {
                slot=reusable.back();
                reusable.pop_back();
                if(gridOption(ScatteredRows)) storage[slot]=Row{};
            } else storage.emplace_back();
            storage[slot].data=value;
            if(gridOption(GapRows) && gap) {
                moveGap(order.data(),index);
                order[beginGap++]=slot;
                --gap;
            } else order.insert(order.begin()+index,slot);
        } else if(gridOption(GapRows) && gap) {
            moveGap(storage.data(),index);
            storage[beginGap++]=Row{value,{}};
            --gap;
        } else if(index==size()) {
            storage.emplace_back();
            storage.back().data=value;
        } else storage.insert(storage.begin()+index,Row{value,{}});
    }
    void remove(size_t index) {
        if(gridOption(IndexRows) && !indexed() && index+1!=size()) {
            // Ordered deletions advance through the two-column rows once.
            // Switch to moving indices only when the delete cursor jumps.
            if(!gridOption(ScatteredRows) ||
               (gap && (index>beginGap?index-beginGap:beginGap-index)>128))
                activateIndex();
        }
        if(indexed()) {
            if(gridOption(GapRows)) moveGap(order.data(),index);
            const auto slot=order[index+gap];
            storage[slot]=Row{};
            reusable.push_back(slot);
            if(gridOption(GapRows)) ++gap;
            else order.erase(order.begin()+index);
        } else if(index+1==size() && (!gap || index>=beginGap)) {
            storage.pop_back();
        } else if(gridOption(GapRows)) {
            moveGap(storage.data(),index);
            storage[beginGap+gap]=Row{};
            ++gap;
        } else storage.erase(storage.begin()+index);
    }
    void set(std::wstring& cell,const wchar_t* text) {cell=text;}
    void set(BlockText& cell,const wchar_t* text) {
        if(cell.start) cell=text;
        else cell.assign(text,&labels);
    }
    void clear() {
        storage.clear();
        order.clear();
        reusable.clear();
        labels.reset();
        beginGap=gap=0;
        mapped=false;
    }
    void release() {
        clear();
        std::vector<Row>().swap(storage);
        std::vector<size_t>().swap(order);
        std::vector<size_t>().swap(reusable);
    }
};
