#include "client/ClientBridge.h"
#include "session/SessionStore.h"
#include "session/MaterialsJson.h"
#include <iostream>
#include <cmath>
#include <stdexcept>
#include <chrono>
namespace {
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Script:nc::ModFileSystem {
    std::string text,name="materials-tests";explicit Script(std::string s):text(std::move(s)){}
    bool exists(const std::string&)const override{return false;}
    std::vector<std::uint8_t>readBytes(const std::string&)const override{return {text.begin(),text.end()};}
    std::vector<std::string>files()const override{return{};}
    const std::string&source()const override{return name;}
};
struct Physics:nc::PhysicsBackend {
    std::map<nc::EntityId,nc::PhysicsState> state;std::map<nc::EntityId,nc::PhysicsProperties> config;int writes=0;
    void create(nc::EntityId id,const nc::PhysicsProperties&p,const nc::PhysicsState&s)override{state[id]=s;config[id]=p;}
    void remove(nc::EntityId id)override{state.erase(id);config.erase(id);}
    nc::PhysicsState read(nc::EntityId id)const override{return state.at(id);}
    void teleport(nc::EntityId id,nc::Position p)override{state[id].position=p;}
    void impulse(nc::EntityId,nc::Position)override{}
    void velocity(nc::EntityId id,nc::Position v)override{state[id].velocity=v;}
    void wake(nc::EntityId)override{}
    bool supportsMaterialProperties()const override{return true;}
    bool setMaterialProperties(nc::EntityId id,const nc::PhysicsProperties&p)override{config[id]=p;++writes;return true;}
};
}
int main(){try{
    nc::PrefabRegistry prefabs;nc::PhysicsProperties p;p.motion=nc::BodyMotion::dynamic;
    check(prefabs.add({"fixture.box","Box",p}).empty(),"prefab");nc::World world(prefabs);Physics physics;world.attachPhysics(physics);nc::ClientBridge client(world);
    auto load=[&](const char*id,const char*s,bool authorized=true){Script script(s);std::vector<std::string>caps;if(authorized)caps.push_back("materials");auto error=client.loadMod(id,script,"client/main.lua",{},caps);check(error.empty(),error.c_str());};
    const auto builtins=world.materials().list().size();
    load("maker",R"(
      assert(nc.materials.experimental_version==0)
      for _,name in ipairs({'concrete','wood','steel','glass','rubber','emissive_panel','mirror',
          'polished_metal','glossy_paint','rough_concrete','matte_wood','ultra_black'}) do
        assert(nc.materials.exists('core:'..name))
      end
      assert(math.abs(nc.materials.get('core:concrete').visual.roughness-.12)<1e-6)
      assert(math.abs(nc.materials.get('core:wood').visual.roughness-.10)<1e-6)
      assert(nc.materials.get('core:mirror').visual.roughness==0)
      assert(nc.materials.get('core:rough_concrete').visual.base_color[1]>.5)
      assert(nc.materials.register({id='maker:rubber',metadata={purpose='test'},physics={density=1100,friction=.95,restitution=.85,hardness=.3,breakable=true,fracture_resistance=.4},visual={base_color={.08,.08,.09},roughness=.9}}))
      local d=assert(nc.materials.get('maker:rubber'));assert(d.owner=='maker' and d.physics.density==1100)
      d.physics.density=1;assert(nc.materials.get('maker:rubber').physics.density==1100)
      local id=assert(nc.spawn('fixture.box'));assert(nc.entity.set_material(id,'maker:rubber'))
      local a=assert(nc.entity.get_material(id));assert(a.id=='maker:rubber' and not a.fallback and math.abs(a.mass-137.5)<.00001)
      return {on_action=function(action)
        if action=='visual' then local m=nc.materials.get('maker:rubber');m.visual.roughness=.2;assert(nc.materials.update(m))
        elseif action=='roughness_range' then
          for _,roughness in ipairs({0, .25, .5, .75, 1}) do
            assert(nc.entity.set_material_overrides(id,{visual={roughness=roughness}}))
            local visual=nc.entity.get_material(id).visual
            assert(visual.roughness==roughness and math.abs(visual.base_color[1]-.08)<1e-6 and visual.metallic==0)
          end
          assert(nc.entity.set_material_overrides(id,{}))
        elseif action=='density' then local m=nc.materials.get('maker:rubber');m.physics.density=1000;assert(nc.materials.update(m))
        elseif action=='overrides' then assert(nc.entity.set_material_overrides(id,{physics={mass=7,friction=.2},visual={base_color={1,0,0},roughness=.4}}));assert(nc.entity.set_material_overrides(id,{visual={roughness=.45}}))
        elseif action=='clear' then assert(nc.entity.clear_material(id)) end
      end}
    )");
    check(world.materials().list().size()==builtins+1,"registry registration");const auto id=world.entities().begin()->first;
    auto e=*world.get(id);check(e.physics.mass==137.5&&e.physics.friction==.95&&e.physics.restitution==.85,"material physics not applied");
    const auto snapshot=world.materials().get("maker:rubber");const int writes=physics.writes;
    physics.state[id].velocity={5,2,1};check(client.callAction("visual").empty(),"visual action");check(physics.writes==writes&&world.get(id)->physics.mass==137.5,"visual update touched physics");
    check(snapshot->visual.roughness==.9f&&world.materials().get("maker:rubber")->visual.roughness==.2f,"snapshot is stale pointer");
    check(client.callAction("roughness_range").empty()&&physics.writes==writes,"roughness edits touched physics");
    check(client.callAction("density").empty(),"density action");check(physics.writes==writes+1&&world.get(id)->physics.mass==125&&physics.state[id].velocity.x==5,"physical update lost motion");
    check(client.callAction("overrides").empty(),"override action");e=*world.get(id);check(e.physics.mass==7&&e.physics.friction==.2&&e.resolvedMaterial->visual.color[0]==1,"instance overrides missing");
    const auto second=world.spawn({"fixture.box",{},"consumer"}).id;check(!world.setMaterial(second,{"maker:rubber"},"consumer"),"shared material assign");check(world.get(second)->physics.mass==125&&world.get(second)->resolvedMaterial->visual.color[0]==.08f,"overrides leaked to other instance");
    load("invalid",R"(
      assert(not nc.materials.register({id='core:steel'}))
      assert(not nc.materials.register({id='maker:rubber'}))
      assert(not nc.materials.register({id='invalid:wrong',physics={density=0/0}}))
      assert(not nc.materials.register({id='invalid:wrong',physics={density='20'}}))
      assert(not nc.materials.register({id='invalid:wrong',physics={friction=2}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={roughness=-.1}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={roughness=1.01}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={base_color={1,2,3}}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={opacity=false}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={base_color_texture='textures/../escape'}}))
      assert(not nc.materials.register({id='invalid:wrong',visual={normal_map='textures/missing.png'}}))
      assert(not nc.materials.register({id='invalid:wrong',experimental_version=1}))
      assert(not nc.materials.register({id='invalid:wrong',unexpected=true}))
      assert(not nc.materials.remove('maker:rubber'))
      assert(not nc.materials.get('missing:none') and not nc.materials.exists('missing:none'))
      assert(not nc.entity.set_material(1,'core:steel'))
      assert(not nc.entity.get_material(1))
      assert(not nc.entity.set_material({},'core:steel'))
      local id=assert(nc.spawn('fixture.box'));assert(nc.entity.set_material(id,'missing:none'))
      local d=nc.entity.get_material(id);assert(d.fallback and d.resolved_id=='core:concrete' and d.id=='missing:none')
      assert(not nc.entity.set_material_overrides(id,{visual={roughness=0/0}}))
      assert(nc.entity.clear_material(id))
      return {}
    )");
    load("regular",R"(
      assert(nc.materials.register({id='regular:x'}))
      assert(nc.materials.exists('regular:x'))
      assert(not nc.materials.register({id='core:steel'}))
      assert(not nc.materials.update({id='maker:rubber'}))
      assert(nc.materials.exists('core:steel'))
    )",false);
    // Save only IDs and sparse overrides; definitions are recreated by their mod.
    const auto json=nc::materialInstanceJson(e.material);const auto round=nc::materialInstanceRead(json);check(round.id==e.material.id&&*round.overrides.mass==7&&(*round.overrides.color)[0]==1,"instance serialization");
    const auto root=std::filesystem::temp_directory_path()/("nc_materials_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));nc::SessionStore store(root);nc::Session session;session.name="materials";session.entities={e};store.save(session);const auto saved=store.read(session.id);check(saved.entities[0].material.id==e.material.id&&*saved.entities[0].material.overrides.mass==7,"session material save");
    nc::World restored(prefabs);restored.restore(saved.entities);check(restored.get(id)->resolvedMaterial->id=="core:concrete"&&restored.get(id)->physics.mass==7,"missing mod restore fallback");
    check(client.callAction("clear").empty()&&!world.get(id)->resolvedMaterial&&world.get(id)->physics.mass==5,"clear did not restore prefab");
    client.disableMod("maker","test","test","unload check");check(!world.materials().exists("maker:rubber")&&world.get(second)->resolvedMaterial->id=="core:concrete","unload left dangling definition");
    check(snapshot->physics.density==1100,"snapshot invalid after unload");
    check(nc::materials::combineFriction(.25,1)==.5&&nc::materials::combineRestitution(.2,.8)==.8,"contact combine contract");
    nc::materials::Registry registry;for(int i=0;i<64;++i){nc::materials::Definition d;d.id="limit:m"+std::to_string(i);check(!registry.put(d,"limit"),"registry budget early");}nc::materials::Definition d;d.id="limit:overflow";check(registry.put(d,"limit")!=nullptr,"unbounded registry");
    world.detachPhysics();std::cout<<"Materials Lib: Lua, ownership, validation, sparse overrides, physical/visual independence, snapshots, fallback, unload, save/restore and budgets PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
