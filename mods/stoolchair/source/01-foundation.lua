-- StoolChair.cpp: a virtual furniture volume, rendered near a floating origin.
local active=false
local configuredSeed=math.floor(nc.settings.get("seed"))
local session=nc.session.get_state()
local seed=configuredSeed
if seed==0 then
    seed=2166136261
    for i=1,#session.id do seed=((seed~session.id:byte(i))*16777619)&0x7fffffff end
    if seed==0 then seed=731047 end
end
local legacy=nc.settings.get("legacy")
local regionLimit=math.min(nc.world.region_limit or 32,128)
local extendedView=regionLimit>=128
local viewSectors=extendedView and(legacy and 8 or 10)or(legacy and 3 or 4)
local FLOORS,HALF_X,HALF_Z=269,3000000,2500000
local MIN_Y,MAX_Y=-1609,5
local origin={x=0,y=0,z=0}
local entry={x=0,y=.05,z=2.4}
local removed,loaded,props={},{},{}
local clock,serial=0,0
local worldTick,aiTick,saveWorld,loadWorld,interactionTick,detach
local generationBusy=false
local noiseEvents={}
for _,name in ipairs({"activation","cell_detached","creature_state","furniture_removed"})do assert(nc.events.declare(name,{public=true}))end
local function announce(name,data)nc.events.emit("custom:"..name,data)end
local function clamp(x,a,b)return math.max(a,math.min(b,x))end
local function hash(x,z,k)
    local h=seed~(math.floor(x)*0x9e3779b97f4a7c15)~(math.floor(z)*0xbf58476d1ce4e5b9)~(math.floor(k)*0x94d049bb133111eb)
    h=(h~(h>>30))*0xbf58476d1ce4e5b9;h=(h~(h>>27))*0x94d049bb133111eb
    return(h~(h>>31))&0x7fffffff
end
local function key(x,z,l)return "r_"..(x<0 and "m"..-x or x).."_"..(l or 0).."_"..(z<0 and "m"..-z or z)end
local function cellkey(x,y,z)return x..","..y..","..z end
local function levelAt(y)return clamp(math.floor((5-y-.00001)/6),0,FLOORS-1)end
local function global(p)return{x=p.x+origin.x,y=p.y+origin.y,z=p.z+origin.z}end
local function localPoint(p)return{x=p.x-origin.x,y=p.y-origin.y,z=p.z-origin.z}end
local function cellKind(x,y,z)return hash(x,z,y*71)%3==0 and "stool"or "chair"end
local function note(text)nc.ui.notify(text)end
local cellTurns={{1,0,1,0},{0,1,.7071067811865476,.7071067811865476},{-1,0,0,1},{0,-1,-.7071067811865476,.7071067811865476}}
local function packed(prefab,x,y,z,k)
    local poses=furniturePacking[prefab];local pair=poses[1+hash(x,z,y*313+k)%#poses]
    local turn=cellTurns[1+hash(x,z,y*139+k+191)%4];local c,s,ch,sh=turn[1],turn[2],turn[3],turn[4]
    local lift=y%6==5 and .499-pair[4]or 0
    if y==MAX_Y then lift=-.499-pair[3]end
    local function make(p)return{prefab="stoolchair."..prefab,x=x+.5+c*p[6]+s*p[8]-origin.x,y=y+.5+p[7]+lift-origin.y,z=z+.5-s*p[6]+c*p[8]-origin.z,qw=ch*p[1]-sh*p[3],qx=ch*p[2]+sh*p[4],qy=ch*p[3]+sh*p[1],qz=ch*p[4]-sh*p[2],scale=p[5]}end
    if legacy then return make(pair[1])end
    return make(pair[1]),make(pair[2])
end
local function box(x,y,z,sx,sy,sz)return{x=x-origin.x,y=y-origin.y,z=z-origin.z,sx=sx,sy=sy,sz=sz}end
local function greedy(width,height,present,emit)
    local used={}
    for v=0,height-1 do for u=0,width-1 do local k=u+v*width
        if not used[k]and present(u,v)then
            local w=1;while u+w<width and not used[k+w]and present(u+w,v)do w=w+1 end
            local h=1
            while v+h<height do local ok=true;for a=0,w-1 do if used[k+a+h*width]or not present(u+a,v+h)then ok=false;break end end;if not ok then break end;h=h+1 end
            for b=0,h-1 do for a=0,w-1 do used[k+a+b*width]=true end end
            emit(u,v,w,h)
        end
    end end
end
local function cellAt(hit)
    local n=hit.normal or{x=0,y=1,z=0};local p=global(hit.position)
    return math.floor(p.x-n.x*.03),math.floor(p.y-n.y*.03),math.floor(p.z-n.z*.03)
end
local function leave()
    for id in pairs(props)do nc.remove(id)end;props={}
    for id in pairs(loaded)do nc.world.remove_region(id)end;loaded={}
    nc.ui.hud("");nc.world.reset_environment();active=false;announce("activation",{active=false,seed=seed})
end
local function enter()
    local ok=nc.world.set_environment{replace_room=true,fog_r=210/255,fog_g=199/255,fog_b=146/255,fog_start=extendedView and(legacy and 12 or 18)or(legacy and 3 or 5),fog_end=extendedView and(legacy and 28 or 35)or(legacy and 8 or 11),ambient=.48}
    if not ok then note("Another mod owns the environment.");return end
    active=true;nc.ui.hud("ui/hud.json")
    assert(nc.world.set_region{id="entry_support",boxes={box(entry.x,entry.y-.15,entry.z,16,.2,16)}});loaded.entry_support=true
    local p=localPoint(entry);nc.player.teleport(p.x,p.y,p.z);announce("activation",{active=true,seed=seed})
end
assert(nc.input.register_action("toggle",{default_key="T"}))
assert(nc.events.on("action:toggle",function(e)if e.data.phase=="pressed"then if active then leave()else enter()end end end))
