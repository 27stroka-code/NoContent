local editor,reason = require("PhysicAnimEditor").open{
    profile="main",
    exportPath="physic-anim.json",
}
assert(editor,reason)
return editor
