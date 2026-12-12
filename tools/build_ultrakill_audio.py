"""Original procedural mechanical effects (no audio copied from ULTRAKILL)."""
from pathlib import Path
import wave
import numpy as np
out=Path(__file__).resolve().parents[1]/'mods/ultrakill/audio';out.mkdir(exist_ok=True)
rate=44100
for index,(name,duration,base,decay) in enumerate([('revolver',.26,125,22),('shotgun',.46,65,13),('rail',.65,480,9),('punch',.16,80,25),('dash',.23,210,17),('explosion',.7,42,8),('equip',.11,1100,45)]):
 t=np.arange(int(rate*duration))/rate;rng=np.random.default_rng(8400+index);noise=rng.uniform(-1,1,len(t));smooth=np.convolve(noise,np.ones(9)/9,'same')
 if name=='rail':x=(.4*np.sin(2*np.pi*(base*t-220*t*t))+.25*np.sin(2*np.pi*(base*2.1*t))+.4*smooth)*np.exp(-t*decay)
 elif name in ('dash','punch'):x=(.8*smooth+.15*np.sin(2*np.pi*base*t))*np.exp(-t*decay)
 else:x=(.6*np.sin(2*np.pi*(base*t-base*.65*t*t))+.65*smooth+.22*noise*np.exp(-t*70))*np.exp(-t*decay)
 x*=np.minimum(1,t*1600);x=np.tanh(x*1.5)*.78
 with wave.open(str(out/(name+'.wav')),'wb') as f:f.setnchannels(1);f.setsampwidth(2);f.setframerate(rate);f.writeframes((x*32767).astype('<i2').tobytes())
print('7 procedural sounds generated')
