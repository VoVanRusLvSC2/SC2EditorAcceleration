"""Additional edge cases for the CPU-only Windows control harness."""
from bench_v11_shapes import isolated,launch

def run():
    with isolated() as (_,name):
        for n,script,middle,began,held in [
            (129,"default",None,0,0),
            (130,"default",None,130,1),
            (400,"emoji",None,0,0),
            (400,"han",None,0,0),
            (400,"arabic",None,0,0),
            (400,"last",None,130,0),
            (400,"default",(150,100,10),130,0),
        ]:
            for flags in (0,8):
                sample=launch(name,"flat12",n,flags,["1x1"],1,script,middle)["rows"][0]
                assert sample["confirmed"]==3*n
                assert (sample["startBatch"],sample["batch"])==(began,held),sample
    print("14 flat-mode checks passed")

if __name__ == "__main__":
    run()
