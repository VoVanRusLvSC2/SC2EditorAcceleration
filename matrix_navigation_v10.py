"""Revisit patterns and invalidation. Never start a game, editor or renderer."""
from bench_v10_pairs import run_pairs
from matrix_paths_v10 import variant
from pathlib import Path
if __name__=="__main__":
    shapes=[("siblings",5000,100),("siblings",50000,1000),("churn",5000,100),("churn",20000,500),
            ("burst",20000,100),("deep",20000,100),("paint",50000,100)]
    run_pairs("path-locality",[variant(11),variant(15)],shapes,7,start=1)
    run_pairs("path-combination",[(Path(".work/treelab9.exe"),{}),variant(15)],
              shapes+[("paintSort",50000,100),("mixed",20000,1000)],7)
