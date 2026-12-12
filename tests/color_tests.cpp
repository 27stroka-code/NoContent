#include "color/Color.h"
#include "client/ClientBridge.h"
#include "mods/ModFileSystem.h"
#include "mods/ModRegistry.h"
#include "lighting/LightRegistry.h"
#include "session/LightingJson.h"
#include "server/World.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace nc::color;
namespace {
void check(bool v,const char*m){if(!v)throw std::runtime_error(m);}
void near(double a,double b,double e=1e-6){check(std::abs(a-b)<=e,"colour numerical tolerance");}
template<class F>void invalid(F f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected,"invalid colour accepted");}
class Script:public nc::ModFileSystem {
 std::string text_,name_="color-test";
public:explicit Script(std::string s):text_(std::move(s)){}
 bool exists(const std::string&)const override{return true;}
 std::vector<std::uint8_t>readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
 std::vector<std::string>files()const override{return {"client/main.lua"};}
 const std::string&source()const override{return name_;}
};
struct CountingBackend:nc::PhysicsBackend {
 int physicalUpdates=0;
 void create(nc::EntityId,const nc::PhysicsProperties&,const nc::PhysicsState&)override{}
 void remove(nc::EntityId)override{}
 nc::PhysicsState read(nc::EntityId)const override{return {};}
 void teleport(nc::EntityId,nc::Position)override{} void impulse(nc::EntityId,nc::Position)override{}
 void velocity(nc::EntityId,nc::Position)override{} void wake(nc::EntityId)override{}
 bool supportsMaterialProperties()const override{return true;}
 bool setMaterialProperties(nc::EntityId,const nc::PhysicsProperties&)override{++physicalUpdates;return true;}
};
void mathematics(){
 auto c=hex("#f408");near(c.x,1);near(c.y,68/255.);near(c.alpha,136/255.);
 near(decodeSRGB(.04045),.00313080495356037);near(decodeSRGB(.5),.21404114048223255);
 near(encodeSRGB(.18),.46135612950044164);
 auto red=convert(hex("#ff0000"),Space::oklab);
 near(red.x,.6279553606);near(red.y,.2248630611);near(red.z,.1258462985);
 auto cylindrical=convert(red,Space::oklch);near(cylindrical.y,.2576833077);near(cylindrical.z,29.2338852,1e-5);
 auto hsl=convert({Space::hsl,210,.5,.4},Space::srgb);near(hsl.x,.2);near(hsl.y,.4);near(hsl.z,.6);
 auto hsv=convert({Space::srgb,.2,.4,.6},Space::hsv);near(hsv.x,210);near(hsv.y,2./3.);near(hsv.z,.6);
 near(convert(mix(hex("#000"),hex("#fff"),.5),Space::srgb).x,.7353569830524495);
 for(auto s:{Space::srgb,Space::linear,Space::hsv,Space::hsl,Space::oklab,Space::oklch})
  for(int r=0;r<=4;++r)for(int g=0;g<=4;++g)for(int b=0;b<=4;++b){Color source{Space::srgb,r/4.,g/4.,b/4.,.37};auto out=convert(convert(source,s),Space::srgb);near(out.x,source.x,2e-6);near(out.y,source.y,2e-6);near(out.z,source.z,2e-6);near(out.alpha,.37);}
 for(double v:{-2.,-.01,0.,.001,1.,4.,1000.})near(encodeSRGB(decodeSRGB(v)),v,1e-8);
 auto hdr=convert(convert({Space::linear,8,2,.1,.4},Space::oklab),Space::linear);near(hdr.x,8,2e-6);check(hdr.x>1,"HDR clipped");
 Color a{Space::hsv,350,1,1,0},b{Space::hsv,10,1,1,1};near(mix(a,b,.5,Space::hsv).x,0);near(mix(a,b,.5,Space::hsv,HuePath::decreasing).x,180);
 near(mix(a,b,.5,Space::hsv).alpha,.5);
 auto achro=mix({Space::hsv,0,0,.5},b,.5,Space::hsv);near(achro.x,10);
 near(mix({Space::hsv,0,0,.5},b,.5,Space::hsv,HuePath::longest).x,10);
 auto p=premultiply({Space::linear,4,2,1,.25});near(p.x,1);near(unpremultiply(p).x,4);
 near(unpremultiply(premultiply({Space::linear,4,2,1,0})).x,0);
 auto alpha=mix(hex("#f000"),hex("#00ff"),.5,Space::linear,HuePath::shortest,true);near(alpha.x,0);near(alpha.z,1);near(alpha.alpha,.5);
 auto warm=temperature({1800}),white=temperature({6500}),cool=temperature({15000});check(warm.x>warm.y&&warm.y>warm.z,"warm Kelvin order");check(white.y>.8&&white.z>.8,"daylight vicinity");check(cool.z>cool.x,"cool Kelvin order");
 Gradient gradient({{1,hex("#fff")},{0,hex("#000")}},Space::linear);near(gradient.sample(.5).x,.5);near(gradient.sample(-1).x,0);near(gradient.sample(2).x,1);
 Gradient hard({{0,hex("#000")},{.5,hex("#f00")},{.5,hex("#0f0")},{1,hex("#fff")}},Space::linear);near(hard.sample(.5).y,1);
 Animation animation(gradient,2,true,true);near(animation.sample(1).x,.5);near(animation.sample(3).x,.5);near(animation.sample(4).x,0);
 invalid([]{hex("#ffQQ00");});invalid([]{hex("fff");});invalid([]{temperature({999});});invalid([]{convert({Space::linear,4,0,0},Space::hsv);});
 invalid([]{decodeSRGB(1e308);});
 invalid([]{mix(hex("#000"),hex("#fff"),NAN);});invalid([]{validate({Space::linear,INFINITY,0,0});});
 invalid([]{Gradient g({},Space::linear);});invalid([]{Animation a(Gradient({{0,hex("#000")}}),0);});
 std::cout<<"Color core: IEC, reference OKLab, 750 round-trips, HDR, hue, alpha, Kelvin, gradients and animations PASS\n";
}
void luaIntegration(){
 nc::PrefabRegistry prefabs;nc::PhysicsProperties props;props.colliders={{nc::ColliderShape::box,{}, {1,1,1}}};check(prefabs.add({"color_test.box","box",props}).empty(),"colour fixture prefab");
 CountingBackend backend;nc::World world(prefabs);world.attachPhysics(backend);nc::ClientBridge bridge(world);
 nc::lighting::LightRegistry lights;nc::GameplayHost host;
 std::vector<nc::ParticleEmission> particles;
 host.particles=[&](const auto&,const nc::ParticleEmission&e){particles.push_back(e);return true;};
 host.lightCreate=[&](const auto&o,const auto&n,const auto&d){return lights.create(o,n,d);};
 host.lightGet=[&](const auto&o,auto h)->std::optional<nc::lighting::LightStatus>{const auto*l=lights.get(o,h);if(!l)return{};return nc::lighting::LightStatus{*l,{}};};
 host.lightUpdate=[&](const auto&o,auto h,const auto&d){return lights.update(o,h,d);};bridge.setGameplayHost(host);
 auto err=bridge.loadMod("color_test",Script(R"lua(
 local C=nc.color
 assert(C.experimental_version==0)
 local red=assert(C.hex('#FF404080'));assert(red.space=='srgb' and red.x==1 and red.alpha==128/255)
 local half=assert(C.to_linear(C.srgb(.5,.5,.5)));assert(math.abs(half.x-.21404114048223255)<1e-10)
 assert(C.rgb(255,120,50).y==120/255);assert(C.rgba(255,0,0,128).alpha==128/255)
 assert(not C.rgb(256,0,0));assert(not C.linear(0/0,0,0));assert(not C.to_linear({1,0,0}));assert(not C.temperature(999))
 assert(C.to_srgb(C.linear(4,0,0)).x>1);assert(not C.to_hsv(C.linear(4,0,0)))
 local g=assert(C.gradient{space='linear',stops={{1,'#fff'},{.5,'#f00'},{.5,'#0f0'},{0,'#000'}}})
 assert(g:sample(.5).y==1);assert(g:sample(-1).x==0);assert(g:sample(2).x==1)
 local value=g:sample(0);value.x=99;assert(g:sample(0).x==0)
 assert(not C.gradient{stops={}});assert(not C.gradient{space='no',stops={{0,'#fff'}}})
 local animation=assert(C.animation{colors={'#000','#fff'},duration=2,loop=true,ping_pong=true,interpolation='linear'})
 assert(animation:sample(1).x==.5 and animation:sample(3).x==.5)
 assert(not animation:sample(-1));assert(not C.animation{colors={'#000'},duration=0})
 assert(nc.materials.register{id='color_test:paint',physics={density=650},visual={base_color=C.hex('#80808080'),alpha_mode='blend',emissive_color=C.linear(4,2,1)}})
 local m=nc.materials.get('color_test:paint');assert(math.abs(m.visual.base_color[1]-.2158605)<1e-6 and m.physics.density==650 and math.abs(m.visual.opacity-128/255)<1e-6 and m.visual.emissive_color[1]==4)
 local object=assert(nc.spawn('color_test.box'));assert(nc.entity.set_material(object,'color_test:paint'))
 local mass=nc.entity.get_material(object).mass
 assert(nc.entity.set_material_overrides(object,{visual={base_color=C.rgba(50,120,200,100),emission=C.linear(8,4,2)}}))
 local instance=nc.entity.get_material(object);assert(instance.mass==mass and instance.physics.density==650 and math.abs(instance.visual.opacity-100/255)<1e-6 and instance.visual.emissive_color[1]==8)
 local h=assert(nc.lighting.create('lamp',{experimental_version=0,units='cd',intensity=120,range=12,persistent=true}))
 assert(nc.lighting.set_color(h,C.temperature(3200)));local light=nc.lighting.get(h).properties;assert(light.intensity==120 and light.range==12 and light.units=='cd' and light.persistent)
 assert(nc.lighting.set_color(h,C.linear(4,2,1)));assert(nc.lighting.get(h).properties.r==4)
 assert(not nc.lighting.set_color(h,C.rgba(255,0,0,128)));assert(nc.lighting.get(h).properties.r==4)
 assert(nc.ui.particles{kind='dust',color=C.rgba(255,120,50,128)})
 assert(nc.ui.particles{kind='dust',color=C.rgba(255,120,50,128),opacity=.25})
 return {}
 )lua"),"client/main.lua",{},{"materials","world_lighting","ui_overlay"});
 check(err.empty(),err.c_str());
 check(backend.physicalUpdates==1,"visual colour override touched physics backend");
 check(particles.size()==2,"typed particle colours not delivered");near(particles[0].color.x,1);near(particles[0].opacity,128/255.);near(particles[1].opacity,.25);
 nc::lighting::LightingSave save;save.authority="color_test";
 save.lights.push_back({"color_test","lamp",lights.lights().begin()->second.desc});
 const auto restored=nc::lightingRead(nc::lightingJson(save));
 check(restored.lights[0].properties.linearColor&&restored.lights[0].properties.color.x==4,"saved light lost linear HDR tag");
 auto files=nc::ModFileSystem::fromDirectory(std::filesystem::path(__FILE__).parent_path().parent_path()/"mods/color_api_demo");
 bridge.shutdown();check(bridge.memoryUsed()==0,"color object cleanup at unload");
 world.detachPhysics();
 std::cout<<"Color Lua: typed values, copied gradients, animation, Materials alpha/HDR and light intensity preservation PASS\n";
}
}
int main(){try{mathematics();luaIntegration();return 0;}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
