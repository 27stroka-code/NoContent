local path = "C:/NoContent/examples/physic-anim-editor"
package.path = path.."/?.lua;"..package.path
local Anim = require("PhysicAnim")
local Editor = require("PhysicAnimEditor")
local out = os.getenv("TEMP").."/physic-anim-editor-test.json"
UserSettings.setStringForKey("PhysicAnim:contract_test","")
local editor = assert(Editor.open{profile="contract_test",exportPath=out})
assert(editor.renderGraph:getNumLines()>50)
local function approx(value,target) assert(math.abs(value-target)<.00001,tostring(value)) end
editor.inputs.impulse=100
editor.inputs.angle=90
editor:refresh()
approx(editor.object.position.y,.38)
local applied=editor.object.rotation
assert(math.abs(applied.z)>.1)
local point=editor.points[3]
editor:mouse(point[1],point[2],true);editor:mouse(point[1],point[2]-19,true);editor:mouse(point[1],point[2]-19,false)
assert(#editor.undo==1)
editor:history(true);approx(editor.recipe.curves[1].keys[3][2],.38)
editor:history(false)
assert(editor:save())
local file=assert(io.open(out,"rb"))
local encoded=file:read("*a");file:close()
local parsed=assert(Anim.decode(encoded))
assert(encoded==assert(Anim.encode(parsed)))
assert(parsed.nocontent_api==1 and parsed.doriax=="0.8.5")
assert(not Anim.decode(encoded:gsub('"version":1','"version":2')))
assert(not Anim.decode(encoded:gsub('100','1e9999')))
assert(not Anim.decode(encoded.." os.execute('invalid')"))
local many={version=1,id="many",mode="event",event="impact",duration=.45,curves={}}
for i=1,70 do
    many.curves[i]={metric="impulse",interpolation="linear",
        target={kind="translation",axis="y"},keys={{0,0},{100,.025}}}
end
local decodedMany=assert(Anim.decode(assert(Anim.encode(many))))
assert(#decodedMany.curves==70)
approx(Anim.evaluate(decodedMany,{impulse=100})[1].value,1.75)
local values=Anim.inputs{temperature_k=410,average_force=150}
assert(values.temperature==410 and values.force==150)
local heating={version=1,id="heat",mode="state",event="heat",duration=.45,curves={
    {metric="temperature",interpolation="linear",target={kind="translation",axis="y"},keys={{300,0},{500,1}}},
}}
local temperature,offset=300,0
local heatPlayer=assert(Anim.player({physics={get_snapshot=function()return{}end}},heating,
    function(_,outputs) offset=outputs[1].value end,
    {entity=1,inputs=function()return Anim.inputs{temperature_k=temperature}end}))
heatPlayer:update(.01);approx(offset,0)
temperature=400
heatPlayer:update(.01);approx(offset,.5)
approx(Anim.inputs({normal={0,1,0}},{1,0,0}).angle,90)

local history={{event_version=1,sequence=1,entity=5,kind="impact",
    normal={x=1,y=0,z=0},values={normal_impulse=100}}}
local sent={}
local api={physics={
    get_snapshot=function()return {events=history} end,
    results=function(after)
        local events={}
        for _,event in ipairs(history) do if event.sequence>after then events[#events+1]=event end end
        return events
    end
}}
local player=assert(Anim.player(api,parsed,function(id,pose)sent[#sent+1]={id=id,pose=pose} end))
player:update(.1);assert(#sent==0,"restored events replayed")
history[2]={event_version=1,sequence=2,entity=5,kind="impact",material="core:steel",
    normal={x=1,y=0,z=0},values={normal_impulse=100}}
player:update(.1)
assert(#sent==1 and #sent[1].pose==2)
for _=1,10 do player:update(.1) end
assert(#sent[#sent].pose==0,"pose did not return to neutral")
assert(Anim.registerMetric("unloaded_test",{field="pressure_pa",unit="Pa",minimum=0,maximum=100}))
parsed.curves[1].metric="unloaded_test"
assert(#Anim.evaluate(parsed,Anim.inputs(history[2]))==1,"missing custom metric was invented")
Engine.removeScene(editor.layer)
print("PhysicAnimEditor: live 3D, graph drag, undo/redo, export, two inputs, event dedup and missing metric PASS")
