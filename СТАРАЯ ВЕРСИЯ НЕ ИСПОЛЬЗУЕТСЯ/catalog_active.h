#pragma once
// Included inside catalog. Direct navigation is restricted to the existing, verified
// Unicode forwarding path, with no preceding host subclass and no deferred labels.
// The ordinary SetWindowSubclass implementation remains available independently.
namespace opened {
struct Slot {
    HWND h=nullptr;
    Tree* value=nullptr;
};
struct Windows {
    Slot slots[16]{};
    Slot* recent=nullptr;
    unsigned count=0;

    Tree* find(HWND h) noexcept {
        if(!count || !h) return nullptr;
        if(recent && recent->h==h) return recent->value;
        for(auto& slot:slots) if(slot.h==h) {
            recent=&slot;
            return slot.value;
        }
        return nullptr;
    }
    bool install(Tree& tree,WNDPROC original) noexcept {
        if(!tree.navigation || tree.defer || !original || !tree.h || find(tree.h)) return false;
        for(auto& slot:slots) if(!slot.h) {
            tree.originalTree=original;
            slot={tree.h,&tree};
            ++count;
            recent=&slot;
            return true;
        }
        return false;
    }
    void close(Tree& tree) noexcept {
        for(auto& slot:slots) if(slot.value==&tree && slot.h==tree.h) {
            slot={};
            recent=nullptr;
            --count;
            return;
        }
    }
};
static thread_local Windows windows;
} // namespace opened
