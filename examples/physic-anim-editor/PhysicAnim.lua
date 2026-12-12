local M = {version = 1}
local axes = {x = 1, y = 2, z = 3}
local limits = {translation = 2, rotation = 180, scale = 1, bone = 180, bone_translation = 2, morph = 1}
local qualities = {Low = 4, Medium = 8, High = 12, Ultra = 16}
local metrics = {
    impulse = {field = "normal_impulse", unit = "N s", minimum = 0, maximum = 100},
    angle = {unit = "deg", minimum = 0, maximum = 90},
    speed = {field = "normal_speed", unit = "m/s", minimum = 0, maximum = 15},
    energy = {field = "relative_energy", unit = "J", minimum = 0, maximum = 500},
    temperature = {field = "temperature_k", unit = "K", minimum = 273, maximum = 573},
    force = {field = "average_force", unit = "N", minimum = 0, maximum = 6000},
}

local function finite(x)
    return type(x) == "number" and x == x and math.abs(x) < math.huge
end
local function clamp(x, lo, hi) return math.max(lo, math.min(hi, x)) end
local function token(x)
    return type(x) == "string" and #x <= 80 and x:match("^[%w_%.:/%-]+$") ~= nil
end
local function targetName(x)
    return type(x)=="string" and #x>0 and #x<=80 and not x:find("[%z\1-\31]")
end

function M.metrics()
    local list = {}
    for id, metric in pairs(metrics) do
        list[#list+1] = {id = id, unit = metric.unit, minimum = metric.minimum, maximum = metric.maximum}
    end
    table.sort(list, function(a,b) return a.id < b.id end)
    return list
end

function M.registerMetric(id, definition)
    if not token(id) or metrics[id] or type(definition) ~= "table" or
        not token(definition.field) or type(definition.unit) ~= "string" or #definition.unit > 16 or
        not finite(definition.minimum) or not finite(definition.maximum) or definition.minimum >= definition.maximum or
        math.abs(definition.minimum) > 1e9 or math.abs(definition.maximum) > 1e9 then
        return nil, "invalid_metric"
    end
    metrics[id] = {field=definition.field, unit=definition.unit, minimum=definition.minimum, maximum=definition.maximum}
    return true
end

function M.validate(value)
    if type(value) ~= "table" or value.version ~= 1 or not token(value.id) or
       (value.nocontent_api ~= nil and value.nocontent_api ~= 1) or
       (value.doriax ~= nil and value.doriax ~= "0.8.5") or
       (value.space ~= nil and value.space ~= "world" and value.space ~= "local") or
       (value.mode ~= "event" and value.mode ~= "state") or not token(value.event) or
       (value.material ~= nil and not token(value.material)) or
       (value.other_material ~= nil and not token(value.other_material)) or
       (value.style ~= nil and not token(value.style)) or
       not finite(value.duration) or value.duration < .05 or value.duration > 10 or
       type(value.curves) ~= "table" or #value.curves < 1 then
        return nil,"invalid_recipe"
    end
    for _, curve in ipairs(value.curves) do
        if type(curve) ~= "table" then return nil,"invalid_curve" end
        local target, keys = curve.target, curve.keys
        if not metrics[curve.metric] then return nil,"unavailable_metric" end
        if type(target) ~= "table" or not limits[target.kind] or not axes[target.axis] or
           (target.name ~= nil and not targetName(target.name)) or
           ((target.kind == "bone" or target.kind == "bone_translation" or target.kind == "morph") and not targetName(target.name)) or
           (curve.interpolation ~= "linear" and curve.interpolation ~= "smooth") or
           type(keys) ~= "table" or #keys < 2 or #keys > 12 then return nil,"invalid_curve" end
        local last = -math.huge
        for _, k in ipairs(keys) do
            if type(k) ~= "table" or #k ~= 2 or not finite(k[1]) or not finite(k[2]) or
               k[1] <= last or math.abs(k[1]) > 1e9 or math.abs(k[2]) > limits[target.kind] or
               (target.kind == "morph" and k[2] < 0) then return nil,"invalid_key" end
            last = k[1]
        end
    end
    return true
end

function M.sample(curve, x)
    local keys = curve.keys
    if x <= keys[1][1] then return keys[1][2] end
    for i = 2,#keys do
        local a,b = keys[i-1],keys[i]
        if x <= b[1] then
            local t = (x-a[1])/(b[1]-a[1])
            if curve.interpolation == "smooth" then t=t*t*(3-2*t) end
            return a[2]+(b[2]-a[2])*t
        end
    end
    return keys[#keys][2]
end

function M.evaluate(recipe, inputs)
    local outputs, order = {}, {}
    for _, curve in ipairs(recipe.curves) do
        local value = inputs[curve.metric]
        if finite(value) then
            local target = curve.target
            local key = target.kind .. ":" .. (target.name or "") .. ":" .. target.axis
            if not outputs[key] then
                outputs[key] = {target=target,value=0}
                order[#order+1] = outputs[key]
            end
            local item = outputs[key]
            item.value = item.value + M.sample(curve,value)
        end
    end
    for _,item in ipairs(order) do
        local lim = limits[item.target.kind]
        item.value = clamp(item.value,item.target.kind == "morph" and 0 or -lim,lim)
    end
    return order
end

function M.inputs(event, up, selectedMetrics)
    local result = {}
    local values = event.values or event
    selectedMetrics=selectedMetrics or metrics
    for id,metric in pairs(selectedMetrics) do
        if metric.field and finite(values[metric.field]) then result[id] = values[metric.field] end
    end
    local n = event.normal
    if selectedMetrics.angle and type(n) == "table" then
        local x,y,z = n.x or n[1],n.y or n[2],n.z or n[3]
        up = up or {0,1,0}
        if finite(x) and finite(y) and finite(z) and finite(up[1]) and finite(up[2]) and finite(up[3]) then
            local length = math.sqrt(x*x+y*y+z*z)*math.sqrt(up[1]^2+up[2]^2+up[3]^2)
            if length > 1e-8 and finite(length) then
                result.angle=math.deg(math.acos(clamp(math.abs(x*up[1]+y*up[2]+z*up[3])/length,0,1)))
            end
        end
    end
    return result
end

-- Restricted JSON data. Unicode names are stored as UTF-8 bytes.
local function decodeJson(text)
    local cursor = 1
    local function nextToken()
        local _,last=text:find("^%s*",cursor)
        cursor=last+1
        return text:sub(cursor,cursor)
    end
    local function readString()
        local parts
        local start=cursor+1
        while true do
            local stop=text:find('["\\%z\1-\31]',start)
            if not stop then return nil end
            local symbol=text:sub(stop,stop)
            if symbol=='"' then
                cursor=stop+1
                local tail=text:sub(start,stop-1)
                return parts and table.concat(parts)..tail or tail
            end
            if symbol~="\\" then return nil end
            local escaped=text:sub(stop+1,stop+1)
            if escaped~='"' and escaped~="\\" and escaped~="/" then return nil end
            parts=parts or {}
            parts[#parts+1]=text:sub(start,stop-1)..escaped
            start=stop+2
        end
    end
    local parse
    parse = function(depth)
        if depth > 8 then return nil end
        local symbol=nextToken()
        if symbol=="{" or symbol=="[" then
            local object=symbol=="{"
            local out, close = {}, object and "}" or "]"
            cursor=cursor+1
            symbol=nextToken()
            if symbol==close then cursor=cursor+1;return out end
            local i=1
            while true do
                local key = i
                if object then
                    if symbol~='"' then return nil end
                    key=readString()
                    if not token(key) or out[key]~=nil or nextToken()~=":" then return nil end
                    cursor=cursor+1
                end
                local value = parse(depth+1)
                if value == nil then return nil end
                out[key] = value
                symbol=nextToken()
                if symbol==close then cursor=cursor+1;return out end
                if symbol~="," then return nil end
                cursor=cursor+1
                if object then symbol=nextToken() end
                i=i+1
            end
        end
        if symbol=='"' then return readString() end
        if text:sub(cursor,cursor+3)=="true" then cursor=cursor+4;return true end
        if text:sub(cursor,cursor+4)=="false" then cursor=cursor+5;return false end
        local _,last,numeral=text:find("^([%-]?%d+%.?%d*[eE]?[+%-]?%d*)",cursor)
        local value=tonumber(numeral)
        if finite(value) then cursor=last+1;return value end
    end
    local value=parse(0)
    if nextToken()=="" then return value end
end

function M.decode(text)
    if type(text) ~= "string" or #text > 16384 then return nil,"recipe_size" end
    local value=decodeJson(text)
    if type(value)~="table" then return nil,"invalid_recipe_json" end
    local validate=(value.version==2 or value.version==3) and M.validateSpace or M.validate
    local valid,reason=validate(value)
    if not valid then return nil,reason end
    return value
end

function M.encode(recipe)
    local valid,reason=M.validate(recipe)
    if not valid then return nil,reason end
    local function quoted(value) return '"'..value:gsub('[\\"]','\\%0')..'"' end
    local function number(value) return ("%.12g"):format(value):gsub(",",".") end
    local curves={}
    for _,curve in ipairs(recipe.curves) do
        local keys={}
        for _,key in ipairs(curve.keys) do
            keys[#keys+1]="["..number(key[1])..","..number(key[2]).."]"
        end
        local t=curve.target
        local name=t.name and ',"name":'..quoted(t.name) or ""
        curves[#curves+1]='  {"metric":'..quoted(curve.metric)..',"interpolation":'..quoted(curve.interpolation)..
            ',"target":{"kind":'..quoted(t.kind)..',"axis":'..quoted(t.axis)..name..'},"keys":['..table.concat(keys,",")..']}'
    end
    local result='{"version":1,"nocontent_api":1,"doriax":"0.8.5","id":'..quoted(recipe.id)..
        ',"mode":'..quoted(recipe.mode)..',"event":'..quoted(recipe.event)..
        ',"duration":'..number(recipe.duration)
    for _,field in ipairs({"material","other_material","style","space"}) do
        if recipe[field] then result=result..','..quoted(field)..':'..quoted(recipe[field]) end
    end
    return result..',"curves":[\n'..table.concat(curves,",\n")..'\n]}\n'
end

function M.player(api, recipe, sink, options)
    if type(recipe)=="table" and (recipe.version==2 or recipe.version==3) and M.spacePlayer then
        return M.spacePlayer(api,recipe,sink,options)
    end
    local valid,reason=M.validate(recipe)
    if not valid then return nil,reason end
    options=options or {}
    local capacity=qualities[options.quality or "Medium"]
    if not capacity then return nil,"invalid_quality" end
    local required={}
    for _,curve in ipairs(recipe.curves) do required[curve.metric]=metrics[curve.metric] end
    local last,active=0,{}
    local player={}
    function player:reset()
        for id in pairs(active) do sink(id,{}) end
        active={}
        last=0
        local snapshot=api.physics.get_snapshot()
        for _,event in ipairs(snapshot and snapshot.events or {}) do last=math.max(last,event.sequence) end
    end
    function player:update(dt)
        if not finite(dt) then return end
        dt=clamp(dt,0,.1)
        if recipe.mode == "state" then
            if options.inputs and options.entity then
                local values=options.inputs(options.entity) or {}
                sink(options.entity,M.evaluate(recipe,values))
            end
            return
        end
        for _,event in ipairs(api.physics.results(last) or {}) do
            if event.event_version==1 and event.sequence>last then
                last=event.sequence
                if event.kind==recipe.event and (not recipe.material or recipe.material==event.material) and
                   (not recipe.other_material or recipe.other_material==event.other_material) and
                   (not recipe.style or recipe.style==options.style) and
                   (not options.entity or options.entity==event.entity or options.entity==event.other) then
                    local id=options.entity or event.entity
                    local count=0
                    for _ in pairs(active) do count=count+1 end
                    if id and id>0 and (active[id] or count<capacity) then
                        local up=recipe.space=="local" and options.up and options.up(id)
                        active[id]={time=recipe.duration, outputs=M.evaluate(recipe,M.inputs(event,up,required))}
                        if options.present then options.present(event) end
                    end
                end
            end
        end
        for id,reaction in pairs(active) do
            local weight=reaction.time/recipe.duration
            local outputs={}
            for i,item in ipairs(reaction.outputs) do outputs[i]={target=item.target,value=item.value*weight} end
            sink(id,outputs)
            reaction.time=reaction.time-dt
            if reaction.time<=0 then active[id]=nil;sink(id,{}) end
        end
    end
    player:reset()
    return player
end

return M
