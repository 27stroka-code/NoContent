"""Run Physical Lab through the shipped NoContent binary."""
import argparse
import time
from pathlib import Path

from physical_lab import bench


def collect(install,backend,scenario,output):
    task=bench.Run(install,backend,scenario,output)
    print(task.root,flush=True)
    try:
        while True:
            count,result=task.poll()
            if result is not None:
                return result
            time.sleep(.08)
    finally:
        task.cancel()


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("install",type=Path)
    cli.add_argument("backend",choices=("gl","vk"))
    cli.add_argument("output",type=Path)
    cli.add_argument("--batch",action="store_true")
    cli.add_argument("--gate",action="store_true")
    args=cli.parse_args()
    scenario=bench.concrete()
    if args.gate:
        scenario["duration"]=.22
        scenario["chance_enabled"],scenario["chance"]=True,.5
        scenario["trials"]=bench.samples(8,scenario["seed"],0,0)
    elif args.batch:
        scenario["duration"]=.26
        scenario["shot"]["velocity"]=[0,0,-18]
        scenario["trials"]=bench.samples(100,scenario["seed"],.25,.25)
    else:
        scenario["trials"]=[dict(speed=i/55,strength=1,roll=0) for i in
                            (.25,8,17.6,18,18.2,55,70,55)]
    result=collect(args.install,args.backend,scenario,args.output)
    trials=result["trials"]
    if args.gate:
        assert {t["gameplay_allowed"] for t in trials}=={True,False}
        assert all((t["outcome"]=="opening")==t["gameplay_allowed"] for t in trials)
        assert abs(trials[0]["impact"]["values"]["normal_impulse"]-trials[-1]["impact"]["values"]["normal_impulse"])<.05
    elif args.batch:
        assert len(trials)==100 and 0<result["summary"]["opening"]["count"]<100
        n=result["summary"]["opening"]["count"]
        large=bench.wilson(n,100)
        small=bench.wilson(sum(t["outcome"]=="opening" for t in trials[:10]),10)
        assert large[1]-large[0]<small[1]-small[0]
    else:
        assert [t["outcome"] for t in trials]==["no_contact","contact","crack","spall",
                                                "opening","opening","opening","opening"]
        assert trials[5]["path"]==trials[7]["path"]
        keys=("normal_speed","normal_impulse","relative_energy","manifold_area")
        for key in keys:
            assert trials[5]["impact"]["values"].get(key)==trials[7]["impact"]["values"].get(key)
        assert trials[5]["normal_inward"]==trials[7]["normal_inward"]
    for row in result["trials"] if not args.batch else result["trials"][:3]:
        print(row["index"],row["initial"]["shot_velocity"][2],row["outcome"],row["damage"],row["passed"])
    print(result["summary"])
