-- Loaded into the existing PhysicAnim module by the exporter. V1 keeps its evaluator.
local M=...
local limits={translation=2,rotation=180,bone=180,bone_translation=2,morph_offset=1,dust=1}
local axes={x=1,y=2,z=3}
local capacities={Low=3,Medium=6,High=10,Ultra=16}
local function finite(x)
    return type(x)=="number" and x==x and math.abs(x)<=1e9
end
local function clamp(x,lo,hi) return math.max(lo,math.min(hi,x)) end
local function token(x)
    return type(x)=="string" and #x>0 and #x<=80 and x:match("^[%w_%.:/%-]+$")~=nil
end
local function name(x)
    return type(x)=="string" and #x>0 and #x<=80 and not x:find("[%z\1-\31]")
end
local function validInput(input,v)
    if input.type=="scalar" then return finite(v) end
    if input.type=="vector" then
        return type(v)=="table" and #v==3 and finite(v[1]) and finite(v[2]) and finite(v[3])
    end
    if type(v)=="string" then
        for _,option in ipairs(input.categories) do if option==v then return true end end
    end
    return finite(v) and v%1==0 and input.categories[v]~=nil
end
local function timing(t)
    return type(t)=="table" and #t==4 and finite(t[1]) and finite(t[2]) and finite(t[3]) and finite(t[4]) and
        t[1]>=0 and t[1]<=2 and t[2]>=0 and t[2]<=2 and t[3]>=.03 and t[3]<=8 and t[4]>=.25 and t[4]<=4
end
function M.validateSpace(r)
    local mapping=type(r)=="table" and r.version==3
    if type(r)~="table" or (r.version~=2 and not mapping) or r.nocontent_api~=1 or r.doriax~="0.8.5" or
       not token(r.id) or not token(r.event) or (r.mode~="event" and r.mode~="state") or
       (r.material~=nil and not token(r.material)) or (r.other_material~=nil and not token(r.other_material)) or
       (r.publisher~=nil and (r.mode~="event" or not token(r.publisher))) or
       (r.domain~=nil and r.domain~="clamp") or
       type(r.inputs)~="table" or #r.inputs==0 or type(r.targets)~="table" or #r.targets==0 or
       type(r.states)~="table" or type(r.curves)~="table" or
       (#r.states==0 and (not mapping or #r.curves==0)) or
       (r.fx_duration~=nil and (not mapping or not finite(r.fx_duration) or r.fx_duration<.03 or r.fx_duration>8)) then
        return nil,"invalid_space"
    end
    local dimensions,ids,providers=0,{},{}
    for _,input in ipairs(r.inputs) do
        if type(input)~="table" or not token(input.id) or ids[input.id] or
           (input.type~="scalar" and input.type~="vector" and input.type~="category") or
           not token(input.field) or (input.provider~=nil and (r.mode~="event" or not token(input.provider))) or
           (input.source~="event" and input.source~="damage" and input.source~="event_meta" and
             not (mapping and input.source=="live" and not input.provider)) then
            return nil,"invalid_space_input"
        end
        ids[input.id]=true
        if input.provider then providers[input.provider]=true end
        dimensions=dimensions+(input.type=="vector" and 3 or 1)
        if input.type=="category" then
            if type(input.categories)~="table" or #input.categories==0 then return nil,"invalid_categories" end
            local seen={}
            for _,label in ipairs(input.categories) do
                if not token(label) or seen[label] then return nil,"invalid_categories" end
                seen[label]=true
            end
        elseif not finite(input.min) or not finite(input.max) or input.min>=input.max then return nil,"invalid_space_range" end
    end
    if r.publisher and not providers[r.publisher] then return nil,"undeclared_event_provider" end
    if #r.states*(dimensions+#r.targets)+12*#r.curves>8192 then return nil,"space_work_budget" end
    local seen={}
    for _,t in ipairs(r.targets) do
        if type(t)~="table" or not limits[t.kind] or not axes[t.axis] or
           ((t.kind=="morph_offset" or t.kind=="bone" or t.kind=="bone_translation") and not name(t.name)) or
           (t.name~=nil and not name(t.name)) then return nil,"invalid_space_target" end
        local key=t.kind..":"..(t.name or "")..":"..t.axis
        if seen[key] then return nil,"duplicate_space_target" end
        seen[key]=true
        if t.bounds~=nil then
            local b,lim=t.bounds,limits[t.kind]
            if not mapping or type(b)~="table" or #b~=2 or not finite(b[1]) or not finite(b[2]) or
               b[1]<(t.kind=="dust" and 0 or -lim) or b[2]>lim or b[1]>b[2] then
                return nil,"invalid_visual_bounds"
            end
        end
    end
    for _,s in ipairs(r.states) do
        if type(s)~="table" or type(s.at)~="table" or #s.at~=#r.inputs or
           type(s.pose)~="table" or #s.pose~=#r.targets or not timing(s.timing) then return nil,"invalid_space_state" end
        for i,input in ipairs(r.inputs) do
            if not validInput(input,s.at[i]) then return nil,"invalid_space_coordinate" end
        end
        for i,t in ipairs(r.targets) do
            local value=s.pose[i]
            if not finite(value) or math.abs(value)>limits[t.kind] or (t.kind=="dust" and value<0) then
                return nil,"invalid_space_pose"
            end
        end
    end
    for _,c in ipairs(r.curves) do
        local input=type(c)=="table" and r.inputs[c.input]
        if not input or input.type=="category" or not r.targets[c.target] or
           (input.type=="vector" and c.component~=1 and c.component~=2 and c.component~=3) or
           (input.type=="scalar" and c.component~=nil) or
           (c.mix~="add" and c.mix~="multiply") or c.interpolation~="linear" or
           (c.extrapolate~=nil and (not mapping or type(c.extrapolate)~="boolean")) or
           type(c.keys)~="table" or #c.keys<2 or #c.keys>12 then return nil,"invalid_space_curve" end
        local last=-math.huge
        for _,k in ipairs(c.keys) do
            if type(k)~="table" or #k~=2 or not finite(k[1]) or k[1]<=last or
               not finite(k[2]) or math.abs(k[2])>180 or (c.mix=="multiply" and
               (k[2]<0 or k[2]>(mapping and 16 or 2))) then
                return nil,"invalid_space_key"
            end
            last=k[1]
        end
        if c.gate~=nil then
            local gate=r.inputs[c.gate]
            if not gate or gate.type=="vector" or not validInput(gate,c.threshold) then return nil,"invalid_space_gate" end
        end
    end
    return true
end

local function category(input,value)
    if type(value)=="number" then return input.categories[value] end
    return value
end

local function normalize(input,value)
    return clamp((value-input.min)/(input.max-input.min),-64,64)
end

local function coordinates(inputs, values, distances)
    local result={}
    for i,input in ipairs(inputs) do
        local v=values[i]
        if not validInput(input,v) then return nil,"missing_metric:"..input.id end
        if input.type=="category" then result[i]=category(input,v)
        elseif distances then
            if input.type=="scalar" then result[i]=normalize(input,v)
            else result[i]={normalize(input,v[1]),normalize(input,v[2]),normalize(input,v[3])} end
        end
    end
    return result
end

local function categoryKey(at,categories)
    if #categories==0 then return "" end
    local labels={}
    for i,index in ipairs(categories) do labels[i]=at[index] end
    return table.concat(labels,"|")
end

local function includeBounds(low,high,index,value)
    low[index]=math.min(low[index] or value,value)
    high[index]=math.max(high[index] or value,value)
end

local function mappedCurve(curve,x)
    if curve.extrapolate~=false then
        local keys=curve.keys
        local a,b
        if x<keys[1][1] then a,b=keys[1],keys[2]
        elseif x>keys[#keys][1] then a,b=keys[#keys-1],keys[#keys] end
        if a then
            local rise=b[2]-a[2]
            if rise==0 then return a[2] end
            return clamp(a[2]+((x-a[1])/(b[1]-a[1]))*rise,-1e9,1e9)
        end
    end
    return M.sample(curve,x)
end

function M.compileSpace(r)
    local ok,err=M.validateSpace(r)
    if not ok then return nil,err end
    local mapping=r.version==3
    local hasSamples=#r.states>0
    local categories,numbers,groups={},{},{}
    for i,input in ipairs(r.inputs) do
        local indices=input.type=="category" and categories or numbers
        indices[#indices+1]=i
    end
    for _,state in ipairs(r.states) do
        local at=coordinates(r.inputs,state.at,true)
        local key=categoryKey(at,categories)
        local group=groups[key]
        if not group then group={samples={},low={},high={}};groups[key]=group end
        group.samples[#group.samples+1]={at=at,pose=state.pose,timing=state.timing}
        if r.domain=="clamp" then
            for _,i in ipairs(numbers) do
                if r.inputs[i].type=="vector" then
                    group.low[i],group.high[i]=group.low[i] or {},group.high[i] or {}
                    for j=1,3 do includeBounds(group.low[i],group.high[i],j,at[i][j]) end
                else includeBounds(group.low,group.high,i,at[i]) end
            end
        end
    end
    return function(values)
        local at,why=coordinates(r.inputs,values,hasSamples)
        if not at then return nil,why end
        local group=groups[categoryKey(at,categories)]
        if not group and not mapping then return nil,"unmatched_category" end
        if group and r.domain=="clamp" then
            for _,i in ipairs(numbers) do
                if r.inputs[i].type=="vector" then
                    for j=1,3 do at[i][j]=clamp(at[i][j],group.low[i][j],group.high[i][j]) end
                else at[i]=clamp(at[i],group.low[i],group.high[i]) end
            end
        end
        local t,p={0,0,0,0},{}
        for j=1,#r.targets do p[j]=0 end
        local total=0
        for _,state in ipairs(group and group.samples or {}) do
            local distance=0
            for _,i in ipairs(numbers) do
                if r.inputs[i].type=="vector" then
                    local a,b=at[i],state.at[i]
                    local x,y,z=a[1]-b[1],a[2]-b[2],a[3]-b[3]
                    distance=distance+(x*x+y*y+z*z)/3
                else
                    local d=at[i]-state.at[i]
                    distance=distance+d*d
                end
            end
            local exact=distance<1e-14
            local w=exact and 1 or 1/distance
            if exact then
                total=0
                for j=1,#p do p[j]=0 end
                for j=1,4 do t[j]=0 end
            end
            total=total+w
            for j,v in ipairs(state.pose) do p[j]=p[j]+v*w end
            for j,v in ipairs(state.timing) do t[j]=t[j]+v*w end
            if exact then break end
        end
        if total>0 then
            for j=1,#p do p[j]=p[j]/total end
            for j=1,4 do t[j]=t[j]/total end
        end
        local logFactors,signs
        if mapping then logFactors,signs={},{} end
        for _,curve in ipairs(r.curves) do
            local gate=curve.gate and r.inputs[curve.gate]
            if not gate or (gate.type=="category" and at[curve.gate]==category(gate,curve.threshold)) or
               (gate.type=="scalar" and values[curve.gate]>=curve.threshold) then
                local input=values[curve.input]
                local x=curve.component and input[curve.component] or input
                local n=mapping and mappedCurve(curve,x) or M.sample(curve,x)
                local i=curve.target
                if curve.mix=="add" then p[i]=p[i]+n
                elseif mapping then
                    if n==0 then signs[i]=0
                    else
                        logFactors[i]=(logFactors[i] or 0)+math.log(math.abs(n))
                        signs[i]=(signs[i] or 1)*(n<0 and -1 or 1)
                    end
                else p[i]=p[i]*n end
            end
        end
        for j,target in ipairs(r.targets) do
            local lim=limits[target.kind]
            if mapping and signs[j] then
                p[j]=signs[j]==0 and 0 or p[j]*signs[j]*math.exp(math.min(700,logFactors[j] or 0))
            end
            local low,high=target.kind=="dust" and 0 or -lim,lim
            if target.bounds then low,high=target.bounds[1],target.bounds[2] end
            p[j]=clamp(p[j],low,high)
        end
        return p,t
    end
end

local function pairKey(e)
    return e.tick..":"..math.min(e.entity,e.other)..":"..math.max(e.entity,e.other)
end

local function eventContext(event,joined,primary)
    local links,key={},pairKey(event)
    for scope,records in pairs(joined) do links[scope]=records[key] end
    return {event=event,damage=links[primary].damage,lookup=function(scope)
        local record=links[scope]
        if record then return scope==primary and event or record.event,record.damage end
    end}
end
function M.spaceInputs(inputs,e,damage,lookup,live)
    local values={}
    for i,input in ipairs(inputs) do
        local selected,consequence=e,damage
        if input.provider and lookup then
            selected,consequence=lookup(input.provider)
        end
        local source=input.source=="event_meta" and selected or input.source=="damage" and consequence or
                     input.source=="live" and live or input.source=="event" and selected and selected.values
        if type(source)=="table" then
            local f=input.field
            if input.type=="vector" then values[i]={source[f.."_x"],source[f.."_y"],source[f.."_z"]}
            else values[i]=source[f] end
        end
        if not validInput(input,values[i]) then return nil,"missing_metric:"..input.id end
    end
    return values
end

function M.spaceEnvelope(age,t)
    if age<t[1] then return age/t[1] end
    if age<t[1]+t[2] then return 1 end
    return math.max(0,1-(age-t[1]-t[2])/t[3])^t[4]
end

function M.spacePlayer(api,r,sink,options)
    local evaluate,err=M.compileSpace(r)
    if not evaluate then return nil,err end
    options=options or {}
    local capacity=capacities[options.quality or "Medium"]
    if not capacity or (not options.entity and not r.publisher) then return nil,"space_requires_entity_or_publisher" end
    local primary=r.publisher or ""
    local scopes={[primary]=0}
    for _,input in ipairs(r.inputs) do scopes[input.provider or primary]=0 end
    local mapping=r.version==3
    local wantsLive=false
    for _,input in ipairs(r.inputs) do wantsLive=wantsLive or input.source=="live" end
    if wantsLive and type(options.inputs)~="function" then return nil,"live_inputs_required" end
    local active,wasActive,reported,current={},false,{},nil
    local player={}
    local function read(scope, after)
        if scope=="" then return api.physics.results(after) end
        return api.physics.results(after,scope)
    end
    function player:reset()
        if wasActive then sink(options.entity,{}) end
        active,wasActive,reported,current={},false,{},nil
        for scope in pairs(scopes) do
            local last=0
            for _=1,4 do
                local page=read(scope,last)
                if not page or #page==0 then break end
                last=page[#page].sequence
                if #page<128 then break end
            end
            scopes[scope]=last
        end
    end
    local function report(reason)
        if reason and not reported[reason] then
            reported[reason]=true
            if options.on_missing then options.on_missing(reason) end
        end
    end
    local function presentPose(pose)
        if not pose then
            if wasActive then wasActive=false;sink(options.entity,{}) end
            return
        end
        local outputs={}
        for i,target in ipairs(r.targets) do
            if target.kind~="dust" then outputs[#outputs+1]={target=target,value=pose[i]} end
        end
        wasActive=true
        sink(options.entity,outputs)
    end
    if r.mode=="state" then
        if type(options.inputs)~="function" then return nil,"state_inputs_required" end
        function player:reset()
            if wasActive then sink(options.entity,{}) end
            wasActive,reported=false,{}
        end
        function player:update()
            local raw=options.inputs(options.entity)
            local values,why=M.spaceInputs(r.inputs,{values=raw},nil,nil,raw)
            local pose
            if values then pose,why=evaluate(values) end
            if not pose then
                report(why)
            end
            presentPose(pose)
        end
        return player
    end
    function player:update(dt)
        if not finite(dt) then return end
        dt=clamp(dt,0,.1)
        local joined,primaryBatch={},{}
        for scope,last in pairs(scopes) do
            local byPair={}
            joined[scope]=byPair
            for _=1,4 do
                local batch,why=read(scope,last)
                if not batch then report(why or "unavailable_provider:"..scope);break end
                for _,event in ipairs(batch) do
                    last=math.max(last,event.sequence)
                    if event.event_version==1 and (event.kind==r.event or event.kind=="damage") then
                        local key=pairKey(event)
                        local record=byPair[key] or {}
                        if event.kind==r.event then
                            record.event=event
                            if scope==primary then primaryBatch[#primaryBatch+1]=event end
                        end
                        if event.kind=="damage" then record.damage=event.values end
                        byPair[key]=record
                    end
                end
                if #batch<128 then break end
            end
            scopes[scope]=last
        end
        local work=0
        for _,event in ipairs(primaryBatch) do
            local id=options.entity
            if work>=capacity then break end
            if (not id or event.entity==id or event.other==id) and
               (not r.material or event.material==r.material) and (not r.other_material or event.other_material==r.other_material) then
                work=work+1
                local context=eventContext(event,joined,primary)
                if mapping then
                    current=context
                    current.burst=true
                else
                    local values,why=M.spaceInputs(r.inputs,event,context.damage,context.lookup)
                    if values then
                        local p,t=evaluate(values)
                        if p then
                            if #active==capacity then table.remove(active,1) end
                            active[#active+1]={age=0,pose=p,timing=t}
                            if options.present then options.present(event,p,r.targets) end
                        else report(t) end
                    else report(why) end
                end
            end
        end
        if mapping then
            if not current or (not wantsLive and not current.burst) then return end
            local live=wantsLive and options.inputs(options.entity,current.event)
            local values,why=M.spaceInputs(r.inputs,current.event,current.damage,current.lookup,live)
            local pose
            if values then pose,why=evaluate(values) end
            if pose then
                if current.burst and options.present then options.present(current.event,pose,r.targets) end
                current.burst=false
            else
                report(why)
                if not wantsLive then current.burst=false end
            end
            presentPose(pose)
            return
        end
        if #active==0 then
            if wasActive then wasActive=false;sink(options.entity,{}) end
            return
        end
        wasActive=true
        local weights={}
        for i=#active,1,-1 do
            local a=active[i]
            weights[i]=M.spaceEnvelope(a.age,a.timing)
            a.age=a.age+dt
        end
        local outputs={}
        for j,target in ipairs(r.targets) do
            if target.kind~="dust" then
                local value=0
                for i,a in ipairs(active) do value=value+a.pose[j]*weights[i] end
                local lim=limits[target.kind]
                outputs[#outputs+1]={target=target,value=clamp(value,-lim,lim)}
            end
        end
        sink(options.entity,outputs)
        for i=#active,1,-1 do
            local a=active[i]
            if a.age>=a.timing[1]+a.timing[2]+a.timing[3] then table.remove(active,i) end
        end
    end
    player:reset()
    return player
end
