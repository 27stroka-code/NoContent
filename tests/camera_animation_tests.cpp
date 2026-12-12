#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include <iostream>
#include <stdexcept>
namespace {
void check(bool ok,const char*message){if(!ok)throw std::runtime_error(message);}
class Script final:public nc::ModFileSystem {
    std::string text_,source_="camera-animation-tests";
public:
    explicit Script(std::string text):text_(std::move(text)){}
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string& source()const override{return source_;}
};
}
int main(){try{
    nc::PrefabRegistry prefabs;check(prefabs.add({"fixture.box","Probe"}).empty(),"prefab");
    nc::World world(prefabs);nc::ClientBridge client(world);
    nc::CameraState camera;nc::AvatarPose pose;std::string avatarOwner;int cameraWrites=0,poseWrites=0;
    nc::GameplayHost host;
    host.cameraGet=[&]{return camera;};
    host.cameraSet=[&](const std::string&owner,const nc::CameraMode&m){
        if(!camera.owner.empty()&&camera.owner!=owner)return false;
        ++cameraWrites;camera.mode=m.mode;camera.owner=m.mode=="player"?"":owner;
        camera.bodyControl=m.mode=="player"||m.bodyControl;return true;
    };
    host.avatarPose=[&](const std::string&owner,const nc::AvatarPose*p){
        if(!avatarOwner.empty()&&avatarOwner!=owner)return false;
        ++poseWrites;avatarOwner=p?owner:"";pose=p?*p:nc::AvatarPose{};return true;
    };
    host.cleanup=[&](const std::string&owner){if(camera.owner==owner)camera={};if(avatarOwner==owner){avatarOwner.clear();pose={};}};
    host.notify=[](const std::string&){};client.setGameplayHost(host);
    auto load=[&](const char*id,const std::vector<std::string>&caps){auto fs=nc::ModFileSystem::fromDirectory(std::filesystem::path(NC_TEST_MODS)/id);auto error=client.loadMod(id,*fs,"client/main.lua",{},caps);check(error.empty(),error.c_str());};
    auto key=[&](const char*k){bool consumed=client.keyEvent(k,true);client.keyEvent(k,false);return consumed;};
    load("player_animations",{"avatar_pose","input_capture","ui_overlay"});
    check(key("G")&&avatarOwner=="player_animations","standalone gesture did not start");
    for(int i=0;i<10;++i)check(client.update(.0325).empty(),"gesture update");
    check(pose.root.x>=34&&pose.root.x<35&&pose.weight>.9,"Baby Swipes did not enter the 56-degree low pose");
    for(int i=0;i<8;++i)check(client.update(.0325).empty(),"swipe update");
    check(pose.root.y>60&&pose.leftArm.z<=-40&&pose.leftArm.z>=-60&&pose.rightArm.z==0&&pose.floorContact==1&&pose.armRootWeight==0&&pose.supportBias>.99,
          "Baby Swipes did not rotate with independent support arms");
    for(int i=0;i<4;++i)check(client.update(.0325).empty(),"rise update");
    check(pose.root.x>55&&pose.root.x<=56,"Baby Swipes did not rise towards the 34-degree high pose");
    for(int i=0;i<69;++i)client.update(.05);
    check(avatarOwner=="player_animations","Baby Swipes ended before 4.17 seconds");
    client.update(.05);
    check(avatarOwner.empty(),"gesture did not release pose");
    load("you_are_a_camera",{"camera_control","input_capture","ui_overlay"});
    auto error=client.loadMod("probe",Script(R"(
        local id=assert(nc.spawn('fixture.box'))
        assert(nc.input.register_action('clear',{default_key='C'}))
        assert(nc.events.on('action:clear',function(e) if e.data.phase=='pressed' then nc.set_position(id,9,0,0) end end))
        return {}
    )"),"client/main.lua");check(error.empty(),error.c_str());
    check(!key("F"),"inactive camera captures F");
    check(key("C")&&camera.mode=="free"&&!camera.bodyControl,"C did not detach camera");
    check(world.entities().begin()->second.position.x==0,"camera C also triggered another mod");
    check(key("F")&&camera.mode=="fixed"&&!camera.bodyControl,"F did not fix camera");
    check(key("M")&&camera.mode=="fixed"&&camera.bodyControl,"M did not release real body");
    check(key("M")&&!camera.bodyControl,"M did not pause body again");
    check(key("F")&&camera.mode=="free","second F did not release camera");
    key("G");for(int i=0;i<5;++i)client.update(.05);
    check(avatarOwner=="player_animations"&&camera.mode=="free","independent mods interfere");
    const int beforeCamera=cameraWrites,beforePose=poseWrites;
    error=client.loadMod("invalid_specs",Script(R"(
        local ok,e=nc.camera.set_mode({experimental_version=1,mode='free'});assert(not ok)
        ok,e=nc.camera.set_mode({experimental_version=0,mode='free',extra=true});assert(not ok)
        ok,e=nc.camera.set_mode({experimental_version=0,mode='free',body_control=true});assert(not ok)
        ok,e=nc.camera.set_mode({experimental_version=0,mode='free',speed=0/0});assert(not ok)
        ok,e=nc.avatar.set_pose({experimental_version=0,right_arm={x=0/0}});assert(not ok)
        ok,e=nc.avatar.set_pose({experimental_version=0,root={extra=1}});assert(not ok)
        ok,e=nc.camera.set_mode({experimental_version=0,mode='player'});assert(not ok and e=='camera_busy_or_unavailable')
        ok,e=nc.avatar.set_pose({experimental_version=0});assert(not ok and e=='avatar_pose_busy')
        return {}
    )"),"client/main.lua",{},{"camera_control","avatar_pose"});check(error.empty(),error.c_str());
    check(cameraWrites==beforeCamera&&poseWrites==beforePose,"invalid descriptor partially mutated host");
    error=client.loadMod("unauthorized",Script(R"(
        local ok,e=nc.input.register_action('take',{default_key='F',consume=true});assert(not ok and e=='capability_required')
        ok,e=nc.camera.set_mode({experimental_version=0,mode='free'});assert(not ok and e=='capability_required')
        ok,e=nc.avatar.set_pose({experimental_version=0});assert(not ok and e=='capability_required')
        return {}
    )"),"client/main.lua");check(error.empty(),error.c_str());
    check(key("C")&&camera.mode=="player"&&camera.owner.empty(),"C did not return to body");
    check(!key("F"),"return to body retained F capture");
    key("C");check(client.keyEvent("F",true),"held F capture");
    client.disableMod("you_are_a_camera","test","test","unload test");
    check(camera.mode=="player"&&client.keyEvent("F",false),"unload did not restore camera or retain paired key release");
    check(!key("F"),"unloaded camera still captures F");
    check(!key("C")&&world.entities().begin()->second.position.x==9,"unload did not restore shared input");
    client.disableMod("player_animations","test","test","unload test");
    check(avatarOwner.empty(),"unload retained avatar pose");
    int emissions=0;host.particles=[&](const std::string& owner,const nc::ParticleEmission&e){
        check(owner=="particle_probe"&&e.kind=="ripple"&&e.count==2,"particle descriptor host contract");++emissions;return true;
    };client.setGameplayHost(host);
    error=client.loadMod("particle_probe",Script(R"(
        assert(nc.ui.particles({kind='ripple',position={0,1,0},count=2,size=.5,lifetime=1,color={.6,.8,1}}))
        assert(not nc.ui.particles({kind='explosion',position={0,1,0}}))
        assert(not nc.ui.particles({kind='dust',position={0/0,0,0}}))
        assert(not nc.ui.particles({kind='dust',count=97}))
        assert(not nc.ui.particles({kind='dust',opacity=2}))
        assert(not nc.ui.particles({kind='dust',unexpected=true}))
        assert(not nc.camera.set_mode({experimental_version=0,mode='fixed',position={0,1,0}}))
        assert(not nc.camera.set_mode({experimental_version=0,mode='fixed',position={0,1,0},target={0,1,0}}))
        assert(nc.camera.set_mode({experimental_version=0,mode='fixed',position={3,2,4},target={0,1,0}}))
        return {}
    )"),"client/main.lua",{},{"ui_overlay","camera_control"});check(error.empty(),error.c_str());check(emissions==1,"invalid emissions reached renderer");
    auto catalog=nc::ModRegistry::load(NC_TEST_MODS,true);check(catalog.visuals.size()>0,"existing catalog broken");
    std::cout<<"PASS camera/animation real Lua mods, exclusive input, strict capabilities/specs, ownership, lifecycle cleanup\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
