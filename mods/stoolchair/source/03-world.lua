-- Generator v2: 6,000 x 5,000 km, 269 floors; only a local 3D neighbourhood exists in RAM.
local nodes,queue,builder={},{},nil
local storage=false
local folder="world_v2_"..seed
local legacyFolder="world_"..seed
local home={x=0,y=.05,z=2.4}
local lastStream,saveAt,lastAmbient=-1,0,0
local plannedKey,retirePending=nil,false
local guardDirty,ioBusy=true,false
local guardX,guardZ,guardFloor=0,0,0
local overrides={}
local directions={{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}}
local function inside(cx,cz,l)return l>=0 and l<FLOORS and cx>=-HALF_X/8 and cx<HALF_X/8 and cz>=-HALF_Z/8 and cz<HALF_Z/8 end
local function initial(cx,cz,l)return l==0 and cx>=-1 and cx<=0 and cz>=-1 and cz<=0 end
local function parent(cx,cz,l)
    if cx==0 and cz==0 then return 0,0 end
    local alongX=cz==0 or cx~=0 and hash(cx,cz,l*91+7)%2==0
    return alongX and cx+(cx>0 and -1 or 1)or cx,alongX and cz or cz+(cz>0 and -1 or 1)
end
local function connection(cx,cz,l,dx,dz)
    if not inside(cx+dx,cz+dz,l)then return false end
    if initial(cx,cz,l)or initial(cx+dx,cz+dz,l)then return true end
    local px,pz=parent(cx,cz,l);if px==cx+dx and pz==cz+dz then return true end
    local qx,qz=parent(cx+dx,cz+dz,l);if qx==cx and qz==cz then return true end
    local ax,az=math.min(cx,cx+dx),math.min(cz,cz+dz)
    return hash(ax,az,l*137+(dx~=0 and 41 or 43))%100<25+hash(math.floor(ax/7),math.floor(az/7),l*331)%35
end
local function stairAt(cx,cz,l)
    if l<0 or l>=FLOORS-1 then return false end
    local mx,mz=math.floor(cx/4),math.floor(cz/4)
    local sx=2*(hash(mx,mz,l*719+11)%2)+(1-l%2);local sz=hash(mx,mz,l*719+13)%4
    if l==0 and mx==0 and mz==0 then sx,sz=1,0 end
    return cx==mx*4+sx and cz==mz*4+sz
end
local function pathMask(cx,cz,l)
    if initial(cx,cz,l)then local cells={};for i=0,63 do cells[i]=true end;return cells,3,3 end
    local cells={};local px,pz=1+hash(cx,cz,l*419+61)%3,1+hash(cx,cz,l*419+63)%3
    local function paint(x,z,w,h)
        for v=z,z+(h or 2)-1 do for u=x,x+(w or 2)-1 do if u>=0 and u<8 and v>=0 and v<8 then cells[u+v*8]=true end end end
    end
    local step=0
    local function route(x,z,tx,tz)
        while x~=tx or z~=tz do
            paint(x,z);step=step+1
            if z==tz or x~=tx and hash(cx+step,cz,l*293+step)%2==0 then x=x+(tx>x and 1 or -1)else z=z+(tz>z and 1 or -1)end
        end;paint(x,z)
    end
    paint(px,pz,4,4)
    for _,d in ipairs({{1,0},{-1,0},{0,1},{0,-1}})do if connection(cx,cz,l,d[1],d[2])then
        local ax,az=math.min(cx,cx+d[1]),math.min(cz,cz+d[2]);local portal=1+hash(ax,az,l*101+(d[1]~=0 and 47 or 53))%5
        route(px,pz,d[1]==0 and portal or d[1]==1 and 6 or 0,d[2]==0 and portal or d[2]==1 and 6 or 0)
    end end
    for i=1,hash(cx,cz,l*313+77)%4 do
        local x,z=hash(cx,cz,l*613+i*17)%6,hash(cx,cz,l*613+i*19)%6
        route(px,pz,x,z);paint(x,z,2+hash(cx,cz,l*113+i)%3,2+hash(cx,cz,l*127+i)%3)
    end
    if stairAt(cx,cz,l)or stairAt(cx,cz,l-1)then paint(0,3,8,2)end
    if initial(cx,cz,l)then for i=0,63 do cells[i]=true end end
    return cells,px,pz
end
local function read(path)if storage then return nc.files.read(folder.."/"..path)end end
local function write(path,text)
    if storage then local ok,err=nc.files.write(folder.."/"..path,text);if not ok then note("StoolChair save: "..tostring(err));return false end end;return true
end
local propBuckets={}
local function captureProps()
    propBuckets={}
    for id,p in pairs(props)do local e=nc.get_entity(id);p.snapshot=e
        if e then local at=global(e.position);local id=key(math.floor(at.x/8),math.floor(at.z/8),levelAt(at.y));local bucket=propBuckets[id]or{};propBuckets[id]=bucket;bucket[#bucket+1]={p,e}end
    end
end
local function node(cx,cz,l)
    local id=key(cx,cz,l);if nodes[id]then return nodes[id]end
    local n={id=id,x=cx,z=cz,l=l,base=-l*6,height=3+hash(math.floor(cx/3),math.floor(cz/3),l*173)%3,down=stairAt(cx,cz,l),up=stairAt(cx,cz,l-1),holes={},saved={},dirty=false}
    if initial(cx,cz,l)then n.height=5 end
    nodes[id]=n;return n
end
local function record(line,n)
    local a={};for s in line:gmatch("[^ ]+")do a[#a+1]=s end
    local valid=#a==17 and(a[2]=="chair"or a[2]=="stool")
    for i=3,16 do a[i]=tonumber(a[i]);if not a[i]or a[i]~=a[i]or math.abs(a[i])>1000000000 then valid=false end end
    if valid then
        valid=a[3]>=-HALF_X and a[3]<HALF_X and a[5]>=-HALF_Z and a[5]<HALF_Z and a[4]>=MIN_Y and a[4]<=MAX_Y+1 and a[13]>=0 and a[13]<=100 and(a[14]==0 or a[14]==1)
        valid=valid and math.floor(a[3]/8)==n.x and math.floor(a[5]/8)==n.z and levelAt(a[4])==n.l
    end
    if valid and #n.saved<32 then n.saved[#n.saved+1]=a end
end
local function edits(n,text,withProps)
    if not text then return end
    for line in text:gmatch("[^\n]+")do
        if line=="a 1"then n.simulated=true end
        local x,y,z=line:match("^r (-?%d+) (-?%d+) (-?%d+)$")
        if x then x,y,z=tonumber(x),tonumber(y),tonumber(z)
            if math.floor(x/8)==n.x and math.floor(z/8)==n.z and y>=MIN_Y and y<=MAX_Y and levelAt(y+.5)==n.l then local k=cellkey(x,y,z);n.holes[k]=true;removed[k]=true end
        elseif withProps and line:sub(1,2)=="p "then record(line,n)end
    end
end
local function loadNode(n)
    if n.read then return end;n.read=true
    local text=read("regions/"..n.id..".txt")
    if text and text:match("^stoolchair2 "..seed.."\n")then n.persisted=true;edits(n,text,true)
    elseif storage and n.l<=1 then
        local oldKey="r_"..(n.x<0 and "m"..-n.x or n.x).."_"..(n.z<0 and "m"..-n.z or n.z)
        local old=nc.files.read(legacyFolder.."/regions/"..oldKey..".txt")
        if old and old:match("^stoolchair1 "..seed.."\n")then edits(n,old,true);n.dirty=true;n.persisted=true end
    end
    local snapshot=overrides[n.id]
    if snapshot then n.saved={};n.simulated=snapshot.simulated;for _,line in ipairs(snapshot.lines)do record(line,n)end;overrides[n.id]=nil end
end
local function occupied(x,y,z)
    if x< -HALF_X or x>=HALF_X or z< -HALF_Z or z>=HALF_Z or y<MIN_Y or y>MAX_Y then return true end
    if removed[cellkey(x,y,z)]then return false end
    if x< -HALF_X+2 or x>=HALF_X-2 or z< -HALF_Z+2 or z>=HALF_Z-2 or y==MIN_Y or y==MAX_Y then return true end
    local l=levelAt(y+.5);local cx,cz=math.floor(x/8),math.floor(z/8);local n=node(cx,cz,l);local u,v=x-cx*8,z-cz*8
    if not n.walk then n.walk,n.px,n.pz=pathMask(cx,cz,l)end
    if v>=3 and v<=4 and u>=1 and u<=6 then
        if n.down then local top=n.base-(u-1);if y>=top and y<=n.base+4 then return false end end
        if n.up then local top=n.base+6-(u-1);if y<top then return true else return false end end
    end
    return y<n.base or y>=n.base+n.height or not n.walk[u+v*8]
end
local function propLine(kind,e,p)
    local at=global(e.position);local q,v=e.rotation,e.velocity
    return string.format("p %s %.3f %.3f %.3f %.6g %.6g %.6g %.6g %.4g %.4g %.4g %.4g %d %.4g %.5g %s",kind,at.x,at.y,at.z,q.w,q.x,q.y,q.z,v.x,v.y,v.z,e.health,p.alive and 1 or 0,p.threat or 0,p.age or 0,p.state or "Idle")
end
local function propLines(n)
    local lines={}
    for _,a in ipairs(n.saved)do local fields={};for i=1,#a do fields[i]=tostring(a[i])end;lines[#lines+1]=table.concat(fields," ")end
    for _,item in ipairs(propBuckets[n.id]or{})do local p,e=item[1],item[2];lines[#lines+1]=propLine(p.kind,e,p)end
    return lines
end
local function saveNode(n)
    local lines={"stoolchair2 "..seed,"a "..(n.simulated and 1 or 0)};local keys={};for k in pairs(n.holes)do keys[#keys+1]=k end;table.sort(keys)
    for _,k in ipairs(keys)do lines[#lines+1]="r "..k:gsub(","," ")end
    for _,line in ipairs(propLines(n))do lines[#lines+1]=line end
    if write("regions/"..n.id..".txt",table.concat(lines,"\n").."\n")then n.dirty=false;n.persisted=true end
end
local function restoreProps(n)
    local count=0;for _ in pairs(props)do count=count+1 end
    if count>=32 then return false end
    local waiting={};local restored=0
    for _,a in ipairs(n.saved)do
        if count>=32 or restored>=2 then waiting[#waiting+1]=a else
            local at=localPoint({x=a[3],y=a[4],z=a[5]});local id=nc.spawn("stoolchair."..a[2],at.x,at.y,at.z);restored=restored+1
            if id then count=count+1;props[id]={kind=a[2],alive=a[14]==1,threat=a[15],age=a[16],state=a[17],born=clock};nc.set_rotation(id,a[6],a[7],a[8],a[9]);nc.set_velocity(id,clamp(a[10],-40,40),clamp(a[11],-40,40),clamp(a[12],-40,40));if a[13]<100 then nc.damage_entity(id,100-a[13])end end
        end
    end;n.saved=waiting;return restored>0
end
local function queueNode(n,first)
    if n.queued then return end;n.queued=true;if first then table.insert(queue,1,n)else queue[#queue+1]=n end
end
local function startBuild(n)
    loadNode(n);ioBusy=true
    if not n.walk then n.walk,n.px,n.pz=pathMask(n.x,n.z,n.l)end
    builder={n=n,y=n.base-1,finish=n.l==0 and 5 or n.base+4,base={},fill={},boxes={},last={},solid={}}
end
local function buildPlane()
    local b=builder;local n,y=b.n,b.y;local grid={}
    for v=0,7 do for u=0,7 do local x,z=n.x*8+u,n.z*8+v
        if occupied(x,y,z)then
            grid[u+v*8]=true
            b.solid[(y-n.base+1)*64+u+v*8]=true
            local prefab=y%6==5 and "floor_stool"or hash(x,z,y*151)%3==0 and "wall_stool"or "wall_chair"
            local first,second=packed(prefab,x,y,z,19);b.base[#b.base+1]=first;if second then b.fill[#b.fill+1]=second end
        end
    end end
    local now={}
    greedy(8,8,function(u,v)return grid[u+v*8]end,function(u,v,w,h)
        local k=u..","..v..","..w..","..h;local old=b.last[k]
        if old then old.sy=old.sy+1;old.y=old.y+.5;now[k]=old
        else local piece=box(n.x*8+u+w/2,y+.5,n.z*8+v+h/2,w,1,h);b.boxes[#b.boxes+1]=piece;now[k]=piece end
    end);b.last=now;b.y=y+1
end
local function commitBuild()
    local b=builder;local n=b.n;local instances=b.base
    for i=1,math.min(#b.fill,768-#instances)do instances[#instances+1]=b.fill[i]end
    assert(nc.world.set_region{id=n.id,instances=instances,boxes=b.boxes})
    loaded[n.id]=true;n.ready=true;n.queued=false;n.solid=b.solid;builder=nil;guardDirty=true
end
local function finishDetaches(n)
    -- Spawning, anchoring/grabbing and saving run separately from geometry work.
    for _=1,math.min(2,#n.detaches)do local d=table.remove(n.detaches,1)
        local kind=cellKind(d.x,d.y,d.z)
        local position={x=d.x+.5,y=d.y+.03,z=d.z+.5}
        local normal=d.normal
        if d.intent=="grab" and normal then
            -- The loose chair is taller than the packed cell. Place it on
            -- the exposed side so adjacent collision boxes do not pin it.
            local height=kind=="chair" and 1.2 or .68
            if normal.y>.5 then
                position.y=d.y+1.04
            elseif normal.y<-.5 then
                position.y=d.y-height-.04
            else
                local nx=normal.x>.5 and 1 or normal.x<-.5 and -1 or 0
                local nz=normal.z>.5 and 1 or normal.z<-.5 and -1 or 0
                position.x=position.x+nx*.92
                position.z=position.z+nz*.92
                if kind=="chair" and occupied(d.x+nx,d.y+1,d.z+nz) and
                   not occupied(d.x+nx,d.y-1,d.z+nz) then
                    position.y=d.y-.24
                end
            end
        end
        local at=localPoint(position)
        local id=nc.spawn("stoolchair."..kind,at.x,at.y,at.z)
        if id then
            props[id]={kind=kind,born=clock}
            announce("cell_detached",{entity=id,x=d.x,y=d.y,z=d.z,kind=kind})
            if d.intent=="strike" then
                nc.damage_entity(id,35)
            elseif d.intent=="grab" and d.grabRequest==grabRequest and nc.workspace.get_state().active then
                if not nc.workspace.grab(id,true) then note("Мебель отделилась. Наведи курсор и нажми E.") end
            elseif d.intent=="seat" and nc.player.anchor(id,0,.68,0,.95) then
                seated=id
            end
        end
    end
    if #n.detaches==0 then n.detaches=nil end;captureProps();saveNode(n)
end
local function cancel(n)
    if builder and builder.n==n then builder=nil;n.queued=false end
end
detach=function(hit,intent,request)
    local count=0;for _ in pairs(props)do count=count+1 end;for _,n in pairs(nodes)do count=count+(n.detaches and #n.detaches or 0)end;if count>=32 then note("Too much loose furniture nearby.");return end
    local x,y,z=cellAt(hit)
    if x< -HALF_X+2 or x>=HALF_X-2 or z< -HALF_Z+2 or z>=HALF_Z-2 or y<=MIN_Y or y>=MAX_Y or not occupied(x,y,z)then return end
    local n=nodes[key(math.floor(x/8),math.floor(z/8),levelAt(y+.5))];if not n or not n.ready then return end
    local k=cellkey(x,y,z);removed[k]=true;n.holes[k]=true;n.dirty=true
    n.detaches=n.detaches or{};n.detaches[#n.detaches+1]={x=x,y=y,z=z,intent=intent,grabRequest=request,normal=hit.normal};cancel(n);queueNode(n,true);captureProps();saveNode(n)
end
local function unload(n)
    saveNode(n);cancel(n)
    local ids={};for id,p in pairs(props)do local e=p.snapshot;if e then local at=global(e.position);if math.floor(at.x/8)==n.x and math.floor(at.z/8)==n.z and levelAt(at.y)==n.l then ids[#ids+1]=id end end end
    for _,id in ipairs(ids)do nc.remove(id)end
    nc.world.remove_region(n.id);loaded[n.id]=nil;guardDirty=true;ioBusy=true
    for k in pairs(n.holes)do removed[k]=nil end;nodes[n.id]=nil
end
saveWorld=function(enabled)
    if not storage then return end;captureProps()
    local list={};for _,n in pairs(nodes)do if n.read and(n.ready or #n.saved>0)then list[#list+1]=n end end;table.sort(list,function(a,b)return a.id<b.id end)
    local lines={"stoolchair2 "..seed}
    for _,n in ipairs(list)do lines[#lines+1]="n "..n.id.." "..(n.simulated and 1 or 0);for _,line in ipairs(propLines(n))do lines[#lines+1]=line end end
    -- One bounded active snapshot covers ALL loaded sectors, not just the first dozen.
    write("active.txt",table.concat(lines,"\n").."\n")
    local p=global(nc.player.get_state().feet)
    write("progress.txt",string.format("stoolchair2 %d %d %.5f %.5f %.5f\n",seed,enabled and 1 or 0,p.x,p.y,p.z))
end
local function readOverrides()
    overrides={};local text=read("active.txt");if not text or not text:match("^stoolchair2 "..seed.."\n")then return end
    local current;local count=0
    for line in text:gmatch("[^\n]+")do local id,simulated=line:match("^n (r_m?%d+_%d+_m?%d+) ([01])$")
        if id then count=count+1;if count<=regionLimit then current={lines={},simulated=simulated=="1"};overrides[id]=current else current=nil end
        elseif current and line:sub(1,2)=="p "and #current.lines<32 then current.lines[#current.lines+1]=line end
    end
end
local foundationEnter,foundationLeave=enter,leave
enter=function()
    nodes={};queue={};builder=nil;removed={};guardDirty=true;entry={x=0,y=.05,z=2.4};origin={x=0,y=0,z=0}
    local starting=math.floor(nc.settings.get("start_floor"))-1
    if starting>0 then
        local n=node(0,0,starting);local found=false
        for v=0,7 do for u=0,7 do if not found and not occupied(u,n.base,v)and not occupied(u,n.base+1,v)and occupied(u,n.base-1,v)then entry={x=u+.5,y=n.base+.05,z=v+.5};found=true end end end
    end
    if nc.files.root()then storage=true;nc.files.mkdir(folder);nc.files.mkdir(folder.."/regions")end
    local text=read("progress.txt");if not text and storage then text=nc.files.read(legacyFolder.."/progress.txt")end
    if text then
        local s,enabled,x,y,z=text:match("^stoolchair[12] (%d+) (%d) ([%d.%-]+) ([%d.%-]+) ([%d.%-]+)")
        x,y,z=tonumber(x),tonumber(y),tonumber(z)
        if tonumber(s)==seed and x and y and z and math.abs(x)<HALF_X-3 and math.abs(z)<HALF_Z-3 and y>MIN_Y+1 and y<MAX_Y then entry={x=x,y=y,z=z}end
    end
    origin={x=math.floor((entry.x+128)/256)*256,y=math.floor((entry.y+128)/256)*256,z=math.floor((entry.z+128)/256)*256}
    home={x=entry.x,y=entry.y,z=entry.z};readOverrides();foundationEnter();if not active then return end
    if text then for id in pairs(props)do nc.remove(id)end;props={}end
    lastStream=-1;plannedKey=nil;retirePending=false;saveAt=clock+5
    write("world.txt",string.format("stoolchair2 %d\nfloors %d\nwidth %d\ndepth %d\narea_km2 30000000\n",seed,FLOORS,HALF_X*2,HALF_Z*2))
end
leave=function()foundationLeave();nodes={};queue={};builder=nil;overrides={}end
local function updateGuard()
    local boxes={}
    for _,n in pairs(nodes)do if n.ready and math.abs(n.x-guardX)<=1 and math.abs(n.z-guardZ)<=1 and math.abs(n.l-guardFloor)<=1 then
        local bottom,top=n.base-1,n.l==0 and 6 or n.base+5
        for _,d in ipairs(directions)do local cx,cz,l=n.x+d[1],n.z+d[2],n.l+d[3];local other=nodes[key(cx,cz,l)]
            if not other or not other.ready then
                if d[1]~=0 then boxes[#boxes+1]=box(n.x*8+(d[1]<0 and -.06 or 8.06),(bottom+top)/2,n.z*8+4,.12,top-bottom,8)
                elseif d[2]~=0 then boxes[#boxes+1]=box(n.x*8+4,(bottom+top)/2,n.z*8+(d[2]<0 and -.06 or 8.06),8,top-bottom,.12)
                else boxes[#boxes+1]=box(n.x*8+4,d[3]<0 and top+.06 or bottom-.06,n.z*8+4,8,.12,8)end
            end
        end
    end end
    assert(nc.world.set_region{id="stream_guard",boxes=boxes});loaded.stream_guard=true;guardDirty=false
end
local function rebase(p)
    local dx=math.abs(p.x)>192 and math.floor((p.x+128)/256)*256 or 0
    local dy=math.abs(p.y)>192 and math.floor((p.y+128)/256)*256 or 0
    local dz=math.abs(p.z)>192 and math.floor((p.z+128)/256)*256 or 0
    if dx==0 and dy==0 and dz==0 then return false end
    assert(nc.world.shift_origin(dx,dy,dz));origin.x=origin.x+dx;origin.y=origin.y+dy;origin.z=origin.z+dz
    if builder then local n=builder.n;builder=nil;n.queued=false;queueNode(n,true)end
    for _,prop in pairs(props)do
        prop.snapshot=nil;prop.pathAt=0
        for _,name in ipairs({"lastKnown","nextStep"})do local at=prop[name];if at then at.x=at.x-dx;at.y=at.y-dy;at.z=at.z-dz end end
    end
    for _,at in ipairs(noiseEvents)do at.x=at.x-dx;at.y=at.y-dy;at.z=at.z-dz end
    lastStream=-1;plannedKey=nil;return true
end
worldTick=function(dt)
    ioBusy=false;local planned=false
    local player=nc.player.get_state();local feet=player.feet or player.position
    local rebased=rebase(feet);if rebased then player=nc.player.get_state();feet=player.feet end
    local at=global(feet);local cx,cz,l=math.floor(at.x/8),math.floor(at.z/8),levelAt(at.y)
    if guardX~=cx or guardZ~=cz or guardFloor~=l then guardX,guardZ,guardFloor=cx,cz,l;guardDirty=true end
    if at.x< -HALF_X or at.x>=HALF_X or at.z< -HALF_Z or at.z>=HALF_Z or at.y<MIN_Y-2 then local safe=localPoint(home);nc.player.teleport(safe.x,safe.y,safe.z);return true end
    local current=nodes[key(cx,cz,l)];if player.grounded and current and current.ready then home={x=at.x,y=at.y,z=at.z}end
    if current and current.ready and loaded.entry_support then nc.world.remove_region("entry_support");loaded.entry_support=nil end
    if clock-lastAmbient>9 then lastAmbient=clock;if hash(math.floor(clock),seed,93)%3==0 then nc.ui.sound(hash(math.floor(clock),seed,94)%2==0 and "audio/scrape.wav"or "audio/creak.wav",.05)end end
    local firstX=math.floor(at.x/8-(viewSectors-1)/2);local firstZ=math.floor(at.z/8-(viewSectors-1)/2)
    local velocity=player.velocity or{x=0,z=0}
    local streamKey=firstX..","..firstZ..","..cx..","..cz..","..l..","..math.floor(clamp(velocity.x,-4,4))..","..math.floor(clamp(velocity.z,-4,4))
    if clock-lastStream>.075 and(plannedKey~=streamKey or retirePending)then
        lastStream=clock;plannedKey=streamKey;planned=true
        local wanted={}
        local function want(x,z,floor)if inside(x,z,floor)then wanted[key(x,z,floor)]={x=x,z=z,l=floor}end end
        for x=firstX,firstX+viewSectors-1 do for z=firstZ,firstZ+viewSectors-1 do want(x,z,l)end end
        for _,floor in ipairs({l-1,l+1})do want(cx,cz,floor);want(cx-1,cz,floor);want(cx+1,cz,floor);want(cx,cz-1,floor);want(cx,cz+1,floor)end
        local far={};for id,n in pairs(nodes)do if n.ready and not wanted[id]then far[#far+1]=n end end
        retirePending=#far>1
        if #far>0 then table.sort(far,function(a,b)return math.abs(a.x-cx)+math.abs(a.z-cz)+math.abs(a.l-l)>math.abs(b.x-cx)+math.abs(b.z-cz)+math.abs(b.l-l)end);captureProps();unload(far[1])end
        for i=#queue,1,-1 do local n=queue[i];if not wanted[n.id]then n.queued=false;table.remove(queue,i)end end
        if builder and not wanted[builder.n.id]then builder.n.queued=false;builder=nil end
        for id,n in pairs(nodes)do if not n.ready and not n.queued and not wanted[id]then for k in pairs(n.holes)do removed[k]=nil end;nodes[id]=nil end end
        for id,w in pairs(wanted)do local n=nodes[id]or node(w.x,w.z,w.l);if not n.ready then queueNode(n)end end
        local aheadX,aheadZ=at.x+clamp(velocity.x,-4,4),at.z+clamp(velocity.z,-4,4)
        for _,n in ipairs(queue)do n.priority=(n.x*8+4-aheadX)^2+(n.z*8+4-aheadZ)^2+(n.base+2-at.y)^2*.7+(n.l==l and -100 or 0)end
        table.sort(queue,function(a,b)return a.priority<b.priority end)
    end
    -- One bounded job per callback. Never combine planning, a dense plane, a
    -- commit, guard regeneration and interaction spawns in one instruction budget.
    if rebased or planned then return true end
    if guardDirty then updateGuard();return true end
    for _,n in pairs(nodes)do if n.ready and not n.queued and n.detaches then finishDetaches(n);return true end end
    for _,n in pairs(nodes)do if n.ready and #n.saved>0 then if restoreProps(n)then return true end;break end end
    if clock>=saveAt then saveAt=clock+5;saveWorld(true);return true end
    if builder then
        if builder.y<=builder.finish then buildPlane()else commitBuild()end
        return true
    end
    if #queue>0 then
        local n=queue[1];local count=0;for _ in pairs(loaded)do count=count+1 end
        if n.ready or count<regionLimit-1 then table.remove(queue,1);if nodes[n.id]then startBuild(n)end;return true end
    end
    for _,n in pairs(nodes)do if n.dirty and n.read then captureProps();saveNode(n);return true end end
    return false
end
loadWorld=function()if nc.session.get_state().world_preset=="stoolchair.furniture_world"then enter()end end
assert(nc.events.on("entity:spawn",function(e)if e.data.restored then nc.remove(e.entity)end end))
