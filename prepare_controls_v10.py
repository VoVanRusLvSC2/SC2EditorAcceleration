"""Materialize experimental headers for separate CPU control trials only."""
from pathlib import Path
import os
import shutil
root=Path(__file__).resolve().parent
lab=root/".work/controls"
lab.mkdir(parents=True,exist_ok=True)
for path in [*root.glob("catalog*.h"),root/"width_probe_v10.h",root/"bench_v10_catalog.h",
             root/"bench_v10_tree.cpp",root/"bench_v9_controls.cpp"]:
    shutil.copyfile(path,lab/path.name)
os.chdir(lab)
def edit(name,*pairs):
 p=Path(name);s=p.read_text("utf8")
 for a,b in pairs:
    assert s.count(a)==1,(a[:120],s.count(a))
    s=s.replace(a,b)
 p.write_text(s,'utf8',newline='\n')
edit("catalog_grid.h",
("    ScatteredRows=4096","    ScatteredRows=4096, TrialFront=16384"),
("struct WidthCache {",'''struct WidthCache {
    using Hit=const std::pair<const std::wstring,LRESULT>*;
    Hit front[gridOption(TrialFront)?512:1]{};
    void resetFront(){
        if(gridOption(TrialFront)) std::fill_n(front,512,nullptr);
    }'''),
("    void clear(){","    void clear(){\n        resetFront();"),
("    void forget(const wchar_t* text){","    void forget(const wchar_t* text){\n        resetFront();"),
("    void rotate(){","    void rotate(){\n        resetFront();"),
("if(enabled9(PartialEvict)){","if(enabled9(PartialEvict)){\n                resetFront();"))
edit("catalog_controls.h",
('''        cache.scratch.assign(text,length);''','''        size_t slot=0;
        if(gridOption(TrialFront) && length>=4) {
            slot=((size_t(text[length-1])*31+text[length-2])*17+text[length/3]+length*7)%512;
            auto hit=cache.front[slot];
            if(hit && hit->first.size()==length && !wmemcmp(text,hit->first.data(),length)){
                ++cache.hits;
                return hit->second;
            }
        }
        cache.scratch.assign(text,length);'''),
('''        if(it!=cache.widths.end()) {''','''        if(it!=cache.widths.end()) {
            if(gridOption(TrialFront)) cache.front[slot]=&*it;'''),
('''            ++state->misses;''','''            if(gridOption(TrialFront)) state->front[slot]=&*stored.first;
            ++state->misses;'''))
edit("bench_v10_catalog.h",('''        states[g].reset();''','''        if(catalog::gridOption(catalog::MeasuredDC) && !native && n>=500) {
            assert(states[g]->probe.beyond>0 && "no direct measurement");
        }
        states[g].reset();'''))
