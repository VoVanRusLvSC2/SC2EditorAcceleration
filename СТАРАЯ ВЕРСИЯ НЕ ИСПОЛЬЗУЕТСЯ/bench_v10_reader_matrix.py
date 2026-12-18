"""Crossover resource limits for independent XML construction in the real core."""
from pathlib import Path
import argparse
from bench_v10_edit import campaign

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--sizes",nargs="+",type=int,default=[20000,50000])
    p.add_argument("--workers",nargs="+",type=int,default=[1,2,4,8,16])
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--split",type=int,choices=range(1,11),default=4)
    p.add_argument("--cases",nargs="+",default=["initial"])
    a=p.parse_args()
    base=Path(".").resolve()
    for i,workers in enumerate(a.workers):
        assert 1<=workers<=16
        control={"SC2_ACCEL_XML_KIB":"1024","SC2_ACCEL_THREADS":"16"}
        candidate={"SC2_ACCEL_XML_KIB":"0","SC2_ACCEL_THREADS":str(workers)}
        print("compare V9-style 1 MiB process threshold against threads",workers,flush=True)
        campaign(a.name+"-"+str(workers),[base,base],[control,candidate],a.pairs,a.sizes,bool(i%2),a.cases,a.split)
