import json
from zipfile import ZIP_DEFLATED, ZipFile

from .format import ROOT


def compact(value):
    return json.dumps(value, separators=(",", ":"), allow_nan=False, ensure_ascii=False)


def pack_demo(path, mod_id, glb, recipe, metrics):
    if recipe["version"]>=2:
        return pack_space(path,mod_id,glb,recipe)
    source = ROOT / "runtime"
    fallback = json.loads((source / "clay.json").read_text(encoding="utf-8").replace("physicanim_demo", mod_id))
    manifest = json.loads((source / "manifest.json").read_text(encoding="utf-8").replace("physicanim_demo", mod_id))
    manifest.update(name="PhysicAnim Blender Demo", description="Imported GLB with a PhysicAnim reaction on the left target.")
    prefabs = json.loads((source / "prefabs.json").read_text(encoding="utf-8").replace("physicanim_demo", mod_id))
    prefabs[f"{mod_id}.card"]["world_model"] = "models/reaction.glb"
    registration = []
    standard = {"impulse", "angle", "speed", "energy", "force", "temperature"}
    for metric_id in sorted({item["metric"] for item in recipe["curves"]} - standard):
        metric = metrics[metric_id]
        registration.append(
            'assert(Anim.registerMetric(%s,{field=%s,unit=%s,minimum=%s,maximum=%s}))'
            % (compact(metric_id), compact(metric["field"]), compact(metric["unit"]),
               compact(metric["min"]), compact(metric["max"]))
        )
    runtime = (source / "PhysicAnim.lua").read_text(encoding="utf-8")
    client = (source / "client.lua").read_text(encoding="utf-8").replace("physicanim_demo", mod_id)
    lua = "\n".join(["local Anim=(function()", runtime, "end)()", *registration,
                     f"local defaults={{{compact(compact(recipe))},{compact(compact(fallback))}}}",
                     "if not nc.physics_visual.model_pose then nc.diagnostics.log('WARN',"
                     "'This model needs the NoContent PhysicAnim rendering update.') end", client])
    with ZipFile(path, "w", ZIP_DEFLATED) as archive:
        archive.writestr(f"{mod_id}/manifest.json", compact(manifest))
        archive.writestr(f"{mod_id}/server/prefabs.json", compact(prefabs))
        archive.writestr(f"{mod_id}/client/main.lua", lua)
        archive.write(glb, f"{mod_id}/models/reaction.glb")
        archive.writestr(f"{mod_id}/recipes/reaction.json", compact(recipe))


def lua_data(data):
    """Produce literals from the shipped fixture data, without executing author input."""
    if isinstance(data, dict):
        return "{"+",".join(f"[{compact(key)}]={lua_data(value)}" for key,value in data.items())+"}"
    if isinstance(data, list):
        return "{"+",".join(map(lua_data,data))+"}"
    return compact(data)


def pack_space(path,mod_id,glb,recipe):
    source=ROOT/"runtime"
    fixture=json.loads((source/"space_fixture.json").read_text(encoding="utf-8"))
    if recipe["version"]==2:
        fixture.pop("thermal",None)
    manifest=json.loads((source/"manifest.json").read_text(encoding="utf-8").replace("physicanim_demo",mod_id))
    prefix=f"{mod_id}."
    prefabs={}
    for name,obj,motion in [("target",fixture["target"],"static")]+[
            (f"shot{i}",shot,"dynamic") for i,shot in enumerate(fixture["shots"],1)]:
        prefabs[prefix+name]=dict(label=name,parts=[dict(shape="box",size=obj["size"],color=[.53,.54,.56])],
                                   physics=dict(type=motion,friction=.6,restitution=0))
    visual=dict(label="Reaction mesh",parts=[dict(shape="box",size=[.8,.8,.2],color=[1,1,1])],
                physics=dict(enabled=False),world_model="models/reaction.glb")
    if recipe.get("clip"):
        visual["world_animation"]=recipe["clip"]
    prefabs[prefix+"visual"]=visual
    manifest.update(name="PhysicAnim Metric Mapping" if recipe["version"]==3 else "PhysicAnim Pose Space",
                    version="0.4.0",content=list(prefabs),
                    description="Parameterized visual motion on a controlled impact bench.",
                    dependencies=sorted({i["provider"] for i in recipe["inputs"] if "provider" in i}))
    base=(source/"PhysicAnim.lua").read_text(encoding="utf-8")
    motion=(source/"PhysicAnimSpace.lua").read_text(encoding="utf-8")
    client=(source/"space_lab.lua").read_text(encoding="utf-8")
    lua="\n".join(("local Anim=(function()",base,"end)()",";(function(...)",motion,"end)(Anim)",
                   "local prefix="+compact(prefix),"local fixture="+lua_data(fixture),
                   "local recipeEvent="+compact(recipe["event"]),"local encodedRecipe="+compact(compact(recipe)),client))
    with ZipFile(path,"w",ZIP_DEFLATED) as archive:
        archive.writestr(prefix[:-1]+"/manifest.json",compact(manifest))
        archive.writestr(prefix[:-1]+"/server/prefabs.json",compact(prefabs))
        archive.writestr(prefix[:-1]+"/client/main.lua",lua)
        archive.write(glb,prefix[:-1]+"/models/reaction.glb")
        archive.writestr(prefix[:-1]+"/recipes/reaction.json",compact(recipe))
