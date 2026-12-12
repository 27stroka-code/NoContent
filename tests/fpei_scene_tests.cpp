#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "physics/HeadlessJolt.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <stdexcept>
using namespace nc;
using namespace nc::physics;
void need(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
int main(){try{
 const auto root=std::filesystem::path(__FILE__).parent_path().parent_path();
 std::set<std::string> enabled{"fpei_plot"};auto catalog=ModRegistry::load(root/"mods",true,&enabled);
 for(const auto &d:catalog.diagnostics)std::cout<<d.message<<"\n";
 need(catalog.diagnostics.empty(),"FPEI content manifest rejected");
 PhysicsProperties floor;floor.motion=BodyMotion::staticBody;floor.friction=.7;floor.restitution=0;floor.colliders={{ColliderShape::box,{}, {18,.5,18}}};
 need(catalog.prefabs.add({"test.floor","headless floor",floor}).empty(),"floor prefab");
 HeadlessJolt backend;World world(catalog.prefabs);world.attachPhysics(backend);

 ClientBridge client(world);PlayerContext player;player.feet={0,0,-9};player.position={0,.95,-9};player.eye={0,1.8,-9};player.direction={0,0,1};
 lighting::LightRegistry lights;std::map<std::string,HudUpdate> hudValues;GameplayHost host;CameraMode seenCamera;int cameraWrites=0;
 host.player=[&]{return player;};std::ofstream layout(root.parent_path()/"NoContent-build/fpei-layout.tsv");unsigned regionIndex=0;
 host.region=[&](const auto&,const StaticRegion&r){
  for(const auto&i:r.instances)layout<<r.id<<"\t"<<i.prefab<<"\t"<<i.position.x<<"\t"<<i.position.y<<"\t"<<i.position.z<<"\t"<<i.axisScale.x<<"\t"<<i.axisScale.y<<"\t"<<i.axisScale.z<<"\n";
  layout.flush();
  std::vector<ColliderPart> small;
  for(const auto &b:r.boxes){const int nx=int(std::ceil(b.size.x/20)),ny=int(std::ceil(b.size.y/20)),nz=int(std::ceil(b.size.z/20));
   for(int x=0;x<nx;++x)for(int y=0;y<ny;++y)for(int z=0;z<nz;++z){auto v=b;v.size={b.size.x/nx,b.size.y/ny,b.size.z/nz};
    v.offset=add(b.offset,{-.5*b.size.x+(x+.5)*v.size.x,-.5*b.size.y+(y+.5)*v.size.y,-.5*b.size.z+(z+.5)*v.size.z});small.push_back(v);}}
  for(std::size_t n=0;n<small.size();n+=10){PhysicsProperties p;p.motion=BodyMotion::staticBody;p.mass=1;p.friction=.7;p.restitution=0;p.colliders.clear();
   for(std::size_t k=n;k<std::min(n+10,small.size());++k)p.colliders.push_back(small[k]);
   auto id="test.region"+std::to_string(regionIndex++);need(catalog.prefabs.add({id,id,p}).empty(),"region prefab");need(bool(world.spawn({id,{},"test"})),"region spawn");
  }return true;};host.removeRegion=[](const auto&,const auto&){return true;};
 host.environment=[](const auto&,const auto*){return true;};host.hud=[](const auto&,const auto&){return true;};host.widget=[&](const auto&,const HudUpdate&u){hudValues[u.id]=u;return true;};
 host.sound=[](const auto&,const auto&,double){return true;};host.beam=[](const auto&,const auto&){return true;};host.effect=[](const auto&,const auto&,auto,auto){return true;};
 host.cameraSet=[&](const auto&,const CameraMode&m){seenCamera=m;++cameraWrites;return true;};host.lightProfile=[](const auto&,const auto*){return true;};
 host.lightCreate=[&](const auto&o,const auto&n,const auto&d){return lights.create(o,n,d);};
 host.lightUpdate=[&](const auto&o,auto h,const auto&d){return lights.update(o,h,d);};
 host.lightGet=[&](const auto&o,auto h)->std::optional<lighting::LightStatus>{if(auto*l=lights.get(o,h))return lighting::LightStatus{*l,{}};return{};};
 host.rayFrom=[&](Position o,Position d,double range,EntityId ignore){Query q;q.origin=o;q.direction=d;q.distance=range;q.ignore=ignore;auto hits=backend.models()->query(q);if(hits.empty())return AimHit{false,0,{},range};auto h=hits[0];return AimHit{true,h.entity,h.point,h.distance,h.normal};};
 client.setGameplayHost(host);client.setSessionContext({"fpei","mod","fpei_plot.auxiliary",false});
 auto session=std::filesystem::temp_directory_path()/("nc-fpei-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));std::filesystem::create_directory(session);client.setSessionDirectory(session);
 auto files=ModFileSystem::fromDirectory(root/"mods/fpei_plot");
 const auto error=client.loadMod("fpei_plot",*files,"client/main.lua",{}, {"world_geometry","world_lighting","world_query","physics_models","ui_overlay","input_capture","session_files","camera_control"});
 need(error.empty(),error.c_str());
 auto step=[&](double seconds){for(int i=0;i<int(seconds*60);++i){need(client.fixedUpdate(1./60).empty(),"FPEI Lua fixed update failed");world.beforePhysicsStep(1./60);backend.step(1./60);world.update(1./60);need(client.update(1./60).empty(),"FPEI Lua update failed");need(client.isEnabled("fpei_plot"),"FPEI mod disabled");}};
 auto at=[&](double x,double z){player.feet={x,0,z};player.position={x,.95,z};player.eye={x,1.8,z};const Position panel=z<0?Position{-2,1.25,-2.2}:z<3?Position{1.4,1.25,2}:Position{1.4,1.25,4.4};player.direction=normalized(sub(panel,player.eye));};
 auto key=[&](const char*k){bool consumed=client.keyEvent(k,true);client.keyEvent(k,false);return consumed;};
 auto find=[&](const char*name){for(const auto&e:world.entities())if(e.second.prefabId==std::string("fpei_plot.")+name)return e.first;throw std::runtime_error("FPEI body missing");};
 auto hinge=[&]{for(const auto&j:world.physicsModels().joints("fpei_plot"))if(j.description.b==find("plate"))return j.state.coordinate;throw std::runtime_error("plate joint missing");};
 need(seenCamera.mode=="fixed"&&seenCamera.bodyControl,"FPEI must start in body-controlled surveillance");
 const auto firstEye=*seenCamera.position;const auto direction=player.direction;need(key("E"),"E must be consumed by next camera");need(cameraWrites==2&&length(sub(*seenCamera.position,firstEye))>1,"E camera station unchanged");
 need(key("Q")&&length(sub(*seenCamera.position,firstEye))<1e-9,"Q must return to prior camera");need(length(sub(direction,player.direction))==0,"camera switch changed actor facing");need(!client.workspace().active(),"Q opened Workspace during camera capture");
 at(-1.3,-2.2);key("F");step(.2);need(lights.find("fpei_plot","lamp3")->desc.intensity==0,"power activated before cable connection");
 step(4);auto carryForce=[&]{const auto b=world.physicsModels().body(find("plug"));return length(sub(b->sampledForce,mul(backend.models()->gravity(),b->mass)));};auto idle=world.physicsModels().body(find("plug"));need(idle&&carryForce()<1e-4,"loose cable pulled toward a distant player");
 const auto plug=idle->position;const double dy=.95-plug.y;need(std::abs(dy)<1,"plug outside reachable pickup height");
 at(plug.x+std::sqrt(1.03*1.03-dy*dy),plug.z);step(.15);need(carryForce()<1e-4,"cable picked up outside one metre");
 at(plug.x+.1,plug.z-.1);step(.3);need(carryForce()>1,"cable not picked up within one metre");
 at(-1.52,-4.98);step(3);{std::ifstream state(session/"fpei_plot/checkpoint.txt");std::string v;std::getline(state,v);need(v!="1","socket connected outside one metre");}
 at(-2.1,-5.1);step(12);at(0,-8);key("F");step(.1);need(lights.find("fpei_plot","lamp3")->desc.intensity==0,"remote camera permitted distant interaction");
 at(-1.3,-2.2);player.direction=mul(player.direction,-1);key("F");step(.1);need(lights.find("fpei_plot","lamp3")->desc.intensity==0,"back-facing interaction accepted");
 at(-2.8,-2.2);key("F");step(.1);need(lights.find("fpei_plot","lamp3")->desc.intensity==0,"interaction through cabinet accepted");
 at(-1.3,-2.2);key("E");step(.1);need(lights.find("fpei_plot","lamp3")->desc.intensity==0,"E activated a prop instead of camera");at(-2.196,-3.911);step(.15);need(hudValues["key_power"].alpha==1&&hudValues["key_power_glyph"].text=="F"&&length(hudValues["key_power_glyph"].color)==0,"nearby usable panel has no black F key prompt");
 key("H");step(.15);need(hudValues["key_power"].alpha==0,"cinematic hide leaves F icon visible");key("H");step(.15);key("F");step(1);need(hudValues["key_power"].alpha==0,"used power switch still advertises F");need(lights.find("fpei_plot","lamp3")->desc.intensity>0,"socket/lever progression failed");
 at(1.1,4.4);key("F");step(9);
 std::cout<<"[FPEI] wrong arm angle="<<hinge()<<" door_y="<<world.get(find("door"))->position.y<<"\n";
 need(world.get(find("door"))->position.y<2.0,"wrong arm opened the door");need(std::abs(hinge())<.16,"short arm holds plate depressed");
 bool contact=false;for(const auto&e:world.physicsModels().events("fpei_plot",0))if(e.kind=="impact"&&((e.entity==find("load")&&e.other==find("plate"))||(e.entity==find("plate")&&e.other==find("load"))))contact=true;
 need(contact,"load never contacted plate");
 key("F");step(6);at(1.1,2);key("F");step(5);at(1.1,4.4);key("F");step(13);
 std::cout<<"[FPEI] long arm angle="<<hinge()<<" door_y="<<world.get(find("door"))->position.y<<"\n";
 need(world.get(find("door"))->position.y>5.0,"long arm did not release and raise door");
 at(0,12);step(.3);client.save();std::ifstream saved(session/"fpei_plot/checkpoint.txt");std::string checkpoint;std::getline(saved,checkpoint);need(checkpoint=="4","exit checkpoint not saved");saved.close();
 need(client.diagnostics().empty(),"FPEI emitted diagnostics");client.shutdown();need(client.diagnostics().empty(),"FPEI unload failed");world.detachPhysics();
 std::cout<<"[FPEI SCENE] actual mod: cable, power, wrong arm rejected, long arm releases pin and physical door PASS\n";
 return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}}
