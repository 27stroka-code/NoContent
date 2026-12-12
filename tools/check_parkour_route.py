"""Conservative capsule-sweep ballistics; not a proof of human/controller playability."""
from pathlib import Path
import argparse,json,math
import numpy as np
ROOT=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--mod',type=Path,default=ROOT/'mods/parkour')
mod=parser.parse_args().mod
data=json.loads((mod/'data/route.json').read_text())
nodes=data['nodes'];allboxes=[b for r in data['regions'] for b in r['boxes']]
for region in data['regions']:
 assert len(region['boxes'])<=256 and len(region['triangles'])<=512
 for box in region['boxes']:
  assert all(.02<=box[k]<=64 for k in ['sx','sy','sz']),box
  assert -1000<=box['y']<=4096,box
branches=data.get('branches',[])
main=nodes+[dict(data['finish'],sx=10,sz=10,ramp=False)]
edges=list(zip(main,main[1:]))
branch_edges=[edge for branch in branches for edge in zip(branch,branch[1:])]
edges+=branch_edges
failures=[];maxspeed=0;plans=[];ramp_edges=0;alternate_jumps=0;pace_counts={'sprint':0,'brake':0}
for src,dst in edges:
 i=src['id']
 if src['ramp'] or dst['ramp']:
  length=math.hypot(dst['x']-src['x'],dst['z']-src['z'])
  if not src['ramp']:length-=max(src['sx'],src['sz'])/2
  if not dst['ramp']:length-=max(dst['sx'],dst['sz'])/2
  assert length>0 and (dst['y']-src['y'])/length<.8,('ramp too steep',i)
  ramp_edges+=1
  continue
 d=np.array([dst['x']-src['x'],dst['z']-src['z']]);length=np.linalg.norm(d);direction=d/length
 # Fall gravity switches at the apex, exactly as in the native ordinary controller.
 apex=6.2**2/(2*9.81);rise=dst['y']-src['y']
 if rise>=apex:failures.append([i,'jump height']);continue
 time=6.2/9.81+math.sqrt(2*(apex-rise)/(9.81*2.5))
 pace=dst.get('pace')
 if pace and isinstance(i,int):
  # Bounds include capsule overlap at both ends, even when the player uses corners.
  radii=np.array([(src['sx']+dst['sx'])/2,(src['sz']+dst['sz'])/2])
  shortest=np.linalg.norm(np.maximum(np.abs(d)-radii,0))-.56
  longest=np.linalg.norm(np.abs(d)+radii)+.56
  wrong_speed_reaches=(shortest<=4.5*time if pace=='sprint' else longest>=7.65*time)
  if wrong_speed_reaches:
   failures.append([i,dst['id'],f'{pace} is optional at the wrong steady speed'])
   continue
  pace_counts[pace]+=1
 else:
  pace=None
 nearby=[b for b in allboxes if b['y']+b['sy']/2>src['y']+.01 and b['y']-b['sy']/2<src['y']+4 and abs(b['x']-src['x'])<12 and abs(b['z']-src['z'])<12]
 success=None
 extent=min((src['sx']/2-.4)/max(abs(direction[0]),1e-6),(src['sz']/2-.4)/max(abs(direction[1]),1e-6))
 target_extent=min((dst['sx']/2-.4)/max(abs(direction[0]),1e-6),(dst['sz']/2-.4)/max(abs(direction[1]),1e-6))
 launch_fractions=np.linspace(-.95,.95,25) if pace else [.95,.75,.5,.25,0,-.35,-.7,-.95]
 for back in launch_fractions:
  start=np.array([src['x'],src['z']])-direction*back*extent
  if pace:
   landing_offset=(7.65 if pace=='sprint' else 4.5)*time-length-back*extent
   if abs(landing_offset)>target_extent:
    continue
   landing_offsets=[landing_offset]
  else:
   landing_offsets=[0,-.5*target_extent,.5*target_extent,-.9*target_extent,.9*target_extent]
  for end_offset in landing_offsets:
   end=np.array([dst['x'],dst['z']])+direction*end_offset
   velocity=(end-start)/time;speed=np.linalg.norm(velocity)
   if not pace and speed>7.2:continue
   blocked=False
   for t in np.linspace(.01,time-.01,80):
    y=src['y']+(6.2*t-.5*9.81*t*t if t<=6.2/9.81 else apex-.5*9.81*2.5*(t-6.2/9.81)**2)
    x,z=start+velocity*t
    for b in nearby:
     if y>=b['y']+b['sy']/2-.002 or y+1.9<=b['y']-b['sy']/2:continue
     dx=max(abs(x-b['x'])-b['sx']/2,0);dz=max(abs(z-b['z'])-b['sz']/2,0)
     if dx*dx+dz*dz<.28**2:blocked=True;break
    if blocked:break
   if not blocked:success={'from':i,'to':dst.get('id','summit'),'time':time,'speed':float(speed),'launch_xz':start.tolist(),'land_xz':end.tolist()};break
  if success:break
 if not success:
  failures.append([i,dst.get('id','summit'),'swept path blocked'])
 else:
  maxspeed=max(maxspeed,success['speed'])
  plans.append(success)
  if isinstance(i,str) or isinstance(dst.get('id'),str) and dst['id'].startswith('alt'):
   alternate_jumps+=1
report={'height':data['height'],'jump_edges_checked':len(plans),'ramp_edges':ramp_edges,
        'alternate_routes':len(branches),'alternate_jump_edges':alternate_jumps,
        'paced_jumps':pace_counts,'failed_edges':failures,'max_required_speed':maxspeed,
        'scope':'Ideal horizontal velocity and conservative capsule against collision boxes. Ramp sections are checked for slope. Native playability requires a game run.',
        'plans':plans}
output=mod/'data/validation.json'
output.write_text(json.dumps(report,indent=2))
print(json.dumps({k:v for k,v in report.items() if k!='plans'}))
if failures:raise SystemExit(1)
