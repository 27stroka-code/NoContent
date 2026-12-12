#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "lighting/ColorPipeline.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
using namespace nc::lighting;
int main(){try{
    auto check=[](bool b,const char*m){if(!b)throw std::runtime_error(m);};
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge client(world);nc::GameplayHost host;LightRegistry lights;ProfileStatus state{"lighting_hdr_v0",{}};
    host.lightCreate=[&](const auto&o,const auto&n,const auto&d){return lights.create(o,n,d);};host.lightRemove=[&](const auto&o,auto h){return lights.remove(o,h);};
    host.lightProfileGet=[&]{return state;};host.lightProfile=[&](const std::string&o,const Profile*p){if(o!=state.authority)return false;if(p)state.profile=OwnedProfile{o,*p};else state.profile.reset();return true;};host.cleanup=[&](const auto&o){lights.cleanup(o);};client.setGameplayHost(host);
    const auto examples=nc::ModRegistry::load(NC_LIGHT_EXAMPLES,true);auto i=std::find_if(examples.ordered.begin(),examples.ordered.end(),[](const auto&m){return m.id=="lighting_hdr_v0";});check(i!=examples.ordered.end(),"HDR example missing");
    const auto&m=*i;auto error=client.loadMod(m.id,*m.files,m.clientEntry,m.dependencies,m.capabilities);check(error.empty(),error.c_str());
    check(state.profile&&state.profile->properties.hdr&&state.profile->properties.exposure==.25f,"HDR example did not set profile");
    check(lights.lights().size()==1&&lights.lights().begin()->second.desc.candela&&lights.lights().begin()->second.desc.intensity==120,"HDR example lost physical source");
    LightSelector selector;LightQuery q;check(selector.select(lights,LightPass::direct,q,4,0).empty(),"Physical source leaked into legacy");q.photometric=true;check(selector.select(lights,LightPass::direct,q,4,.01).size()==1,"Physical HDR source not selected");
    client.shutdown();check(lights.lights().empty(),"HDR example leaked resources");
    for(float value:{0.f,.001f,.18f,1.f,16.f})check(std::abs(linearToSrgb(srgbToLinear(value))-value)<.0001f,"Color transfer roundtrip");
    check(displayChannel(4,1)>displayChannel(1,1),"HDR display clips highlights");
    std::cout<<"HDR profile, 120 cd example, legacy suspension, linear display and cleanup PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
