"""Physical Lab data, trial sampling, NoContent launch and result collection."""
import json
import math
import os
from pathlib import Path
import random
import re
import shutil
import subprocess
import tempfile
import time


ROOT = Path(__file__).parent
MOD = "physical_lab"
MODELS = ("core:rigid_body", "core:impact", "core:damage_accumulation",
          "core:brittle_fracture", "core:aerodynamic_drag")


def concrete():
    return dict(
        version=1, seed=173, gravity=0.0, air_density=0.0, duration=.55, path_stride=2,
        shot=dict(position=[0,1.43,.9],size=[.61,.61,.61],rotation=[1,0,0,0],
                  shape="box",material="core:concrete",overrides=dict(mass=2100),
                  velocity=[0,0,-55],spin=[0,0,0],temperature=0,specific_heat=880),
        wall=dict(position=[0,1.22,-1.7],size=[4,2.4,.3],rotation=[1,0,0,0],normal=[0,0,1],
                  right=[1,0,0],up=[0,1,0],
                  material="core:concrete",overrides={},fracture=True,fixed_joint=False,
                  young_modulus=0,fracture_energy=0,tensile_strength=0,compressive_strength=0),
        damage=dict(cells_x=3,cells_y=3,supports="clamped",spall_threshold=.55,
                    border_fraction=.15,spall_depth_fraction=.4,spall_energy_fraction=.15,
                    debris_budget=32,debris_lifetime=3),
        extra={},chance_enabled=False,chance=1,trials=[dict(speed=1,strength=1,roll=0)]
    )


def write_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, allow_nan=False, indent=2), encoding="utf-8")


def samples(count, seed, speed_spread, strength_spread, method="mc"):
    """Uniform Monte Carlo or LHS. Gameplay rolls use their own stream."""
    rng = random.Random(seed)
    rolls = random.Random(seed ^ 0x94D049BB)
    if count == 1:
        return [dict(speed=1, strength=1, roll=rolls.random())]
    units = []
    for spread in (speed_spread, strength_spread):
        if method=="lhs":
            order=list(range(count))
            rng.shuffle(order)
            fractions=[(i+rng.random())/count for i in order]
        else:
            fractions=[rng.random() for _ in range(count)]
        units.append([1+(2*u-1)*spread for u in fractions])
    return [dict(speed=speed, strength=strength, roll=rolls.random())
            for speed, strength in zip(*units)]


def wilson(success, total):
    z = 1.959963984540054
    p = success / total
    div = 1 + z*z/total
    center = (p + z*z/(2*total))/div
    margin = z*math.sqrt(p*(1-p)/total + z*z/(4*total*total))/div
    return [max(0,center-margin),min(1,center+margin)]


def summarize(trials):
    return {name:dict(count=n, fraction=n/len(trials), interval95=wilson(n,len(trials)))
            for name,n in (
                ("contact",sum(t["outcome"]!="no_contact" for t in trials)),
                ("spall",sum(t["outcome"]=="spall" for t in trials)),
                ("opening",sum(t["outcome"]=="opening" for t in trials)),
                ("passed",sum(t["passed"] for t in trials)),
            )} if trials else {}


def probability_grid(trials, bins=4):
    if not trials:
        return {}
    speed=[t["inputs"]["speed"] for t in trials]
    strength=[t["inputs"]["strength"] for t in trials]
    ranges=[(min(v),max(v)) for v in (speed,strength)]
    cells=[[[] for _ in range(bins)] for _ in range(bins)]

    def index(value,limits):
        lo,hi=limits
        return min(bins-1,int((value-lo)*bins/(hi-lo))) if hi>lo else 0

    for row,s,t in zip(trials,speed,strength):
        cells[index(t,ranges[1])][index(s,ranges[0])].append(row)
    return dict(speed_factor=ranges[0],strength_factor=ranges[1],
                rows=[[dict(trials=len(cell),opening=sum(t["outcome"]=="opening" for t in cell),
                            passed=sum(t["passed"] for t in cell)) for cell in line] for line in cells])


def lua(data):
    if isinstance(data, dict):
        return "{"+",".join(f"[{lua(k)}]={lua(v)}" for k,v in data.items())+"}"
    if isinstance(data, (tuple,list)):
        return "{"+",".join(lua(v) for v in data)+"}"
    if isinstance(data,str):
        return '"'+''.join(chr(b) if 32<=b<127 and b not in (34,92) else f"\\{b:03d}"
                           for b in data.encode("utf-8"))+'"'
    if isinstance(data,bool):
        return "true" if data else "false"
    if isinstance(data,(int,float)) and math.isfinite(data):
        return repr(data)
    raise ValueError("Invalid trial value")


def prefabs(scenario):
    out={}

    def add(name,size,motion,shape="box"):
        key=f"{MOD}.{name}"
        part=dict(shape=shape,color=[.54,.56,.58])
        if shape=="box":
            part["size"]=size
        else:
            part["radius"]=size[0]/2
            if shape=="cylinder":
                part["height"]=size[1]
        out[key]=dict(label=name,parts=[part],
                      physics=dict(type=motion))
        return key

    shot,wall=scenario["shot"],scenario["wall"]
    add("shot",shot["size"],"dynamic",shot["shape"])
    add("wall",wall["size"],"dynamic" if wall["fixed_joint"] else "static")
    if wall["fixed_joint"]:
        add("anchor",[.1,.1,.1],"static")
    if not wall["fracture"]:
        return out,{}
    # Match the existing edge_chips prefab contract. Physics Lib chooses the zone,
    # detached pieces and impulses at runtime.
    props=scenario["damage"]
    w,h,t=wall["size"]
    w,h=w/props["cells_x"],h/props["cells_y"]
    border=props["border_fraction"]
    inner_x,inner_y=w*(1-2*border),h*(1-2*border)
    edge_x,edge_y=w*border,h*border
    depth=t*props["spall_depth_fraction"]
    pieces={
        "static_fragment":([w,h,t],"static"),
        "dynamic_fragment":([inner_x,inner_y,t],"dynamic"),
        "chip_corner_fragment":([edge_x,edge_y,t],"dynamic"),
        "chip_edge_x_fragment":([inner_x,edge_y,t],"dynamic"),
        "chip_edge_y_fragment":([edge_x,inner_y,t],"dynamic"),
        "spall_backing_fragment":([w,h,t-depth],"static"),
        "spall_center_fragment":([inner_x,inner_y,depth],"static"),
        "spall_corner_fragment":([edge_x,edge_y,depth],"dynamic"),
        "spall_edge_x_fragment":([inner_x,edge_y,depth],"dynamic"),
        "spall_edge_y_fragment":([edge_x,inner_y,depth],"dynamic"),
    }
    return out,{name:add(name,size,motion) for name,(size,motion) in pieces.items()}


def binary(root, backend):
    name = "NoContent.exe" if os.name=="nt" else "NoContent"
    answer=(root if backend=="gl" else root/"renderers/vulkan")/name
    if not answer.is_file():
        raise ValueError(f"NoContent executable not found: {answer}")
    return answer


def link_directory(src, dest):
    if os.name=="nt":
        proc=subprocess.run(["cmd","/d","/c","mklink","/J",str(dest),str(src)],
                            capture_output=True,creationflags=subprocess.CREATE_NO_WINDOW)
        if proc.returncode:
            raise RuntimeError(f"Could not stage NoContent's {src.name} directory.")
    else:
        dest.symlink_to(src,target_is_directory=True)


class Run:
    def __init__(self, install, backend, scenario, output=None, prepare=None):
        install=Path(install).resolve()
        exe=binary(install,backend)
        for folder in ("assets","lua"):
            if not (install/folder).is_dir():
                raise ValueError(f"NoContent directory has no {folder} folder.")
        self.root=Path(tempfile.mkdtemp(prefix="NoContent-Physical-Lab-"))
        self.output=Path(output).resolve() if output else self.root/"export"
        self.output.mkdir(parents=True,exist_ok=True)
        self.scenario=scenario
        self.backend=backend
        self.finished_at=None
        self.started=time.monotonic()
        session=self.root/"userdata/sessions/lab"
        self.results=session/MOD
        self.results.mkdir(parents=True)
        server=self.root/"mods"/MOD/"server"
        client=server.parent/"client"
        server.mkdir(parents=True)
        client.mkdir()
        packages,pieces=prefabs(scenario)
        config=dict(scenario,fragments=pieces,models=MODELS)
        entry="local setup="+lua(config)+"\n"+(ROOT/"lab.lua").read_text(encoding="utf-8")
        if len(entry.encode("utf-8"))>65536:
            raise ValueError("Lab trial script exceeds the NoContent mod entry limit.")
        (client/"main.lua").write_text(entry,encoding="utf-8")
        write_json(server/"prefabs.json",packages)
        write_json(server.parent/"manifest.json",dict(id=MOD,name="Physical Lab",version="0.1.0",apiVersion=1,
                   clientEntry="client/main.lua",dependencies=[],content=list(packages),
                   capabilities=["physics_models","materials","session_files"]))
        write_json(self.output/"scenario.json",scenario)
        if prepare:
            prepare(self.output)
        write_json(session/"session.json",dict(version=1,id="lab",name="Physical Lab",world_type="standard",
                   mods=[MOD],room=dict(x=16,y=10,z=16,ceiling=False,sun_preset=1),autosave_minutes=5,
                   updated="2026-12-05 00:00",has_snapshot=False,entities=[],
                   player=dict(position=[6,1,6],yaw=0,pitch=0,crouched=False)))
        write_json(self.root/"userdata/settings.json",dict(version=1,backend=backend,width=640,height=360,
                   fullscreen=False,volume=0,sensitivity=1,language="en",vsync=False,taa=False,world_gi=0))
        (self.root/"nocontent.portable").touch()
        for folder in ("assets","lua"):
            link_directory(install/folder,self.root/folder)
        target=self.root/exe.name
        shutil.copy2(exe,target)
        for dll in exe.parent.glob("*.dll"):
            shutil.copy2(dll,self.root/dll.name)
        flags={}
        if os.name=="nt":
            startup=subprocess.STARTUPINFO()
            startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow=0
            flags["startupinfo"]=startup
        with (self.root/"console.log").open("wb") as stream:
            self.process=subprocess.Popen([str(target),"--session","lab"],cwd=self.root,stdout=stream,
                stderr=subprocess.STDOUT,env=dict(os.environ,NC_NATIVE_SESSION_QA="1",
                NC_USERDATA=str(self.root/"userdata"),NC_DIAGNOSTICS_QUIET="1"),**flags)

    def diagnostics(self):
        for path in (self.root/"userdata/logs/mod-diagnostics.jsonl",
                     self.root/"userdata/logs/nocontent.log",self.root/"console.log"):
            if path.is_file() and path.stat().st_size:
                return path.read_text(encoding="utf-8",errors="replace")[-3500:]
        return ""

    def cancel(self):
        if self.process.poll() is None:
            self.process.terminate()

    def poll(self):
        files=sorted(self.results.glob("trial-*.json"))
        if (self.results/"done.txt").is_file():
            if self.finished_at is None:
                self.finished_at=time.monotonic()
                (self.root/"native-qa-exit.request").touch()
            if self.process.poll() is None and time.monotonic()-self.finished_at<8:
                return len(files),None
            if self.process.poll() is None:
                self.cancel()
                raise RuntimeError("NoContent timed out while closing the test session.")
            if self.process.returncode!=0 or len(files)!=len(self.scenario["trials"]):
                raise RuntimeError("Incomplete NoContent result.\n"+self.diagnostics())
            rows=[json.loads(path.read_text(encoding="utf-8")) for path in files]
            catalog=json.loads((self.results/"catalog.json").read_text(encoding="utf-8"))
            full=dict(version=1,backend=self.backend,seed=self.scenario["seed"],trials=rows,
                      summary=summarize(rows),catalog=catalog,
                      sampling=self.scenario.get("sampling","mc"),grid=probability_grid(rows),
                      wall_clock_s=time.monotonic()-self.started)
            write_json(self.output/"results.json",full)
            return len(files),full
        diagnostic_file=self.root/"userdata/logs/mod-diagnostics.jsonl"
        diagnostics=self.diagnostics() if self.process.poll() is not None or diagnostic_file.is_file() else ""
        if self.process.poll() is not None or '"disabled":true' in diagnostics:
            self.cancel()
            raise RuntimeError("NoContent stopped before completing the lab.\n"+diagnostics)
        timeout=30+(self.scenario["duration"]+1.5)*len(self.scenario["trials"])*3
        if time.monotonic()-self.started>timeout:
            self.cancel()
            raise RuntimeError("Physical Lab timed out.\n"+self.diagnostics())
        return len(files),None


def validate_id(value):
    if not re.fullmatch(r"[a-z][a-z0-9_]{0,63}:[a-z][a-z0-9_]{0,63}",value):
        raise ValueError(f"Invalid material ID: {value}")
    return value
