"""Summarize the last complete local active interval; never mix earlier QA runs."""
import argparse,csv,json
from pathlib import Path

def summarize(base):
    def rows(name):
        with (base/name).open(encoding="utf-8-sig",newline="") as f:return list(csv.DictReader(f))
    def number(v):return float(str(v).replace(",","."))
    def stat(a):
        a=sorted(a)
        return {k:round(a[min(len(a)-1,int((len(a)-1)*q))],4) for k,q in [("p50",.5),("p95",.95),("p99",.99)]} if a else {}
    host=rows("minecraft-host-profile.csv");steps=rows("nocontent-companion-profile.csv");server=rows("nocontent-server-profile.csv");java=rows("nocontent-render-profile.csv")
    spans=[];span=[]
    for r in server:
        if int(r["active_players"]):span.append(r)
        elif span:spans.append(span);span=[]
    if span:spans.append(span)
    active=spans[-1];start=int(active[0]["time_ns"]);end=int(active[-1]["time_ns"])
    start_tick=int(active[0]["tick"]);end_tick=int(active[-1]["tick"])
    in_window=lambda r:start-10_000_000_000<=int(r["time_ns"])<=end
    summary={"scope":"Short local integrated winterF world; companion installed; stationary/pad; no new chunk travel; no unchanged-server baseline","active_seconds":round((end-start)/1e9,3)}
    for flag in [0,1]:
        h=[r for r in host if r["playing"]=="1" and int(r["ultrakill"])==flag and float(r["frame_ms"])>0]
        st=[r for r in server if in_window(r) and (int(r["active_players"])>0)==bool(flag)]
        cp=[r for r in steps if ((r["active"]=="true")==bool(flag)) and (start_tick<=int(r["tick"])<=end_tick if flag else start_tick-200<=int(r["tick"])<start_tick)]
        summary["active" if flag else "inactive"]={"host_frame_ms":stat([float(r["frame_ms"]) for r in h]),"bridge_update_with_upload_ms":stat([float(r["bridge_update_ms"]) for r in h if r["uploaded"]=="1"]),"server_tick_ms":stat([int(r["elapsed_ns"])/1e6 for r in st]),"companion_step_ms":stat([int(r["elapsed_ns"])/1e6 for r in cp]),"server_samples":len(st),"host_samples":len(h)}
    summary["java_capture_ms"]=stat([int(r["capture_ns"])/1e6 for r in java if in_window(r) and int(r["capture_ns"])>0])
    summary["java_frame_ms"]=stat([int(r["frame_ns"])/1e6 for r in java if in_window(r) and int(r["frame_ns"])>0])
    summary["resolution"]=sorted(set((r["width"],r["height"]) for r in host if r["uploaded"]=="1"))
    summary["java_max_heap_mib"]=round(max(int(r["heap_bytes"]) for r in java if in_window(r))/1048576,1)
    proc=rows("processes.csv");duration=number(proc[-1]["wall_s"])-number(proc[0]["wall_s"])
    metadata=json.loads((base/"metadata.json").read_text(encoding="utf-8-sig"));cpus=metadata["logicalProcessors"]
    for kind in ["cpp","java"]:
        summary[kind+"_cpu_machine_percent"]=round((number(proc[-1][kind+"_cpu_s"])-number(proc[0][kind+"_cpu_s"]))/duration/cpus*100,1)
        summary[kind+"_max_working_set_mib"]=round(max(int(r[kind+"_working_set"]) for r in proc)/1048576,1)
    seconds=sum(float(r["frame_ms"]) for r in host)/1000
    summary["ipc_frame_mib_per_s"]=round((int(host[-1]["received_bytes"])-int(host[0]["received_bytes"]))/1048576/seconds,2)
    summary["received_frames_per_s"]=round((int(host[-1]["received_frames"])-int(host[0]["received_frames"]))/seconds,2)
    (base/"summary.json").write_text(json.dumps(summary,indent=2),encoding="utf-8")
    print(json.dumps(summary,indent=2))

if __name__=="__main__":
    parser=argparse.ArgumentParser();parser.add_argument("directory",type=Path);args=parser.parse_args();summarize(args.directory)
