#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "session/SessionStore.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace {
void check(bool b,const char* text){if(!b)throw std::runtime_error(text);}
}
int main(){try{
    auto catalog=nc::ModRegistry::load(NC_TEST_MODS,true);
    auto mod=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[](const auto&m){return m.id=="skybox";});
    check(mod!=catalog.ordered.end(),"map is a regular discovered mod");
    check(bool(catalog.visuals.at("skybox.island").worldModel)&&bool(catalog.visuals.at("skybox.tree").worldModel),"self-contained GLBs pass existing resource validation");
    std::vector<std::string>warnings;auto presets=nc::SessionStore::presets(catalog,warnings);
    check(std::any_of(presets.begin(),presets.end(),[](const auto&p){return p.id=="skybox.floating_island"&&p.owner=="skybox";}),"map is selectable via ordinary world presets");
    const auto* island=catalog.prefabs.find("skybox.island");
    auto support=[&](double x,double z){for(const auto& b:island->physics.colliders)if(std::abs(x-b.offset.x)<=b.size.x*.5&&std::abs(z-b.offset.z)<=b.size.z*.5)return true;return false;};
    for(double x=-18.25;x<18.5;x+=.5)for(double z=-11.75;z<12;z+=.5)check(support(x,z)==(z<=-2||x<=-8.5),"collision follows the exact L outline without an invisible rectangular floor");
    nc::WorldEnvironment env;env.sky=true;check(nc::validEnvironment(env),"outdoor environment accepted");env.replaceRoom=false;check(!nc::validEnvironment(env),"outdoor sky requires owned replacement");env.replaceRoom=true;env.sunPreset=3;check(!nc::validEnvironment(env),"sun preset remains bounded");
    env.sunPreset=1;
    env.sunFillMinimum=1.1;
    check(!nc::validEnvironment(env),"sun fill minimum rejects out-of-range values");
    env.sunFillMinimum=.18;
    check(nc::validEnvironment(env),"sky accepts a map-specific sun fill minimum");
    env.sky=false;
    check(!nc::validEnvironment(env),"sun fill minimum requires an outdoor sky");
    for(int mode=0;mode<3;++mode){
        nc::World world(catalog.prefabs);nc::ClientBridge bridge(world);nc::PlayerContext player;player.feet={0,0,2.4};bool outdoor=false;int teleports=0;std::vector<nc::StaticRegion> terrain;
        if(mode==1){check(bool(world.spawn({"skybox.island",{0,0,0},"skybox"})),"restore island");check(bool(world.spawn({"skybox.tree",{-12,0,-7},"skybox"})),"restore tree");player.feet={-14,0,6};}
        nc::GameplayHost host;host.player=[&]{return player;};host.environment=[&](const std::string&,const nc::WorldEnvironment*e){
            // Restoring a saved outdoor world can block in the native scene transition.
            if(mode==1&&e)std::this_thread::sleep_for(std::chrono::milliseconds(80));
            outdoor=e&&e->sky;
            if(outdoor)check(e->sunFillMinimum==.18,"Skybox uses its own shadow fill");
            return !e||nc::validEnvironment(*e);
        };host.teleport=[&](const std::string&,nc::Position p){++teleports;player.feet=p;return true;};host.cleanup=[&](const std::string&){outdoor=false;};
        host.region=[&](const std::string&,const nc::StaticRegion&r){terrain.push_back(r);return nc::validRegion(r);};
        bridge.setGameplayHost(host);bridge.setSessionContext({"map_fixture",mode==2?"standard":"mod",mode==2?"":"skybox.floating_island",mode==1});
        check(bridge.loadMod(mod->id,*mod->files,mod->clientEntry,{},mod->capabilities).empty(),"real Lua map loads");if(mode==1)bridge.restoredEntities();
        for(int i=0;i<30;++i)bridge.update(.02);
        check(bridge.isEnabled("skybox"),"map remains inside Lua quotas");
        if(mode==2){check(!outdoor&&world.entities().empty(),"installation does not replace unrelated sessions");continue;}
        check(outdoor&&world.entities().size()==2,"map has one island and one tree, including on restore");
        std::size_t triangles=0;double highest=0;
        for(const auto&r:terrain){
            check(r.boxes.empty()&&r.triangles.empty()&&r.surface&&nc::validRegion(r),"ground is a bounded native heightfield");
            const auto& grid=*r.surface;
            check(grid.collision&&grid.step==.5&&grid.texture=="textures/grass.png"&&grid.repeat==8&&
                  grid.scatterTexture=="textures/blade.png"&&grid.scatterShadows&&!grid.castShadows&&
                  grid.scatterDensity==.54&&grid.groundCoverDensity==0&&grid.scatterBladeDepth==.018,
                  "meadow materials with sparse, solid island grass");
            triangles+=2*(grid.columns-1)*(grid.rows-1);
            for(double y:grid.heights)highest=std::max(highest,y);
        }
        check(terrain.size()==14&&triangles==4080&&highest>.5&&highest<1,"heightfields preserve the complete continuous island");
        check(teleports==(mode==0?1:0),"restored safe player position is preserved");
        player.feet={10,-30,7};bridge.update(.02);check(player.feet.x==-13&&player.feet.y==.04&&player.feet.z==7,"fall recovery returns to solid island ground");
        bridge.shutdown();check(!outdoor,"ordinary mod cleanup releases environment");
    }
    std::cout<<"PASS Skybox: preset, validated world models, L collision, session isolation, restore, fall recovery and cleanup\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
