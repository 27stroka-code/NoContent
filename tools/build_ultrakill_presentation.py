"""Author mod-owned SVG HUD/layout; copy local research icons without modification."""
import json,pathlib,shutil
ROOT=pathlib.Path(__file__).resolve().parents[1]/'mods/ultrakill'
RESEARCH=pathlib.Path('C:/NoContent-backups/ultrakill-research-20261015')
(ROOT/'ui').mkdir(exist_ok=True);(ROOT/'textures/hud').mkdir(exist_ok=True,parents=True)
def svg(name,w,h,body):
 (ROOT/'textures/hud'/name).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{body}</svg>',encoding='utf-8')
svg('weapon-panel.svg',300,130,'<path d="M0 31 L284 0 L300 13 L300 103 L12 130 L0 118Z" fill="#101013" fill-opacity="0.72"/><path d="M248 5 L248 109" stroke="#29292d" stroke-width="2"/>')
svg('stats-panel.svg',300,88,'<path d="M0 31 L284 0 L300 12 L300 64 L12 88 L0 76Z" fill="#101013" fill-opacity="0.76"/>')
svg('bar.svg',246,26,'<path d="M0 8 L238 0 L246 6 L246 18 L8 26 L0 21Z" fill="white"/>')
svg('rank-panel.svg',220,130,'<path d="M0 0 L204 0 L220 16 L220 130 L16 130 L0 114Z" fill="#101013" fill-opacity="0.72"/><path d="M0 0 H204 L220 16" fill="none" stroke="#ffffff" stroke-opacity="0.15" stroke-width="2"/>')
for name,filename in {'revolver':'icon-2028336883456411544.png','shotgun':'icon--4736197960597461064.png','railgun':'icon--1303373153946955516.png','charge':'icon--6581632103081326399.png','dash':'icon-6115778078314036977.png'}.items():
 shutil.copyfile(RESEARCH/filename,ROOT/'textures/hud'/(name+'.png'))
# Code-authored vector silhouettes stay sharp and tint correctly at every resolution.
paths={
 'revolver':['M15 88 L32 39 L24 30 L40 18 H77 L86 24 H209 L216 16 H226 V61 H96 L83 53 H65 L50 94 Z','M45 83 L61 36 H79 V50','M88 29 V55 H209 V31 H100 V49 H197','M46 27 H67 M44 34 H65 M42 41 H63'],
 'shotgun':['M17 87 L35 42 L27 24 L65 15 L86 24 H227 V59 H88 L74 51 L53 94 Z','M90 31 H220 M90 51 H220 M112 25 V58 M145 25 V58 M178 25 V58 M211 25 V58'],
 'railgun':['M17 87 L36 42 L29 17 L87 13 L102 27 H219 L228 40 L218 59 H93 L71 51 L53 94 Z','M45 24 H73 L82 38 L73 50 H45 L37 38 Z','M112 23 V63 M138 23 V63 M164 23 V63 M190 23 V63 M215 23 V63']}
for name,lines in paths.items():svg(name+'.svg',240,104,'<g fill="none" stroke="white" stroke-width="3" stroke-linejoin="round">'+''.join('<path d="'+p+'"/>' for p in lines)+'</g>')
svg('charge.svg',32,88,'<path d="M13 2 H29 L19 34 H29 L7 86 L12 48 H2Z" fill="none" stroke="white" stroke-width="3"/>')
svg('dash.svg',32,36,'<path d="M2 4 L14 17 L2 31 M17 4 L29 17 L17 31" fill="none" stroke="white" stroke-width="6"/>')
layout=[]
def image(id,x,y,w,h,texture='',color=(1,1,1,1),fill=False,anchor='bottom_left'):
 layout.append(dict(id=id,type='image',anchor=anchor,x=x,y=y,width=w,height=h,color=color,fill=fill,**({'texture':'textures/hud/'+texture} if texture else {})))
def text(id,content,x,y,size,color=(1,1,1,1),anchor='bottom_left'):
 layout.append(dict(id=id,type='text',text=content,anchor=anchor,x=x,y=y,font_size=size,color=color))
image('weapon_panel',24,-100,300,130,'weapon-panel.svg')
for name in ['revolver','shotgun','railgun']:image(name,44,-132,208,85,name+'.svg',(0.05,.85,1,1 if name=='revolver' else 0))
image('charge_icon',278,-128,30,84,'charge.svg',(.05,.85,1,1))
image('stats_panel',24,-24,300,88,'stats-panel.svg')
image('health',33,-62,246,26,'bar.svg',(1,.04,.07,1),True)
text('hp','+100',44,-66,26)
for i in range(3):
 image('stamina_track'+str(i),33+i*83,-35,79,16,color=(.01,.16,.20,1))
 image('stamina'+str(i),33+i*83,-35,79,16,color=(.02,.8,1,1),fill=True)
image('dash_icon',283,-39,27,35,'dash.svg',(.02,.8,1,1))
text('weapon_name','PIERCER',38,-238,11,(.6,.7,.73,.75))
image('rail_track',38,-117,228,2,color=(.04,.15,.17,1));image('rail_charge',38,-117,228,2,color=(.05,.85,1,1),fill=True)
image('rank_panel',-24,24,220,130,'rank-panel.svg',(1,1,1,0),anchor='top_right')
text('rank','',-40,37,36,(1,.3,.1,0),'top_right');text('rank_name','',-40,81,12,(1,1,1,0),'top_right')
image('rank_meter',-40,105,188,4,color=(1,.3,.1,0),fill=True,anchor='top_right')
text('style_event','',-40,126,12,(1,1,1,0),'top_right')
(ROOT/'ui/hud.json').write_text(json.dumps(layout,indent=2),encoding='utf-8')
p=ROOT/'server/prefabs.json';recipes=json.loads(p.read_text(encoding='utf-8-sig'))
for name in ['revolver','shotgun','railgun']:
 recipe=recipes['ultrakill.'+name];recipe.pop('view_mesh',None);recipe['view_model']='models/'+name+'.glb'
recipes['ultrakill.feedbacker']={'label':'Feedbacker viewmodel','parts':[{'shape':'box','size':[.1,.1,.1]}],'view_model':'models/leftarm.glb'}
p.write_text(json.dumps(recipes,indent=2),encoding='utf-8')
p=ROOT/'manifest.json';manifest=json.loads(p.read_text(encoding='utf-8-sig'));manifest['version']='1.4.6';manifest['content']=list(recipes);manifest['description']='Animated textured first-person weapons, mod-owned HUD and movement controller. Local ULTRAKILL resource study; no enemies or waves.'
p.write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
print('HUD:',len(layout),'widgets; manifest 1.4.6')
