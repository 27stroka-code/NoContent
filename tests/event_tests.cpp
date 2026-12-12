#include "client/ClientBridge.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
namespace {
int checks=0;
void check(bool value,const char* message) {++checks;if(!value) throw std::runtime_error(message);}
class Script final:public nc::ModFileSystem {
    std::string text_,source_="events-fixture";
public:
    explicit Script(std::string text):text_(std::move(text)){}
    void edit(std::string text){text_=std::move(text);}
    bool exists(const std::string&)const override{return true;}
    std::vector<std::uint8_t> readBytes(const std::string&)const override{return {text_.begin(),text_.end()};}
    std::vector<std::string> files()const override{return {"client/main.lua"};}
    const std::string& source()const override{return source_;}
    bool editable()const override{return true;}
};
std::string load(nc::ClientBridge& bridge,const std::string& id,const std::string& source,const std::vector<std::string>& deps={}) {
    return bridge.loadMod(id,Script(source),"client/main.lua",deps);
}
double x(const nc::World& world,const std::string& owner) {
    for(const auto& pair:world.entities()) if(pair.second.owner==owner) return pair.second.position.x;
    return -1;
}
const char* probe=R"(
    local id
    local function add(n) local e=assert(nc.get_entity(id));assert(nc.set_position(id,e.position.x+n,0,0)) end
    return {on_start=function() id=assert(nc.spawn('fixture.box')) end,on_update=function() add(1) end}
)";
class RoutingBackend final:public nc::PhysicsBackend {
public:
    std::map<nc::EntityId,nc::PhysicsState> states;
    std::vector<nc::PhysicsContact> contacts;
    void create(nc::EntityId id,const nc::PhysicsProperties&,const nc::PhysicsState& state)override{states[id]=state;}
    void remove(nc::EntityId id)override{states.erase(id);}
    nc::PhysicsState read(nc::EntityId id)const override{return states.at(id);}
    void teleport(nc::EntityId id,nc::Position p)override{states.at(id).position=p;}
    void impulse(nc::EntityId,nc::Position)override{}
    void velocity(nc::EntityId,nc::Position)override{}
    void wake(nc::EntityId)override{}
    std::vector<nc::PhysicsContact> takeContacts()override{auto result=contacts;contacts.clear();return result;}
};
void verifyLuaReload(const nc::PrefabRegistry& prefabs){
    nc::World world(prefabs);
    nc::ClientBridge bridge(world);
    std::string visible;
    nc::GameplayHost host;
    host.label=[&](const std::string&,const nc::OverlayLabel& label){visible=label.text;return true;};
    bridge.setGameplayHost(std::move(host));
    auto file=std::make_shared<Script>(R"(
        local id
        assert(nc.input.register_action('go',{default_key='G'}))
        assert(nc.events.on('action:go',function(e)
            if e.data.phase=='pressed' then assert(nc.set_position(id,1,0,0)) end
        end))
        return {on_start=function()
            id=assert(nc.spawn('fixture.box'))
            assert(nc.ui.label('state','old','top_right',5,1))
        end}
    )");
    check(bridge.loadMod("reload",*file,"client/main.lua",{},{"ui_overlay"},{},true).empty(),"start reload fixture");
    const auto id=world.entities().begin()->first;
    file->edit("return {");
    check(bridge.reloadChangedScripts().rejected==1&&bridge.isEnabled("reload"),"syntax error keeps previous Lua runtime");
    file->edit(R"(
        assert(nc.input.register_action('go',{default_key='H'}))
        return {on_reload=function()
            assert(nc.ui.label('state','should not show','top_right',5,1))
            nc.spawn('fixture.box')
        end}
    )");
    check(bridge.reloadChangedScripts().rejected==1&&visible=="old"&&world.entities().size()==1,
          "staging rejects live mutations and discards staged UI");
    bridge.keyEvent("G",true);bridge.keyEvent("G",false);
    check(x(world,"reload")==1,"old key still works after rejection");
    file->edit(R"(
        local id
        assert(nc.input.register_action('go',{default_key='H'}))
        assert(nc.events.on('action:go',function(e)
            if e.data.phase=='pressed' then assert(nc.set_position(id,2,0,0)) end
        end))
        return {on_reload=function(entities)
            assert(#entities==1)
            id=entities[1]
            assert(nc.get_entity(id).position.x==1)
            assert(nc.ui.label('state','new','top_right',5,1))
        end}
    )");
    check(bridge.reloadChangedScripts().updated==1&&visible=="new"&&
          bridge.events().actionCount()==1&&bridge.events().subscriptionCount()==1,
          "commits staged UI and replaces callbacks once");
    bridge.keyEvent("G",true);bridge.keyEvent("G",false);
    check(x(world,"reload")==1,"old key removed");
    bridge.keyEvent("H",true);bridge.keyEvent("H",false);
    check(world.entities().size()==1&&world.entities().begin()->first==id&&x(world,"reload")==2,
          "new key changes the original object");
    const auto again=bridge.reloadChangedScripts();
    check(!again.updated&&!again.rejected,"unchanged source is not executed again");
}
}
int main() {
try {
    nc::PrefabRegistry prefabs;check(prefabs.add({"fixture.box","Event fixture"}).empty(),"fixture");
    verifyLuaReload(prefabs);
    {
        nc::World world(prefabs);
        nc::ClientBridge bridge(world);
        check(load(bridge,"shared",R"(
            return {on_start=function()
                assert(nc.replication.declare('screen',1))
                assert(nc.replication.set('screen','public session'))
                local box=assert(nc.spawn('fixture.box'))
                assert(nc.replication.set('screen','public box',box))
                assert(nc.replication.get('screen',box)=='public box')
                assert(nc.replication.set('screen','too soon',box)==nil)
                assert(nc.replication.set('foreign','bad')==nil)
            end}
        )").empty(),"Lua mod publishes explicit public state");
        const auto values=bridge.capturePublicData();
        check(values.size()==2 && values[0].mod=="shared" &&
              values[0].payload=="public session","public state for late join");
        check(world.remove(values[1].entity)==nc::EntityError::none &&
              bridge.capturePublicData().size()==1,"despawn clears entity-scoped state");
        nc::replication::RemotePlayers players;
        check(players.join(100,1) && players.join(200,2),"register two peers");
        nc::replication::PlayerInput input;input.sequence=1;input.forward=1;
        check(!players.submit(200,1,input) && players.submit(100,1,input) &&
              !players.submit(100,1,input),"authorize input and reject duplicates");
        check(players.take(1)->forward==1 && !players.take(2),"deliver only to controlled actor");
        nc::replication::LocalPlayerState state{};
        check(!players.publish(1,state,2) && players.publish(1,state,1) &&
              players.get(1)->acknowledged==1 && players.leave(100) && !players.get(1),
              "authority publishes acknowledgements and disconnect clears player");
    }

    {
        nc::World world(prefabs);
        nc::ClientBridge bridge(world);
        check(!bridge.captureReplication().localPlayer,"replication works without a gameplay host");
        nc::GameplayHost host;
        host.player=[]{
            nc::PlayerContext player;
            player.feet={2,0,3};
            player.direction={0,0,-1};
            player.velocity={0,0,-2};
            player.crouched=true;
            return player;
        };
        bridge.setGameplayHost(std::move(host));
        const auto snapshot=bridge.captureReplication();
        check(snapshot.localPlayer && snapshot.localPlayer->feet.x==2 &&
              snapshot.localPlayer->velocity.z==-2 && snapshot.localPlayer->crouched,
              "native replication capture includes local player state");
    }

    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"actions",R"(
            local id
            local action=assert(nc.input.register_action('throw_object',{default_key='G'}))
            assert(action=='action:actions.throw_object')
            local v,e=nc.input.register_action('reserved',{default_key='W'});assert(v==nil and e=='reserved_key')
            assert(nc.events.on('action:throw_object',function(e)
                assert(e.name==action)
                local n=e.data.phase=='pressed' and 1 or 10
                local p=assert(nc.get_entity(id)).position;assert(nc.set_position(id,p.x+n,0,0))
            end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end}
        )").empty(),"named action register");
        bridge.keyEvent("G",true);bridge.keyEvent("G",true);
        check(x(world,"actions")==1,"press and auto-repeat suppression");
        bridge.keyEvent("G",false);bridge.keyEvent("G",false);
        check(x(world,"actions")==11,"release once");
        bridge.keyEvent("G",true);bridge.keyEvent("G",false);
        check(x(world,"actions")==22,"next press release");
        bridge.disableMod("actions","manual","disabled","test");
        check(world.entities().empty()&&bridge.events().actionCount()==0&&bridge.events().subscriptionCount()==0
            &&bridge.memoryUsed()==0,"manual unload releases action/subscriptions/entities/VM");
        bridge.keyEvent("G",true);check(bridge.events().pending()==0,"no dangling action after unload");
    }
    {
        nc::EventHub hub;hub.addOwner("z",{});hub.addOwner("a",{});
        std::string a,z;std::uint64_t token=0;
        check(!hub.registerAction("z","same","G",z)&&!hub.registerAction("a","same","G",a),"shared key accepted");
        hub.subscribe("z",z,1,token);hub.subscribe("a",a,2,token);
        hub.key("G",true);nc::LuaEvent event;
        check(hub.pop(event)&&event.target=="a"&&hub.pop(event)&&event.target=="z","shared key order by qualified ID");
        hub.removeOwner("a");hub.key("G",false);
        check(hub.pop(event)&&event.target=="z"&&!hub.pop(event),"one owner's unload preserves other binding");
        std::string longOwner(64,'a'),longName(64,'b'),canonical,resolved;
        hub.addOwner(longOwner,{});
        check(!hub.declare(longOwner,longName,true,canonical)&&!hub.resolve(longOwner,canonical,resolved)
            &&resolved==canonical,"long canonical names remain resolvable");
        check(std::string(hub.registerAction("z","interact","G",canonical))=="reserved_action","legacy action names reserved");
        check(std::string(hub.registerAction("z","qe_default","Q",canonical))=="reserved_key","Q remains reserved without explicit capture");
        check(std::string(hub.registerAction("z","ee_default","E",canonical))=="reserved_key","E remains reserved without explicit capture");
        check(!hub.registerAction("z","prev_camera","Q",canonical,true),"explicit Q capture accepted");
        check(!hub.registerAction("z","next_camera","E",canonical,true),"explicit E capture accepted");
        check(hub.key("Q",true)&&hub.key("Q",false),"Q consumes both edges");
        while(hub.pop(event)){}

        hub.subscribe("z","player:jump",3,token);
        for(std::size_t i=0;i<nc::EventHub::maxQueue-1;++i)
            if(hub.enqueue({"player:jump","z"})) throw std::runtime_error("queue rejected before its documented capacity");
        check(std::string(hub.enqueue({"player:jump","z"}))=="event_queue_limit"
            &&hub.pending()<nc::EventHub::maxQueue&&hub.droppedEvents()==1,"queue overflow is counted and bounded");
        hub.removeOwner("z");check(hub.pending()==0,"retire clears queued events");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"publisher",R"(
            local id
            assert(nc.events.declare('signal',{public=true}))
            assert(nc.events.declare('secret'))
            assert(nc.events.on('custom:signal',function(e)
                assert(e.data.count==7);e.data.count=99
                local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+1,0,0)
            end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end,
                on_action=function() assert(nc.events.emit('custom:signal',{count=7,text='hello',flag=true})) end}
        )").empty(),"publisher declaration");
        check(load(bridge,"consumer",R"(
            local id
            local v,e=nc.events.on('custom:publisher.secret',function() end);assert(v==nil and e=='event_forbidden')
            v,e=nc.events.emit('custom:publisher.signal',{});assert(v==nil and e=='event_forbidden')
            assert(nc.events.on('custom:publisher.signal',function(e)
                assert(e.source=='publisher' and e.data.count==7 and e.data.text=='hello' and e.data.flag)
                local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+10,0,0)
            end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end}
        )",{"publisher"}).empty(),"public event with explicit dependency");
        check(load(bridge,"independent",R"(
            local v,e=nc.events.on('custom:publisher.signal',function() error('forbidden') end)
            assert(v==nil and e=='event_forbidden');return {}
        )").empty(),"undeclared dependency denied");
        bridge.callAction("interact");
        check(x(world,"publisher")==1&&x(world,"consumer")==10,"cross-state custom event is copied and delivered");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"lifecycle",R"(
            local id,unload_probe,unloaded
            local function add(n) local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+n,0,0) end
            assert(nc.events.on('lifecycle:load',function(e) assert(e.name=='lifecycle:load');add(2) end))
            assert(nc.events.on('lifecycle:start',function() add(8) end))
            assert(nc.events.on('lifecycle:fixed_update',function(e) assert(e.data.dt>0);add(32) end))
            assert(nc.events.on('lifecycle:update',function() add(128) end))
            assert(nc.events.on('lifecycle:unload',function() assert(unloaded);assert(nc.remove(unload_probe)) end))
            return {on_load=function() id=assert(nc.spawn('fixture.box'));unload_probe=assert(nc.spawn('fixture.box'));add(1) end,
                on_start=function() add(4) end,on_fixed_update=function(dt) assert(dt>0);add(16) end,
                on_update=function() add(64) end,on_unload=function() assert(nc.remove(id));unloaded=true end}
        )").empty(),"lifecycle register");
        check(x(world,"lifecycle")==15,"load/start callback and event order");
        bridge.fixedUpdate(1.0/60);check(x(world,"lifecycle")==63,"fixed callback and event");
        bridge.update(.016);check(x(world,"lifecycle")==255,"update callback and event");
        int removedDuringUnload=0;
        const auto observer=world.observe([&](const nc::WorldChange& change) {
            if(change.removed&&change.owner=="lifecycle"&&bridge.isEnabled("lifecycle")) ++removedDuringUnload;
        });
        bridge.shutdown();check(world.entities().empty()&&bridge.memoryUsed()==0&&bridge.diagnostics().empty()
            &&removedDuringUnload==2,"graceful shutdown invokes unload callback/event before releasing entities");
        world.unobserve(observer);
        bridge.shutdown();check(bridge.events().pending()==0,"shutdown idempotent");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"entities",R"(
            local count=0
            assert(nc.events.on('entity:spawn',function(e) assert(nc.get_entity(e.entity));count=count+1 end))
            assert(nc.events.on('entity:removed',function(e)
                assert(e.entity==nil and e.removed_id and not nc.get_entity(e.removed_id));count=count+10
            end))
            return {on_start=function() local id=assert(nc.spawn('fixture.box'));assert(nc.remove(id)) end,
                on_action=function() assert(count==10) end}
        )").empty(),"entity events installed");
        bridge.pumpEvents();bridge.callAction("interact");
        check(bridge.isEnabled("entities"),"stale spawn cancelled, removal provides tombstone only");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"remove_during_delivery",R"(
            assert(nc.events.on('entity:spawn',function(e) assert(nc.remove(e.entity)) end))
            assert(nc.events.on('entity:spawn',function() error('STALE_ENTITY_AFTER_FIRST_HANDLER') end))
            return {on_start=function() assert(nc.spawn('fixture.box')) end}
        )").empty(),"remove during delivery fixture");
        bridge.pumpEvents();
        check(bridge.isEnabled("remove_during_delivery")&&world.entities().empty()&&bridge.diagnostics().empty(),
            "entity is revalidated between handlers of the same event");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"unsubscribe",R"(
            local id,second
            assert(nc.events.declare('go'))
            assert(nc.events.on('custom:go',function() assert(nc.events.off(second));nc.set_position(id,1,0,0) end))
            second=assert(nc.events.on('custom:go',function() error('REMOVED_HANDLER') end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end,
                on_action=function() nc.events.emit('custom:go') end}
        )").empty(),"off fixture");
        bridge.callAction("interact");check(bridge.isEnabled("unsubscribe")&&x(world,"unsubscribe")==1,"off during dispatch skips removed callback");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"player",R"(
            local id
            local function add(n) local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+n,0,0) end
            for _,name in ipairs({'player:move','player:jump','player:crouch','player:interact'}) do
                assert(nc.events.on(name,function() add(1) end))
            end
            assert(nc.events.on('entity:interact',function(e) assert(e.entity==id);add(10) end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end}
        )").empty(),"player events register");
        for(const auto* name:{"player:move","player:jump","player:crouch"}) bridge.playerEvent(name);
        bridge.interact(world.entities().begin()->first);
        check(x(world,"player")==14,"player and targeted interaction delivered");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"looper",R"(
            assert(nc.events.declare('loop'))
            assert(nc.events.on('custom:loop',function() assert(nc.events.emit('custom:loop')) end))
            return {on_start=function() assert(nc.events.emit('custom:loop')) end}
        )").empty(),"loop starts without recursion");
        check(load(bridge,"healthy",probe).empty(),"independent loop fixture");
        bridge.update(.016);bridge.pumpEvents();
        check(!bridge.isEnabled("looper")&&bridge.isEnabled("healthy")&&x(world,"healthy")==1,"recursive custom event controlled, independent survives");
        check(bridge.diagnostics().back().type=="event_depth_limit","depth failure diagnostic");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"validation",R"(
            assert(nc.events.declare('safe'))
            for _,payload in ipairs({{bad={}}, {bad=function() end}, {bad=0/0}, {bad=string.rep('x',257)}}) do
                local v,e=nc.events.emit('custom:safe',payload);assert(v==nil and e=='invalid_payload')
            end
            local v,e=nc.events.emit('player:jump',{});assert(v==nil and e=='event_forbidden')
            v,e=nc.input.register_action('trap',setmetatable({},{__index=function() error('RAW_LOOKUP_REQUIRED') end}))
            assert(v==nil and e=='invalid_key')
            v,e=nc.events.off(99999);assert(v==nil and e=='unknown_or_foreign_subscription')
            return {}
        )").empty(),"invalid/nested/huge payloads, forged engine events and metamethod options rejected");
    }
    {
        RoutingBackend backend;nc::World world(prefabs);world.attachPhysics(backend);nc::ClientBridge bridge(world);
        const std::string source=R"(
            local id
            assert(nc.events.on('physics:contact_begin',function(e)
                assert(e.entity==id and e.other==nil and e.data.other_kind=='entity')
                local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+1,0,0)
            end))
            assert(nc.events.on('physics:contact_end',function(e)
                assert(e.entity==id and e.other==nil and e.data.other_removed)
                local p=assert(nc.get_entity(id)).position;nc.set_position(id,p.x+10,0,0)
            end))
            return {on_start=function() id=assert(nc.spawn('fixture.box')) end}
        )";
        check(load(bridge,"a",source).empty()&&load(bridge,"b",source).empty(),"contact route fixtures");
        const auto a=world.entities().begin()->first,b=world.entities().rbegin()->first;
        backend.contacts.push_back({true,{a,nc::ContactKind::entity},{b,nc::ContactKind::entity}});
        bridge.fixedUpdate(.016);
        check(x(world,"a")==1&&x(world,"b")==1,"contacts routed only to owners, foreign IDs hidden");
        world.remove(a);
        backend.contacts.push_back({false,{a,nc::ContactKind::entity},{b,nc::ContactKind::entity}});
        bridge.update(.016);
        check(bridge.isEnabled("a")&&bridge.isEnabled("b")&&x(world,"b")==11,"removed self cancelled, surviving peer receives safe end");
        world.detachPhysics();
    }
    {
        nc::World world(prefabs);nc::LuaLimits limits;limits.memoryBytes=64*1024;nc::ClientBridge bridge(world,limits);
        check(load(bridge,"memory",R"(
            local memory={}
            assert(nc.events.on('player:move',function() error('HANDLER_MUST_NOT_RUN') end))
            return {on_action=function() memory[#memory+1]=string.rep('x',512) end}
        )").empty(),"event allocation fixture");
        for(int i=0;i<110&&bridge.isEnabled("memory")&&limits.memoryBytes-bridge.memoryUsed()>3000;++i)
            bridge.callAction("fill");
        check(bridge.isEnabled("memory"),"Lua heap filled without prior failure");
        check(load(bridge,"healthy",probe).empty(),"independent state under event OOM");
        nc::EventData data;for(char c='a';c<='p';++c) data.emplace(std::string(1,c),std::string(256,c));
        bridge.playerEvent("player:move",std::move(data));bridge.update(.016);
        check(!bridge.isEnabled("memory")&&bridge.isEnabled("healthy")&&bridge.diagnostics().back().type=="memory_limit",
            "allocation failure while constructing event argument is protected");
    }
    for(const auto& source:std::vector<std::string>{
        "for i=1,65 do assert(nc.events.on('player:jump',function() end)) end;return {}",
        "for i=1,17 do assert(nc.events.declare('e'..i)) end;return {}",
        "for i=1,17 do assert(nc.input.register_action('a'..i,{default_key='G'})) end;return {}",
        "assert(nc.events.on('player:jump',function() while true do end end));return {}"
    }) {
        nc::World world(prefabs);nc::ClientBridge bridge(world);load(bridge,"bad",source);
        load(bridge,"healthy",probe);bridge.playerEvent("player:jump");bridge.update(.016);bridge.pumpEvents();
        check(!bridge.isEnabled("bad")&&bridge.isEnabled("healthy"),"event resource/instruction quota isolates offender");
        check(bridge.events().subscriptionCount()==0&&bridge.events().actionCount()==0,"quota failure removes owned routes");
    }
    {
        nc::World world(prefabs);nc::ClientBridge bridge(world);
        check(load(bridge,"burst",R"(
            local id=assert(nc.spawn('fixture.box'));local count=0
            assert(nc.events.on('physics:result',function() count=count+1;assert(nc.set_position(id,count,0,0)) end))
            return {}
        )").empty(),"server burst fixture");
        for(int i=0;i<400;++i)bridge.playerEvent("physics:result");
        check(bridge.events().pending()==400,"server burst enqueue");
        for(int i=0;i<12;++i)bridge.update(.016);
        check(bridge.isEnabled("burst")&&bridge.events().pending()==0&&x(world,"burst")==400,
              "bounded server bursts deferred without losing events or disabling owner");
    }
    std::cout<<"PASS stage_III "<<checks<<" event/action/lifecycle/isolation checks\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL stage_III: "<<e.what()<<'\n';return 1;}
}
