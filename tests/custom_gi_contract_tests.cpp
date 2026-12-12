#include "client/ClientBridge.h"
#include "mods/ModFileSystem.h"
#include <iostream>
#include <stdexcept>

class Script final:public nc::ModFileSystem{
    std::string text_,name_="custom-gi-contract";
public:
    explicit Script(std::string text):text_(std::move(text)){}
    bool exists(const std::string&p)const override{return p=="client/main.lua";}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string&source()const override{return name_;}
};
void check(bool ok,const char*message){if(!ok)throw std::runtime_error(message);}
int main(){try{
    nc::PrefabRegistry prefabs;nc::World world(prefabs);nc::ClientBridge client(world);nc::GameplayHost host;
    nc::WorldEnvironment current;unsigned calls=0;
    host.environment=[&](const std::string&,const nc::WorldEnvironment*e){if(e){check(nc::validEnvironment(*e),"invalid GI reached host");current=*e;++calls;}return true;};
    client.setGameplayHost(host);
    auto load=[&](const char*id,const char*code,bool capability=true){return client.loadMod(id,Script(std::string(code)+"\nreturn {}"),"client/main.lua",{},capability?std::vector<std::string>{"world_geometry"}:std::vector<std::string>{});};
    check(load("old",R"(assert(nc.world.set_environment{replace_room=true,ambient=.4}))").empty(),"legacy environment rejected");
    check(calls==1&&!current.worldGI,"legacy environment silently enabled GI");
    check(load("new",R"(
        assert(nc.world.experimental_gi_version==0)
        assert(nc.world.set_environment{replace_room=true,ambient=.4,gi={experimental_version=0,min_x=-35,min_y=-6,min_z=-35,max_x=35,max_y=90,max_z=35}})
    )").empty(),"experimental GI environment rejected");
    check(calls==2&&current.worldGI&&current.giMin.y==-6&&current.giMax.y==90,"custom GI bounds lost");
    check(load("bad",R"(
        local function rejected(gi,expected)
            local ok,err=nc.world.set_environment{replace_room=true,gi=gi};assert(ok==nil and err==expected,tostring(err).." expected "..expected)
        end
        rejected(false,"invalid_environment_gi")
        rejected({experimental_version=1},"unsupported_environment_gi_version")
        rejected({experimental_version=0},"invalid_environment_gi")
        rejected({experimental_version=0,min_x=0,min_y=0,min_z=0,max_x=0,max_y=5,max_z=5},"invalid_environment")
        rejected({experimental_version=0,min_x=0,min_y=0,min_z=0,max_x=257,max_y=5,max_z=5},"invalid_environment")
        rejected({experimental_version=0,min_x=0/0,min_y=0,min_z=0,max_x=5,max_y=5,max_z=5},"invalid_environment")
        local ok=nc.world.set_environment{replace_room=false,gi={experimental_version=0,min_x=0,min_y=0,min_z=0,max_x=5,max_y=5,max_z=5}};assert(ok==nil)
    )").empty(),"invalid custom GI input validation failed");
    check(calls==2,"invalid GI environment reached host");
    check(load("denied",R"(local ok,err=nc.world.set_environment{};assert(ok==nil and err=="capability_required"))",false).empty(),"GI capability protection failed");
    check(calls==2,"uncapable mod reached environment host");
    client.shutdown();std::cout<<"Custom GI bounds, experimental opt-in, legacy defaults and Lua validation PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
