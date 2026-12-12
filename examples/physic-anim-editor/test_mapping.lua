local root=assert(debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])"))
local Anim=assert(loadfile(root.."PhysicAnim.lua"))()
assert(loadfile(root.."PhysicAnimSpace.lua"))(Anim)

local function close(a,b)
    assert(math.abs(a-b)<1e-8,("%g ~= %g"):format(a,b))
end
local function input(id,source)
    return {id=id,field=id,type="scalar",source=source,min=0,max=1}
end
local function curve(i,t,mix,keys)
    return {input=i,target=t,mix=mix,keys=keys,interpolation="linear"}
end
local target={kind="translation",axis="x"}
local r={version=3,nocontent_api=1,doriax="0.8.5",id="mapping",mode="event",event="impact",
    inputs={input("deformation","live"),input("temperature","live"),input("speed","event")},
    targets={target,{kind="morph_offset",name="Limited",axis="x",bounds={0,.42}}},
    states={},curves={
        curve(2,1,"multiply",{{0,1},{1,2}}),
        curve(1,1,"add",{{0,0},{.05,.25}}),
        curve(3,1,"multiply",{{0,1},{1,1.5}}),
        curve(1,2,"add",{{0,0},{.05,.33},{.10,.66}}),
    }}
local eval=assert(Anim.compileSpace(r))
close(eval({.05,0,0})[1],.25)
close(eval({.10,0,0})[1],.50)
local p=eval({.10,.5,1})
close(p[1],1.125)
close(p[2],.42)
local previous=r.curves[2]
previous.extrapolate=false
close(eval({.10,0,0})[1],.25)
previous.extrapolate=true
r.domain="clamp"
r.states={{at={.05,0,0},pose={.1,0},timing={0,0,.03,1}}}
local layered=assert(Anim.compileSpace(r))
close(layered({.05,0,0})[1],.35)
close(layered({.10,0,0})[1],.60)
r.states={}

local stream={}
local api={physics={results=function(after)
    if #stream==1 and after<1 then return stream end
    return {}
end}}
local live={deformation=.05,temperature=0}
local pose
local player=assert(Anim.player(api,r,function(_,outputs) pose=outputs end,{
    entity=1,inputs=function() return live end,
}))
stream[1]={sequence=1,tick=1,kind="impact",event_version=1,entity=2,other=1,values={speed=1}}
player:update(.01)
close(pose[1].value,.375)
live.deformation,live.temperature=.10,.5
for _=1,100 do player:update(.1) end
close(pose[1].value,1.125)
live=nil
player:update(.1)
assert(#pose==0,"missing live state must clear the visual offset")
player:reset()
assert(#pose==0)
print("MAPPING_PASS no pose samples, extrapolation, optional saturation, sum/product, live state without envelope")

for _, count in ipairs({2,8,16,32}) do
    local bench={version=3,nocontent_api=1,doriax="0.8.5",id="bench",mode="event",event="impact",
        inputs={},targets={target,{kind="translation",axis="y"}},curves={},states={}}
    local values={}
    for i=1,count do
        bench.inputs[i]=input("m"..i,"live")
        bench.curves[i]=curve(i,1+i%2,i<=2 and "add" or "multiply",
            i<=2 and {{0,0},{1,.1}} or {{0,.9},{1,1.1}})
        values[i]=.4+i*.01
    end
    local evaluate=assert(Anim.compileSpace(bench))
    for _=1,1000 do evaluate(values) end
    local times,runs={},15000
    for i=1,5 do
        collectgarbage("collect")
        local start=os.clock()
        for _=1,runs do evaluate(values) end
        times[i]=(os.clock()-start)*1e6/runs
    end
    table.sort(times)
    print(("MAPPING_BENCH %d metrics, 2 targets, median %.2f us/eval"):format(count,times[3]))
end
