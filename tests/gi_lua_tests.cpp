#include "client/ClientBridge.h"
#include "mods/ModFileSystem.h"
#include <iostream>
#include <map>
#include <stdexcept>
class Script final:public nc::ModFileSystem{
    std::string text_,name_="gi-light-contract";
public:
    explicit Script(std::string t):text_(std::move(t)){}
    bool exists(const std::string&p)const override{return p=="client/main.lua";}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return{text_.begin(),text_.end()};}
    std::vector<std::string> files()const override{return{"client/main.lua"};}
    const std::string& source()const override{return name_;}
};
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(){try{
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge bridge(world);nc::GameplayHost host;std::map<std::string,double> lights;
    host.light=[&](const std::string&o,const std::string&id,nc::Position,nc::Position,double intensity,double){lights[o+":"+id]=intensity;return true;};
    host.removeLight=[&](const std::string&o,const std::string&id){return lights.erase(o+":"+id)>0;};
    host.cleanup=[&](const std::string&o){for(auto it=lights.begin();it!=lights.end();)if(it->first.rfind(o+":",0)==0)it=lights.erase(it);else ++it;};bridge.setGameplayHost(host);
    auto load=[&](const char* id,std::string text,bool capability){return bridge.loadMod(id,Script(text+"\nreturn {}"),"client/main.lua",{},capability?std::vector<std::string>{"world_lighting"}:std::vector<std::string>{});};
    check(load("denied",R"(local ok,err=nc.world.set_light("lamp",0,1,0,1,1,1,10,8);assert(ok==nil and err=="capability_required"))",false).empty(),"capability denial script");check(lights.empty(),"uncapable mod reached host");
    check(load("a",R"(
        assert(nc.world.set_light("lamp",0,1,0,1,1,1,10,8))
        local ok,err=nc.world.set_light("bad",0,1,0,1,1,1,0/0,8);assert(ok==nil and err=="invalid_light")
        ok,err=nc.world.set_light("bad",0,1,0,1,1,1,-1,8);assert(ok==nil and err=="invalid_light")
        ok,err=nc.world.set_light("../foreign",0,1,0,1,1,1,10,8);assert(ok==nil and err=="invalid_light_id")
        ok,err=nc.world.set_light("bad",0,1,0,1,1,1,10,10000);assert(ok==nil and err=="invalid_light")
    )",true).empty(),"bounded light API");check(lights.size()==1&&lights.count("a:lamp"),"invalid lights reached host");
    check(load("b",R"(local ok,err=nc.world.remove_light("lamp");assert(ok==nil and err=="light_unavailable");assert(nc.world.set_light("lamp",0,2,0,1,0,0,20,8)))",true).empty(),"owner isolation");
    check(lights.size()==2&&lights.at("a:lamp")==10&&lights.at("b:lamp")==20,"cross-mod light overwrite");
    bridge.disableMod("a","test","disabled","Unload light owner");check(!lights.count("a:lamp")&&lights.count("b:lamp"),"unload light cleanup");bridge.shutdown();check(lights.empty(),"shutdown lights leaked");
    std::cout<<"World GI Lua capability, input validation, owner isolation, unload cleanup PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
