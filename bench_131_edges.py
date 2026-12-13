from bench_v11_shapes import isolated,launch

if __name__=="__main__":
    with isolated() as (_,desk):
        for flag in (8,264,520,776,24,40,72,136,0):
            run=launch(desk,"early13",500,flag,["1x1","10x2","24x1","25x1"],1)
            for r in run["rows"]:
                assert r["confirmed"]==1500 and r["fast"]==1
                assert r["batch"]==int(r["stride"]<=24 and not flag&240),(flag,r)
        for script in ("emoji","last","han","arabic"):
            r=launch(desk,"early13",500,8,["10x2"],1,script)["rows"][0]
            assert not r["batch"] and r["confirmed"]==1500
        r=launch(desk,"early13",500,8,["10x2"],1,"default",(200,200,40))["rows"][0]
        assert not r["batch"] and r["confirmed"]==1500
    print("14 edge scenarios passed")
