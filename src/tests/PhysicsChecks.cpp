#include "PhysicsChecks.h"
#include "doriax/LightingStyle.h"
#include "doriax/WorldView.h"
#include "client/ClientBridge.h"
#include "subsystem/PhysicsSystem.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <cstdlib>
#include "util/Angle.h"

namespace nc {
namespace {
void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(std::string("physics_check_failed: ") + label);
}
bool near(double a, double b, double epsilon = 0.01) { return std::abs(a - b) <= epsilon; }
PhysicsProperties ball(double mass, double gravity = 0, double friction = 0, double restitution = 1) {
    PhysicsProperties config;
    config.motion = BodyMotion::dynamic;
    config.mass = mass;
    config.gravity = gravity;
    config.friction = friction;
    config.restitution = restitution;
    config.colliders = {{ColliderShape::sphere, {}, {0.5, 0.5, 0.5}}};
    return config;
}
}
void verifyPhysics(WorldView& view) {
    require(view.world_.entities().empty(), "fixtures require an empty game world");
    const auto playerPosition = view.playerBody_->getPosition();
    const auto playerVelocity = view.playerBody_->getLinearVelocity();
    PrefabRegistry prefabs;
    auto add = [&](const char* id, PhysicsProperties config) {
        require(prefabs.add({id, id, config}).empty(), "register test prefab");
    };
    add("check.light", ball(1));
    add("check.heavy", ball(2));
    add("check.rest", ball(1, 1, 0.8, 0));
    add("check.slippery", ball(1, 1, 0, 0));
    auto cylinder = ball(0);
    cylinder.density = 40;
    cylinder.colliders = {{ColliderShape::cylinder, {}, {0.4, 0.6, 0.4}}};
    add("check.cylinder", cylinder);
    auto compound = ball(0);
    compound.colliders = {{ColliderShape::box, {-0.35, 0, 0}, {0.3, 0.4, 0.5}},
        {ColliderShape::box, {0.35, 0, 0}, {0.3, 0.4, 0.5}}};
    add("check.compound", compound);
    auto kinematic = ball(1);
    kinematic.motion = BodyMotion::kinematic;
    kinematic.colliders = {{ColliderShape::box, {}, {0.5, 0.5, 0.5}}};
    add("check.kinematic", kinematic);
    auto staticBox = kinematic;
    staticBox.motion = BodyMotion::staticBody;
    add("check.static", staticBox);
    World world(prefabs);
    world.attachPhysics(view.physics_);
    bool runController = false;
    double stepMilliseconds = 0, maxStepMilliseconds = 0;
    unsigned stepCount = 0;
    auto step = [&](int count) {
        for (int i = 0; i < count; ++i) {
            // The exact same PhysicsSystem::fixedUpdate used by Engine. No custom simulation.
            if (runController) view.fixedUpdatePlayer(1.0f / 60.0f);
            else view.physics_.prepareFixedStep();
            const auto start = std::chrono::steady_clock::now();
            view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.0 / 60.0);
            const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            stepMilliseconds += elapsed;
            maxStepMilliseconds = std::max(maxStepMilliseconds, elapsed);
            ++stepCount;
            world.update(1.0 / 60.0);
        }
    };
    auto spawn = [&](const char* id, Position position) {
        const auto result = world.spawn({id, position, "test"});
        require(static_cast<bool>(result), "spawn physics fixture");
        return result.id;
    };
    auto clear = [&] {
        while (!world.entities().empty()) require(world.remove(world.entities().begin()->first) == EntityError::none, "remove fixture");
        require(view.physics_.bodyCount() == 0, "body removal releases resources");
    };
    try {
        // Exercise the real controller and Jolt trajectory, without a low ceiling cutting it short.
        runController = true;
        step(2);
        const float jumpStartY = view.playerBody_->getPosition().y;
        const float standingMass = view.playerMass();
        const float standingHeight = view.playerColliderHeight();
        require(view.jump(), "jump trajectory starts from support");
        int flightSteps = 0, apexStep = 0;
        float peakY = jumpStartY;
        do {
            step(1);
            ++flightSteps;
            peakY = std::max(peakY, view.playerBody_->getPosition().y);
            if (!apexStep && view.playerVerticalSpeed() <= 0) apexStep = flightSteps;
        } while ((!view.isGrounded() || !apexStep) && flightSteps < 180);
        const double riseSeconds = apexStep / 60.0;
        const double fallSeconds = (flightSteps - apexStep) / 60.0;
        require(apexStep > 0 && flightSteps < 180 && riseSeconds > 0.5 && riseSeconds < 0.75
            && peakY - jumpStartY > 1.7 && peakY - jumpStartY < 2.05, "jump rise and height preserved");
        require(fallSeconds > 0.25 && fallSeconds < 0.5 && fallSeconds < riseSeconds * 0.8,
            "descent is faster than rise and lands reliably");
        require(near(view.playerMass(), standingMass, 0.001) && near(view.playerColliderHeight(), standingHeight, 0.001)
            && near(standingMass, 72, 0.01) && near(standingHeight, 1.9, 0.001), "fall fix preserves standing mass and collider");
        std::cout << "[PLAYER] jump_rise_s=" << riseSeconds << " fall_s=" << fallSeconds
            << " height_m=" << peakY - jumpStartY << " mass_kg=" << view.playerMass()
            << " collider_m=" << view.playerColliderHeight() << '\n';
        // Rebuilding the crouch collider while falling must retain the faster gravity.
        runController = false;
        view.playerBody_->setPosition({0, 2.5f, 2.4f});
        view.playerBody_->setLinearVelocity({0, -1, 0});
        view.setCrouched(true);
        step(1);
        require(view.playerVerticalSpeed() < -1.35f && view.playerVerticalSpeed() > -1.5f
            && near(view.playerMass(), 38, 0.01) && near(view.playerColliderHeight(), 1.04, 0.001),
            "crouch preserves falling acceleration and its existing mass and size");
        view.setCrouched(false);
        view.playerBody_->setPosition(playerPosition);
        view.playerBody_->setLinearVelocity(playerVelocity);
        view.playerBody_->setGravityFactor(1);
        view.grounded_ = true;
        view.cameraImpulseVelocity_ = 0;
        view.crouchCameraOffset_ = 0;
        std::cout << "[PLAYER] faster_fall_mass_hitbox_unchanged=ok\n";

        const auto light = spawn("check.light", {-2, 1, -2});
        const auto heavy = spawn("check.heavy", {2, 1, -2});
        require(near(view.physics_.liveMass(light), 1) && near(view.physics_.liveMass(heavy), 2), "effective Jolt mass");
        ClientBridge lua(world);
        require(lua.runText("assert(nc.apply_impulse(1,1,0,0)); assert(nc.apply_impulse(2,1,0,0)); "
            "assert(nc.get_entity(1).motion=='dynamic'); assert(nc.get_entity(2).mass==2); "
            "local v,e=nc.set_velocity(1,51,0,0); assert(v==nil and e=='invalid_velocity')").empty(), "Lua physics authority");
        require(near(world.get(light)->velocity.x, 1) && near(world.get(heavy)->velocity.x, 0.5), "impulse divided by mass");
        step(30);
        require(near(world.get(light)->position.x, -1.5, 0.04), "fixed timestep integration and single authority");
        clear();
        std::cout << "[PHYSICS] mass_impulse_fixed_step=ok\n";

        const auto falling = spawn("check.rest", {-2, 2.2, -2});
        step(20);
        const double expectedFall = 9.81 * (1.0 / 60.0) * (1.0 / 60.0) * 20 * 21 / 2;
        require(near(world.get(falling)->position.y, 2.2 - expectedFall, 0.03)
            && near(world.get(falling)->velocity.y, -9.81 / 3, 0.05), "gravity integrated exactly once");
        clear();
        std::cout << "[PHYSICS] single_gravity_authority=ok\n";

        const double wall = metrics::roomWidth * 0.5;
        const auto wallBall = spawn("check.light", {wall - 0.9, 1.4, -2});
        require(world.setVelocity(wallBall, {5, 0, 0}) == EntityError::none, "set velocity");
        bool reflected = false;
        for (int i = 0; i < 40; ++i) {
            step(1);
            const auto entity = world.get(wallBall);
            require(entity->position.x < wall - 0.2, "wall penetration");
            reflected = reflected || entity->velocity.x < -0.2;
        }
        require(reflected, "sphere reflects from room wall");
        clear();
        std::cout << "[PHYSICS] wall_collision=ok\n";

        const auto ceilingBall = spawn("check.light", {0, metrics::roomHeight - 0.8, -2});
        world.setVelocity(ceilingBall, {0, 4, 0});
        bool ceilingHit = false;
        for (int i = 0; i < 30; ++i) {
            step(1);
            const auto entity = world.get(ceilingBall);
            require(entity->position.y < metrics::roomHeight - 0.2, "ceiling penetration");
            ceilingHit = ceilingHit || entity->velocity.y < -0.2;
        }
        require(ceilingHit, "physical ceiling is five metres high");
        clear();
        std::cout << "[METRES] room_16x16_ceiling_5=ok\n";

        const auto first = spawn("check.light", {-1, 1.4, -2});
        const auto second = spawn("check.light", {0, 1.4, -2});
        world.setVelocity(first, {3, 0, 0});
        step(25);
        require(world.get(second)->velocity.x > 1 && world.get(first)->velocity.x < 1, "dynamic bodies transfer momentum");
        clear();
        std::cout << "[PHYSICS] body_body_collision=ok\n";

        // Include the real controller: it must not erase a physical hit immediately.
        runController = true;
        view.playerBody_->setPosition({0, view.playerColliderHeight() * 0.5f, 1.5f});
        view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        const auto playerBall = spawn("check.heavy", {-1, 0.9, 1.5});
        world.setVelocity(playerBall, {8, 0, 0});
        bool playerHit = false;
        for (int i = 0; i < 25; ++i) {
            step(1);
            playerHit = playerHit || view.playerBody_->getLinearVelocity().x > 0.03;
        }
        require(playerHit && view.playerBody_->getPosition().x > 0.01f, "player receives momentum");
        clear();
        runController = false;
        view.playerBody_->setPosition(playerPosition);
        view.playerBody_->setLinearVelocity(playerVelocity);
        std::cout << "[PHYSICS] player_collision=ok\n";

        const auto moving = spawn("check.kinematic", {-1, 1, -2});
        const auto pushed = spawn("check.light", {0, 1, -2});
        require(world.setVelocity(moving, {2, 0, 0}) == EntityError::none, "kinematic velocity");
        require(world.applyImpulse(moving, {1, 0, 0}) == EntityError::notDynamic, "kinematic impulse rejected");
        step(30);
        require(near(world.get(moving)->position.x, 0, 0.03) && world.get(pushed)->velocity.x > 0.5, "kinematic body pushes dynamic body");
        clear();
        const auto solid = spawn("check.static", {0, 1, -2});
        const auto projectile = spawn("check.light", {-1, 1, -2});
        world.setVelocity(projectile, {4, 0, 0});
        step(20);
        require(world.get(projectile)->velocity.x < -0.2 && near(world.get(solid)->position.x, 0), "static prefab collision");
        require(world.setVelocity(solid, {1, 0, 0}) == EntityError::notMovable, "static velocity rejected");
        clear();
        std::cout << "[PHYSICS] static_kinematic=ok\n";

        const auto cyl = spawn("check.cylinder", {-wall + 2, 1, -2});
        const auto group = spawn("check.compound", {wall - 2, 1, -2});
        require(near(view.physics_.liveMass(cyl), prefabs.find("check.cylinder")->physics.mass), "cylinder volume and density");
        require(near(view.physics_.liveMass(group), 4.8), "compound uses sum of shape volumes");
        world.setVelocity(cyl, {-5, 0, 0});
        world.setVelocity(group, {5, 0, 0});
        bool cylinderHit = false, compoundHit = false;
        for (int i = 0; i < 50; ++i) {
            step(1);
            cylinderHit = cylinderHit || world.get(cyl)->velocity.x > 0.1;
            compoundHit = compoundHit || world.get(group)->velocity.x < -0.1;
            require(world.get(cyl)->position.x > -wall + 0.15 && world.get(group)->position.x < wall - 0.1, "non-sphere bounds");
        }
        require(cylinderHit && compoundHit, "cylinder and compound collide with walls");
        clear();
        std::cout << "[PHYSICS] cylinder_compound_geometry=ok\n";

        const auto resting = spawn("check.rest", {-2, 0.3, -2});
        step(360);
        require(world.get(resting)->sleeping && near(world.get(resting)->position.y, 0.25, 0.03), "floor and sleep");
        require(world.wake(resting) == EntityError::none && !world.get(resting)->sleeping, "explicit wake");
        world.applyImpulse(resting, {0, 1, 0});
        step(5);
        require(world.get(resting)->position.y > 0.27 && !world.get(resting)->sleeping, "impulse wakes body");
        require(world.setPosition(resting, {-2, 1, -2}) == EntityError::none, "teleport");
        step(1);
        require(world.get(resting)->position.y > 0.9 && near(world.get(resting)->velocity.x, 0), "teleport retained by transform sync");
        clear();
        const auto sticky = spawn("check.rest", {-2, 0.26, -2});
        const auto slippery = spawn("check.slippery", {-2, 0.26, 0});
        world.setVelocity(sticky, {2, 0, 0});
        world.setVelocity(slippery, {2, 0, 0});
        step(30);
        require(world.get(sticky)->velocity.x < world.get(slippery)->velocity.x - 0.1, "material friction");
        clear();
        std::cout << "[PHYSICS] floor_friction_sleep_wake_teleport_removal=ok\n";

        // Supporting a player on a prefab must allow jumping, rather than checking only y=0.
        const auto support = spawn("check.static", {0, 0.25, 1.5});
        view.playerBody_->setPosition({0, 1.4f, 1.5f});
        view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        step(10);
        require(view.jump(), "jump from prefab support");
        world.remove(support);
        clear();
        view.playerBody_->setPosition(playerPosition);
        view.playerBody_->setLinearVelocity(playerVelocity);
        view.grounded_ = true;
        view.cameraImpulseVelocity_ = 0;
        view.cameraImpulseOffset_ = 0;
        view.gaitBlend_ = 0;
        view.crouchCameraOffset_ = 0;
        view.updateCamera();
        const auto eye = view.camera_.getPosition();
        const auto bodyPosition = view.playerBody_->getPosition();
        require(near(eye.y - (bodyPosition.y - view.playerColliderHeight() * 0.5f), metrics::standingEyeHeight, 0.0001),
            "standing eyes are at the pyramid head centre");
        const auto& floor = view.room_[0]->getBody3D().getComponent<doriax::Body3DComponent>().shapes[0];
        require(near(floor.width, 16) && near(floor.depth, 16), "room has one chunk floor area");
        std::cout << "[METRES] standing_camera_head_centre=ok\n";
        // Exercise the generic region API against real Jolt raycasts. Replacing a
        // batch must remove its old collider, including the newly opened passage.
        StaticRegion region;region.id="physics_region";region.boxes={{ColliderShape::box,{30,1,0},{3,2,.2}}};
        require(view.setRegion("test",region),"create merged region");
        require(view.raycastFrom({30,1,3},{0,0,-1},6).hit,"region collider blocks real ray");
        region.boxes={{ColliderShape::box,{29,1,0},{1,2,.2}},{ColliderShape::box,{31,1,0},{1,2,.2}}};
        require(view.setRegion("test",region),"replace only edited region");
        require(!view.raycastFrom({30,1,3},{0,0,-1},6).hit&&view.raycastFrom({29,1,3},{0,0,-1},6).hit,"actual gap is open and adjacent furniture remains solid");
        require(view.removeRegion("test",region.id)&&!view.raycastFrom({29,1,3},{0,0,-1},6).hit,"region cleanup removes Jolt body");
        region.boxes.clear();for(int i=0;i<256;++i)region.boxes.push_back({ColliderShape::box,{40.+(i%16)*.7,1,40.+(i/16)*.7},{.3,2,.3}});
        require(view.setRegion("test",region),"full-capacity static region fixture");
        for(int i=0;i<256;++i)require(view.raycastFrom({40.+(i%16)*.7,1,40.4+(i/16)*.7},{0,0,-1},.8).hit,"all 256 region boxes survive raw mesh capacity limits");
        view.removeRegion("test",region.id);std::cout<<"[WORLD_REGION] all_256_boxes_native_collision=PASS\n";
        StaticRegion surface;surface.id="smooth_surface";
        for(int x=0;x<16;++x)for(int z=0;z<16;++z){
            const auto point=[](double x,double z){return Position{30+x*.5,1+x*.025,30+z*.5};};
            const auto a=point(x,z),b=point(x,z+1),c=point(x+1,z+1),d=point(x+1,z);
            surface.triangles.push_back({a,b,c});surface.triangles.push_back({a,c,d});
        }
        require(view.setRegion("test",surface),"full-capacity continuous collision surface");
        for(int x=0;x<16;++x)for(int z=0;z<16;++z){
            const auto hit=view.raycastFrom({30+(x+.5)*.5,4,30+(z+.5)*.5},{0,-1,0},4);
            require(hit.hit&&near(hit.position.y,1+(x+.5)*.025,.002)&&hit.normal.y>.99,"all surface partitions preserve slope and height");
        }
        require(!view.spherecastFrom({30.1,1.38,34},{1,.05,0},7.7,.3).hit,"player-sized sweep crosses surface seams without invisible box walls");
        view.playerBody_->setPosition({34,2.16f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        step(15);
        require(view.jump(),"standing jump on a continuous slope");
        require(!view.jump(),"jump cannot be repeated while ascending");
        view.playerBody_->setPosition({34,2.16f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        step(15);
        view.playerBody_->setLinearVelocity({6,.3f,0});
        require(view.jump(),"jump while walking uphill must accept upward tangent velocity");
        view.playerBody_->setPosition({29.9f,1.9335f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        require(view.jump(),"capsule edge support allows jumping when the centre ray misses the ledge");
        view.setCrouched(true);
        view.playerBody_->setPosition({29.9f,1.9335f-(1.9f-view.playerColliderHeight())*.5f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        require(view.jump(),"crouched capsule edge support allows jumping");
        view.setCrouched(false);
        view.playerBody_->setPosition({34,3.16f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        require(!view.jump(),"airborne player cannot jump without nearby support");
        StaticRegion supportWall;supportWall.id="support_wall";supportWall.boxes={{ColliderShape::box,{45.5,2,34},{.5,4,3}}};
        require(view.setRegion("test",supportWall),"wall beside airborne player fixture");
        view.playerBody_->setPosition({45,2,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        require(!view.jump(),"side wall contact must not count as ground");
        view.removeRegion("test",supportWall.id);
        StaticRegion traction;traction.id="idle_traction";
        const Position ta{50,1,30},tb{50,1,38},tc{58,3.56,38},td{58,3.56,30};
        traction.triangles={{ta,tb,tc},{ta,tc,td}};
        require(view.setRegion("test",traction),"stair-grade resting slope fixture");
        const auto savedCursor=view.cursorFree_;const auto savedManual=view.manualController_;
        view.cursorFree_=true;view.manualController_=false;runController=true;
        for(bool low:{false,true}){
            view.setCrouched(low);
            view.playerBody_->setPosition({54,2.28f+view.playerColliderHeight()*.5f+.03f,34});
            view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);step(60);
            const auto rest=view.playerBody_->getPosition();step(600);
            const auto end=view.playerBody_->getPosition();
            require((end-rest).length()<.025f,"standing/crouched player does not drift down stair-grade slopes for ten seconds");
            require(view.isGrounded(),"slope traction retains actual support");
        }
        view.setCrouched(false);
        require(view.jump(),"rest traction allows immediate takeoff");
        const auto takeoff=view.playerBody_->getPosition();step(12);
        require(view.playerBody_->getPosition().y>takeoff.y+.5f,"rest traction does not pin a jumping capsule");
        view.playerBody_->setPosition({54,3.26f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);step(60);
        const auto beforeImpulse=view.playerBody_->getPosition();view.impulsePlayer({view.playerMass()*8,0,0});step(6);
        require(view.playerBody_->getPosition().x>beforeImpulse.x+.3f,"fast external impulses are not cancelled by rest traction");
        view.playerBody_->setPosition({54,3.26f,34});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
        view.manualController_=true;const auto beforeSlide=view.playerBody_->getPosition();step(30);
        require(view.playerBody_->getPosition().x<beforeSlide.x-.1f,"manual mod controller keeps intentional slope sliding");
        view.manualController_=savedManual;view.cursorFree_=savedCursor;runController=false;
        view.removeRegion("test",traction.id);
        std::cout<<"[PLAYER_TRACTION] standing_crouched_10s_no_drift_jump_impulse_manual_slide=PASS\n";
        view.playerBody_->setPosition(playerPosition);view.playerBody_->setLinearVelocity(playerVelocity);
        view.removeRegion("test",surface.id);
        require(!view.raycastFrom({34,4,34},{0,-1,0},3.5).hit,"surface cleanup removes its native bodies");
        std::cout<<"[WORLD_REGION] smooth_surface_512_triangles_no_step_walls=PASS\n";
        std::cout<<"[PLAYER_SUPPORT] slope_uphill_ledge_crouch_no_air_jump=PASS\n";
        for(std::size_t i=0;i<worldRegionLimit;++i){region.id="capacity_"+std::to_string(i);require(view.setRegion("test",region),"extended region capacity with two compound bodies per region");}
        region.id="capacity_overflow";require(!view.setRegion("test",region),"region capacity remains bounded");
        require(view.raycastFrom({50.5,1,50.9},{0,0,-1},.8).hit,"last collider remains physical at the extended capacity");
        for(std::size_t i=0;i<worldRegionLimit;++i)view.removeRegion("test","capacity_"+std::to_string(i));
        std::cout<<"[WORLD_REGION] bounded_128_regions_256_compound_bodies=PASS\n";
        WorldEnvironment environment;environment.replaceRoom=false;
        require(view.setEnvironment("test",&environment),"acquire generic atmosphere");
        require(!view.setEnvironment("other",&environment),"another mod cannot replace owned atmosphere");
        require(view.teleportPlayer("test",{0,.03,2.4}),"teleport to actual support");
        const auto seat=view.world_.spawn({"check.render_box",{0,.3,1.2},"test"});require(bool(seat),"anchor fixture");
        require(view.anchorPlayer("test",seat.id,{0,.68,0},.95),"anchor to own physical object");view.updateCamera();
        require(near(view.playerContext().eye.y,.3+.68+.95,.001),"seated camera uses specified eye height");
        require(view.anchorPlayer("test",0,{},.95),"find safe place beside the seat");
        require(!view.playerBody_->isSensor(),"standing restores physical player collision");
        view.world_.remove(seat.id);require(!view.shiftOrigin("test",{256,0,0}),"origin translation requires a replaced room");require(view.setEnvironment("test",nullptr),"release atmosphere");
        environment.replaceRoom=true;require(view.setEnvironment("test",&environment),"acquire free world coordinate frame");
        region.boxes={{ColliderShape::box,{300,1,0},{1,2,.2}}};require(view.setRegion("test",region),"floating origin region fixture");
        const auto traveller=view.world_.spawn({"check.render_box",{300,2,2},"test"});require(bool(traveller),"floating origin moving fixture");
        view.world_.setVelocity(traveller.id,{4,2,-3});view.playerBody_->setPosition({300,1,3});view.playerBody_->setLinearVelocity({12,3,-2});view.updateCamera();
        const auto facing=view.yaw_;const auto eyeBefore=view.camera_.getPosition();
        require(!view.shiftOrigin("other",{256,0,0}),"foreign mod cannot shift a world frame");
        require(view.shiftOrigin("test",{256,0,0}),"shift local scene coordinates");view.world_.update(0);
        const auto moved=view.world_.get(traveller.id);const auto velocity=view.playerBody_->getLinearVelocity();
        require(moved&&near(moved->position.x,44)&&near(moved->velocity.x,4)&&near(moved->velocity.y,2),"Jolt object translation preserves velocity");
        require(near(view.playerBody_->getPosition().x,44)&&near(velocity.x,12)&&near(velocity.y,3)&&near(velocity.z,-2)&&near(view.yaw_,facing)&&near(view.camera_.getPosition().x,eyeBefore.x-256),"player camera and momentum survive origin translation");
        require(view.raycastFrom({44,1,3},{0,0,-1},6).hit,"translated static region remains in the real broad phase");
        view.playerBody_->setPosition({44,-72,3});view.updatePlayer(0);require(near(view.playerBody_->getPosition().y,-72),"a custom world supports negative floor coordinates without the room rescue teleport");
        const auto border=view.world_.spawn({"check.render_box",{-900,2,2},"test"});require(bool(border),"atomic translation fixture");
        require(!view.shiftOrigin("test",{256,0,0})&&near(view.playerBody_->getPosition().x,44)&&near(view.world_.get(traveller.id)->position.x,44),"invalid translation rejects before changing any body");
        view.world_.remove(border.id);view.world_.remove(traveller.id);view.removeRegion("test",region.id);require(view.setEnvironment("test",nullptr),"restore original room after origin checks");
        std::cout<<"[WORLD_ORIGIN] jolt_camera_momentum_atomic_validation=PASS\n";
        view.playerBody_->setPosition(playerPosition);view.playerBody_->setLinearVelocity(playerVelocity);view.updateCamera();
        std::cout<<"[WORLD_EXTENSION] real_jolt_region_hole_cleanup_anchor_safe_stand=PASS\n";
        view.world_.update(0);
        world.detachPhysics();
        std::cout << "[METRICS] fixture_physics_steps=" << stepCount << " mean_ms="
            << stepMilliseconds / stepCount << " max_ms=" << maxStepMilliseconds << '\n';
        std::cout << "[PHYSICS] prefab_support_jump=ok\n[PHYSICS] stage_I=PASS\n";
    } catch (...) {
        world.detachPhysics();
        view.playerBody_->setPosition(playerPosition);
        view.playerBody_->setLinearVelocity(playerVelocity);
        throw;
    }
}
void verifySessionWorld(WorldView& view,RoomOptions room,double sensitivity) {
    if(std::getenv("NC_SHADOWS_OFF"))view.ceilingLight_->setShadows(false); // Isolated render A/B, never a player setting.
    require(view.room_.size()==(room.ceiling?6u:5u),"session ceiling creates/removes actual room body");
    require(near(view.room_.front()->getBody3D().getPosition().y,-.08),"session floor position");
    require(near(view.room_.back()->getBody3D().getPosition().x,room.x*.5+.08),"session X changes real wall");
    const auto south=room.ceiling?3u:2u;
    require(near(view.room_[south]->getBody3D().getPosition().z,room.z*.5+.08),"session Z changes real wall");
    if(room.ceiling)require(near(view.room_[1]->getBody3D().getPosition().y,room.y+.08),"session Y changes real ceiling");
    require(bool(view.sky_)==!room.ceiling,"sky follows ceiling option");
    require(view.ceilingLight_&&view.ceilingLight_->getType()==(room.ceiling?doriax::LightType::SPOT:doriax::LightType::DIRECTIONAL),"open session has real directional sunlight");
    require(view.lightFixture_.size()==(room.ceiling?2u:0u),"no floating ceiling fixture outdoors");
    if(!room.ceiling){const auto d=view.ceilingLight_->getDirection();const auto degrees=std::asin(-d.y)*180/3.14159265f;require(near(degrees,std::array<float,3>{12,75,25}.at(room.sunPreset),.01),"saved sun inclination reaches renderer");}
    require(near(view.mouseSensitivity,.003*sensitivity,.00001),"saved sensitivity reaches camera");
    const auto& entities = view.world_.entities();
    const auto bodies = std::count_if(entities.begin(), entities.end(),
        [](const auto& entry) { return entry.second.physics.enabled; });
    require(view.physics_.bodyCount()==static_cast<std::size_t>(bodies),"restored physical objects attached to Jolt");
    std::cout<<"[SESSION_TEST] actual_room_ceiling_sensitivity_bodies=ok\n";
}
void verifyStationaryJump(WorldView& view,int frame){
    if(!std::getenv("NC_MOVEMENT_JUMP_CHECK"))return;
    static double start=0,peak=0,elapsed=0;static bool landed=false,reported=false;
    if(frame==200){start=view.playerContext().feet.y;peak=start;
        require(view.isGrounded(),"stationary jump starts grounded");
        require(view.jump(),"ordinary controller accepts jump");view.setCursorFree(true);landed=false;elapsed=0;reported=false;}
    if(frame>200&&!reported){elapsed+=doriax::Engine::getDeltatime();peak=std::max(peak,view.playerContext().feet.y);
        if(peak-start>1.5&&view.isGrounded()&&std::abs(view.playerContext().feet.y-start)<.12)landed=true;}
    // Count simulated time: a faster renderer must not shorten the jump test.
    if(!reported&&elapsed>=1.2){reported=true;require(peak-start>1.5,"ordinary jump reaches expected height");
        std::cout<<"[MOVEMENT_JUMP_STATE] feet="<<view.playerContext().feet.y<<" start="<<start<<" grounded="<<view.isGrounded()<<" peak="<<peak<<" landed="<<landed<<"\n";
        require(landed,"ordinary jump returns to support");
        std::cout<<"[MOVEMENT_JUMP] feet_y="<<start<<" rise="<<peak-start<<" landed=1\n";}
}
void verifyShadowStability(WorldView& view,int frame){
    if(!std::getenv("NC_SHADOW_STABILITY"))return;
    require(bool(view.sunShadow_)&&view.ceilingLight_->getType()==doriax::LightType::DIRECTIONAL,"shadow stability requires outdoor session");
    const auto& light=view.ceilingLight_->getComponent<doriax::LightComponent>();
    require(light.numShadowCascades==1,"fixed volume must not switch camera cascades");
    static doriax::Matrix4 baseline,cameraBaseline;static double maxDelta=0;static bool cameraChanged=false;
    if(frame==10){baseline=light.cameras[0].lightViewProjectionMatrix;cameraBaseline=view.camera_.getComponent<doriax::CameraComponent>().viewProjectionMatrix;}
    if(frame>10){
        const auto matrix=light.cameras[0].lightViewProjectionMatrix;
        const auto camera=view.camera_.getComponent<doriax::CameraComponent>().viewProjectionMatrix;
        for(int col=0;col<4;++col)for(int row=0;row<4;++row){maxDelta=std::max(maxDelta,double(std::abs(matrix[col][row]-baseline[col][row])));cameraChanged|=std::abs(camera[col][row]-cameraBaseline[col][row])>.0001f;}
        require(maxDelta<1e-7,"sun shadow projection swims with camera movement");
        for(float x:{-view.roomHalfWidth,view.roomHalfWidth})for(float y:{0.f,view.roomHeight})for(float z:{-view.roomHalfDepth,view.roomHalfDepth}){
            const auto clip=matrix*doriax::Vector4(x,y,z,1);require(std::abs(clip.x/clip.w)<=1&&std::abs(clip.y/clip.w)<=1&&std::abs(clip.z/clip.w)<=1,"fixed shadow projection clips room");
        }
    }
    // Exercise real camera movement, yaw/pitch and FOV while native rendering runs.
    auto player=view.savePlayer();player.position.x=std::sin(frame*.07)*3;player.position.z=std::cos(frame*.06)*3;
    player.yaw=3.14+std::sin(frame*.045)*.9;player.pitch=std::sin(frame*.04)*.6;view.restorePlayer(player);
    view.camera_.setPerspective(doriax::Angle::degToDefault(float(65+10*std::sin(frame*.025))),960.f/540,.05f,160.f);
    if(frame==100){require(cameraChanged,"shadow stability camera did not move");std::cout<<"[SHADOW_STABILITY] camera_motion_fov_jitter=ok max_matrix_delta="<<maxDelta<<" room_coverage=ok\n";}
}
void addPhysicsRenderFixtures(ModRegistry& mods) {
    auto config = ball(0);
    config.colliders = {{ColliderShape::box, {-0.3, 0, 0}, {0.3, 0.4, 0.3}},
        {ColliderShape::box, {0.3, 0, 0}, {0.3, 0.4, 0.3}}};
    require(mods.prefabs.add({"check.render_box", "Render compound", config}).empty(), "render fixture registry");
    mods.visuals.emplace("check.render_box", PrefabVisual{{
        {VisualShape::box, {-0.3, 0, 0}, {0.3, 0.4, 0.3}, {1, 0.2f, 0.2f}, {}},
        {VisualShape::box, {0.3, 0, 0}, {0.3, 0.4, 0.3}, {0.2f, 1, 0.2f}, {}}}, {}});
    config.colliders = {{ColliderShape::cylinder, {}, {0.4, 0.6, 0.4}}};
    require(mods.prefabs.add({"check.render_cylinder", "Render cylinder", config}).empty(), "render fixture registry");
    mods.visuals.emplace("check.render_cylinder", PrefabVisual{{
        {VisualShape::cylinder, {}, {0.4, 0.6, 0.4}, {0.2f, 0.6f, 1}, {}}}, {}});
}
void addLightingRenderFixtures(ModRegistry& mods){
    for(const auto& item:std::vector<std::pair<std::string,Position>>{{"check.shadow_cube",{1,1,1}},{"check.shadow_pillar",{1,3,1}},{"check.shadow_plate",{2.4,.3,1.6}}}){
        PhysicsProperties body;body.motion=BodyMotion::staticBody;body.colliders={{ColliderShape::box,{},item.second}};
        require(mods.prefabs.add({item.first,"Lighting test occluder",body}).empty(),"lighting fixture registry");
        mods.visuals.emplace(item.first,PrefabVisual{{{VisualShape::box,{},item.second,{.48f,.53f,.59f},{}}},{}});
    }
}
void verifyContactEvents(WorldView& view) {
    auto& world=view.world_;
    require(world.entities().empty(),"contact checks need an empty world");
    view.physics_.takeContacts();
    auto step=[&] {
        view.physics_.prepareFixedStep();
        view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.0/60);
        world.update(1.0/60);
        return view.physics_.takeContacts();
    };
    auto matches=[](const PhysicsContact& c,EntityId id,ContactKind kind) {
        return (c.a.id==id&&c.a.kind==ContactKind::entity&&c.b.kind==kind)
            ||(c.b.id==id&&c.b.kind==ContactKind::entity&&c.a.kind==kind);
    };
    const auto compound=world.spawn({"check.render_box",{-3,.19,-3},"contact_check"}).id;
    int begins=0,ends=0;
    for(int i=0;i<3;++i) for(const auto& c:step()) if(matches(c,compound,ContactKind::floor)) {
        if(c.begin) ++begins;else ++ends;
    }
    require(begins==1,"compound's multiple subshape contacts aggregate to one body begin");
    require(world.setPosition(compound,{-3,2,-3})==EntityError::none,"teleport compound off floor");
    for(int i=0;i<3;++i) for(const auto& c:step()) if(matches(c,compound,ContactKind::floor)&&!c.begin) ++ends;
    require(ends==1,"compound ends once when final floor contact disappears");
    world.remove(compound);view.physics_.takeContacts();
    const auto ballId=world.spawn({"event_demo.orb",{7.2,2,-3},"contact_check"}).id;
    world.setVelocity(ballId,{5,0,0});
    bool wallBegin=false,wallEnd=false;
    for(int i=0;i<90;++i) for(const auto& c:step()) if(matches(c,ballId,ContactKind::wall)) {
        wallBegin=wallBegin||c.begin;wallEnd=wallEnd||!c.begin;
    }
    require(wallBegin&&wallEnd,"real Jolt wall begin/end collected between fixed steps");
    world.remove(ballId);view.physics_.takeContacts();
    const auto a=world.spawn({"event_demo.orb",{-4,2,-4},"contact_check"}).id;
    const auto b=world.spawn({"event_demo.orb",{-3.5,2,-4},"other_check"}).id;
    bool touching=false;
    for(const auto& c:step()) if(c.begin&&((c.a.id==a&&c.b.id==b)||(c.a.id==b&&c.b.id==a))) touching=true;
    require(touching,"entity-to-entity contact begins");
    world.remove(a);
    bool removalEnd=false;
    for(const auto& c:view.physics_.takeContacts()) if(!c.begin&&((c.a.id==a&&c.b.id==b)||(c.a.id==b&&c.b.id==a))) removalEnd=true;
    require(removalEnd&&world.get(b).has_value(),"removal synthesizes safe end for surviving body");
    world.remove(b);view.physics_.takeContacts();
    const auto eye=view.camera_.getPosition();
    auto direction=view.camera_.getTarget()-eye;direction.normalize();
    const auto aimed=world.spawn({"event_demo.orb",{eye.x+direction.x*2,eye.y+direction.y*2,eye.z+direction.z*2},"contact_check"}).id;
    view.physics_.prepareFixedStep();
    require(view.interactionTarget()==aimed,"camera ray finds a real mod body within three metres");
    world.setPosition(aimed,{eye.x+direction.x*4,eye.y+direction.y*4,eye.z+direction.z*4});
    view.physics_.prepareFixedStep();
    require(view.interactionTarget()==0,"interaction ray respects three metre reach");
    world.remove(aimed);view.physics_.takeContacts();
    require(world.entities().empty()&&view.physics_.bodyCount()==0,"contact fixtures completely removed");
    std::cout<<"[EVENT_PHYSICS] compound_aggregation_wall_begin_end_entity_removal=ok\n[EVENT_PHYSICS] camera_ray_interaction_range=ok\n";
}
void verifyRoomGraphics(WorldView& view) {
    require(view.physics_.bodyCount() == view.world_.entities().size()
        && view.objects_.size() == view.world_.entities().size(), "mod bodies and visuals match live world after cleanup");
    require(view.scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D()->GetNumBodies()
        == view.world_.entities().size() + view.room_.size() + 1, "actual Jolt body count has no retired mod bodies");
    std::cout << "[MOD_RESOURCE] world=" << view.world_.entities().size()
        << " physics=" << view.physics_.bodyCount() << " rendered=" << view.objects_.size() << '\n';
    require(view.scene_.getComponentArray<doriax::LightComponent>()->size() == 1
        && view.ceilingLight_ && view.ceilingLight_->getType() == doriax::LightType::SPOT
        && view.ceilingLight_->isShadows(), "one real ceiling spot with shadows");
    const auto& light = view.ceilingLight_->getComponent<doriax::LightComponent>();
    require(light.shadowMapIndex >= 0 && view.ready(), "live shadow atlas and GPU pipelines ready");
    const auto colour = view.ceilingLight_->getColor();
    const auto expected = balancedLighting() ? doriax::Vector3{1.f,.963f,.89f} : doriax::Vector3{.8f,.88f,1.f};
    require(std::abs(colour.x-expected.x)<.002f && std::abs(colour.y-expected.y)<.002f
        && std::abs(colour.z-expected.z)<.002f, "ceiling light must match the selected colour profile");
    const auto source = view.ceilingLight_->getPosition();
    auto coneCosAtWall = [&](float height) {
        const float down = source.y - height;
        const float half=std::max(view.roomHalfWidth,view.roomHalfDepth);
        return down / std::sqrt(half*half + down * down);
    };
    require(coneCosAtWall(view.roomHeight*.2f) > light.innerConeCos && coneCosAtWall(view.roomHeight*.84f) < light.outerConeCos,
        "direct light covers lower wall and excludes upper band");
    const float farthest=std::sqrt(source.y*source.y+view.roomHalfWidth*view.roomHalfWidth+view.roomHalfDepth*view.roomHalfDepth);
    require(view.ceilingLight_->getRange()>farthest&&view.ceilingLight_->getCameraFar()>=view.ceilingLight_->getRange(),"light and shadow reach all floor corners for this room size");
    require(view.ceilingLight_->getBias()<=.004f,"shadow depth bias remains bounded");
    require(view.room_.size() == (view.roomOptions_.ceiling?6u:5u) && view.lightFixture_.size() == 2, "room and one lamp fixture");
    for (auto& surface : view.room_) {
        const auto material = surface->getMaterial();
        require(material.metallicFactor == 0 && material.roughnessFactor > 0.9f
            && material.baseColorTexture.getWidth() > 0 && material.baseColorTexture.getHeight() > 0
            && material.baseColorTexture.getWrapU() == doriax::TextureWrap::REPEAT
            && material.baseColorTexture.getWrapV() == doriax::TextureWrap::REPEAT
            && surface->isReceiveLights() && surface->isReceiveShadows() && !surface->isCastShadows(),
            "concrete texture uploaded, matte material lit and shadowed");
    }
    for (const auto& entity : view.objects_)
        for (const auto& part : entity.second)
            require(part->isReceiveLights() && part->isReceiveShadows() && part->isCastShadows(),
                "prefab casts real shadows onto concrete receivers");
    std::cout << "[GRAPHICS] single_spot_shadow_atlas_textured_concrete=ok\n";
    std::cout<<"[LIGHTING] room="<<view.roomHalfWidth*2<<"x"<<view.roomHeight<<"x"<<view.roomHalfDepth*2
        <<" range="<<view.ceilingLight_->getRange()<<" intensity="<<view.ceilingLight_->getIntensity()<<" bias="<<view.ceilingLight_->getBias()<<" shadow_slot="<<light.shadowMapIndex<<'\n';
}
void spawnPhysicsRenderFixtures(WorldView& view) {
    for (const auto& definition : {std::make_pair("check.render_box", Position{-1.5, 1.3, -1}),
        std::make_pair("check.render_cylinder", Position{1.5, 1.3, -1})}) {
        const auto result = view.world_.spawn({definition.first, definition.second, "test"});
        require(static_cast<bool>(result), "render fixture spawn");
        const auto entity = view.world_.get(result.id);
        view.physics_.remove(result.id);
        view.physics_.create(result.id, entity->physics,
            PhysicsState{definition.second, {}, {}, {0.9238795325, 0, 0, 0.3826834324}});
    }
    view.world_.update(0);
}
void verifyPhysicsRendering(WorldView& view) {
    unsigned checked = 0;
    for (const auto& pair : view.world_.entities()) {
        const auto& entity = pair.second;
        if (entity.prefabId.rfind("check.render_", 0) != 0) continue;
        const auto& shapes = view.objects_.at(pair.first);
        const auto& parts = view.mods_.visuals.at(entity.prefabId).parts;
        const auto pose = view.physics_.read(pair.first);
        require(std::abs(pose.rotation[3]) > 0.1, "test includes nonidentity physical rotation");
        const doriax::Quaternion rotation(static_cast<float>(pose.rotation[0]), static_cast<float>(pose.rotation[1]),
            static_cast<float>(pose.rotation[2]), static_cast<float>(pose.rotation[3]));
        for (std::size_t i = 0; i < shapes.size(); ++i) {
            const auto offset = rotation * doriax::Vector3(static_cast<float>(parts[i].offset.x),
                static_cast<float>(parts[i].offset.y), static_cast<float>(parts[i].offset.z));
            const auto p = shapes[i]->getPosition();
            const auto q = shapes[i]->getRotation();
            require(near(p.x, pose.position.x + offset.x) && near(p.y, pose.position.y + offset.y)
                && near(p.z, pose.position.z + offset.z) && near(q.z, pose.rotation[3]), "render follows physical pose and rotated offsets");
        }
        ++checked;
    }
    require(checked == 2 && view.ready(), "rotated compound/cylinder GPU resources ready");
    // Use the actual view, cached meshes and active physical bodies to test chunk transitions.
    EntityId fixture = 0;
    for (const auto& pair : view.world_.entities())
        if (pair.second.prefabId == "check.render_box") fixture = pair.first;
    require(fixture != 0, "chunk render fixture");
    const auto original = view.world_.get(fixture)->position;
    const auto cameraPosition = view.camera_.getPosition();
    const auto bodyCount = view.physics_.bodyCount();
    const auto originalVisible = view.visibleEntities();
    view.setRenderDistanceChunks(0);
    view.sync(view.world_);
    const auto nearbyVisible = view.visibleEntities();
    view.world_.setPosition(fixture, {9, original.y, original.z});
    view.sync(view.world_);
    require(!view.objects_.at(fixture)[0]->isVisible() && view.visibleEntities() + 1 == nearbyVisible,
        "outside chunk is hidden from rendering");
    require(view.physics_.bodyCount() == bodyCount && view.world_.get(fixture).has_value(),
        "render culling preserves physics and authority");
    view.camera_.setPosition({16, cameraPosition.y, 0});
    view.sync(view.world_);
    require(view.objects_.at(fixture)[0]->isVisible() && !view.room_[0]->isVisible(),
        "camera crossing chunk restores mesh and hides remote room");
    view.camera_.setPosition(cameraPosition);
    // Origin in chunk 1, but its rotated visual bounds overlap chunk 0: keep the whole object.
    view.world_.setPosition(fixture, {8.05, original.y, original.z});
    view.sync(view.world_);
    require(view.objects_.at(fixture)[0]->isVisible(), "rotated multipart object crosses chunk edge");
    view.world_.setPosition(fixture, original);
    view.setRenderDistanceChunks(metrics::defaultRenderRadiusChunks);
    view.sync(view.world_);
    require(view.visibleEntities() == originalVisible && view.room_[0]->isVisible(), "chunk test restores gameplay view");
    std::cout << "[CHUNKS] culling_crossing_bounds_physics_preserved=ok\n";
    std::cout << "[PHYSICS] rotated_compound_cylinder_render=ok\n";
}
}
