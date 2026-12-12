"""Generate code-authored instrument HUD plates. No downloaded game UI assets."""
from PIL import Image,ImageDraw
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]/'assets/ui'
ROOT.mkdir(exist_ok=True)
def canvas(w,h):return Image.new('RGBA',(w*3,h*3))
def poly(d,pts,fill):d.polygon([(int(x*3),int(y*3)) for x,y in pts],fill=fill)
def line(d,pts,color=(20,222,255,255),width=2):d.line([(int(x*3),int(y*3)) for x,y in pts],fill=color,width=width*3,joint='curve')
def icon(d,pts):line(d,[(x,y*.72+8) for x,y in pts])
for name in ['sidearm','scatter','coil']:
 im=canvas(320,142);d=ImageDraw.Draw(im)
 poly(d,[(0,20),(14,4),(310,4),(320,16),(320,125),(303,140),(0,140)],(12,18,23,185))
 line(d,[(14,4),(310,4),(320,16)],(42,65,74,190),1)
 if name=='sidearm':
  icon(d,[(25,99),(46,47),(38,37),(55,25),(94,25),(103,32),(237,32),(243,25),(253,25),(253,71),(115,71),(99,62),(84,62),(69,111),(25,99)])
  icon(d,[(57,92),(75,44),(97,43),(97,61)]);icon(d,[(106,37),(106,64),(234,64),(234,40),(118,40),(118,58),(221,58)])
  for y in [35,43,51]:icon(d,[(64,y),(87,y)])
 elif name=='scatter':
  icon(d,[(25,100),(48,52),(40,31),(83,22),(106,32),(254,32),(254,66),(105,66),(87,58),(69,111),(25,100)])
  for y in [40,56]:icon(d,[(110,y),(246,y)])
  for x in [133,166,199,232]:icon(d,[(x,34),(x,64)])
 else:
  icon(d,[(27,105),(47,55),(37,25),(106,20),(126,35),(251,35),(259,49),(250,68),(115,68),(85,60),(70,113),(27,105)])
  for x in [135,160,185,210,235]:icon(d,[(x,30),(x+8,30),(x+8,73),(x,73),(x,30)])
  icon(d,[(57,29),(92,29),(102,45),(92,58),(57,58),(48,44),(57,29)])
 poly(d,[(291,20),(276,66),(287,66),(278,106),(305,54),(291,54),(301,20)],(14,220,255,255))
 im.resize((320,142),Image.Resampling.LANCZOS).save(ROOT/(name+'.png'))
im=canvas(320,58);d=ImageDraw.Draw(im);poly(d,[(0,13),(14,0),(320,0),(320,45),(305,58),(0,58)],(12,18,23,190))
for x in [16,110,204]:poly(d,[(x,28),(x+86,28),(x+86,40),(x,40)],(22,64,76,255))
im.resize((320,58),Image.Resampling.LANCZOS).save(ROOT/'segments.png')
im=canvas(210,70);d=ImageDraw.Draw(im);poly(d,[(0,0),(196,0),(210,14),(210,70),(14,70),(0,56)],(12,18,23,175));im.resize((210,70),Image.Resampling.LANCZOS).save(ROOT/'rank.png')
