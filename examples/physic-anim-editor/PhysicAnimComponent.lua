local Editor = require("PhysicAnimEditor")
local Component = {
    properties={
        {name="modelPath",displayName="GLB in assets",type="String",default=""},
        {name="exportPath",displayName="Recipe JSON path",type="String",default="lua://physic-anim.json"},
        {name="profile",displayName="Recipe profile",type="String",default="main"},
    },
}

function Component:init()
    for _,name in ipairs({"onUpdate","onMouseDown","onMouseMove","onMouseUp"}) do
        RegisterEngineEvent(self,name)
    end
end

function Component:onMouseDown(...)
    if self.editor then self.editor:onMouseDown(...) end
end
function Component:onMouseMove(...)
    if self.editor then self.editor:onMouseMove(...) end
end
function Component:onMouseUp(...)
    if self.editor then self.editor:onMouseUp(...) end
end

function Component:onUpdate()
    if not Engine.isSceneRunning(self.scene) then
        if self.editor then
            Engine.removeScene(self.editor.layer)
            self.editor=nil
        end
        return
    end
    if self.editor then self.editor:onUpdate();return end
    if self.attempted then return end
    self.attempted=true
    local exportPath=self.exportPath and self.exportPath~="" and self.exportPath or "lua://physic-anim.json"
    local editor,reason=Editor.open{
        scene=self.scene,
        profile=self.profile~="" and self.profile or "main",
        modelPath=self.modelPath~="" and self.modelPath or nil,
        exportPath=FileData.getSystemPath(exportPath),
    }
    assert(editor,reason)
    self.editor=editor
end

return Component
