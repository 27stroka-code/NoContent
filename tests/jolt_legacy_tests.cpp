#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <atomic>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace {
using namespace JPH;
struct Layers final:BroadPhaseLayerInterface {
    uint GetNumBroadPhaseLayers()const override{return 2;}
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer)const override{return BroadPhaseLayer(uint8(layer));}
#if defined(JPH_EXTERNAL_PROFILE)||defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer)const override{return "test";}
#endif
};
struct BroadFilter final:ObjectVsBroadPhaseLayerFilter {bool ShouldCollide(ObjectLayer a,BroadPhaseLayer b)const override{return a!=0||b.GetValue()!=0;}};
struct PairFilter final:ObjectLayerPairFilter {bool ShouldCollide(ObjectLayer a,ObjectLayer b)const override{return a!=0||b!=0;}};
struct Contacts final:ContactListener {
    std::atomic<unsigned> count{0};
    void OnContactAdded(const Body&,const Body&,const ContactManifold&,ContactSettings&)override{++count;}
};
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
float simulate(int workers){
    Layers layers;BroadFilter broad;PairFilter pairs;Contacts contacts;
    PhysicsSystem world;world.Init(128,0,256,128,layers,broad,pairs);world.SetContactListener(&contacts);
    TempAllocatorImpl temp(10*1024*1024);JobSystemThreadPool jobs(cMaxPhysicsJobs,cMaxPhysicsBarriers,workers);
    auto& bodies=world.GetBodyInterface();
    BodyCreationSettings floor(new BoxShape(Vec3(10,.5f,10)),RVec3(0,-.5,0),Quat::sIdentity(),EMotionType::Static,0);
    auto floorId=bodies.CreateAndAddBody(floor,EActivation::DontActivate);
    BodyCreationSettings ball(new SphereShape(.25f),RVec3(0,3,0),Quat::sIdentity(),EMotionType::Dynamic,1);
    auto ballId=bodies.CreateAndAddBody(ball,EActivation::Activate);
    auto step=[&](int n){for(int i=0;i<n;++i)check(world.Update(1.f/60,1,&temp,&jobs)==EPhysicsUpdateError::None,"Jolt update error");};
    step(180);check(std::abs(bodies.GetPosition(ballId).GetY()-.25f)<.04f,"gravity/floor collision");check(contacts.count>0,"contact event");
    bodies.AddImpulse(ballId,Vec3(0,300,0));step(15);check(bodies.GetPosition(ballId).GetY()>.5f,"impulse wakes/lifts body");
    bodies.SetLinearVelocity(ballId,Vec3(3,0,0));step(10);check(bodies.GetPosition(ballId).GetX()>.2f,"horizontal velocity");
    bodies.RemoveBody(ballId);bodies.DestroyBody(ballId);
    auto* a=bodies.CreateBody(BodyCreationSettings(new SphereShape(.2f),RVec3(0,5,0),Quat::sIdentity(),EMotionType::Static,0));
    auto* b=bodies.CreateBody(BodyCreationSettings(new SphereShape(.2f),RVec3(2,5,0),Quat::sIdentity(),EMotionType::Dynamic,1));
    bodies.AddBody(a->GetID(),EActivation::DontActivate);bodies.AddBody(b->GetID(),EActivation::Activate);
    FixedConstraintSettings fixed;fixed.mAutoDetectPoint=true;Ref<Constraint> joint=fixed.Create(*a,*b);world.AddConstraint(joint);
    bodies.AddImpulse(b->GetID(),Vec3(100,200,100));step(120);const auto distance=(bodies.GetPosition(b->GetID())-bodies.GetPosition(a->GetID())).Length();check(std::abs(distance-2)<.04f,"fixed joint drift");
    world.RemoveConstraint(joint);joint=nullptr;for(auto id:{a->GetID(),b->GetID(),floorId}){bodies.RemoveBody(id);bodies.DestroyBody(id);}
    std::cout<<"PASS Jolt workers="<<workers<<" gravity contacts impulses fixed_joint dt=1/60\n";return distance;
}
}
int main(){try{JPH::RegisterDefaultAllocator();JPH::Factory::sInstance=new JPH::Factory;JPH::RegisterTypes();
    const auto single=simulate(0),dual=simulate(1);check(std::abs(single-dual)<.01f,"worker-count dependent physics");JPH::UnregisterTypes();delete JPH::Factory::sInstance;JPH::Factory::sInstance=nullptr;return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
