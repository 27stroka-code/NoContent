#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "session/SessionStore.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cmath>
#include <tuple>
#include <regex>
#include <memory>
using nc::Position;
namespace {
void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
Position sub(Position a,Position b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Position add(Position a,Position b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
double dot(Position a,Position b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Position cross(Position a,Position b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
struct OBB {Position center,half,axis[3],lo,hi;};
bool overlaps(const OBB&a,const OBB&b){
    if(std::min(a.hi.x,b.hi.x)-std::max(a.lo.x,b.lo.x)<1e-5||std::min(a.hi.y,b.hi.y)-std::max(a.lo.y,b.lo.y)<1e-5||std::min(a.hi.z,b.hi.z)-std::max(a.lo.z,b.lo.z)<1e-5)return false;
    auto separated=[&](Position n){if(dot(n,n)<1e-12)return false;const auto half=[&](const OBB&o){return o.half.x*std::abs(dot(n,o.axis[0]))+o.half.y*std::abs(dot(n,o.axis[1]))+o.half.z*std::abs(dot(n,o.axis[2]));};return std::abs(dot(sub(b.center,a.center),n))>=half(a)+half(b)-1e-5;};
    for(int i=0;i<3;++i){if(separated(a.axis[i])||separated(b.axis[i]))return false;for(int j=0;j<3;++j)if(separated(cross(a.axis[i],b.axis[j])))return false;}return true;
}
using Cell=std::tuple<int,int,int>;
struct Placed {std::vector<OBB> parts;};
struct TestPhysics final:nc::PhysicsBackend {
    std::map<nc::EntityId,nc::PhysicsState> states;
    void create(nc::EntityId id,const nc::PhysicsProperties&,const nc::PhysicsState&s)override{states[id]=s;}
    void remove(nc::EntityId id)override{states.erase(id);}
    nc::PhysicsState read(nc::EntityId id)const override{return states.at(id);}
    void teleport(nc::EntityId id,Position p)override{states.at(id).position=p;}
    void impulse(nc::EntityId id,Position p)override{states.at(id).velocity=add(states.at(id).velocity,p);}
    void velocity(nc::EntityId id,Position p)override{states.at(id).velocity=p;}
    void wake(nc::EntityId)override{}
    bool rotation(nc::EntityId id,std::array<double,4> q)override{states.at(id).rotation=q;return true;}
    bool shiftOrigin(Position d)override{for(auto&item:states)item.second.position=sub(item.second.position,d);return true;}
};
struct Harness {
    const nc::ModRegistry& catalog;nc::World world;nc::ClientBridge bridge;nc::GameplayHost host;
    std::map<std::string,nc::StaticRegion> regions;nc::PlayerContext player;Position origin;
    nc::AimHit aimed;bool environment=false;double fogEnd=0;int teleports=0,shifts=0;nc::EntityId anchored=0;
    Harness(const nc::ModRegistry& c,const nc::ModManifest& mod,nc::ModOptions options,std::filesystem::path root={},std::string id="fixture",bool selected=true,Position expectedEntry={0,.05,2.4}):catalog(c),world(c.prefabs),bridge(world){
        origin={std::floor((expectedEntry.x+128)/256)*256,std::floor((expectedEntry.y+128)/256)*256,std::floor((expectedEntry.z+128)/256)*256};player.grounded=true;feet({0,.05,2.4});
        host.player=[this]{return player;};host.environment=[this](const std::string&,const nc::WorldEnvironment* e){if(e){check(nc::validEnvironment(*e),"valid atmosphere");fogEnd=e->fogEnd;}environment=e!=nullptr;return true;};
        host.region=[this](const std::string&,const nc::StaticRegion&r){check(nc::validRegion(r),"region respects instance/collider limits");check(regions.count(r.id)||regions.size()<nc::worldRegionLimit,"region capacity holds on every commit");regions[r.id]=r;return true;};
        host.removeRegion=[this](const std::string&,const std::string&id){regions.erase(id);return true;};
        host.anchor=[this](const std::string&,nc::EntityId id,Position,double,std::optional<double>){anchored=id;return true;};
        host.teleport=[this](const std::string&,Position p){++teleports;feet(p);return true;};
        host.shiftOrigin=[this](const std::string&,Position d){
            check(world.shiftOrigin(d),"host frame translation accepts valid local entities");
            feet(sub(player.feet,d));origin=add(origin,d);++shifts;
            for(auto& r:regions){for(auto& i:r.second.instances)i.position=sub(i.position,d);for(auto& b:r.second.boxes)b.offset=sub(b.offset,d);}return true;
        };
        host.notify=[](const std::string&s){if(s.find("save:")!=std::string::npos)throw std::runtime_error(s);};
        host.cleanup=[this](const std::string&){regions.clear();environment=false;};
        host.rayFrom=[](Position,Position,double range,nc::EntityId){return nc::AimHit{false,0,{},range,{}};};host.raycast=[this](double){return aimed;};
        host.health=[this](const std::string&,double amount){player.health=std::clamp(player.health+amount,0.,100.);return true;};
        bridge.setSessionContext({std::move(id),selected?"mod":"standard",selected?"stoolchair.furniture_world":"",false});
        if(!root.empty())bridge.setSessionDirectory(std::move(root));bridge.setGameplayHost(host);
        check(bridge.loadMod(mod.id,*mod.files,mod.clientEntry,{},mod.capabilities,options).empty(),"real generated Lua loads");
    }
    ~Harness(){bridge.shutdown();}
    void feet(Position p){player.feet=p;player.position=add(p,{0,.95,0});player.eye=add(p,{0,1.8,0});}
    void tick(int count=2000,double dt=.02){for(int i=0;i<count;i++){bridge.update(dt);bridge.fixedUpdate(dt);check(bridge.isEnabled("stoolchair"),"generation, AI and persistence remain within Lua quotas");}}
};
std::map<Cell,std::vector<Placed>> geometry(const Harness& h){
    std::map<Cell,std::vector<Placed>> cells;
    for(const auto& region:h.regions)for(const auto&i:region.second.instances){
        check(i.prefab!="stoolchair.backing","no backing panels are used to hide voids");
        const auto&q=i.rotation;const double w=q[0],x=q[1],y=q[2],z=q[3];
        const Position axes[]={{1-2*(y*y+z*z),2*(x*y+w*z),2*(x*z-w*y)},{2*(x*y-w*z),1-2*(x*x+z*z),2*(y*z+w*x)},{2*(x*z+w*y),2*(y*z-w*x),1-2*(x*x+y*y)}};
        Position low{1e20,1e20,1e20},high{-1e20,-1e20,-1e20};Placed placed;
        for(const auto&p:h.catalog.visuals.at(i.prefab).parts){
            const Position off{p.offset.x*i.scale*i.axisScale.x,p.offset.y*i.scale*i.axisScale.y,p.offset.z*i.scale*i.axisScale.z};
            OBB b;b.center=add(add(i.position,h.origin),{axes[0].x*off.x+axes[1].x*off.y+axes[2].x*off.z,axes[0].y*off.x+axes[1].y*off.y+axes[2].y*off.z,axes[0].z*off.x+axes[1].z*off.y+axes[2].z*off.z});
            b.half={p.size.x*i.scale*i.axisScale.x/2,p.size.y*i.scale*i.axisScale.y/2,p.size.z*i.scale*i.axisScale.z/2};for(int j=0;j<3;++j)b.axis[j]=axes[j];
            Position radius{std::abs(axes[0].x)*b.half.x+std::abs(axes[1].x)*b.half.y+std::abs(axes[2].x)*b.half.z,std::abs(axes[0].y)*b.half.x+std::abs(axes[1].y)*b.half.y+std::abs(axes[2].y)*b.half.z,std::abs(axes[0].z)*b.half.x+std::abs(axes[1].z)*b.half.y+std::abs(axes[2].z)*b.half.z};b.lo=sub(b.center,radius);b.hi=add(b.center,radius);
            low={std::min(low.x,b.lo.x),std::min(low.y,b.lo.y),std::min(low.z,b.lo.z)};high={std::max(high.x,b.hi.x),std::max(high.y,b.hi.y),std::max(high.z,b.hi.z)};placed.parts.push_back(b);
        }
        Cell cell{int(std::floor(low.x+1e-5)),int(std::floor(low.y+1e-5)),int(std::floor(low.z+1e-5))};
        check(cell==Cell{int(std::floor(high.x-1e-5)),int(std::floor(high.y-1e-5)),int(std::floor(high.z-1e-5))},"every part stays inside its furniture cell");
        auto& old=cells[cell];check(old.size()<2,"at most two packed furniture objects per cell");
        for(const auto& model:old)for(const auto&a:model.parts)for(const auto&b:placed.parts)check(!overlaps(a,b),"interleaving furniture has no intersecting wooden parts");old.push_back(std::move(placed));
    }return cells;
}
bool solid(const Harness& h,int x,int y,int z){
    const Position p{x+.5-h.origin.x,y+.5-h.origin.y,z+.5-h.origin.z};
    const auto coordinate=[](int n){return n<0?"m"+std::to_string(-n):std::to_string(n);};
    const auto l=std::clamp(int(std::floor((4.49999-y)/6)),0,268);
    const auto region=h.regions.find("r_"+coordinate(int(std::floor(x/8.)))+"_"+std::to_string(l)+"_"+coordinate(int(std::floor(z/8.))));
    if(region!=h.regions.end())for(const auto&b:region->second.boxes)if(std::abs(p.x-b.offset.x)<b.size.x/2-1e-5&&std::abs(p.y-b.offset.y)<b.size.y/2-1e-5&&std::abs(p.z-b.offset.z)<b.size.z/2-1e-5)return true;return false;
}
void verifyVolume(const Harness& h,bool legacy){
    const auto cells=geometry(h);std::size_t interior=0,paired=0;
    for(const auto& entry:cells){const auto[x,y,z]=entry.first;paired+=entry.second.size()==2;check(solid(h,x,y,z),"rendered furniture occupies actual solid terrain");
        if(cells.count({x-1,y,z})&&cells.count({x+1,y,z})&&cells.count({x,y-1,z})&&cells.count({x,y+1,z})&&cells.count({x,y,z-1})&&cells.count({x,y,z+1}))++interior;
    }
    std::regex pattern("r_(m?[0-9]+)_([0-9]+)_(m?[0-9]+)");
    auto number=[](std::string s){return s[0]=='m'?-std::stoi(s.substr(1)):std::stoi(s);};
    for(const auto& r:h.regions){std::smatch m;if(!std::regex_match(r.first,m,pattern))continue;const int cx=number(m[1]),l=std::stoi(m[2]),cz=number(m[3]);
        for(int y=-6*l-1;y<=(l==0?5:-6*l+4);++y)for(int x=cx*8;x<cx*8+8;++x)for(int z=cz*8;z<cz*8+8;++z)check(solid(h,x,y,z)==bool(cells.count({x,y,z})),"solid volume is furnished throughout, including hidden interior cells");
    }
    check(interior>100,"map contains bulk furniture rather than thin decorated surfaces");check(legacy?paired==0:paired>100,"density profile is applied to real objects");
    std::cout<<"[VOLUME] cells="<<cells.size()<<" interior="<<interior<<" paired="<<paired<<'\n';
}
std::uint64_t fingerprint(const Harness& h){std::uint64_t result=1469598103934665603ULL;for(const auto& r:h.regions)for(const auto&i:r.second.instances)for(double value:{i.position.x,i.position.y,i.position.z,i.rotation[0],i.rotation[1],i.rotation[2],i.rotation[3],i.scale})result=(result^std::uint64_t(std::llround(value*100000)))*1099511628211ULL;return result;}
std::string read(const std::filesystem::path&p){std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};}
void write(const std::filesystem::path&p,const std::string&s){std::filesystem::create_directories(p.parent_path());std::ofstream(p)<<s;}
}
int main(int argc,char**argv){try{
    nc::WorldEnvironment large;large.sky=true;large.viewDistance=3200;large.shadowFollowRadius=96;
    check(nc::validEnvironment(large),"opt-in large-world presentation");
    large.viewDistance=4097;check(!nc::validEnvironment(large),"bounded view distance");
    large.viewDistance=1;check(!nc::validEnvironment(large),"nonzero view distance minimum");
    large.viewDistance=3200;large.shadowFollowRadius=8;check(!nc::validEnvironment(large),"shadow resolution floor");
    large.shadowFollowRadius=96;large.sky=false;check(!nc::validEnvironment(large),"follow shadow needs daylight");
    check(nc::validEnvironment(nc::WorldEnvironment{}),"legacy environment remains valid");
    std::cout<<std::unitbuf;
    const bool legacy=argc>1&&std::string(argv[1])=="--legacy";const auto fixtureMods=std::getenv("NC_WORLD_TEST_MODS");auto catalog=nc::ModRegistry::load(fixtureMods?fixtureMods:NC_TEST_MODS,true);
    const auto it=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[](const auto&m){return m.id=="stoolchair";});check(it!=catalog.ordered.end(),"normal loader discovers the mod");const auto& mod=*it;
    auto options=nc::validatedOptions(mod);options["seed"]=731047.;options["legacy"]=legacy;
    std::vector<std::string>warnings;const auto presets=nc::SessionStore::presets(catalog,warnings);check(std::any_of(presets.begin(),presets.end(),[](const auto&p){return p.id=="stoolchair.furniture_world"&&p.owner=="stoolchair";}),"map is registered through ordinary presets");
    const auto root=std::filesystem::temp_directory_path()/("nocontent-world-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));std::filesystem::create_directory(root);
    if(argc>1&&std::string(argv[1])=="--interaction-stress"){
        auto stressOptions=options;stressOptions["seed"]=0.;
        if(argc>2)std::filesystem::copy(std::filesystem::path(argv[2]),root/"stoolchair",std::filesystem::copy_options::recursive);
        write(root/"stoolchair"/"world_v2_1775250186"/"progress.txt","stoolchair2 1775250186 1 93.73742 -6.02000 6.45197\n");
        TestPhysics physics;Harness h(catalog,mod,stressOptions,root,"s17927704314364696_0",true,{93.73742,-6.02,6.45197});h.world.attachPhysics(physics);std::cout<<"[INTERACTION_STRESS] warmup\n";h.tick();std::cout<<"[INTERACTION_STRESS] warmup complete\n";
        auto& workspace=h.bridge.workspace();workspace.cursorRay=[&](double,double){return nc::CursorRay{h.player.eye,{0,0,1}};};workspace.raycast=[&](Position,Position,double,nc::EntityId){return h.aimed;};
        for(int cell=0;cell<6;++cell){
            const int x=92+cell%3,z=5+cell/3;h.aimed={true,0,{x+.5,-6,z+.5},1,{0,1,0}};
            h.bridge.callAction("use");h.tick(18);h.bridge.callAction("use");h.tick(45);
            check(!solid(h,x,-7,z)&&h.environment,"repeated floor edits commit without disabling the world");
        }
        int grabs=0;
        for(int frame=0;frame<1800;++frame){
            const double x=93.73742+frame*.075,z=6.45197+std::sin(frame*.017)*9;
            h.feet(sub({x,-6.02,z},h.origin));h.player.velocity={12,0,2};
            const double delta=frame%11==0?.05:frame%3==0?.005:.016;
            h.aimed={true,0,sub({std::floor(x)+.5,-6,std::floor(z)+.5},h.origin),1,{0,1,0}};
            if(frame%7==0){if(frame%5!=0&&!h.world.entities().empty())h.aimed.entity=h.world.entities().begin()->first;h.bridge.callAction("use");}
            if(frame%60==20&&!h.world.entities().empty()){
                const auto id=h.world.entities().begin()->first;h.aimed.entity=id;h.bridge.callAction("interact");h.bridge.callAction("interact");
            }
            if(frame%120==40&&!h.world.entities().empty()){workspace.setActive(true);const auto id=h.world.entities().begin()->first;const auto at=add(h.player.feet,{1,0,0});h.world.setPosition(id,at);h.aimed.entity=id;h.aimed.position=at;h.aimed.distance=1;workspace.key(69,true);workspace.key(69,false);}
            if(frame%120==41){if(workspace.held())++grabs;workspace.drop();workspace.setActive(false);}
            if(frame%200==0)std::cout<<"[INTERACTION_STRESS] frame="<<frame<<" regions="<<h.regions.size()<<'\n';
            h.tick(1,delta);
            check(h.environment,"interactions cannot restore the concrete room");
        }
        check(grabs>0,"real Workspace Q+E grabs are exercised alongside structural edits");h.bridge.save();check(h.bridge.isEnabled("stoolchair")&&h.environment,"saving cannot deactivate the furniture world");h.bridge.shutdown();std::filesystem::remove_all(root);std::cout<<"PASS interaction stress: edits, Q+E grabs, seating, movement, variable frames and autosave\n";return 0;
    }
    const auto folder=root/"stoolchair"/"world_v2_731047";Position savedFeet;
    {
        Harness h(catalog,mod,options,root,"fixture",false);check(!h.environment&&h.regions.empty(),"installing the mod preserves the concrete map");
        h.bridge.keyEvent("T",true);h.bridge.keyEvent("T",false);check(h.regions.count("entry_support"),"safe support exists before the first physics step");h.tick();
        check(h.environment&&!h.regions.count("entry_support")&&h.regions.size()>10,"streamed geometry replaces temporary support");verifyVolume(h,legacy);
        check(h.fogEnd==(legacy?28:35),"fog reveals the added one and a half chunks");
        for(int i=0;i<32;++i){const double angle=i*6.283185307179586/32;const auto p=add(h.player.feet,h.origin);const int cx=int(std::floor((p.x+std::cos(angle)*h.fogEnd)/8)),cz=int(std::floor((p.z+std::sin(angle)*h.fogEnd)/8));const auto coord=[](int n){return n<0?"m"+std::to_string(-n):std::to_string(n);};check(h.regions.count("r_"+coord(cx)+"_0_"+coord(cz)),"ready terrain covers the full new fog radius in every direction");}
        const auto metadata=read(folder/"world.txt");check(metadata.find("floors 269")!=std::string::npos&&metadata.find("width 6000000")!=std::string::npos&&metadata.find("depth 5000000")!=std::string::npos&&metadata.find("area_km2 30000000")!=std::string::npos,"world dimensions are exactly 30 million square kilometres with 269 floors");
        auto cells=geometry(h);check(cells.count({0,-1,2}),"initial floor is furniture");h.aimed={true,0,{.5,0,2.5},1,{0,1,0}};h.bridge.callAction("use");h.tick(20);h.bridge.callAction("use");h.tick(30);
        cells=geometry(h);check(!cells.count({0,-1,2})&&!solid(h,0,-1,2)&&cells.count({1,-1,2}),"two strikes remove only the selected furniture cell and collision");
        check(read(folder/"regions"/"r_0_0_0.txt").find("r 0 -1 2")!=std::string::npos,"terrain edits reach disk immediately");
        const auto entity=h.world.entities().begin()->first;h.aimed={true,entity,{2,.6,1},1,{0,1,0}};h.bridge.callAction("interact");check(h.anchored==entity,"normal furniture seating survives the new generator");h.bridge.callAction("interact");check(!h.anchored,"standing releases the seat");
        const auto teleports=h.teleports;h.player.velocity={18,3,-2};h.feet({300,.05,2.4});h.tick(1,.005);check(h.shifts==1&&h.origin.x==256&&std::abs(h.player.feet.x-44)<1e-8&&h.player.velocity.x==18&&h.player.velocity.y==3,"floating origin preserves physical velocity and global position");h.tick(1500,.005);check(h.teleports==teleports,"ordinary streaming does not teleport the avatar backwards");verifyVolume(h,legacy);
        h.bridge.save();savedFeet=add(h.player.feet,h.origin);check(read(folder/"progress.txt").find("300.00000")!=std::string::npos,"global coordinates, not the local render origin, are persisted");check(std::filesystem::exists(folder/"active.txt"),"all active sectors share a bounded atomic session snapshot");
    }
    {
        Harness h(catalog,mod,options,root,"fixture",false);check(!h.environment&&h.regions.empty(),"stored progress cannot override a concrete map choice");
    }
    {
        Harness h(catalog,mod,options,root,"fixture",true,savedFeet);h.tick();check(std::abs(add(h.player.feet,h.origin).x-savedFeet.x)<.001,"saved global position restores without accumulating origin errors");
        h.feet(sub({.5,.05,2.5},h.origin));h.tick(500);const auto cells=geometry(h);check(!cells.count({0,-1,2}),"returning to the entry floor preserves the real opening");h.bridge.keyEvent("T",true);h.bridge.keyEvent("T",false);check(!h.environment&&h.regions.empty()&&h.world.entities().empty(),"deactivation releases every terrain region and prop");
    }
    std::uint64_t first=0;
    for(int floor:{2,135,269}){
        auto selected=options;selected["start_floor"]=double(floor);Harness h(catalog,mod,selected,{},"floor-"+std::to_string(floor),true,{0,-6.*(floor-1)+.05,0});h.tick();check(h.environment&&h.regions.size()<=nc::worldRegionLimit,"deep floors generate within fixed resource bounds");verifyVolume(h,legacy);auto value=fingerprint(h);check(!first||value!=first,"different floors have independent random geometry");first=value;
        check(h.regions.count("r_0_"+std::to_string(floor-1)+"_0"),"requested floor is actually generated");
    }
    // The first staircase has a real six-metre descent; the next floor is not a menu teleport.
    {
        Harness h(catalog,mod,options);h.feet({11.5,.05,3.5});h.tick();
        check(!solid(h,13,-1,3)&&solid(h,13,-5,3)&&!solid(h,13,-4,3),"stairwell opens the slab and builds its lower stepped landing");
    }
    for(const auto& corner:std::vector<Position>{{2999980,-1607.95,2499980},{-2999980,-1607.95,-2499980},{2999996,.05,2499996}}){
        const auto path=root/(corner.x>0?"far-positive":"far-negative");write(path/"stoolchair"/"world_v2_731047"/"progress.txt","stoolchair2 731047 1 "+std::to_string(corner.x)+" "+std::to_string(corner.y)+" "+std::to_string(corner.z)+"\n");
        Harness h(catalog,mod,options,path,"far",true,corner);h.tick();check(std::abs(add(h.player.feet,h.origin).x-corner.x)<.001&&std::abs(h.player.feet.x)<193,"far corners use precise local physics coordinates");verifyVolume(h,legacy);
    }
    {
        auto random=options;random["seed"]=0.;Harness a(catalog,mod,random,{},"new-session-A");Harness b(catalog,mod,random,{},"new-session-B");Harness again(catalog,mod,random,{},"new-session-A");a.tick(100);b.tick(100);again.tick(100);
        check(fingerprint(a)!=fingerprint(b),"new sessions receive genuinely different deterministic seeds");check(fingerprint(a)==fingerprint(again),"the same session seed regenerates identical furniture");
    }
    nc::StaticRegion bad;bad.id="bad";bad.instances.resize(769);check(!nc::validRegion(bad),"instance limit remains bounded");bad.instances.resize(1);bad.instances[0].prefab="stoolchair.chair";bad.instances[0].axisScale={0,1,1};check(!nc::validRegion(bad),"invalid axis scale rejected");
    bad.instances.clear();bad.triangles.push_back({nc::Position{0,0,0},nc::Position{0,0,1},nc::Position{1,0,1}});
    check(nc::validRegion(bad),"open continuous surface is valid");
    bad.triangles[0][2]={0,0,0};check(!nc::validRegion(bad),"degenerate surface rejected");
    bad.triangles[0][2]={65,0,1};check(!nc::validRegion(bad),"oversized triangle rejected");
    bad.triangles[0][2]={1,0,1};bad.triangles.resize(513,bad.triangles[0]);check(!nc::validRegion(bad),"surface allocation remains bounded");
    check(root.is_absolute()&&root.filename().string().rfind("nocontent-world-test-",0)==0,"verified test cleanup root");std::filesystem::remove_all(root);
    std::cout<<"PASS world extension: real volumetric furniture, 269 floors, exact world area, random topology, stairs, floating origin, local edits and persistence\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
