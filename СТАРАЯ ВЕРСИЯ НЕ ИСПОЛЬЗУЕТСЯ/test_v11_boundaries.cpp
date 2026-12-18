// Standalone diagnostic test. No Editor process or desktop interaction.
#define NOMINMAX
#include "catalog_controls.h"
#include <cassert>

int main() {
    static catalog::diagnostic::Page page{};
    auto& session=catalog::diagnostic::session;
    session.page=&page;
    catalog::dispatch::milestone::Traffic counters{};
    for(int i=0;i<100;++i) counters.note(nullptr,WM_PAINT);
    counters.note(nullptr,WM_SETFOCUS);
    counters.note(nullptr,TVM_SELECTITEM);
    assert(page.header.committed==3 && counters.boundaries==0);
    assert(!strcmp(page.rows[0].tag,"tree-before-fill"));
    assert(page.rows[0].detail==WM_PAINT);
    counters.note(nullptr,TVM_INSERTITEMW);
    for(int i=0;i<100;++i) counters.note(nullptr,WM_PAINT);
    assert(page.header.committed==7 && counters.boundaries==1);
    assert(!strcmp(page.rows[6].tag,"tree-writes") && page.rows[6].n==1);
    session.page=nullptr;
}
