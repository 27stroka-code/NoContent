#include "lighting/LightRegistry.h"
#include "client/ClientBridge.h"
#include "mods/ModFileSystem.h"
#include "mods/ModRegistry.h"
#include <iostream>
#include <stdexcept>
#include <limits>
#include <chrono>
#include <algorithm>

using namespace nc::lighting;
namespace {
void check(bool x,const char*m){if(!x)throw std::runtime_error(m);}
class Script:public nc::ModFileSystem{
    std::string code_,name_="light-registry-test";
public:
    explicit Script(std::string s):code_(std::move(s)){}
    bool exists(const std::string&p)const override{return p=="client/main.lua";}
    std::vector<std::uint8_t>readBytes(const std::string&)const override{return{code_.begin(),code_.end()};}
    std::vector<std::string>files()const override{return{"client/main.lua"};}
    const std::string&source()const override{return name_;}
};
void registry(){
    LightRegistry r;LightDesc d;auto first=r.create("map","lamp",d);check(bool(first),"create");
    check(!r.create("map","lamp",d),"duplicate");check(!r.get("other",first.handle),"owner isolation");
    auto bad=d;bad.range=std::numeric_limits<float>::infinity();check(!r.update("map",first.handle,bad),"finite validation");check(r.get("map",first.handle)->desc.range==12,"atomic invalid update");
    check(!r.remove("other",first.handle),"foreign remove");check(!r.remove("map",{first.handle.id,first.handle.generation+1}),"stale generation");
    d.entity=17;d.position={1,2,3};check(r.update("map",first.handle,d),"attach");
    r.resolve([](const std::string&o,std::uint64_t id)->std::optional<nc::gi::Vec>{return o=="map"&&id==17?std::optional<nc::gi::Vec>{{4,5,6}}:std::nullopt;});
    check(r.get("map",first.handle)->worldPosition.x==5,"attachment transform");
    r.shift({2,0,0});check(r.get("map",first.handle)->desc.position.x==1,"shift changed local offset");
    r.resolve([](const std::string&,std::uint64_t)->std::optional<nc::gi::Vec>{return{};});check(!r.get("map",first.handle)->parentAvailable,"removed parent still active");
    check(r.remove("map",first.handle),"remove");auto again=r.create("map","lamp",{});check(again.handle.id!=first.handle.id&&!r.get("map",first.handle),"stale handle alias");
    r.cleanup("map");check(r.lights().empty(),"cleanup");
    for(unsigned i=0;i<256;++i)check(bool(r.create("map","lamp"+std::to_string(i),{})),"logical light admission tied to raster budget");
    check(!r.create("map","overflow",{}),"owner limit");check(bool(r.create("other","lamp",{})),"owner limit leaked");
    r.cleanup("map");check(r.lights().size()==1,"cleanup removed other owner");
}
void selection(){
    LightRegistry r;LightSelector select;LightDesc d;d.range=128;
    for(unsigned i=0;i<200;++i){d.position={float(int(i%20)-10),2,float(i/20)};check(bool(r.create("map","lamp"+std::to_string(i),d)),"200 source creation");}
    LightQuery q{{0,1,0},{0,0,-1},128};auto chosen=select.select(r,LightPass::direct,q,4,0);
    check(chosen.size()==4,"direct budget");
    auto start=std::chrono::steady_clock::now();
    for(unsigned frame=1;frame<400;++frame){q.center.x=frame%2?.01f:-.01f;auto next=select.select(r,LightPass::direct,q,4,frame/60.);check(next==chosen,"camera jitter swapped equal neighbours");}
    auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    auto gi=select.select(r,LightPass::transport,q,32,7);check(gi.size()==32,"GI tied to direct budget");
    auto shadows=select.select(r,LightPass::shadow,q,2,7,&chosen);check(shadows.size()==2,"shadow budget");for(auto id:shadows)check(std::find(chosen.begin(),chosen.end(),id)!=chosen.end(),"shadow without direct light");
    const auto removed=chosen.front();check(r.remove("map",r.lights().at(removed).handle),"selected remove");chosen=select.select(r,LightPass::direct,q,4,7.1);check(std::find(chosen.begin(),chosen.end(),removed)==chosen.end(),"hold retained removed light");
    d.position={0,1,0};d.priority=3;d.intensity=20000;auto urgent=r.create("event","flash",d);chosen=select.select(r,LightPass::direct,q,4,7.2);check(std::find(chosen.begin(),chosen.end(),urgent.handle.id)!=chosen.end(),"strong event starved");
    auto off=d;off.enabled=false;r.update("event",urgent.handle,off);chosen=select.select(r,LightPass::direct,q,4,7.21);check(std::find(chosen.begin(),chosen.end(),urgent.handle.id)==chosen.end(),"disabled light held");
    check(select.select(r,LightPass::direct,q,0,8).empty(),"zero budget");
    LightRegistry fair;LightSelector shares;d.position={0,0,0};d.intensity=10000;
    for(unsigned i=0;i<10;++i)check(bool(fair.create("dominant","lamp"+std::to_string(i),d)),"fair fixture");
    d.intensity=1;auto other=fair.create("other","lamp",d);auto balanced=shares.select(fair,LightPass::direct,q,4,0);
    check(std::find(balanced.begin(),balanced.end(),other.handle.id)!=balanced.end(),"owner monopolized every slot");
    check(shares.select(fair,LightPass::direct,q,1,.01).size()==1,"budget decrease");
    LightRegistry physical;LightSelector physicalSelect;d.candela=true;auto cd=physical.create("map","cd",d);check(bool(cd),"candela admission");
    check(physicalSelect.select(physical,LightPass::direct,q,4,0).empty(),"Candela source shown without HDR");q.photometric=true;
    check(physicalSelect.select(physical,LightPass::direct,q,4,.01).size()==1,"Candela source not admitted in HDR");
    std::cout<<"200 lights: 399 jitter selections "<<elapsed<<" ms, no swaps; direct=4 shadow=2 GI=32 PASS\n";
}
void lua(){
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge client(world);nc::GameplayHost host;LightRegistry registry;
    host.lightCreate=[&](const auto&o,const auto&name,const auto&d){return registry.create(o,name,d);};
    host.lightUpdate=[&](const auto&o,auto h,const auto&d){return registry.update(o,h,d);};
    host.lightRemove=[&](const auto&o,auto h){return registry.remove(o,h);};
    host.lightGet=[&](const std::string&o,LightHandle h)->std::optional<LightStatus>{auto l=registry.get(o,h);if(!l)return{};return LightStatus{*l,{}};};
    host.lightLimits=[&](const std::string&){return LightLimits{unsigned(registry.lights().size()),0,3,2,31};};
    host.cleanup=[&](const auto&o){registry.cleanup(o);};client.setGameplayHost(host);
    auto load=[&](const char*id,const char*code,bool capability=true){auto error=client.loadMod(id,Script(std::string(code)+"\nreturn {}"),"client/main.lua",{},capability?std::vector<std::string>{"world_lighting"}:std::vector<std::string>{});if(!error.empty())throw std::runtime_error(std::string(id)+": "+error);};
    load("map",R"(
        assert(nc.lighting.experimental_version==0)
        local p={experimental_version=0,units='legacy',x=0,y=2,z=0,intensity=100,range=12}
        local h=assert(nc.lighting.create('lamp',p));assert(h.id>0 and h.generation>0)
        local s=assert(nc.lighting.get(h));assert(s.properties.y==2 and not s.direct)
        p.intensity=300;assert(nc.lighting.update(h,p));assert(nc.lighting.get(h).properties.intensity==300)
        local ok,e=nc.lighting.create('lamp',p);assert(ok==nil and e=='duplicate_light')
        p.range=0/0;ok,e=nc.lighting.update(h,p);assert(ok==nil and e=='invalid_light')
        assert(nc.lighting.get(h).properties.range==12);p.range=12
        p.units='lm';assert(nc.lighting.update(h,p)==nil);p.units='legacy'
        p.units='legacy\0other';assert(nc.lighting.update(h,p)==nil);p.units='legacy'
        p.unknown=1;assert(nc.lighting.update(h,p)==nil);p.unknown=nil
        p.enabled='true';assert(nc.lighting.update(h,p)==nil);p.enabled=true
        p.entity=123;ok,e=nc.lighting.update(h,p);assert(ok==nil and e=='light_parent_not_owned');p.entity=0
        assert(nc.lighting.update(h,p))
        assert(nc.lighting.update(h,nc.lighting.get(h).properties))
        local physical=assert(nc.lighting.create('physical',{experimental_version=0,units='cd',r=.5,intensity=120,range=20}))
        local cd=nc.lighting.get(physical);assert(cd.properties.units=='cd' and cd.properties.r==.5)
        assert(nc.lighting.remove(physical))
        local c=nc.lighting.capabilities();assert(c.max_lights>=200 and c.direct_budget==3 and c.gi_budget==31 and not c.photometric)
    )");
    load("other",R"(local h={id=1,generation=1};assert(nc.lighting.get(h)==nil);assert(nc.lighting.remove(h)==nil))");
    load("denied",R"(local ok,e=nc.lighting.capabilities();assert(ok==nil and e=='capability_required'))",false);
    check(registry.lights().size()==1,"invalid Lua calls mutated registry");
    const auto examples=nc::ModRegistry::load(NC_LIGHT_EXAMPLES,true);
    auto example=std::find_if(examples.ordered.begin(),examples.ordered.end(),[](const auto&m){return m.id=="lighting_api_v0";});check(example!=examples.ordered.end(),"example manifest not registered");const auto&m=*example;
    check(client.loadMod(m.id,*m.files,m.clientEntry,m.dependencies,m.capabilities).empty(),"example Lua failed");
    check(registry.lights().size()==4,"example on_start did not create sources");
    client.shutdown();check(registry.lights().empty(),"Lua unload did not release lights");
    std::cout<<"Lua ownership, strict descriptors, lifecycle and capabilities PASS\n";
}
}
int main(){try{registry();selection();lua();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
