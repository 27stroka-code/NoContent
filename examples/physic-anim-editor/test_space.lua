local root=assert(debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])"))
local Anim=assert(loadfile(root.."PhysicAnim.lua"))()
assert(loadfile(root.."PhysicAnimSpace.lua"))(Anim)

local function close(a,b)
    assert(math.abs(a-b)<1e-8,("%g ~= %g"):format(a,b))
end
local target={kind="morph_offset",name="Face",axis="x"}
local timing={0,.1,.2,1}
local recipe={version=2,nocontent_api=1,doriax="0.8.5",id="space_test",mode="event",event="impact",
    publisher="space_provider",
    inputs={
        {id="speed",field="speed",type="scalar",source="event",min=0,max=10},
        {id="direction",field="velocity",type="vector",source="event",min=-1,max=1},
        {id="feature",field="feature",type="category",source="event",categories={"face","corner"}},
        {id="damage",field="damage",type="scalar",source="damage",provider="space_provider",min=0,max=1},
    },
    targets={target},
    states={
        {at={0,{1,0,0},"face",0},pose={.1},timing=timing},
        {at={10,{0,0,1},"face",1},pose={.5},timing=timing},
        {at={5,{.5,0,.5},"corner",.5},pose={.9},timing=timing},
    },
    curves={
        {input=1,target=1,gate=3,threshold="face",keys={{0,1},{10,2}},mix="multiply",interpolation="linear"},
        {input=1,target=1,gate=4,threshold=.5,keys={{0,0},{10,.2}},mix="add",interpolation="linear"},
        {input=2,component=3,target=1,gate=3,threshold="face",keys={{0,0},{1,.1}},mix="add",interpolation="linear"},
    },
}
local evaluate=assert(Anim.compileSpace(recipe))
close(evaluate({0,{1,0,0},1,0})[1],.1)
close(evaluate({5,{.5,0,.5},1,.5})[1],.60)
close(evaluate({5,{.5,0,.5},2,.5})[1],1)
local missing,why=evaluate({0,{1,0,0},1})
assert(not missing and why=="missing_metric:damage")
assert(not Anim.decode("42"))

local stream,output={},nil
local api={physics={results=function(after,provider)
    assert(provider=="space_provider")
    local tail={}
    for _,e in ipairs(stream) do if e.sequence>after then tail[#tail+1]=e end end
    return tail
end}}
local player=assert(Anim.player(api,recipe,function(_,value) output=value end))
for i=1,2 do
    stream[#stream+1]={sequence=2*i-1,tick=i,entity=13,other=21,event_version=1,kind="impact",
        values={speed=0,velocity_x=1,velocity_y=0,velocity_z=0,feature=1}}
    stream[#stream+1]={sequence=2*i,tick=i,entity=21,other=13,event_version=1,kind="damage",values={damage=0}}
end
player:update(.1)
close(output[1].value,.2)
for _=1,3 do player:update(.1) end
assert(#output==0)
player:reset()
player:update(.1)
assert(#output==0)

local state={version=2,nocontent_api=1,doriax="0.8.5",id="temperature",mode="state",event="thermal",
    inputs={{id="temperature",field="temperature_k",type="scalar",source="event",min=200,max=400}},
    targets={target},curves={},states={{at={300},pose={.4},timing=timing}}}
local signal={temperature_k=300}
player=assert(Anim.player({},state,function(_,value) output=value end,{entity=1,inputs=function() return signal end}))
player:update(.1)
close(output[1].value,.4)
signal=nil
player:update(.1)
assert(#output==0)

local boundary={
    version=2,nocontent_api=1,doriax="0.8.5",id="boundary",mode="event",event="impact",
    inputs={
        {id="speed",field="speed",type="scalar",source="event",min=0,max=100},
        {id="direction",field="direction",type="vector",source="event",min=-10,max=10},
        {id="kind",field="kind",type="category",source="event",categories={"face","edge","corner"}},
    },
    targets={target},
    curves={},
    states={
        {at={10,{1,0,0},"face"},pose={.2},timing={0,.1,.2,1}},
        {at={20,{1,0,0},"face"},pose={.8},timing={.15,.2,.4,2}},
        {at={2,{-3,0,1},"edge"},pose={.4},timing=timing},
    },
}
local legacy=assert(Anim.compileSpace(boundary))
local old=legacy({100,{1,0,0},"face"})[1]
assert(old>.50 and old<.57)
boundary.domain="clamp"
local bounded=assert(Anim.compileSpace(boundary))
local limit,endTiming=bounded({100,{3,0,-1},"face"})
close(limit[1],.8)
close(endTiming[1],.15)
close(endTiming[3],.4)
close(bounded({20,{1,0,0},"face"})[1],limit[1])
close(bounded({-100,{1,0,0},"face"})[1],.2)
close(bounded({15,{1,0,0},"face"})[1],.5)
close(bounded({100,{1,0,0},"edge"})[1],.4)
local bad,reason=bounded({12,{1,0,0},"corner"})
assert(not bad and reason=="unmatched_category")
boundary.curves={{input=1,target=1,keys={{20,0},{80,.1}},mix="add",interpolation="linear"}}
bounded=assert(Anim.compileSpace(boundary))
close(bounded({80,{1,0,0},"face"})[1],.9)
boundary.domain="invalid"
assert(not Anim.compileSpace(boundary))
print(("SPACE_DOMAIN_PASS high speed %.4f legacy, %.4f clamped; low bound, vector, category and curve checked"):format(old,limit[1]))
print("SPACE_PASS typed inputs, sparse interpolation, gated curves, paired provider events, overlap, clear, thermal state")
for _, count in ipairs({2,8,16,32}) do
    local bench={version=2,nocontent_api=1,doriax="0.8.5",id="bench",mode="event",event="impact",domain="clamp",
        inputs={},targets={target,{kind="bone",name="Panel",axis="z"}},curves={},states={}}
    local values={}
    for i=1,count do
        bench.inputs[i]={id="m"..i,field="f"..i,type="scalar",source="event",min=-2,max=2}
        values[i]=math.sin(i)
    end
    for j=1,8 do
        local at={}
        for i=1,count do at[i]=math.sin(i+j) end
        bench.states[j]={at=at,pose={j/8,j*3},timing=timing}
    end
    local eval=assert(Anim.compileSpace(bench))
    for i=1,2000 do eval(values) end
    local measures={}
    local runs=20000
    for trial=1,5 do
        collectgarbage("collect")
        local start=os.clock()
        for i=1,runs do eval(values) end
        measures[trial]=(os.clock()-start)*1e6/runs
    end
    table.sort(measures)
    print(("SPACE_BENCH %d metrics, 8 poses, 2 targets, median %.2f us/eval"):format(count,measures[3]))
end
