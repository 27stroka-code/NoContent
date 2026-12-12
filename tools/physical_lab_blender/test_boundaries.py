"""Reproduce the local damage thresholds and distinguish labels from solver sensitivity."""
import argparse
import csv
import math
from pathlib import Path

from physical_lab import bench
from test_native import collect


def scenario(group):
    s=bench.concrete()
    s["duration"]=.26
    base=group.removesuffix("_extra")
    rates=[18.25+i*.05 for i in range(7)] if group!=base else [17.5+i*.05 for i in range(16)]
    group=base
    strength=1
    if group=="thresholds":
        s["extra"]={"damage":{"crack_threshold":.4}}
        s["damage"]["spall_threshold"]=.9
    elif group=="shift_2cm":
        s["shot"]["position"][0]+=.02
    elif group.startswith("yaw_"):
        degrees=float(group.removeprefix("yaw_").removesuffix("deg"))
        angle=math.radians(degrees*.5)
        s["shot"]["rotation"]=[math.cos(angle),0,math.sin(angle),0]
        if degrees!=1:
            rates=[17.6,18,18.2]
    elif group=="strength_plus_1pct":
        strength=1.01
    elif group=="jolt_advanced":
        s["extra"]={"rigid":{"quality":"advanced"}}
    elif group=="damage_advanced":
        s["extra"]={"damage":{"quality":"advanced"}}
    elif group=="contact_18ms":
        s["extra"]={"damage":{"contact_duration":.018}}
    elif group!="reference":
        raise ValueError(group)
    s["trials"]=[dict(speed=v/55,strength=strength,roll=0) for v in rates]
    return s


def experiment(install,backend,out,group):
    data=collect(install,backend,scenario(group),out)
    rows=[]
    for t in data["trials"]:
        impact=t.get("impact",{}).get("values",{})
        damage=t.get("impact_damage",{}).get("values",{})
        rows.append(dict(group=group,backend=backend,speed=round(-t["initial"]["shot_velocity"][2],3),
                         outcome=t["outcome"],damage=t["damage"],first_damage=damage.get("max_damage"),
                         area=impact.get("manifold_area"),impulse=impact.get("normal_impulse"),
                         relative_energy=impact.get("relative_energy"),allocated=damage.get("damage_allocation"),
                         fracture_work=damage.get("fracture_work"),feature=impact.get("box_feature")))
    with (out/"boundaries.csv").open("w",encoding="utf-8",newline="") as stream:
        writer=csv.DictWriter(stream,fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print(group,backend," ".join(f"{r['speed']:.2f} {r['outcome']} {r['damage']:.4f}" for r in rows),flush=True)


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("install",type=Path)
    cli.add_argument("backend",choices=("gl","vk"))
    cli.add_argument("out",type=Path)
    cli.add_argument("groups",nargs="+")
    args=cli.parse_args()
    for group in args.groups:
        experiment(args.install,args.backend,args.out/f"{group}-{args.backend}",group)
