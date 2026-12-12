-- Call require("interface_editor_demo") in a standalone Doriax Lua project to open the demo.
local editor=require("UIEditor")
local scene=Scene()
local camera=Camera(scene)
camera.type=CameraType.CAMERA_UI
scene:setCamera(camera)
scene:setBackgroundColor(.07,.09,.11,1)
local title=Text(scene)
title.name="TitleText"
title.text="NoContent"
title.fontSize=32
title:setPosition(345,75,0)
local play=Button(scene)
play.name="PlayButton"
play.label="Play"
play:setPosition(345,135,0)
play:setSize(204,44)
play:setColorNormal(.23,.30,.34,1)
play:setColorHovered(.28,.38,.43,1)
play:setColorPressed(.32,.43,.49,1)
local state={scene=scene,camera=camera,title=title,play=play,presses=0}
function state:playPressed()
    self.presses=self.presses+1
    self.title.text="Play pressed"
end
RegisterEvent(state,play:getUIComponent().onClick,"playPressed")
Engine.setCanvasSize(800,480)
Engine.setScene(scene)
state.editor=editor.attach(scene,{{"PlayButton","button"},{"TitleText","text"}},"demo_v1")
return state

