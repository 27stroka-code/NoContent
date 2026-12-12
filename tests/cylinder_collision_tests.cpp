#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <tuple>

namespace {
using namespace JPH;
constexpr double pi=3.14159265358979323846,turn=4*pi,rise=89./500;
void check(bool ok,const char*why){if(!ok)throw std::runtime_error(why);}
RVec3 position(double x,double y,double z){return RVec3(float(x),float(y),float(z));}
struct Layers final:BroadPhaseLayerInterface {
    uint GetNumBroadPhaseLayers()const override{return 2;}
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer)const override{return BroadPhaseLayer(uint8(layer));}
#if defined(JPH_EXTERNAL_PROFILE)||defined(JPH_PROFILE_ENABLED)
    const char*GetBroadPhaseLayerName(BroadPhaseLayer)const override{return "cylinder test";}
#endif
};
struct BroadFilter final:ObjectVsBroadPhaseLayerFilter{bool ShouldCollide(ObjectLayer a,BroadPhaseLayer b)const override{return a!=0||b.GetValue()!=0;}};
struct PairFilter final:ObjectLayerPairFilter{bool ShouldCollide(ObjectLayer a,ObjectLayer b)const override{return a!=0||b!=0;}};

struct Map {
    nc::ModRegistry catalog=nc::ModRegistry::load(NC_TEST_MODS,true);
    nc::World world{catalog.prefabs};nc::ClientBridge lua{world};nc::PlayerContext player;
    std::map<std::string,nc::StaticRegion> regions;bool supportRemoved=false;
    Map(nc::Position entry={0,.04,16},bool restored=false){
        const auto it=std::find_if(catalog.ordered.begin(),catalog.ordered.end(),[](const auto&m){return m.id=="cylinder";});
        check(it!=catalog.ordered.end(),"Cylinder not discovered by normal mod loader");
        player.feet=entry;nc::GameplayHost host;
        host.player=[&]{return player;};
        host.teleport=[&](const std::string&,nc::Position p){player.feet=p;return true;};
        host.environment=[](const std::string&,const nc::WorldEnvironment*e){return !e||nc::validEnvironment(*e);};
        host.region=[&](const std::string&,const nc::StaticRegion&r){check(nc::validRegion(r),"Cylinder exceeded static region limits");regions[r.id]=r;check(regions.size()<=nc::worldRegionLimit,"Cylinder exceeded region quota");return true;};
        host.removeRegion=[&](const std::string&,const std::string&id){regions.erase(id);supportRemoved|=id=="loading_support";return true;};
        host.cleanup=[&](const std::string&){regions.clear();};lua.setGameplayHost(host);
        lua.setSessionContext({"cylinder-collision-test","mod","cylinder.day_cylinder",restored});
        check(lua.loadMod(it->id,*it->files,it->clientEntry,{},it->capabilities,nc::validatedOptions(*it)).empty(),"Cylinder Lua failed to load");
        for(int i=0;i<900&&!supportRemoved;++i){check(lua.update(1./60).empty(),"Cylinder generation failed");check(lua.isEnabled("cylinder"),"Cylinder disabled during generation");}
        check(supportRemoved&&!regions.count("loading_support"),"Cylinder did not complete or remove its loading support");
        std::size_t count=0;for(const auto&r:regions)count+=r.second.triangles.size();
        std::cout<<"Actual Lua map regions="<<regions.size()<<" triangles="<<count<<'\n';
    }
    ~Map(){lua.shutdown();}
};

void run(){
    Map map;Layers layers;BroadFilter broad;PairFilter pairs;PhysicsSystem world;
    world.Init(256,0,1024,1024,layers,broad,pairs);
    TempAllocatorImpl temp(16*1024*1024);JobSystemThreadPool jobs(cMaxPhysicsJobs,cMaxPhysicsBarriers,0);
    auto& bodies=world.GetBodyInterface();
    // Use the real Lua regions and the native adapter's relative coordinates
    // and welded indexed meshes. No simplified replacement staircase fixture.
    for(const auto&entry:map.regions){const auto&faces=entry.second.triangles;if(faces.empty())continue;
        const auto first=faces.front()[0];const Vec3 origin(float(first.x),float(first.y),float(first.z));
        VertexList vertices;IndexedTriangleList triangles;std::map<std::tuple<double,double,double>,uint32> shared;
        for(const auto&face:faces){uint32 indices[3];int k=0;for(const auto&p:face){auto item=shared.emplace(std::make_tuple(p.x,p.y,p.z),uint32(vertices.size()));
            if(item.second)vertices.emplace_back(float(p.x)-origin.GetX(),float(p.y)-origin.GetY(),float(p.z)-origin.GetZ());indices[k++]=item.first->second;}
            triangles.emplace_back(indices[0],indices[1],indices[2]);}
        auto result=MeshShapeSettings(std::move(vertices),std::move(triangles)).Create();check(result.IsValid(),"Cylinder Jolt mesh creation failed");
        BodyCreationSettings settings(result.Get(),RVec3(origin),Quat::sIdentity(),EMotionType::Static,0);settings.mFriction=.8f;
        bodies.CreateAndAddBody(settings,EActivation::DontActivate);
    }
    auto step=[&](int n){for(int i=0;i<n;++i)check(world.Update(1.f/60,1,&temp,&jobs)==EPhysicsUpdateError::None,"Cylinder Jolt update failed");};
    auto ray=[&](RVec3 origin,Vec3 delta,float&fraction){
        RayCastSettings settings;settings.mBackFaceModeTriangles=EBackFaceMode::IgnoreBackFaces;
        ClosestHitCollisionCollector<CastRayCollector> hits;world.GetNarrowPhaseQuery().CastRay(RRayCast(origin,delta),settings,hits);
        if(!hits.HadHit())return false;fraction=hits.mHit.mFraction;return true;
    };
    // Every tread is solid from below, including segment and batch boundaries.
    for(int i=0;i<500;++i){const double a=pi/2+turn*(i+.5)/500,y=rise*(i+.5),bottom=rise*(i+1)-.2;
        float t=0;check(ray(position(23.5*std::cos(a),y-.8,23.5*std::sin(a)),{0,1.4f,0},t),"Stair underside is missing: upward query passes through the real map");
        check(std::abs((y-.8+1.4*t)-bottom)<.005,"Stair underside does not match visible concrete");
        check(ray(position(23.5*std::cos(a),y+.5,23.5*std::sin(a)),{0,-1,0},t),"Stair top has a hole");
        // A helicoid segment is triangulated, so its two planar halves differ
        // slightly from the analytic angle/height relation across the 3m lane.
        check(std::abs((y+.5-t)-y)<.015,"Smooth stair top changed");
        const Vec3 out(float(std::cos(a)),0,float(std::sin(a)));
        check(ray(RVec3(out*21.f)+RVec3(0,float(y-.06),0),out*3,t),"Stair lower side is missing");
        check(std::abs(21+3*t-21.8)<.01,"Stair lower side reaches the wrong radius");
    }
    std::cout<<"PASS 500 stair treads: top, underside and lower side, one-sided Jolt queries\n";
    // A player-sized dynamic capsule fired upwards must hit the underside;
    // walking into an open back face was not caught by old top-only checks.
    for(int i:{30,80,239,240,241,249,250,251,479,498}){
        const double a=pi/2+turn*(i+.5)/500,y=rise*(i+.5),bottom=rise*(i+1)-.2;
        BodyCreationSettings settings(new CapsuleShape(.67f,.28f),position(23.5*std::cos(a),y-2,23.5*std::sin(a)),Quat::sIdentity(),EMotionType::Dynamic,1);
        settings.mMotionQuality=EMotionQuality::LinearCast;settings.mGravityFactor=0;settings.mAllowSleeping=false;
        settings.mAllowedDOFs=EAllowedDOFs::TranslationX|EAllowedDOFs::TranslationY|EAllowedDOFs::TranslationZ;
        const auto id=bodies.CreateAndAddBody(settings,EActivation::Activate);bodies.SetLinearVelocity(id,{0,30,0});
        for(int frame=0;frame<20;++frame){step(1);check(bodies.GetPosition(id).GetY()<=bottom-.95+.04,"Dynamic player capsule passed upwards through concrete");}
        bodies.RemoveBody(id);bodies.DestroyBody(id);
    }
    std::cout<<"PASS dynamic 1.9m capsule: jump/head collision at 30m/s\n";
    // Traverse both turns with real gravity, at ordinary walk and sprint speed.
    // Only horizontal steering is prescribed; vertical motion is solved by Jolt.
    for(float speed:{4.5f,7.65f}){
        const double start=pi/2+turn*.5/500;
        BodyCreationSettings settings(new CapsuleShape(.67f,.28f),position(23.5*std::cos(start),.089+.95+.04,23.5*std::sin(start)),Quat::sIdentity(),EMotionType::Dynamic,1);
        settings.mMotionQuality=EMotionQuality::LinearCast;settings.mFriction=0;settings.mAllowSleeping=false;
        settings.mAllowedDOFs=EAllowedDOFs::TranslationX|EAllowedDOFs::TranslationY|EAllowedDOFs::TranslationZ;
        const auto id=bodies.CreateAndAddBody(settings,EActivation::Activate);double angle=start,previous=start;bool climbed=false;
        for(int frame=0;frame<6000;++frame){
            const auto p=bodies.GetPosition(id);const double a=std::atan2(p.GetZ(),p.GetX());angle+=std::remainder(a-previous,2*pi);previous=a;
            const double r=std::hypot(p.GetX(),p.GetZ()),surface=89*(angle-pi/2)/turn;
            if(p.GetY()-.95<surface-.12){std::cerr<<"Walk failure frame="<<frame<<" speed="<<speed<<" position="<<p.GetX()<<','<<p.GetY()<<','<<p.GetZ()<<" surface="<<surface<<" angle="<<angle<<" velocity_y="<<bodies.GetLinearVelocity(id).GetY()<<'\n';throw std::runtime_error("Walking capsule fell through the spiral ramp");}
            check(std::abs(r-23.5)<.6,"Walking capsule left the staircase lane");
            if(surface>88.75){climbed=true;break;}
            const auto old=bodies.GetLinearVelocity(id);const float correction=float((23.5-r)*4);
            bodies.SetLinearVelocity(id,{float(-std::sin(a)*speed+std::cos(a)*correction),old.GetY(),float(std::cos(a)*speed+std::sin(a)*correction)});step(1);
        }
        check(climbed,"Walking capsule could not climb both turns to 89m");bodies.RemoveBody(id);bodies.DestroyBody(id);
        std::cout<<"PASS full spiral climb speed="<<speed<<"m/s top=89m\n";
    }
    {
        Map trapped({-4.13171577,0,23.64583397},true);
        check(trapped.player.feet.y>1&&std::abs(std::hypot(trapped.player.feet.x,trapped.player.feet.z)-23.5)<.001,"Old save embedded in the stairs was not repaired");
        const double a=pi/2+turn*80.5/500;const nc::Position onTop{23.5*std::cos(a),rise*80.5+.05,23.5*std::sin(a)};
        Map valid(onTop,true);check(std::abs(valid.player.feet.y-onTop.y)<1e-8,"Valid stair save was moved");
        Map below({onTop.x,0,onTop.z},true);check(below.player.feet.y==0,"Clear walkable space below the stairs was blocked");
        Map beside({0,0,16},true);check(beside.player.feet.z==16&&beside.player.feet.y==0,"Player outside the stairs was moved");
        std::cout<<"PASS saved poses: embedded capsule rescued, valid ramp/under-stair/floor positions preserved\n";
    }
}
}
int main(){JPH::RegisterDefaultAllocator();JPH::Factory::sInstance=new JPH::Factory;JPH::RegisterTypes();int result=0;
    try{std::cout<<std::unitbuf;run();}catch(const std::exception&e){std::cerr<<e.what()<<'\n';result=1;}
    JPH::UnregisterTypes();delete JPH::Factory::sInstance;JPH::Factory::sInstance=nullptr;return result;
}
