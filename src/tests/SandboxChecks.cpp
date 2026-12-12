#include "PhysicsChecks.h"
#include "client/ClientBridge.h"
#include "doriax/WorldView.h"
#include "doriax/WorldGIRender.h"
#include "subsystem/PhysicsSystem.h"
#include "subsystem/ActionSystem.h"
#include "util/Angle.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace nc {
void verifySandbox(WorldView& view){
    auto require=[](bool ok,const char* label){if(!ok)throw std::runtime_error(std::string("sandbox_check_failed: ")+label);};
    require(view.world_.entities().empty(),"empty host scene");const auto original=view.savePlayer();
    const char* ids[]={"playground","interaction","collision"};
    for(int mask=1;mask<8;++mask){
        view.physics_.takeContacts();World world(view.mods_.prefabs);world.attachPhysics(view.physics_);ClientBridge bridge(world);
        bridge.setGameplayHost({[&]{return view.playerContext();},[&](double d){return view.raycast(d);},[&](Position p){view.impulsePlayer(p);},[](const std::string&) {}});
        auto resetPlayer=[&](double x=0,double z=3,bool crouch=false){view.restorePlayer({{x,crouch?.52:.95,z},3.14159265,0,crouch});view.physics_.prepareFixedStep();};
        auto step=[&](int n){for(int i=0;i<n;++i){bridge.fixedUpdate(1.0/60);view.physics_.prepareFixedStep();view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.0/60);world.update(1.0/60);bridge.update(1.0/60);}};
        auto press=[&](const char* key){if(std::string(key)=="F"){bridge.callAction("use");return;}bridge.keyEvent(key,true);bridge.keyEvent(key,false);};
        auto last=[&](const std::string& prefab){EntityId id=0;for(const auto& e:world.entities())if(e.second.prefabId==prefab)id=e.first;return id;};
        resetPlayer();
        for(int i=0;i<3;++i)if(mask&(1<<i)){
            auto mod=std::find_if(view.mods_.ordered.begin(),view.mods_.ordered.end(),[&](const ModManifest& m){return m.id==ids[i];});require(mod!=view.mods_.ordered.end(),"bundled standalone mod exists");
            auto options=validatedOptions(*mod);if(i==2)options["fuse"]=10.0;
            require(bridge.loadMod(mod->id,*mod->files,mod->clientEntry,mod->dependencies,mod->capabilities,options).empty(),"public Lua entry loads");
        }
        if(mask&1){
            resetPlayer(-2);press("P");step(1);require(last("playground.cube")!=0,"P creates cube");
            resetPlayer(0);press("X");press("P");step(1);require(last("playground.ball")!=0,"X selects sphere");
            resetPlayer(2);press("X");press("P");step(1);require(last("playground.cylinder")!=0,"X selects cylinder");
            require(std::abs(world.get(last("playground.cube"))->physics.mass-16)<.01&&std::abs(world.get(last("playground.ball"))->physics.mass-2)<.01,"different actual prefab masses");
        }
        EntityId grabbedTarget=0;
        if(mask&2){
            EntityId target=0;
            if(mask&1)target=last("playground.cube");
            else{resetPlayer();press("K");step(1);target=last("interaction.training_cube");require(target!=0,"standalone training object");}
            // Place an existing target at eye height to exercise the real camera/Jolt ray.
            world.setPosition(target,{-2,1.8,0});world.setVelocity(target,{});resetPlayer(-2,3);view.physics_.prepareFixedStep();
            require(view.raycast(6).entity==target,"real Jolt ray picks target");
            press("H");const auto before=world.get(target)->position;step(8);const auto after=world.get(target)->position;
            require(after.z>before.z+.05,"Lua grab moves body using physical velocity");
            press("J");require(world.get(target)->velocity.z<-5,"Lua throws held body");step(1);
            grabbedTarget=target;
        }
        if(mask&4){
            resetPlayer(-3,3);press("B");step(95);auto charge=last("collision.charge");require(charge!=0,"charge remains until detonation");
            require(world.get(charge)->color[0]>.99&&world.get(charge)->color[1]<.2,"real floor collision arms charge and changes colour");
            world.setPosition(charge,{0,.3,0});world.setVelocity(charge,{});resetPlayer(0,1.5);
            const auto blastTarget=(mask&1)?last("playground.cylinder"):0;
            const auto beforeBlast=blastTarget?world.get(blastTarget)->velocity:Position{};
            press("N");bridge.fixedUpdate(1.0/60);const double standing=view.playerVerticalSpeed();require(!world.get(charge)&&standing>0,"Lua blast removes charge and pushes real player");bridge.update(1.0/60);
            if(blastTarget){auto v=world.get(blastTarget)->velocity;require(std::abs(v.x-beforeBlast.x)+std::abs(v.y-beforeBlast.y)+std::abs(v.z-beforeBlast.z)>1,"blast pushes another mod's real physical prop");}
            resetPlayer(-3,3);press("B");step(1);charge=last("collision.charge");require(charge!=0,"second charge");world.setPosition(charge,{0,.3,0});world.setVelocity(charge,{});resetPlayer(0,1.5,true);
            press("N");bridge.fixedUpdate(1.0/60);const double crouching=view.playerVerticalSpeed();require(crouching>standing,"crouch blast launches player further without changing controller masses");bridge.update(1.0/60);
            std::cout<<"[SANDBOX] standing_crouch_blast="<<standing<<","<<crouching<<'\n';
        }
        if(mask&2){bridge.disableMod("interaction","manual","disabled","sandbox cleanup");if(mask&1)require(world.get(grabbedTarget).has_value(),"tool unload never removes another mod's object");}
        if(mask&1){press("Z");require(!last("playground.cube")&&!last("playground.ball")&&!last("playground.cylinder"),"Z clears own playground props");}
        for(int i=0;i<3;++i)if((mask&(1<<i))&&i!=1)require(bridge.isEnabled(ids[i]),"independent mods stay enabled");
        view.sync(world);bridge.shutdown();view.sync(world);require(world.entities().empty()&&view.physics_.bodyCount()==0&&view.visibleEntities()==0,"all mod bodies and visuals released");
        require(bridge.events().actionCount()==0&&bridge.events().subscriptionCount()==0,"all actions/subscriptions released");world.detachPhysics();view.physics_.takeContacts();
        std::cout<<"[SANDBOX] combination="<<mask<<" public_lua_real_jolt_cleanup=ok\n";
    }
    view.restorePlayer(original);view.physics_.prepareFixedStep();view.physics_.takeContacts();
    std::cout<<"[SANDBOX] stage_V=PASS\n";
}
void verifyUltrakill(WorldView& view){
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(std::string("ultrakill_check_failed: ")+message);};
    const auto original=view.savePlayer();view.restorePlayer({{0,.95,3},3.14159265,0,false});
    World world(view.mods_.prefabs);world.attachPhysics(view.physics_);ClientBridge bridge(world);
    PlayerContext input;std::map<std::string,std::string> texts;std::map<std::string,HudUpdate> hudValues;unsigned readySounds=0;
    auto host=view.gameplayHost();
    host.player=[&]{auto p=view.playerContext();p.primary=input.primary;p.secondary=input.secondary;p.jump=input.jump;p.sprint=input.sprint;p.cursor=input.cursor;p.wish=input.wish;p.crouched=input.crouched||p.crouched;return p;};
    host.label=[&](const std::string& o,const OverlayLabel& l){texts[l.id]=l.text;return view.showLabel(o,l);};
    const auto widgetHost=host.widget;const auto soundHost=host.sound;
    host.widget=[&](const std::string&o,const HudUpdate&u){hudValues[u.id]=u;return widgetHost(o,u);};
    host.sound=[&](const std::string&o,const std::string&p,double volume){if(p=="audio/rail_ready.wav")++readySounds;return soundHost(o,p,volume);};
    bridge.setGameplayHost(std::move(host));
    const auto mod=std::find_if(view.mods_.ordered.begin(),view.mods_.ordered.end(),[](const auto& m){return m.id=="ultrakill";});
    require(mod!=view.mods_.ordered.end(),"mod found");
    auto options=validatedOptions(*mod,{{"difficulty",std::string("violent")},{"enemies",6.0}});
    require(!options.count("difficulty")&&!options.count("enemies"),"old session settings migrate without waves");
    require(bridge.loadMod(mod->id,*mod->files,mod->clientEntry,{},mod->capabilities,options).empty(),"Lua loads");
    require(world.entities().empty()&&view.motionOwner_.empty(),"inactive game untouched");
    require(view.labels_.count("ultrakill:intro")&&view.labels_.at("ultrakill:intro").hold==5,"five second intro");
    for(int i=0;i<99;++i)view.updatePlayer(.05f);require(view.labels_.count("ultrakill:intro"),"hint visible before timeout");
    for(int i=0;i<10;++i)view.updatePlayer(.05f);require(view.labels_.count("ultrakill:intro"),"hint fades");
    for(int i=0;i<17;++i)view.updatePlayer(.05f);require(!view.labels_.count("ultrakill:intro"),"hint removed");
    auto press=[&](const char* key){if(std::string(key)=="F"){bridge.callAction("use");return;}bridge.keyEvent(key,true);bridge.keyEvent(key,false);};
    auto step=[&](int count){for(int i=0;i<count;++i){bridge.fixedUpdate(1./60);view.fixedUpdatePlayer(1.f/60);view.physics_.prepareFixedStep();view.scene_.getSystem<doriax::PhysicsSystem>()->fixedUpdate(1.f/60);world.update(1./60);bridge.update(1./60);view.updatePlayer(1.f/60);require(bridge.isEnabled("ultrakill"),"mode stays within quotas");}};
    press("V");require(view.motionOwner_=="ultrakill"&&view.modSpeed_==8,"mode enables motion");
    require(view.mods_.visuals.at(view.modelPrefab_).viewModel&&view.modelSlots_.count("right"),"textured skinned model replaces RGB mesh");
    require(view.modHuds_.at("ultrakill").size()>=15&&view.manualController_,"mod-owned HUD and exclusive movement controller");
    require(std::none_of(view.modHuds_.at("ultrakill").begin(),view.modHuds_.at("ultrakill").end(),[](const auto&w){return w.layout.id=="weapon_name";}),"no weapon selection text");
    auto scroll=[&](double y){bridge.playerEvent("input:scroll",{{"x",0.0},{"y",y}});bridge.pumpEvents();};
    scroll(-1);require(view.modelSlots_.at("right").prefab=="ultrakill.shotgun","wheel down selects next weapon");
    scroll(1);require(view.modelSlots_.at("right").prefab=="ultrakill.revolver","wheel up selects previous weapon");
    scroll(1);require(view.modelSlots_.at("right").prefab=="ultrakill.railgun","wheel wraps first to last");
    scroll(-1);scroll(-.4);require(view.modelSlots_.at("right").prefab=="ultrakill.revolver","fractional scroll waits for full notch");
    scroll(-.6);require(view.modelSlots_.at("right").prefab=="ultrakill.shotgun","fractional scroll accumulates");
    input.cursor=true;scroll(-1);require(view.modelSlots_.at("right").prefab=="ultrakill.shotgun","cursor mode ignores wheel");input.cursor=false;press("1");
    auto shotAnimation=view.modelSlots_.at("right").model->findAnimation("fire");
    auto actions=view.viewScene_.getSystem<doriax::ActionSystem>();
    for(int i=0;i<3;++i){
        require(view.animateSlot("ultrakill","right","fire"),"shot animation accepted");
        require(shotAnimation.getComponent<doriax::ActionComponent>().timecount==0,"repeated fire resets the actual animation clock");
        actions->updateAnimationPreview(.1,shotAnimation.getEntity());
        require(shotAnimation.getComponent<doriax::ActionComponent>().timecount>.09f,"shot animation advances");
    }
    view.animateSlot("ultrakill","right","idle");
    require(view.sounds_.size()>=7,"mod sound resources preloaded outside Lua time budget");
    require(view.sounds_.count("ultrakill:audio/rail_ready.wav")==1,"rail ready cue loaded into native audio");
    require(!view.changeHealth("other",-20)&&view.changeHealth("ultrakill",-20)&&view.playerContext().health==80&&view.playerContext().hardDamage==7,"health authority and hard damage");
    view.health_=100;view.hardDamage_=0;view.hardDamageDelay_=0;
    view.gaitBlend_=1;view.playerBody_->setLinearVelocity({0,0,-5});view.updateCamera();view.updatePresentation(0);
    const auto grip=view.modelSlots_.at("right").model->getPosition();
    for(float phase:{0.f,1.57079633f,4.71238898f}){
        view.gaitPhase_=phase;view.updateCamera();view.updatePresentation(0);
        require((view.modelSlots_.at("right").model->getPosition()-grip).length()<.0001f,"viewmodel position stays stable across gait phases");
    }
    view.playerBody_->setLinearVelocity({0,0,0});view.gaitBlend_=0;view.updateCamera();
    const auto leanBase=view.camera_.getPosition();
    const auto leanLook=view.camera_.getTarget()-leanBase;
    const auto leanBody=view.playerBody_->getPosition();
    auto leanStep=[&](float side,float front,int frames,float dt){for(int i=0;i<frames;++i)view.updateCameraLean(dt,side,front);view.updateCamera();};
    leanStep(1,0,1,.01f);
    require(view.cameraRoll_>0&&view.cameraRoll_<.1f,"camera roll starts smoothly instead of snapping");
    leanStep(1,0,60,1.f/60);
    const doriax::Vector3 leanRight(-std::cos(view.yaw_),0,std::sin(view.yaw_));
    const float radians=3.14159265f/180;
    require(std::abs(view.cameraRoll_-4.5f*radians)<.001f,"D banks 4.5 degrees right");
    require((view.camera_.getPosition()-leanBase).length()<.001f,"banking leaves eye position unchanged");
    require((view.camera_.getTarget()-view.camera_.getPosition()-leanLook).length()<.001f,"banking preserves aim direction");
    require((view.camera_.getUp()-(doriax::Vector3(0,1,0)*std::cos(4.5f*radians)+leanRight*std::sin(4.5f*radians))).length()<.001f,"camera up vector banks toward D");
    require(std::abs(view.viewCamera_.getUp().x+std::sin(4.5f*radians))<.001f,"weapon camera banks with world camera");
    leanStep(-1,1,60,1.f/60);
    require(std::abs(view.cameraRoll_+3*radians)<.001f,"W+A banks 3 degrees left");
    require((view.playerBody_->getPosition()-leanBody).length()<.001f,"lean leaves Jolt body in place");
    leanStep(1,1,60,1.f/60);
    require(std::abs(view.cameraRoll_-3*radians)<.001f,"W+D banks 3 degrees right");
    leanStep(-1,0,60,1.f/60);require(std::abs(view.cameraRoll_+4.5f*radians)<.001f,"A banks 4.5 degrees left");
    leanStep(0,1,60,1.f/60);require(std::abs(view.cameraRoll_)<.001f,"W alone or opposing strafe keys return camera level");
    view.cameraRoll_=0;leanStep(1,0,6,1.f/30);const float lean30=view.cameraRoll_;
    view.cameraRoll_=0;leanStep(1,0,24,1.f/120);
    require(std::abs(view.cameraRoll_-lean30)<.00001f&&lean30>4.3f*radians,"camera response is fast and frame-rate independent");
    view.cursorFree_=true;leanStep(1,1,60,1.f/60);view.cursorFree_=false;
    require(std::abs(view.cameraRoll_)<.001f,"cursor mode smoothly levels camera");
    view.motionOwner_.clear();leanStep(1,1,60,1.f/60);view.motionOwner_="ultrakill";
    require(std::abs(view.cameraRoll_)<.001f,"base game has no ULTRAKILL strafe roll");
    press("F");require(view.modelSlots_.count("left")&&view.modelSlots_.at("right").prefab=="ultrakill.revolver","independent animated left arm retains right gun");
    step(30);require(view.modelSlots_.count("left")&&view.modelSlots_.at("left").model->getPosition().y>-.1f,"punch keeps its full strike framing");
    step(20);require(view.modelSlots_.count("left")&&view.modelSlots_.at("left").model->getPosition().y< -1.f,"Feedbacker visibly lowers before hiding");
    step(20);require(!view.modelSlots_.count("left"),"left arm hides only after lowering");
    step(600);require(world.entities().empty(),"no enemies or waves spawn after ten seconds");
    view.restorePlayer({{0,.95,3},3.14159265,0,false});view.physics_.prepareFixedStep();
    auto punchTarget=world.spawn({"playground.cube",{0,1.8,1.2},"playground"});require(bool(punchTarget),"punch target");
    press("F");require(world.get(punchTarget.id)&&world.get(punchTarget.id)->health==100&&world.get(punchTarget.id)->velocity.z< -1,"F pushes another mod's prop without damage");
    const auto punchVelocity=world.get(punchTarget.id)->velocity.z;press("F");require(world.get(punchTarget.id)->health==100&&world.get(punchTarget.id)->velocity.z==punchVelocity,"punch cooldown prevents repeated impulses");
    world.remove(punchTarget.id);
    step(40);view.restorePlayer({{0,.95,3},3.14159265,0,false});view.physics_.prepareFixedStep();
    auto flyingTarget=world.spawn({"playground.cube",{0,1.8,1.2},"playground"});require(bool(flyingTarget),"parry target");
    world.setVelocity(flyingTarget.id,{0,0,6});world.update(0);
    require(!world.get(flyingTarget.id)->grounded,"airborne object has no support");press("F");
    require(world.get(flyingTarget.id)&&world.get(flyingTarget.id)->velocity.z< -24&&world.get(flyingTarget.id)->health==100,"Feedbacker redirects flying object without damage");
    world.remove(flyingTarget.id);step(40);
    auto supportedTarget=world.spawn({"playground.cube",{2,.35,1.2},"playground"});require(bool(supportedTarget),"supported target");world.update(0);
    require(world.get(supportedTarget.id)->grounded,"Jolt floor support distinguishes grounded props");world.remove(supportedTarget.id);

    auto edgeTarget=world.spawn({"playground.cube",{2,1.8,0},"playground"});require(bool(edgeTarget),"sphere sweep fixture");
    const auto narrow=view.raycastFrom({2.43,1.8,2},{0,0,-1},4);
    const auto volume=view.spherecastFrom({2.43,1.8,2},{0,0,-1},4,.1);
    require(!narrow.hit&&volume.hit&&volume.entity==edgeTarget.id,"sphere hitbox catches a grazing impact missed by a line ray");
    require(!view.spherecastFrom({2.43,1.8,2},{0,0,-1},4,.1,edgeTarget.id).hit,"sphere query excludes ignored entity");
    world.remove(edgeTarget.id);
    input.sprint=true;input.wish={0,0,-1};step(1);require(view.playerBody_->getLinearVelocity().length()>10,"dash");input.sprint=false;input.wish={};step(15);
    view.restorePlayer({{0,2.4,3},3.14159265,0,false});step(10);input.jump=true;step(1);input.jump=false;
    require(view.playerVerticalSpeed()<0,"double jump removed away from walls");
    for(int i=0;i<4;++i){
        input.jump=false;view.restorePlayer({{view.roomHalfWidth-.4,2.4,3},3.14159265,0,false});view.physics_.prepareFixedStep();step(14);
        require(view.playerContext().wallNormal.x<-.5,"actual Jolt wall proximity");
        input.jump=true;step(1);input.jump=false;
        require(i<3?view.playerVerticalSpeed()>5:view.playerVerticalSpeed()<=0,"three wall jumps allowed, fourth refused");
    }
    view.restorePlayer({{0,.95,3},3.14159265,0,false});step(35);
    require(view.isGrounded(),"landing restores grounded state for wall jump recharge");
    input.crouched=true;input.wish={1,0,0};step(12);input.crouched=false;input.wish={};
    require(!view.particles_.empty(),"yellow sliding sparks emitted");
    require(view.particles_.front().color.x>.9&&view.particles_.front().color.y>.6,"sparks use yellow colour");
    bool slideLine=false,slideDust=false,cameraMotes=false;
    for(const auto& p:view.particles_){if(!p.slide)continue;if(!p.dust){const float halfY=std::tan(doriax::Angle::defaultToRad(view.camera_.getYFov())*.5f);const float ring=std::hypot(p.cameraOffset.x/(p.cameraOffset.z*halfY*view.camera_.getAspect()),p.cameraOffset.y/(p.cameraOffset.z*halfY));require(ring>=.419f&&ring<=.971f,"line spawn ring keeps center clear");require(p.opacity>=.05f&&p.opacity<=.40f&&p.renderAlpha>=0&&p.renderAlpha<=p.opacity+.001f,"each line keeps its sampled opacity");require(p.blur==0||(p.blur>=.10f&&p.blur<=.25f),"line blur is sharp or 10 to 25 percent");}require(!p.shape,"sliding particles allocate no individual render mesh");if(p.haze){cameraMotes=true;require((p.position-view.camera_.getPosition()).length()<5.f,"grey motes stay inside camera neighbourhood");require(p.color.x>.3&&p.color.x==p.color.y&&p.color.y==p.color.z,"camera motes are grey");continue;}if(p.dust){slideDust=true;require(p.color.x<.03&&p.color.y<.03,"slide dust is black");}else{slideLine=true;require(p.color.x==1&&std::abs(p.color.y-253./255)<.001&&std::abs(p.color.z-114./255)<.001&&p.opacity>=.05f&&p.opacity<=.40f&&p.renderAlpha>=0&&p.renderAlpha<=p.opacity+.001f,"slide lines keep fffd72 with independent 5 to 40 percent opacity");require(std::abs(p.velocity.y)<.001f,"slide streaks stay parallel to horizontal travel");}}
    require(slideLine&&slideDust&&cameraMotes,"sliding emits streaks, soft dust and camera motes");
    require(std::count_if(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.slide&&!p.dust;})<=68,"camera streak count is bounded");
    for(const auto& batch:view.slideLineBatches_)require(batch&&batch->getComponent<doriax::MeshComponent>().submeshes[0].material.alphaMode==doriax::MaterialAlphaMode::BLEND,"slide batches use real alpha blending");
    require(view.slideDustBatch_&&view.slideDustBatch_->getNumInstances()>0,"world slide dust is rendered as GPU instances");
    for(const auto& p:view.particles_)if(p.slide&&!p.dust)require(p.size.x>=(p.haze?.016f:.024f),"camera streaks are twice as wide");
    {
        const float savedYaw=view.yaw_,savedPitch=view.pitch_;const auto savedVelocity=view.playerBody_->getLinearVelocity();
        for(const auto& velocity:{doriax::Vector3(14,0,0),doriax::Vector3(0,0,-14),doriax::Vector3(0,0,14),doriax::Vector3(10,0,-10)}){
            view.playerBody_->setLinearVelocity(velocity);view.yaw_=savedYaw+.7f;view.pitch_=.25f;view.updateCamera();
            auto direction=velocity;direction.normalize();auto forward=view.camera_.getTarget()-view.camera_.getPosition();forward.normalize();
            for(const auto& p:view.particles_)if(p.slide&&!p.dust){
                const auto axis=p.rotation*doriax::Vector3(0,0,1);
                require(axis.dotProduct(-direction)>.999f&&std::abs(p.velocity.y)<.001f,"yellow and grey streaks follow actual forward/back/side/diagonal slide independently of view direction");
                const float nearDepth=(p.position-view.camera_.getPosition()).dotProduct(forward)-std::abs(axis.dotProduct(forward))*p.lineLength*.5f;
                require(nearDepth>.3f,"long movement-aligned streaks remain in front of the near plane");
            }
        }
        view.yaw_=savedYaw;view.pitch_=savedPitch;view.playerBody_->setLinearVelocity(savedVelocity);view.updateCamera();
    }
    require(view.visualEffect("ultrakill","revolver_hit",{0,1,0},{.12,.85,1}),"impact effects remain available during dense slide particles");
    require(view.flashes_.count("ultrakill:revolver_hit"),"impact light remains available during dense slide particles");
    step(40);require(view.particles_.empty(),"particles expire");
    view.playerBody_->setLinearVelocity({0,0,14.4f});
    require(view.visualEffect("ultrakill","slide_dust",{0,.1,3},{.015,.012,.01}),"backward slide dust accepted");
    require(!view.particles_.empty()&&view.particles_.back().velocity.z<0,"backward slide dust moves against actual travel instead of view direction");
    view.visualEffect("ultrakill","clear",{},{});view.playerBody_->setLinearVelocity({0,0,0});
    view.restorePlayer({{0,.95,3},3.14159265,0,false});view.physics_.prepareFixedStep();
    auto prop=world.spawn({"playground.cube",{0,1.8,-1},"playground"});require(bool(prop),"independent test prop");
    input.primary=true;step(1);input.primary=false;
    require(view.flashes_.count("ultrakill:revolver_muzzle")&&view.flashes_.count("ultrakill:revolver_hit"),"Piercer creates separate muzzle and impact lights");
    require(!view.beams_.empty()&&view.beams_.back().shape->getColor().x>.99f&&view.beams_.back().shape->getColor().y>.99f&&view.beams_.back().shape->getColor().z>.99f,"Piercer beam is bright white");
    unsigned hitPixels=0;float smallestPixel=1,largestPixel=0,minGreen=1,maxGreen=0,widestSpark=0;
    for(const auto& particle:view.particles_)if(!particle.slide){++hitPixels;require(particle.color.x==1&&particle.color.y>=.58&&particle.color.y<=1&&particle.color.z<.08,"revolver sparks are bright yellow with orange shades");minGreen=std::min(minGreen,float(particle.color.y));maxGreen=std::max(maxGreen,float(particle.color.y));widestSpark=std::max(widestSpark,std::hypot(particle.velocity.x,particle.velocity.y));const auto size=particle.shape->getAABB().getSize().x;smallestPixel=std::min(smallestPixel,size);largestPixel=std::max(largestPixel,size);}
    require(hitPixels>=16&&hitPixels<=20,"only dense impact pixels remain, with no flash meshes");
    for(const auto& key:{"ultrakill:revolver_muzzle","ultrakill:revolver_hit"}){
        const auto& flash=view.flashes_.at(key);
        // Light::getColor() returns sRGB. The renderer consumes the linear component.
        const auto color=flash.light->getComponent<doriax::LightComponent>().color;
        require(flash.life>0&&flash.life<=.050f&&std::abs(flash.intensity-(std::string(key)=="ultrakill:revolver_muzzle"?19.5f:36.f))<.001f&&flash.light->getIntensity()>15,"50 ms flash uses 30 percent of original intensity");
        constexpr float gamma=2.2f; // Doriax 0.8.5's conversion for light setters.
        require(std::abs(color.x-1.f)<.001f&&std::abs(color.y-std::pow(213.f/255.f,gamma))<.001f
            &&std::abs(color.z-std::pow(108.f/255.f,gamma))<.001f,"flash uses linear warm yellow light");
    }
    require((view.flashes_.at("ultrakill:revolver_hit").light->getPosition()-view.flashes_.at("ultrakill:revolver_muzzle").light->getPosition()).length()>1,"light sources are separated along the shot");
    require(largestPixel>smallestPixel*1.5f,"impact pixel sizes vary");
    require(maxGreen-minGreen>.15f&&widestSpark>3.f,"spark shades vary and particles spread over a wider area");
    require(view.weaponKick_>0,"weapon recoil remains independent of muzzle light");
    require(world.get(prop.id)&&std::abs(world.get(prop.id)->velocity.z)>.5,"gun pushes ordinary physical props");
    step(15);require(view.flashes_.empty(),"firing leaves no lingering muzzle light");
    for(const auto& key:{"2","3"}){press(key);input.primary=true;step(1);if(std::string(key)=="2")require(view.flashes_.count("ultrakill:shotgun_muzzle")&&!view.flashes_.count("ultrakill"),"shotgun creates muzzle light without explosion");else require(view.flashes_.empty(),"railgun keeps its existing firing effect");input.primary=false;step(55);require(view.modelSlots_.count("right"),"all animated weapon models equip and shoot");}
    require(hudValues.at("charge_icon").alpha==.5&&readySounds==0,"rail icon dims immediately and no early ready cue");
    step(245);require(hudValues.at("rail_charge").value>.48&&hudValues.at("rail_charge").value<.52,"rail lightning fills halfway after five seconds");
    const auto& widgets=view.modHuds_.at("ultrakill");auto bolt=std::find_if(widgets.begin(),widgets.end(),[](const auto&w){return w.layout.id=="rail_charge";});
    require(bolt!=widgets.end()&&bolt->clip&&bolt->layout.fillDirection=="bottom_up"&&bolt->clip->getHeight()<bolt->image->getHeight(),"lightning is clipped vertically without stretching");
    press("1");step(300);require(readySounds==1&&hudValues.at("rail_charge").value==1&&hudValues.at("charge_icon").alpha==1,"rail ready at ten seconds while another weapon selected");
    step(30);require(readySounds==1,"ready cue plays exactly once");
    input.secondary=true;step(72);
    require(view.modelSlots_.at("right").clip=="charge","holding Piercer secondary starts charge animation");
    auto& chargedModel=*view.modelSlots_.at("right").model;
    auto modelNode=[&](const std::string& name){
        for(const auto& entry:chargedModel.getComponent<doriax::ModelComponent>().nodesIdMapping)
            if(view.viewScene_.getEntityName(entry.second)==name)return doriax::Bone(&view.viewScene_,entry.second);
        throw std::runtime_error("missing Piercer node: "+name);
    };
    auto shake=modelNode("PiercerChargeShake");
    auto chargeAnimation=chargedModel.findAnimation("charge");
    actions->updateAnimationPreview(.7,chargeAnimation.getEntity());const auto shakeA=shake.getPosition();
    actions->updateAnimationPreview(.017,chargeAnimation.getEntity());const auto shakeB=shake.getPosition();
    require((shakeA-shakeB).length()>.003f,"charge shakes the actual weapon rig");
    input.secondary=false;step(1);
    require(view.modelSlots_.at("right").clip=="alternate","release switches shake to charged shot");
    require(std::abs(view.mods_.visuals.at("ultrakill.revolver").viewModel->clips.at("alternate")-2.5)<.001,"charged display drain lasts 2.5 seconds");
    auto discharge=chargedModel.findAnimation("alternate");
    actions->updateAnimationPreview(1.25,discharge.getEntity());
    actions->updateAnimationPreview(0,discharge.getEntity());
    require(modelNode("ChargeSegment1").getScale().y>.99f&&modelNode("ChargeSegment4").getScale().y<.01f,"monitor drains from top to bottom at half cooldown");
    require(shake.getPosition().length()<.001f,"charged shot stops shaking");
    step(151);require(view.modelSlots_.at("right").clip=="idle","Piercer recovers after charged cooldown");
    input.secondary=true;step(1);input.cursor=true;step(1);
    require(view.modelSlots_.at("right").clip=="idle","cursor mode cancels charge shake");
    input.secondary=false;input.cursor=false;
    press("3");
    input.secondary=true;step(10);require(view.zoom_<.8f,"rail secondary zooms instead of charging");input.secondary=false;step(10);
    press("2");input.secondary=true;step(35);input.secondary=false;step(1);
    bool core=false;for(const auto& e:world.entities())if(e.second.prefabId=="ultrakill.core")core=true;
    require(core,"shotgun alternate ejects a real Jolt core");
    {
        view.sync(world);auto& gi=*view.worldGI_;std::vector<doriax::Shape*> shapes;
        for(auto& shape:view.room_)shapes.push_back(shape.get());for(auto& shape:view.lightFixture_)shapes.push_back(shape.get());
        doriax::Shape* grenade=nullptr;
        for(auto& object:view.objects_)for(auto& shape:object.second){shapes.push_back(shape.get());if(world.get(object.first)->prefabId=="ultrakill.core")grenade=shape.get();}
        require(grenade!=nullptr,"GI regression uses the actual grenade mesh");
        view.flashes_.clear();gi.transientLights_.clear();
        gi.snapshot_=gi.capture(shapes);const auto previous=gi.snapshot_;const auto originalPosition=grenade->getPosition();
        grenade->setPosition(originalPosition+doriax::Vector3(.2f,0,0));gi.snapshot_=gi.capture(shapes);
        require(gi.snapshot_->geometryChanged&&gi.snapshot_->revision!=previous->revision,"moving grenade changes GI geometry revision");
        const auto savedField=gi.field_;auto lastValid=std::make_shared<gi::Field>();lastValid->metrics.revision=previous->revision;lastValid->counts={1,1,1};lastValid->step={1,1,1};gi.field_=lastValid;
        float params[68]{};gi.parameters(params);require(params[3]==1,"moving grenade retains displayed GI until new field is ready");gi.field_=savedField;
        grenade->setPosition(originalPosition);gi.snapshot_=gi.capture(shapes);const auto stableLightingScene=gi.snapshot_;
        require(view.visualEffect("ultrakill","flash",{0,1,0},{1,.45,.08}),"explosion direct flash accepted");
        require(view.visualEffect("ultrakill","revolver_muzzle",{0,1,0},{1,213./255,108./255})&&view.visualEffect("ultrakill","revolver_hit",{0,1,-2},{1,213./255,108./255}),"revolver lights accepted alongside explosion light");
        gi.transientLights_.clear();for(const auto& flash:view.flashes_)gi.transientLights_.push_back(unsigned(flash.second.light->getEntity()));
        gi.snapshot_=gi.capture(shapes);require(gi.snapshot_==stableLightingScene&&!gi.snapshot_->lightingChanged,"explosion flash does not invalidate bounce lighting");
        view.flashes_.at("ultrakill").light->setIntensity(15);gi.snapshot_=gi.capture(shapes);
        require(gi.snapshot_==stableLightingScene,"fading flash keeps GI scene stable");
        view.flashes_.erase("ultrakill");view.flashes_.erase("ultrakill:revolver_muzzle");view.flashes_.erase("ultrakill:revolver_hit");gi.transientLights_.clear();gi.snapshot_=gi.capture(shapes);
        require(view.visualEffect("ultrakill","shotgun_muzzle",{0,1,0},{1,213./255,108./255})&&view.visualEffect("ultrakill","shotgun_hit",{0,1,-2},{1,213./255,108./255}),"shotgun light pair accepted");
        gi.transientLights_.clear();for(const auto& f:view.flashes_)gi.transientLights_.push_back(unsigned(f.second.light->getEntity()));
        const auto shotgunLights=gi.capture(shapes);require(gi.snapshot_==stableLightingScene&&!shotgunLights->lightingChanged,"shotgun flashes do not invalidate world GI");
        view.flashes_.erase("ultrakill:shotgun_muzzle");view.flashes_.erase("ultrakill:shotgun_hit");gi.transientLights_.clear();gi.snapshot_=gi.capture(shapes);
        require(gi.snapshot_==stableLightingScene,"flash expiry keeps GI scene stable");
    }
    step(200);for(const auto& e:world.entities())require(e.second.prefabId!="ultrakill.core","core detonates and removes its body");
    require(view.beams_.size()<=256,"trace rendering is bounded");
    input={};press("R");press("2");view.restorePlayer({{0,.95,3},3.14159265,0,false});step(35);
    if(world.get(prop.id))world.setPosition(prop.id,{5,2,5});
    auto blastProp=world.spawn({"playground.cube",{1.7,1,-7},"playground"});require(bool(blastProp),"boost explosion neighbour");
    input.primary=true;step(1);input.primary=false;
    require(view.projectiles_.size()==12,"shotgun renders twelve copied projectile models");
    require(std::all_of(view.projectiles_.begin(),view.projectiles_.end(),[](const auto& p){return p.second.batched&&!p.second.model;}),"ordinary pellets share GPU geometry instead of loading twelve GLBs");
    require(view.projectileBatches_.at("ultrakill.pellet").model->getNumInstances()==12,"all twelve physical pellets are represented in one GPU batch");
    const auto pelletBatchEntity=view.projectileBatches_.at("ultrakill.pellet").model->getEntity();
    require(view.flashes_.count("ultrakill:shotgun_muzzle")&&!view.flashes_.count("ultrakill"),"ordinary pellets create a light pulse without explosion");press("F");
    require(std::count_if(view.projectiles_.begin(),view.projectiles_.end(),[](const auto& v){return v.second.prefab=="ultrakill.pellet_boosted";})==1,"Feedbacker boosts exactly one pellet");
    step(6);require(view.flashes_.count("ultrakill"),"boosted pellet creates explosion on impact");
    require(std::none_of(view.projectiles_.begin(),view.projectiles_.end(),[](const auto& v){return v.second.prefab=="ultrakill.pellet_boosted";}),"boosted pellet disappears after detonation");
    require(world.get(blastProp.id)&&std::abs(world.get(blastProp.id)->velocity.x)>1,"boost blast applies area impulse to a nearby prop");
    step(23);require(std::any_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.viewSmoke;}),"shotgun emits smoke after the breech opens");
    for(const auto& particle:view.particles_)if(particle.viewSmoke){require(particle.velocity.y>0&&particle.position.z>0,"smoke rises in the weapon layer instead of falling onto the floor");require(particle.color.x==particle.color.y&&particle.color.y==particle.color.z,"breech smoke stays grey");}
    world.remove(blastProp.id);press("R");require(view.projectiles_.empty(),"mode restart clears projectile instances");
    require(view.projectileBatches_.at("ultrakill.pellet").model->getNumInstances()==0,"restart clears the instance buffer without discarding shared geometry");
    require(std::none_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.viewSmoke;}),"restart clears all weapon smoke");
    press("2");view.restorePlayer({{0,.95,3},3.14159265,0,false});step(35);press("F");input.primary=true;step(2);input.primary=false;
    require(std::count_if(view.projectiles_.begin(),view.projectiles_.end(),[](const auto& v){return v.second.prefab=="ultrakill.pellet_boosted";})==1,"active punch window catches a pellet fired immediately after F");
    press("R");

    press("2");view.restorePlayer({{0,.95,3},3.14159265,0,false});step(35);
    input.primary=true;step(1);input.primary=false;press("1");
    for(int i=0;i<30&&!view.flashes_.count("ultrakill:shotgun_hit");++i)step(1);
    require(view.flashes_.count("ultrakill:shotgun_hit")&&!view.flashes_.count("ultrakill")&&!view.flashes_.count("ultrakill:revolver_hit"),"in-flight pellets keep shotgun impact light after changing weapons and never explode");
    require(view.flashes_.size()==1,"pellet cluster shares one impact light instead of twelve lights");
    require(std::any_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.impactSpark&&p.lineLength>.1f;}),"shotgun impacts create elongated luminous spark trails");
    require(std::any_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.impactSmoke&&!p.viewSmoke;}),"shotgun impacts create smoke in the world instead of the weapon layer");
    require(view.impactSparkBatch_->getNumInstances()>0&&view.impactSmokeBatch_->getNumInstances()>0,"impact effects use two GPU instance buffers");
    require(std::all_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return !(p.impactSpark||p.impactSmoke)||!p.shape;}),"impact particles allocate no individual render meshes");
    require(view.projectileBatches_.at("ultrakill.pellet").model->getEntity()==pelletBatchEntity,"repeated shots reuse the preloaded pellet mesh");
    {const auto& flash=view.flashes_.at("ultrakill:shotgun_hit");require(flash.life>0&&flash.life<=.050f&&flash.intensity==36.f,"shotgun impact uses the same short subdued pulse as Piercer");}
    step(10);require(view.flashes_.empty(),"shotgun lights expire without lingering illumination");
    for(const auto& particle:view.particles_)if(particle.impactSmoke)require(particle.velocity.y>0&&particle.color.x==particle.color.y&&particle.color.y==particle.color.z,"impact smoke rises and remains grey");
    step(75);require(std::none_of(view.particles_.begin(),view.particles_.end(),[](const auto&p){return p.impactSpark||p.impactSmoke;}),"shotgun impact trails and smoke expire");press("R");

    input={};press("R");view.restorePlayer({{-5,.95,0},3.14159265,0,false});step(35);
    input.wish={1,0,0};input.sprint=true;step(2);input.jump=true;step(1);input.jump=false;
    require(view.playerVerticalSpeed()>12,"ordered dash jump launches actual Jolt body upward");
    step(8);auto momentum=view.playerBody_->getLinearVelocity();
    require(std::hypot(momentum.x,momentum.z)>28&&!view.isGrounded(),"dash jump retains airborne Jolt speed with movement held");
    input.wish={};step(4);momentum=view.playerBody_->getLinearVelocity();
    require(std::hypot(momentum.x,momentum.z)>28,"releasing WASD does not erase dash-jump momentum");
    auto fastLanding=[&](float horizontal){
        input={};press("R");view.restorePlayer({{-6,1.8,0},3.14159265,0,false});
        view.playerBody_->setLinearVelocity({horizontal,-2,0});view.physics_.prepareFixedStep();view.fixedUpdatePlayer(0);
        require(!view.isGrounded(),"inertia fixture starts in real flight");
        for(int i=0;i<90&&!view.isGrounded();++i)step(1);
        require(view.isGrounded(),"inertia fixture lands on the Jolt floor");step(1);
        std::cout<<"[INERTIA] landing_vx="<<view.playerBody_->getLinearVelocity().x<<" x="<<view.playerBody_->getPosition().x<<'\n';
    };
    fastLanding(16);const float inertiaMass=view.playerMass(),landingSpeed=view.playerBody_->getLinearVelocity().x;step(25);
    std::cout<<"[INERTIA] grace_vx="<<view.playerBody_->getLinearVelocity().x<<" x="<<view.playerBody_->getPosition().x<<'\n';
    require(view.playerBody_->getLinearVelocity().x>landingSpeed*.97f&&view.playerBody_->getLinearVelocity().x<=landingSpeed,"landing grace preserves momentum with only normal Jolt damping");
    step(20);require(std::abs(view.playerBody_->getLinearVelocity().x)<1&&view.playerBody_->getPosition().x<view.roomHalfWidth-1,"landing grace expires and brakes without a wall collision");
    fastLanding(20);step(5);const auto beforeHop=view.playerBody_->getLinearVelocity();input.jump=true;step(1);input.jump=false;
    const float retained=std::sqrt(10.8f*10.8f+.75f*(beforeHop.x*beforeHop.x-10.8f*10.8f));
    require(std::abs(view.playerBody_->getLinearVelocity().x-retained)<.05f&&view.playerVerticalSpeed()>12,"timed hop spends energy on the actual body and keeps normal jump height");
    step(10);require(view.playerBody_->getLinearVelocity().x>retained*.98f&&view.playerBody_->getLinearVelocity().x<=retained&&!view.isGrounded(),"hop retains the reduced momentum with normal Jolt damping in flight");
    require(std::abs(view.playerMass()-inertiaMass)<.001f,"landing inertia does not change collider mass");
    input={};press("R");view.restorePlayer({{0,.95,3},3.14159265,0,false});step(35);
    auto legacy=world.spawn({"ultrakill.husk",{3,1,0},"ultrakill"});require(bool(legacy),"legacy snapshot fixture");bridge.restoredEntities();bridge.pumpEvents();require(!world.get(legacy.id),"old arena objects removed during migration");
    view.sync(world);press("V");view.sync(world);
    require(view.motionOwner_.empty()&&view.weaponModel_.empty()&&view.modelSlots_.empty()&&view.modHuds_.empty()&&view.labels_.empty()&&view.flashes_.empty()&&view.particles_.empty()&&view.projectiles_.empty(),"exit cleans all mod presentation and motion");
    require(world.get(prop.id).has_value(),"mode leaves other mods' props intact");
    press("V");bridge.disableMod("ultrakill","manual","disabled","native test");view.sync(world);
    require(view.motionOwner_.empty()&&view.labels_.empty()&&view.modelSlots_.empty()&&view.modHuds_.empty()&&view.weaponModel_.empty(),"disable cleans resources");
    require(!view.projectileBatches_.count("ultrakill.pellet"),"disabling mod releases its shared projectile geometry");
    world.remove(prop.id);view.sync(world);bridge.shutdown();world.detachPhysics();view.physics_.takeContacts();view.restorePlayer(original);view.physics_.prepareFixedStep();
    std::cout<<"[ULTRAKILL] detailed_meshes_no_waves_no_double_jump_three_wall_jumps_slide_sparks_weapon_lights_ui_cleanup=PASS\n";
}
}
