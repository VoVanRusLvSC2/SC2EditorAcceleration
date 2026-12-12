"""Alternate two release headers on the same isolated control fixtures."""
import csv, subprocess, sys
from pathlib import Path
import io,os
root=Path(__file__).resolve().parent
def run(output):
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
    with output.open("x",encoding="utf8",newline="") as out:
        writer=None
        for i in range(7):
            for arm in [0,1][::(-1 if i%2 else 1)]:
                exe=root/".work"/("baseline.exe","final.exe")[arm]
                text=subprocess.check_output([exe,"release","0","1"],env=env,timeout=240,
                    creationflags=subprocess.CREATE_NO_WINDOW).decode("ascii")
                rows=list(csv.DictReader(io.StringIO(text)))
                assert len(rows)==36 and len({(r['op'],r['n']) for r in rows})==36
                if writer is None:
                    writer=csv.DictWriter(out,fieldnames=rows[0].keys())
                    writer.writeheader()
                for r in rows:
                    r.update(pair=i,arm=arm)
                    writer.writerow(r)
                out.flush()
                print(i+1,exe.name,flush=True)
if __name__=="__main__":
    run(Path(sys.argv[1]))
