#include "color/LuaColor.h"
#include "ClientBridge.h"
#include <chrono>
#include "diagnostics/Diagnostics.h"
#include "lua.hpp"
#include "materials/LuaMaterials.h"
#include "physics/EventSchema.h"
#include "physics/LuaPhysics.h"
#include "server/WorldMetrics.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <iostream>

namespace nc {
namespace {
enum Operation { spawn, remove, list, get, setPosition, setColor, applyImpulse, setVelocity, wake, damageEntity, setRotation, operationCount,
    registerAction=operationCount, subscribeEvent, unsubscribeEvent, declareEvent, emitEvent,
    playerState,raycastWorld,queryRadius,impulsePlayer,getSetting,notifyPlayer,configureMotion,playerVelocity,overlayLabel,resetMotion,equipModel,directionalRay,overlayMeter,visualEffect,equipSlot,playAnimation,hudLayout,hudWidget,playerController,worldRayFrom,visualBeam,playSound,playerHealth,playerZoom,worldLight,worldRemoveLight,worldSphereFrom,worldProjectile,modelSmoke,emitParticles, minecraftOpen,minecraftClose,minecraftState,minecraftCommand,
    workspaceWindow,workspaceOpen,workspaceClose,workspaceDestroy,workspaceWidget,workspaceRemoveWidget,workspaceTool,workspaceRemoveTool,workspaceInteraction,workspaceActivate,workspaceSelect,workspaceSelected,workspaceHit,workspaceDrop,workspaceState,workspaceReadWidget,workspaceReadWindow,workspaceGrab,
    filesRoot,filesList,filesRead,filesWrite,filesMkdir,filesRename,filesRemove, scenarioStart,scenarioStop,scenarioStatus,scenarioExample,
    regionSet,regionRemove,environmentSet,environmentReset,playerTeleport,playerAnchor,sessionState,worldShiftOrigin,
    lightCreate,lightUpdate,lightRemove,lightGet,lightCapabilities,lightFind,lightList,lightProfileSet,lightProfileGet,lightProfileReset,lightPatch,lightColor,
    cameraSet,cameraGet,avatarSet,avatarClear,inputActionEnabled,
    materialRegister,materialUpdate,materialGet,materialExists,materialList,materialRemove,
    entitySetMaterial,entityGetMaterial,entityMaterialOverrides,entityClearMaterial,
    physicsList,physicsDefinition,physicsExists,physicsCreateBody,physicsAdd,physicsRemove,physicsGet,physicsUpdate,
    physicsForce,physicsTorque,physicsImpulse,physicsAngularImpulse,physicsBody,physicsJoint,physicsRemoveJoint,physicsGetJoint,physicsMotor,physicsQuery,physicsSnapshot,physicsDiagnostics,physicsEventsRead,physicsInstances,physicsJoints,physicsSetContactRule,physicsObserveSliding,physicsSetThermal,physicsGetThermal,physicsLinkHeat,physicsAddHeat,physicsSetFluid,physicsGetFluid,physicsSetCircuit,physicsGetCircuit,physicsDebugBodies,physicsInspect,
    physicsSheetSet, physicsSheetBegin, physicsSheetSample, physicsSheetState, physicsSheetFinish, diagnosticLog, diagnosticContext, visualModelPose,
    visualState, visualTransform, visualPlay, visualVariant };
constexpr const char* visualNames[]={"state","set_transform","play","set_model"};
constexpr const char* directNames[]={"spawn","remove","list_spawnables","get_entity","set_position","set_color",
    "apply_impulse","set_velocity","wake","damage_entity","set_rotation"};
constexpr const char* physicsNames[]={"list_models","get_definition","exists","create_body","add_model","remove_model","get_model","update_model","apply_force","apply_torque","apply_impulse","apply_angular_impulse","get_body","create_joint","remove_joint","get_joint","set_motor","query","get_snapshot","diagnostics","results","get_instances","get_joints","set_contact_rule","observe_sliding","set_thermal","get_thermal","link_heat","add_heat","set_fluid_volume","get_fluid","set_circuit_edge","get_circuit_edge","debug_bodies","inspect","set_sheet","begin_sheet_cut","sample_sheet_cut","sheet_state","finish_sheet_cut"};
static_assert(std::size(physicsNames)==physicsSheetFinish-physicsList+1);
constexpr const char* materialNames[]={"register","update","get","exists","list","remove","set_material","get_material","set_material_overrides","clear_material"};
std::string operationName(int op){
    if(op==visualModelPose)return "nc.physics_visual.model_pose";
    if(op>=visualState&&op<=visualVariant)return std::string("nc.physics_visual.")+visualNames[op-visualState];
    if(op<operationCount)return std::string("nc.")+directNames[op];
    if(op>=physicsList&&op<=physicsSheetFinish)return std::string("nc.physics.")+physicsNames[op-physicsList];
    if(op>=materialRegister&&op<=entityClearMaterial)
        return std::string(op<entitySetMaterial?"nc.materials.":"nc.entity.")+materialNames[op-materialRegister];
    return "lua_api_"+std::to_string(op);
}
int traceback(lua_State* L){
    const char* msg=lua_type(L,1)==LUA_TSTRING?lua_tostring(L,1):"lua_error_non_string";
    luaL_traceback(L,L,msg,1);
    return 1;
}
int failureLine(std::string_view text){
    for(std::size_t pos=0;pos+2<text.size();++pos)if(text[pos]==':'){
        std::size_t end=pos+1;
        int line=0;
        while(end<text.size()&&text[end]>='0'&&text[end]<='9'&&line<10000000)
            line=line*10+(text[end++]-'0');
        if(end>pos+1&&end<text.size()&&text[end]==':')return line;
    }
    return 0;
}
void logRejection(lua_State* L,int op,std::string_view owner,const char* reason,const char* subsystem,std::string_view source,std::string_view detail={}) noexcept{
    if(!diagnostics::enabled(diagnostics::Level::warn))return;
    try{
        std::string description;
        const auto count=std::min(lua_gettop(L),8);
        for(int i=1;i<=count;++i){
            if(i>1)description+=", ";
            description+=luaL_typename(L,i);
            if(lua_type(L,i)==LUA_TNUMBER)description+="("+std::to_string(lua_tonumber(L,i))+")";
        }
        if(op==setVelocity)description+=" | expected entity id and three finite components in [-50,50] m/s";
        if(op==applyImpulse)description+=" | expected entity id and three finite components in [-10000,10000] N s";
        if(op>=physicsForce&&op<=physicsAngularImpulse)description+=" | expected entity id, finite vector with length <= 1e8, optional point";
        if(!detail.empty())description=detail;
        if(op==spawn)description+=" | expected nc.spawn(prefab_id) or nc.spawn(prefab_id, x, y, z); check id, err separately";
        if(op==physicsCreateBody)description+=" | expected {prefab='mod.id', position={x,y,z}, material='mod:name'} and physics_models capability";
        lua_Debug caller{};
        const bool located=lua_getstack(L,1,&caller)&&lua_getinfo(L,"Sln",&caller)&&caller.currentline>0;
        const auto code=located?diagnostics::excerpt(source,caller.currentline):std::string{};
        std::string_view file=located&&caller.source?std::string_view(caller.source,caller.srclen):std::string_view{};
        if(!file.empty()&&file.front()=='@')file.remove_prefix(1);
        diagnostics::rejected(subsystem,operationName(op),owner,reason,description,
            {file,located&&caller.name?caller.name:"",code,located?caller.currentline:0});
    }catch(...){}
}
bool readId(lua_State* L, int index, EntityId& id) {
    if (!lua_isinteger(L, index)) return false;
    id = lua_tointeger(L, index);
    return id > 0;
}
bool readNumber(lua_State* L, int index, double& value) {
    if (lua_type(L, index) != LUA_TNUMBER) return false;
    value = lua_tonumber(L, index);
    return true;
}
bool validSmokeTexture(const std::string& path){
    if(path.rfind("textures/",0)!=0||path.size()>200||path.find('\\')!=std::string::npos||path.find(':')!=std::string::npos||path.find('\0')!=std::string::npos)return false;
    for(std::size_t p=0;p<path.size();){const auto end=path.find('/',p);const auto part=path.substr(p,end==std::string::npos?end:end-p);if(part.empty()||part=="."||part=="..")return false;if(end==std::string::npos)return true;p=end+1;}return false;
}
bool validUiText(const char* text,std::size_t size){
    for(std::size_t i=0;i<size;){const auto c=static_cast<unsigned char>(text[i]);if(c<32||c==127)return false;if(c<128){++i;continue;}
        const std::size_t n=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;if(!n||i+n>size)return false;
        for(std::size_t j=1;j<n;++j)if((static_cast<unsigned char>(text[i+j])&0xc0)!=0x80)return false;
        const auto next=static_cast<unsigned char>(text[i+1]);if((c==0xe0&&next<0xa0)||(c==0xed&&next>=0xa0)||(c==0xf0&&next<0x90)||(c==0xf4&&next>0x8f))return false;i+=n;
    }return true;
}
void stringField(lua_State* L, const char* key, const std::string& value) {
    lua_pushlstring(L, value.data(), value.size());
    lua_setfield(L, -2, key);
}
void stringField(lua_State* L, const char* key, const char* value) {
    lua_pushstring(L, value);
    lua_setfield(L, -2, key);
}
void positionField(lua_State* L, const char* key, Position position) {
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, position.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, position.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, position.z); lua_setfield(L, -2, "z");
    lua_setfield(L, -2, key);
}

int visualClock(lua_State* L) {
    using Clock = std::chrono::steady_clock;
    lua_pushnumber(L, std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
    return 1;
}

int newPhysicsVisualRouter(lua_State* L) {
    static constexpr char source[] =
#include "PhysicsVisualLua.inc"
    ;
    const int args = lua_gettop(L);
    if (lua_isnil(L, lua_upvalueindex(1))) {
        if (luaL_loadbufferx(L, source, sizeof(source) - 1, "=nc.physics_visual", "t") != LUA_OK)
            return lua_error(L);
        lua_pushcfunction(L, visualClock);
        lua_pushinteger(L, physics::eventSchemaVersion);
        lua_call(L, 2, 1);
        lua_replace(L, lua_upvalueindex(1));
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, args, 1);
    return 1;
}
}

struct ClientBridge::Runtime {
    ClientBridge* bridge;
    std::string id, file, source, faultType, diagnosticContextValue, lastTraceback, lastExcerpt, materialErrorDetail;
    std::vector<std::string> dependencies;
    lua_State* state = nullptr;
    int reference = LUA_NOREF;
    enum Task { bootstrap, load, text, callback, eventCallback } task = bootstrap;
    const char* callbackName = nullptr;
    const char* argument = nullptr;
    double number = 0;
    std::size_t used = 0, logUsed = 0, logWindowUsed = 0;
    bool denied = false, enabled = false, closing = false;
    bool unloading = false, starting = true;
    bool initialEnvironmentApplied = false;
    bool hotReload = false, stagingReload = false;
    std::string entry;
    std::map<std::string,OverlayLabel> reloadLabels;
    int frameInstructions=1000000, frameCommands=512, frameHandlers=128, frameEmits=128;
    LuaEvent event;
    int eventReference = LUA_NOREF;
    std::string pendingName, pendingKey;
    EventData pendingData;
    std::set<std::string> capabilities;
    ModOptions options;
    PlayerContext playerResult;
    AimHit rayResult;
    std::vector<EntityId> queryResult;
    OptionValue optionResult=false;
    minecraft::Snapshot minecraftResult;
    WorkspaceWindow workspaceWindow;
    WorkspaceWidget workspaceWidget;
    WorkspaceTool workspaceTool;
    bool workspaceResult=false;
    SessionText fileText;
    std::vector<SessionFileEntry> fileEntries;
    std::string filePath,fileTarget,fileContent,fileExpected,fileError;
    lighting::LightDesc lightDesc;
    lighting::LightHandle lightHandle;
    lighting::LightResult lightResult;
    std::optional<lighting::LightStatus> lightStatus;
    lighting::LightLimits lightLimits;
    std::vector<lighting::LogicalLight> lightListResult;
    lighting::Profile profileDesc;
    lighting::ProfileStatus profileResult;
    CameraMode cameraMode;
    CameraState cameraState;
    AvatarPose avatarPose;
    std::shared_ptr<const ModFileSystem> files;
    materials::Definition materialDefinition;
    std::optional<materials::Definition> materialResult;
    std::vector<materials::Definition> materialList;
    materials::Instance materialInstance;
    std::optional<EntityMetadata> materialEntity;
    physics::PhysicsModelParameters physicsParameters;
    std::vector<physics::PhysicsModelDefinition>physicsDefinitions;
    std::vector<physics::PhysicsModelInstance> physicsInstances;std::vector<physics::JointInstance> physicsJoints;
    std::shared_ptr<const physics::IPhysicsModel>physicsDefinition;
    std::optional<physics::PhysicsModelInstance>physicsInstance;
    std::optional<physics::JointInstance>physicsJoint;
    std::optional<physics::BodySample>physicsBody;
    std::vector<physics::QueryHit>physicsHits;
    std::vector<physics::InteractionResult>physicsResults;
    physics::JointDesc jointDesc;physics::Query physicsQuery;physics::Force physicsForce;
    physics::ReplicationFrame physicsFrame;
    physics::Inspection physicsInspection;
    VisualCommand visualCommand;
    VisualState visualResult;
    std::chrono::steady_clock::time_point variantWindow{};
    unsigned variantLoads=0;
    std::optional<EntityMetadata> sheetEntity;
    std::uint64_t physicsSequence=0;
    unsigned fileCalls=0;
    StaticRegion region;
    WorldEnvironment environment;
    std::chrono::steady_clock::time_point lastNotice{};
    std::chrono::steady_clock::time_point deadline, logWindow = std::chrono::steady_clock::now();
    Runtime(ClientBridge& host, std::string owner) : bridge(&host), id(std::move(owner)) { faultType.reserve(32); }
};
replication::Snapshot ClientBridge::captureReplication() {
    auto snapshot=world_.captureReplication();
    if(host_.player){
        const auto player=host_.player();
        snapshot.localPlayer=replication::LocalPlayerState{player.feet,player.direction,
            player.velocity,player.health,player.crouched,player.grounded};
    }
    return snapshot;
}

ClientBridge::ClientBridge(World& world, LuaLimits limits, DiagnosticSink sink)
    : world_(world), limits_(limits), sink_(std::move(sink)), spawnables_(world.prefabs().list()), workspace_(world), scenarios_(world) {
    workspace_.worldClick=[this](EntityId id){return scenarios_.worldClick(id);};
    if (!limits_.memoryBytes || !limits_.totalMemoryBytes || limits_.instructions < 1000
        || limits_.commands < 1 || !limits_.logBytes) throw std::invalid_argument("invalid_lua_limits");
    workspace_.emit=[this](LuaEvent event){event.depth=pumping_?eventDepth_+1:0;const auto owner=event.target;if(events_.enqueue(std::move(event)))eventOverflow_.insert(owner);};
    worldObserver_=world_.observe([this](const WorldChange& c) {
        if(c.removed){workspace_.removed(c.id);publicData_.removeEntity(c.id);}
        if(!events_.hasOwner(c.owner)) return;
        LuaEvent e{c.removed?"entity:removed":"entity:spawn",c.owner,{},
            {{"prefab_id",c.prefabId},{"x",c.position.x},{"y",c.position.y},{"z",c.position.z}}};
        if(c.removed) e.removedId=c.id; else e.entity=c.id;
        e.depth=pumping_?eventDepth_+1:0;
        if(events_.enqueue(std::move(e))) eventOverflow_.insert(c.owner);
    });
}
ClientBridge::~ClientBridge() {
    world_.unobserve(worldObserver_);
    for (auto& mod : mods_) close(*mod);
    if (test_) close(*test_);
}
void* ClientBridge::allocate(void* userdata, void* pointer, std::size_t oldSize, std::size_t newSize) noexcept {
    auto* runtime = static_cast<Runtime*>(userdata);
    auto* self = runtime->bridge;
    if (!pointer) oldSize = 0; // Lua passes a type tag, NOT an allocation size, for new objects.
    if (!newSize) {
        std::free(pointer);
        runtime->used -= oldSize;
        self->totalMemoryUsed_ -= oldSize;
        return nullptr;
    }
    if (newSize > oldSize) {
        const auto extra = newSize - oldSize;
        if (extra > self->limits_.memoryBytes - runtime->used
            || extra > self->limits_.totalMemoryBytes - self->totalMemoryUsed_) {
            runtime->denied = true;
            return nullptr;
        }
    }
    void* result = std::realloc(pointer, newSize);
    if (result) {
        runtime->used = runtime->used - oldSize + newSize;
        self->totalMemoryUsed_ = self->totalMemoryUsed_ - oldSize + newSize;
    }
    return result;
}
std::string ClientBridge::initialize(Runtime& runtime) {
    runtime.closing = false;
    runtime.denied = false;
#if LUA_VERSION_NUM >= 505
    runtime.state = lua_newstate(allocate, &runtime, luaL_makeseed(nullptr));
#else
    runtime.state = lua_newstate(allocate, &runtime);
#endif
    if (!runtime.state) {
        runtime.faultType = runtime.denied ? "memory_limit" : "allocation_error";
        return "lua_state_allocation_failed";
    }
    *static_cast<Runtime**>(lua_getextraspace(runtime.state)) = &runtime;
    runtime.task = Runtime::bootstrap;
    return invoke(runtime);
}
int ClientBridge::protectedCall(lua_State* L) {
    auto* runtime = static_cast<Runtime*>(lua_touserdata(L, 1));
    auto* self = runtime->bridge;
    lua_settop(L, 0);
    if (runtime->task == Runtime::bootstrap) {
        const luaL_Reg libraries[] = {{"_G", luaopen_base}, {LUA_TABLIBNAME, luaopen_table},
            {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}};
        for (const auto& lib : libraries) {
            luaL_requiref(L, lib.name, lib.func, 1);
            lua_pop(L, 1);
        }
        for (const char* name : {"dofile", "loadfile", "load", "collectgarbage", "pcall", "xpcall"}) {
            lua_pushnil(L); lua_setglobal(L, name);
        }
        lua_pushcfunction(L, boundedPrint); lua_setglobal(L, "print");
        lua_pushcfunction(L, safeSetMetatable); lua_setglobal(L, "setmetatable");
        self->pushApi(); lua_setglobal(L, "nc");
        lua_gc(L,LUA_GCCOLLECT); // Reclaim temporary bootstrap tables before user quota is exercised.
        return 0;
    }
    if (runtime->task == Runtime::load || runtime->task == Runtime::text) {
        const int status = luaL_loadbufferx(L, runtime->source.data(), runtime->source.size(), runtime->file.c_str(), "t");
        if (status != LUA_OK) {
            // Assign a short pre-reserved host string before rethrowing the Lua error.
            runtime->faultType = status == LUA_ERRSYNTAX ? "syntax_error" : "memory_limit";
            return lua_error(L);
        }
        const int base = lua_gettop(L) - 1;
        lua_call(L, 0, runtime->task == Runtime::load ? LUA_MULTRET : 0);
        if (runtime->task == Runtime::load) {
            if (lua_gettop(L) == base) lua_newtable(L);
            if (!lua_istable(L, base + 1)) {
                runtime->faultType = "contract_error";
                return luaL_error(L, "mod_must_return_table: expected a callback table or no return value; got %s",
                                  luaL_typename(L, base + 1));
            }
            lua_settop(L, base + 1); // Earlier versions only consumed the first result.
            runtime->reference = luaL_ref(L, LUA_REGISTRYINDEX);
        }
        return 0;
    }
    if(runtime->task==Runtime::eventCallback) {
        lua_rawgeti(L,LUA_REGISTRYINDEX,runtime->eventReference);
        pushEvent(L,runtime->event);
        lua_call(L,1,0);
        return 0;
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, runtime->reference);
    lua_pushstring(L, runtime->callbackName);
    lua_rawget(L, -2); // Do not run a module table's __index outside the callback budget.
    if (lua_isnil(L, -1)) return 0;
    if (!lua_isfunction(L, -1)) { runtime->faultType = "contract_error"; return luaL_error(L, "callback_must_be_function"); }
    lua_remove(L, -2);
    const int arguments = std::strcmp(runtime->callbackName,"on_start")==0
        ||std::strcmp(runtime->callbackName,"on_load")==0||std::strcmp(runtime->callbackName,"on_unload")==0?0:1;
    if (arguments) {
        if (runtime->stagingReload) {
            lua_newtable(L);
            lua_Integer index=0;
            for(const auto& [id,entity]:self->world_.entities())if(entity.owner==runtime->id){
                lua_pushinteger(L,id);lua_rawseti(L,-2,++index);
            }
        }else if (runtime->argument) lua_pushstring(L, runtime->argument);
        else lua_pushnumber(L, runtime->number);
    }
    lua_call(L, arguments, 0);
    return 0;
}
int ClientBridge::replicationApi(lua_State* L){
    auto* runtime=*static_cast<Runtime**>(lua_getextraspace(L));
    auto& bridge=*runtime->bridge;
    const auto op=lua_tointeger(L,lua_upvalueindex(1));
    std::size_t channelSize=0;
    const char* channel=lua_type(L,1)==LUA_TSTRING?lua_tolstring(L,1,&channelSize):nullptr;
    const char* error=nullptr;
    const replication::DataValue* value=nullptr;
    const int args=lua_gettop(L);
    const int entityIndex=op==1?3:2;
    EntityId id=0;
    if(!channel || !channelSize || channelSize>48 || std::memchr(channel,0,channelSize))error="invalid_channel";
    else if(op!=2 && (runtime->stagingReload || runtime->unloading))error="replication_write_unavailable";
    else if((op==0 && args!=2) || (op==1 && (args<2 || args>3)) ||
            (op==2 && (args<1 || args>2)))error="invalid_arguments";
    else if(op!=0 && args==entityIndex &&
            (!lua_isinteger(L,entityIndex)||(id=lua_tointeger(L,entityIndex))<=0))error="invalid_entity_id";
    if(!error)try{
        if(id && !bridge.world_.get(id,runtime->id))error="replication_entity_forbidden";
        else if(op==0){
            const auto version=lua_tointeger(L,2);
            if(!lua_isinteger(L,2) || version<=0 || version>UINT32_MAX)error="invalid_version";
            else error=bridge.publicData_.declare(runtime->id,channel,static_cast<std::uint32_t>(version));
        }else if(op==1){
            std::size_t size=0;
            const auto* payload=lua_type(L,2)==LUA_TSTRING?lua_tolstring(L,2,&size):nullptr;
            if(!payload || size>1024)error="invalid_payload";
            else error=bridge.publicData_.write(runtime->id,channel,id,{payload,size},bridge.world_.physicsModels().tick());
        }else{
            value=bridge.publicData_.read(runtime->id,channel,id);
            if(!value)error="replication_value_missing";
        }
    }catch(...){bridge.engineFailure_=std::current_exception();error="internal_error";}
    if(error){lua_pushnil(L);lua_pushstring(L,error);return 2;}
    if(value){lua_pushlstring(L,value->payload.data(),value->payload.size());return 1;}
    lua_pushboolean(L,1);return 1;
}

void ClientBridge::pushApi() {
    lua_createtable(state_, 0, 32);
    lua_createtable(state_,0,4);
    const char* replicationNames[]={"declare","set","get"};
    for(int op=0;op<3;op++){
        lua_pushinteger(state_,op);
        lua_pushcclosure(state_,replicationApi,1);
        lua_setfield(state_,-2,replicationNames[op]);
    }
    lua_pushinteger(state_,1);
    lua_setfield(state_,-2,"version");
    lua_setfield(state_,-2,"replication");
    lua_createtable(state_, 0, 2);
    lua_pushnil(state_);
    lua_pushcclosure(state_, newPhysicsVisualRouter, 1);
    lua_setfield(state_, -2, "new");
    lua_pushcfunction(state_,directDispatch<visualModelPose>);
    lua_setfield(state_, -2, "model_pose");
    const lua_CFunction operations[]={directDispatch<visualState>,directDispatch<visualTransform>,
        directDispatch<visualPlay>,directDispatch<visualVariant>};
    for(int op=visualState;op<=visualVariant;++op){
        lua_pushcfunction(state_,operations[op-visualState]);
        lua_setfield(state_,-2,visualNames[op-visualState]);
    }
    lua_pushinteger(state_, 1);
    lua_setfield(state_, -2, "version");
    lua_setfield(state_, -2, "physics_visual");
    const lua_CFunction direct[]={directDispatch<0>,directDispatch<1>,directDispatch<2>,directDispatch<3>,directDispatch<4>,directDispatch<5>,directDispatch<6>,directDispatch<7>,directDispatch<8>,directDispatch<9>,directDispatch<10>};
    static_assert(operationCount==11,"Review direct API operation mapping");
    for (int op = 0; op < operationCount; ++op) {
        lua_pushcfunction(state_,direct[op]);
        lua_setfield(state_, -2, directNames[op]);
    }
    const char* groups[]={"input","events"};
    for(const char* group:groups) {
        lua_createtable(state_,0,4);
        const int first=std::strcmp(group,"input")==0?registerAction:subscribeEvent;
        const int last=first==registerAction?registerAction:emitEvent;
        const char* apiNames[]={"register_action","on","off","declare","emit"};
        for(int op=first;op<=last;++op) {
            lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,apiNames[op-registerAction]);
        }
        if(first==registerAction){lua_pushinteger(state_,inputActionEnabled);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,"set_action_enabled");}
        lua_setfield(state_,-2,group);
    }
    for(const char* group:{"player","world","settings","ui"}) {
        lua_createtable(state_,0,2);
        const int first=std::strcmp(group,"player")==0?playerState:std::strcmp(group,"world")==0?raycastWorld:std::strcmp(group,"settings")==0?getSetting:notifyPlayer;
        const int last=first==playerState?impulsePlayer:first==raycastWorld?queryRadius:first;
        for(int op=first;op<=last;++op){if(first==playerState&&op!=playerState&&op!=impulsePlayer)continue;
            lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);
            lua_setfield(state_,-2,op==playerState?"get_state":op==impulsePlayer?"apply_impulse":op==raycastWorld?"raycast":op==queryRadius?"query_radius":op==getSetting?"get":"notify");}
        auto extra=[&](int op,const char* name){lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,name);};
        if(first==playerState){extra(configureMotion,"configure_motion");extra(playerVelocity,"set_velocity");extra(resetMotion,"reset_motion");extra(playerController,"configure_controller");extra(playerHealth,"change_health");extra(playerZoom,"zoom");}
        if(first==playerState){extra(playerTeleport,"teleport");extra(playerAnchor,"anchor");}
        if(first==notifyPlayer){extra(overlayLabel,"label");extra(equipModel,"equip_model");extra(overlayMeter,"meter");extra(visualEffect,"effect");extra(equipSlot,"equip_slot");extra(playAnimation,"play_animation");extra(hudLayout,"hud");extra(hudWidget,"widget");extra(visualBeam,"beam");extra(playSound,"sound");extra(worldProjectile,"projectile");extra(modelSmoke,"emit_smoke");extra(emitParticles,"particles");lua_pushinteger(state_,1);lua_setfield(state_,-2,"world_anchor_version");}
        if(first==raycastWorld){extra(directionalRay,"raycast_direction");extra(worldRayFrom,"raycast_from");extra(worldLight,"set_light");extra(worldRemoveLight,"remove_light");extra(worldSphereFrom,"spherecast_from");}
        if(first==raycastWorld){extra(regionSet,"set_region");extra(regionRemove,"remove_region");extra(environmentSet,"set_environment");extra(environmentReset,"reset_environment");extra(worldShiftOrigin,"shift_origin");lua_pushinteger(state_,1);lua_setfield(state_,-2,"sky_version");lua_pushinteger(state_,1);lua_setfield(state_,-2,"origin_version");lua_pushinteger(state_,1);lua_setfield(state_,-2,"extension_version");lua_pushinteger(state_,worldRegionLimit);lua_setfield(state_,-2,"region_limit");lua_pushinteger(state_,1);lua_setfield(state_,-2,"surface_version");lua_pushinteger(state_,1);lua_setfield(state_,-2,"heightfield_version");lua_pushinteger(state_,1);lua_setfield(state_,-2,"ground_cover_version");lua_pushinteger(state_,1);lua_setfield(state_,-2,"scatter_falloff_version");lua_pushinteger(state_,0);lua_setfield(state_,-2,"experimental_gi_version");}
        lua_setfield(state_,-2,group);
    }
    lua_createtable(state_,0,4);
    const char* lightNames[]={"create","update","remove","get","capabilities","find","list","set_profile","get_profile","reset_profile","patch","set_color"};
    for(int op=lightCreate;op<=lightColor;++op){lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,lightNames[op-lightCreate]);}
    lua_pushinteger(state_,lighting::lightApiVersion);lua_setfield(state_,-2,"experimental_version");lua_setfield(state_,-2,"lighting");
    lua_createtable(state_,0,4);
    const char* mcNames[]={"open","close","get_state","command"};
    for(int op=minecraftOpen;op<=minecraftCommand;++op){
        lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,mcNames[op-minecraftOpen]);
    }
    lua_setfield(state_,-2,"minecraft");
    lua_createtable(state_,0,15);
    const char* workspaceNames[]={"window","open","close","destroy","widget","remove_widget","tool","remove_tool","register_interaction","activate_interaction","select","selected","cursor_hit","drop","get_state","get_widget","get_window","grab"};
    for(int op=workspaceWindow;op<=workspaceGrab;++op){lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,workspaceNames[op-workspaceWindow]);}
    lua_setfield(state_,-2,"workspace");
    lua_createtable(state_,0,7);
    const char* fileNames[]={"root","list","read","write","mkdir","rename","remove"};
    for(int op=filesRoot;op<=filesRemove;++op){lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,fileNames[op-filesRoot]);}
    lua_setfield(state_,-2,"files");
    lua_newtable(state_);
    const char* scenarioNames[] = {"start", "stop", "status", "example"};
    for(int op=scenarioStart;op<=scenarioExample;++op){
        lua_pushinteger(state_,op);
        lua_pushcclosure(state_,dispatch,1);
        lua_setfield(state_,-2,scenarioNames[op-scenarioStart]);
    }
    lua_setfield(state_,-2,"scenario");
    lua_createtable(state_,0,2);
    lua_pushinteger(state_,sessionState);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,"get_state");
    lua_pushinteger(state_,1);lua_setfield(state_,-2,"version");lua_setfield(state_,-2,"session");
    for(const char* group:{"camera","avatar"}) {
        lua_createtable(state_,0,3);const bool camera=std::strcmp(group,"camera")==0;
        for(int i=0;i<2;++i){const int op=camera?(i?cameraGet:cameraSet):(i?avatarClear:avatarSet);
            lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);
            lua_setfield(state_,-2,camera?(i?"get_state":"set_mode"):(i?"clear_pose":"set_pose"));}
        lua_pushinteger(state_,0);lua_setfield(state_,-2,"experimental_version");lua_setfield(state_,-2,group);
    }
    for(const char* group:{"materials","entity"}){
        lua_createtable(state_,0,8);const bool registry=std::strcmp(group,"materials")==0;
        const int first=registry?materialRegister:entitySetMaterial,last=registry?materialRemove:entityClearMaterial;
        for(int op=first;op<=last;++op){lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,materialNames[op-materialRegister]);}
        lua_pushinteger(state_,materials::apiVersion);lua_setfield(state_,-2,"experimental_version");lua_setfield(state_,-2,group);
    }
    lua_createtable(state_,0,24);
    for(int op=physicsList;op<=physicsInspect;++op){if(op>=physicsDebugBodies&&!(*static_cast<Runtime**>(lua_getextraspace(state_)))->capabilities.count("physics_debug"))continue;lua_pushinteger(state_,op);lua_pushcclosure(state_, dispatch, 1);lua_setfield(state_,-2,physicsNames[op-physicsList]);}
    const char* sheetNames[] = {"set_sheet", "begin_sheet_cut", "sample_sheet_cut", "sheet_state", "finish_sheet_cut"};
    for (int op = physicsSheetSet; op <= physicsSheetFinish; ++op) {
        lua_pushinteger(state_, op); lua_pushcclosure(state_, dispatch, 1);
        lua_setfield(state_, -2, sheetNames[op - physicsSheetSet]);
    }
    lua_pushinteger(state_,0);lua_setfield(state_,-2,"experimental_version");lua_setfield(state_,-2,"physics");
    lua_createtable(state_,0,3);
    for(const auto& api:{std::pair<int,const char*>{diagnosticLog,"log"},{diagnosticContext,"set_context"}}){
        lua_pushinteger(state_,api.first);lua_pushcclosure(state_,dispatch,1);lua_setfield(state_,-2,api.second);
    }
    lua_pushinteger(state_,1);lua_setfield(state_,-2,"version");lua_setfield(state_,-2,"diagnostics");
    lua_gc(state_,LUA_GCCOLLECT);
    color::installLazy(state_);
}
void ClientBridge::instructionHook(lua_State* L, lua_Debug*) {
    auto* runtime = *static_cast<Runtime**>(lua_getextraspace(L));
    auto* self = runtime->bridge;
    self->instructions_ -= 1000;
    if((!runtime->starting||runtime->task==Runtime::eventCallback)&&!runtime->unloading) {
        runtime->frameInstructions-=1000;
        if(runtime->frameInstructions<=0) { runtime->faultType="frame_instruction_limit";luaL_error(L,"frame_instruction_limit"); }
    }
    if (self->instructions_ <= 0) { runtime->faultType = "instruction_limit"; luaL_error(L, "instruction_limit"); }
    if (std::chrono::steady_clock::now() > runtime->deadline) { runtime->faultType = "time_limit"; luaL_error(L, "time_limit"); }
}
int ClientBridge::boundedPrint(lua_State* L) {
    auto* runtime = *static_cast<Runtime**>(lua_getextraspace(L));
    const auto cap = runtime->bridge->limits_.logBytes;
    std::size_t bytes = 1;
    // No tostring metamethods and no C++ temporary objects across allocating Lua calls.
    for (int i = 1; i <= lua_gettop(L); ++i) {
        std::size_t length = 0;
        if (lua_type(L, i) == LUA_TSTRING) lua_tolstring(L, i, &length);
        else length = 32;
        if (length > cap || bytes > cap - length) { runtime->faultType = "log_limit"; return luaL_error(L, "log_limit"); }
        bytes += length + 1;
    }
    if (bytes > cap || runtime->logUsed > cap - bytes
        || runtime->logWindowUsed > 4 * cap - bytes) { runtime->faultType = "log_limit"; return luaL_error(L, "log_limit"); }
    runtime->logUsed += bytes;
    runtime->logWindowUsed += bytes;
    try{std::string output;
    for (int i = 1; i <= lua_gettop(L); ++i) {
        if (i > 1) output+='\t';
        if (lua_type(L, i) == LUA_TSTRING) {
            std::size_t length = 0;
            const char* value = lua_tolstring(L, i, &length);
            output.append(value,length);
        } else if (lua_type(L, i) == LUA_TNUMBER) {
            char number[48]{};
            std::snprintf(number,sizeof(number),"%.14g",lua_tonumber(L,i));
            output+=number;
        }
        else if (lua_isboolean(L, i)) output+=lua_toboolean(L,i)?"true":"false";
        else output+=luaL_typename(L,i);
    }
    diagnostics::log(diagnostics::Level::info,"LUA","print",output,runtime->id,runtime->diagnosticContextValue);
    const auto clean=diagnostics::scrub(output);
    std::printf("[MOD_PRINT] %s: %s\n",runtime->id.c_str(),clean.c_str());
    }catch(...){}
    return 0;
}
int ClientBridge::safeSetMetatable(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    if (!lua_isnil(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        for (const char* name : {"__gc", "__close"}) {
            lua_pushstring(L, name);
            lua_rawget(L, 2);
            if (!lua_isnil(L, -1)) return luaL_error(L, "finalizer_forbidden");
            lua_pop(L, 1);
        }
    }
    if (luaL_getmetafield(L, 1, "__metatable")) return luaL_error(L, "protected_metatable");
    lua_settop(L, 2);
    lua_setmetatable(L, 1);
    lua_pushvalue(L, 1);
    return 1;
}
int ClientBridge::dispatch(lua_State* L) noexcept {
    return dispatchOperation(L,static_cast<int>(lua_tointeger(L,lua_upvalueindex(1))));
}
int ClientBridge::dispatchOperation(lua_State* L,int op) noexcept {
    auto* runtime = *static_cast<Runtime**>(lua_getextraspace(L));
    auto* self = runtime->bridge;
    self->error_ = nullptr;
    if (runtime->closing) return luaL_error(L, "mod_disabled");
    if(runtime->stagingReload&&op!=registerAction&&op!=subscribeEvent&&op!=unsubscribeEvent&&
       op!=declareEvent&&op!=inputActionEnabled&&op!=get&&op!=list&&op!=getSetting&&
       op!=sessionState&&op!=playerState&&op!=overlayLabel)
        return luaL_error(L,"operation_not_allowed_during_reload");
    if((!runtime->starting||runtime->task==Runtime::eventCallback)&&!runtime->unloading&&--runtime->frameCommands<0) { runtime->faultType="frame_command_limit";return luaL_error(L,"frame_command_limit"); }
    if (--self->commands_ < 0) { runtime->faultType = "command_limit"; return luaL_error(L, "command_limit"); }
    if(op==diagnosticLog||op==diagnosticContext){
        const int argc=lua_gettop(L);
        const auto fail=[&](){lua_pushnil(L);lua_pushliteral(L,"invalid_diagnostics_arguments");return 2;};
        if(op==diagnosticContext&&argc==1&&lua_isnil(L,1)){
            runtime->diagnosticContextValue.clear();lua_pushboolean(L,1);return 1;
        }
        const int field=op==diagnosticLog?2:1;
        std::size_t length=0;
        const auto* value=lua_type(L,field)==LUA_TSTRING?lua_tolstring(L,field,&length):nullptr;
        if(!value||std::memchr(value,0,length))return fail();
        if(op==diagnosticContext){
            if(argc!=1||length>120)return fail();
            try{runtime->diagnosticContextValue.assign(value,length);}catch(...){return fail();}
        }else{
            if(argc!=2||length>512||lua_type(L,1)!=LUA_TSTRING)return fail();
            const std::string_view level(lua_tostring(L,1),lua_rawlen(L,1));
            using diagnostics::Level;
            Level severity;
            if(level=="INFO"||level=="info")severity=Level::info;
            else if(level=="WARN"||level=="warn")severity=Level::warn;
            else if(level=="ERROR"||level=="error")severity=Level::error;
            else if(level=="DEBUG"||level=="debug")severity=Level::debug;
            else return fail();
            diagnostics::log(severity,"LUA","mod_log",{value,length},runtime->id,runtime->diagnosticContextValue);
        }
        lua_pushboolean(L,1);
        return 1;
    }
    if(diagnostics::tracing()){
        try{diagnostics::log(diagnostics::Level::trace,"LUA",operationName(op),{},runtime->id,runtime->diagnosticContextValue);}catch(...){}
    }
    if(op>=visualModelPose&&op<=visualVariant)return presentationApi(L,op);
    if(op>=physicsList)return physicsApi(L,op);
    if(op>=materialRegister)return materialsApi(L,op);
    if(op==inputActionEnabled)return eventApi(L,op);
    if(op>=cameraSet)return presentationApi(L,op);
    if(op>=lightCreate)return lightingApi(L,op);
    if(op>=regionSet)return regionApi(L,op);
    if(op>=scenarioStart)return scenarioApi(L,op);
    if(op>=filesRoot)return filesApi(L,op);
    if(op>=workspaceWindow)return workspaceApi(L,op);
    if(op>=minecraftOpen)return minecraftApi(L,op);
    if(op>=playerState)return gameplayApi(L,op);
    if(op>=operationCount) return eventApi(L,op);
    if(runtime->unloading&&op!=remove&&op!=get&&op!=list) { lua_pushnil(L);lua_pushliteral(L,"mod_unloading");return 2; }
    try {
        // Runtime identity is already bound to this Lua state. Keeping a second,
        // redundant owner upvalue in every API closure needlessly consumed the
        // small-heap budget as the API grew.
        self->execute(L, op, runtime->id);
    }
    catch (...) { self->engineFailure_ = std::current_exception(); self->error_ = "internal_error"; }
    if(self->eventOverflow_.count(runtime->id)) { runtime->faultType="event_queue_limit";return luaL_error(L,"event_queue_limit"); }
    if(self->error_)logRejection(L,op,runtime->id,self->error_,op==applyImpulse||op==setVelocity?"PHY":"LUA",runtime->source);
    // Lua may longjmp on allocation failure. All temporary C++ objects are gone before pushResult.
    return self->pushResult(L, op);
}
void ClientBridge::execute(lua_State* L, int op, const std::string& owner) {
    const int count = lua_gettop(L);
    const auto* runtime=*static_cast<Runtime**>(lua_getextraspace(L));
    const bool physicsAccess=runtime->capabilities.count("world_physics")!=0;
    const bool queryAccess=physicsAccess||runtime->capabilities.count("world_query")!=0;
    if (op == spawn) {
        if ((count != 1 && count != 4) || lua_type(L, 1) != LUA_TSTRING) {
            error_ = "invalid_arguments"; return;
        }
        size_t length = 0;
        const char* id = lua_tolstring(L, 1, &length);
        const auto prefab = canonicalId(std::string_view(id, length));
        if (!validId(prefab, true)) { error_ = "invalid_prefab_id"; return; }
        Position p;
        if (count == 4) {
            if (!readNumber(L, 2, p.x) || !readNumber(L, 3, p.y) || !readNumber(L, 4, p.z)) {
                error_ = "invalid_arguments"; return;
            }
        }
        const auto result = world_.spawn({prefab, p, owner});
        replyId_ = result.id;
        if (!result) error_ = errorName(result.error);
    } else if (op == remove || op == get || op == wake) {
        EntityId id = 0;
        if (count != 1 || !readId(L, 1, id)) { error_ = "invalid_entity_id"; return; }
        if (op == remove) {
            const auto error = world_.remove(id, owner);
            if (error != EntityError::none) error_ = entityErrorName(error);
        } else if (op == wake) {
            const auto error = world_.wake(id, physicsAccess?std::string():owner);
            if (error != EntityError::none) error_ = entityErrorName(error);
        } else {
            replyEntity_ = world_.get(id, queryAccess?std::string():owner);
            if (!replyEntity_) error_ = world_.get(id) ? "forbidden" : "unknown_entity";
        }
    } else if(op==setRotation){
        EntityId id=0;std::array<double,4> q;
        if(count!=5||!readId(L,1,id)){error_="invalid_rotation";return;}
        for(int i=0;i<4;++i)if(!readNumber(L,i+2,q[i])){error_="invalid_rotation";return;}
        const auto result=world_.setRotation(id,q,physicsAccess?std::string():owner);if(result!=EntityError::none)error_=entityErrorName(result);
    } else if (op == damageEntity) {
        EntityId id=0;double amount=0;
        if(count!=2||!readId(L,1,id)||!readNumber(L,2,amount)){error_="invalid_arguments";return;}
        const auto result=world_.damage(id,amount,physicsAccess?std::string():owner);
        if(result!=EntityError::none)error_=entityErrorName(result);
    } else if (op == list) {
        if (count != 0) error_ = "invalid_arguments";
    } else if (op == setPosition || op == setColor || op == applyImpulse || op == setVelocity) {
        EntityId id = 0;
        if (count != 4 || !readId(L, 1, id)) { error_ = "invalid_arguments"; return; }
        Position value;
        if (!readNumber(L, 2, value.x) || !readNumber(L, 3, value.y) || !readNumber(L, 4, value.z)) {
            error_ = "invalid_arguments"; return;
        }
        EntityError error = EntityError::none;
        if (op == setPosition) error = world_.setPosition(id, value, owner);
        else if (op == setColor) error = world_.setColor(id, {value.x, value.y, value.z}, owner);
        else if (op == setVelocity) error = world_.setVelocity(id, value, physicsAccess?std::string():owner);
        else error = world_.applyImpulse(id, value, physicsAccess?std::string():owner);
        if (error != EntityError::none) error_ = entityErrorName(error);
    } else error_ = "unsupported_operation";
}
int ClientBridge::pushResult(lua_State* L, int op) {
    if (error_) { lua_pushnil(L); lua_pushstring(L, error_); return 2; }
    if (op == spawn) { lua_pushinteger(L, replyId_); return 1; }
    else if (op == remove || op == setPosition || op == setColor || op == applyImpulse
        || op == setVelocity || op == wake || op == damageEntity ||op==setRotation) lua_pushboolean(L, 1);
    else if (op == list) {
        lua_createtable(L, static_cast<int>(spawnables_.size()), 0);
        lua_Integer catalogIndex = 0;
        for (size_t i = 0; i < spawnables_.size(); ++i) {
            if (!world_.isPrefabAvailable(spawnables_[i].id)) continue;
            lua_createtable(L, 0, 3);
            stringField(L, "id", spawnables_[i].id);
            stringField(L, "label", spawnables_[i].label);
            const auto* prefab = world_.prefabs().find(spawnables_[i].id);
            lua_pushboolean(L, prefab && prefab->physics.isDynamic()); lua_setfield(L, -2, "dynamic");
            if (prefab) stringField(L, "motion", motionName(prefab->physics.motion));
            lua_rawseti(L, -2, ++catalogIndex);
        }
    } else if (op == get) {
        lua_createtable(L, 0, 13);
        lua_pushinteger(L, replyEntity_->id); lua_setfield(L, -2, "id");
        stringField(L, "prefabId", replyEntity_->prefabId);
        positionField(L, "position", replyEntity_->position);
        positionField(L, "velocity", replyEntity_->velocity);
        positionField(L, "angular_velocity", replyEntity_->angularVelocity);
        lua_createtable(L, 0, 4);
        const char* components[] = {"w", "x", "y", "z"};
        for (int i = 0; i < 4; ++i) {
            lua_pushnumber(L, replyEntity_->rotation[i]); lua_setfield(L, -2, components[i]);
        }
        lua_setfield(L, -2, "rotation");
        stringField(L, "motion", motionName(replyEntity_->physics.motion));
        lua_pushnumber(L, replyEntity_->physics.mass); lua_setfield(L, -2, "mass");
        lua_pushnumber(L, replyEntity_->physics.density); lua_setfield(L, -2, "density");
        lua_pushnumber(L, replyEntity_->physics.volume); lua_setfield(L, -2, "volume");
        lua_pushboolean(L,replyEntity_->grounded);lua_setfield(L,-2,"grounded");
        lua_pushnumber(L,replyEntity_->health);lua_setfield(L,-2,"health");
        lua_pushboolean(L, replyEntity_->sleeping); lua_setfield(L, -2, "sleeping");
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, replyEntity_->color[0]); lua_setfield(L, -2, "r");
        lua_pushnumber(L, replyEntity_->color[1]); lua_setfield(L, -2, "g");
        lua_pushnumber(L, replyEntity_->color[2]); lua_setfield(L, -2, "b");
        lua_setfield(L, -2, "color");
        lua_pushboolean(L, replyEntity_->physics.isDynamic()); lua_setfield(L, -2, "dynamic");
    }
    lua_pushnil(L);
    return 2;
}
std::string ClientBridge::invoke(Runtime& runtime) {
    state_ = runtime.state;
    instructions_ = limits_.instructions;
    commands_ = limits_.commands;
    runtime.logUsed = 0;
    runtime.denied = false;
    runtime.faultType.clear();
    engineFailure_ = nullptr;
    if((!runtime.starting||runtime.task==Runtime::eventCallback)&&!runtime.unloading&&--runtime.frameHandlers<0) {
        runtime.faultType="frame_callback_limit";state_=nullptr;return "frame_callback_limit";
    }
    runtime.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
    if (std::chrono::steady_clock::now() - runtime.logWindow >= std::chrono::seconds(1)) {
        runtime.logWindow = std::chrono::steady_clock::now();
        runtime.logWindowUsed = 0;
    }
    // Both pushes use existing stack space and allocate no closures (zero upvalues).
    // EVERYTHING that can allocate Lua memory, including bootstrap/callback lookup,
    // argument creation, parsing and reply construction, runs inside this pcall.
    runtime.lastTraceback.clear();runtime.lastExcerpt.clear();
    const bool timed=diagnostics::debugging();
    const auto started=timed?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    lua_pushcfunction(state_,traceback);
    const int handler=lua_gettop(state_);
    lua_pushcfunction(state_, protectedCall);
    lua_pushlightuserdata(state_, &runtime);
    lua_sethook(state_, instructionHook, LUA_MASKCOUNT, 1000);
    const int status = lua_pcall(state_, 1, 0, handler);
    lua_sethook(state_, nullptr, 0, 0);
    std::string error;
    if (status != LUA_OK) {
        std::size_t length = 0;
        const char* message = lua_type(state_, -1) == LUA_TSTRING ? lua_tolstring(state_, -1, &length) : nullptr;
        error = message ? std::string(message, std::min<std::size_t>(length, 4096)) : "lua_error_non_string";
        if(auto marker=error.find("\nstack traceback:");marker!=std::string::npos){
            runtime.lastTraceback=error.substr(marker+1);
            error.resize(marker);
        }
        runtime.lastExcerpt=diagnostics::excerpt(runtime.source,failureLine(error));
        if (status == LUA_ERRMEM) runtime.faultType = runtime.denied ? "memory_limit" : "allocation_error";
        if (runtime.faultType.empty()) runtime.faultType = "runtime_error";
    }
    if (status == LUA_OK && std::chrono::steady_clock::now() > runtime.deadline) {
        runtime.faultType = "time_limit";
        error = "time_limit: callback exceeded 50 ms (native calls checked after return)";
    }
    lua_settop(state_, 0);
    state_ = nullptr;
    if(timed){
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        if(elapsed>=2.0||diagnostics::tracing())
            diagnostics::log(diagnostics::Level::debug,"LUA","callback_cpu_ms",std::to_string(elapsed),runtime.id,runtime.callbackName?runtime.callbackName:"entry");
    }
    if (engineFailure_) std::rethrow_exception(engineFailure_);
    return error;
}
void ClientBridge::close(Runtime& runtime) {
    runtime.enabled = false;
    workspace_.cleanup(runtime.id);
    if (!runtime.state) return;
    if(runtime.id==minecraftOwner_){minecraft_.close();minecraftOwner_.clear();}
    if(host_.cleanup)host_.cleanup(runtime.id);
    world_.physicsModels().cleanup(runtime.id);
    world_.removeMaterials(runtime.id);
    closeVm(runtime);
}
void ClientBridge::closeVm(Runtime& runtime) {
    if(!runtime.state)return;
    runtime.closing = true;
    // User __gc/__close finalizers are forbidden by safeSetMetatable: stock Lua
    // suppresses hooks during __gc. Keep the hook and command guard as defence in depth.
    instructions_ = limits_.instructions;
    runtime.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
    lua_sethook(runtime.state, instructionHook, LUA_MASKCOUNT, 1000);
    lua_close(runtime.state);
    runtime.state = nullptr;
    runtime.reference = LUA_NOREF;
    runtime.source.clear();
    runtime.event={};runtime.pendingData.clear();
}
void ClientBridge::record(ModDiagnostic diagnostic) {
    diagnostic.line=failureLine(diagnostic.message);
    diagnostic.message=diagnostics::scrub(diagnostic.message);
    diagnostic.file=diagnostics::scrub(diagnostic.file);
    diagnostic.traceback=diagnostics::scrub(diagnostic.traceback);
    diagnostic.cause=diagnostics::scrub(diagnostic.cause);
    diagnostics_.push_back(std::move(diagnostic));
    std::cout << "[MOD_ERROR] " << diagnosticJson(diagnostics_.back()) << '\n';
    if (sink_) sink_(diagnostics_.back());
}
bool ClientBridge::isEnabled(const std::string& id) const {
    for (const auto& mod : mods_) if (mod->id == id) return mod->enabled;
    return false;
}
void ClientBridge::disableMod(const std::string& id, const std::string& stage,
                              const std::string& type, const std::string& reason, const std::string& file) {
    if (disabledIds_.count(id)) return;
    const std::string savedType=type, savedReason=reason;
    // Compute transitive dependents first, then retire them in reverse load order.
    std::map<std::string, std::string> affected{{id, id}};
    bool progress = true;
    while (progress) {
        progress = false;
        for (const auto& mod : mods_) {
            if (!mod->enabled || affected.count(mod->id)) continue;
            for (const auto& dependency : mod->dependencies) if (affected.count(dependency)) {
                affected.emplace(mod->id, dependency);
                progress = true;
                break;
            }
        }
    }
    bool found = false;
    for (auto it = mods_.rbegin(); it != mods_.rend(); ++it) {
        auto& mod = **it;
        const auto affectedMod = affected.find(mod.id);
        if(affectedMod!=affected.end())publicData_.removeMod(mod.id);
        if (affectedMod == affected.end()) continue;
        if (mod.id == id) found = true;
        if (!mod.state && !mod.enabled && mod.id != id) continue;
        if(mod.enabled&&(mod.id!=id||stage=="manual")) {
            mod.unloading=true;
            lifecycle(mod,"unload");
        }
        mod.enabled = false;
        events_.removeOwner(mod.id);
        eventOverflow_.erase(mod.id);
        scenarios_.eraseOwner(mod.id);
        world_.disableMod(mod.id); // Backend cleanup failure is an ENGINE error, not swallowed.
        const auto trace=mod.id==id?std::move(mod.lastTraceback):std::string{};
        const auto source=mod.id==id?std::move(mod.lastExcerpt):std::string{};
        close(mod);
        disabledIds_.insert(mod.id);
        record({mod.id, mod.id == id ? stage : "dependencies",
            mod.id == id ? savedType : "dependency_error",
            mod.id == id ? savedReason : "Required mod unavailable: " + affectedMod->second,
            mod.id == id && !file.empty() ? file : mod.file.substr(1),
            mod.id == id ? savedReason : affectedMod->second,0,trace,source,mod.id==id?stage:std::string{}});
        diagnostics::modFailure(diagnostics_.back(),true,mod.id==id&&stage!="dependencies");
    }
    if (!found) {
        events_.removeOwner(id);
        eventOverflow_.erase(id);
        world_.disableMod(id);
        disabledIds_.insert(id);
        record({id, stage, type, reason, file, id});
    }
}
std::string ClientBridge::runText(const std::string& text, const char* name) {
    if (text.size() > 64 * 1024) return "script_size_limit";
    if (!test_) test_ = std::make_unique<Runtime>(*this, "test");
    if (!test_->state) {
        const auto error = initialize(*test_);
        if (!error.empty()) { close(*test_); return error; }
    }
    test_->source = text;
    test_->file = name;
    test_->task = Runtime::text;
    const auto error = invoke(*test_);
    if (!error.empty()) close(*test_); // A test failure cannot contaminate the next assertion.
    return error;
}
std::string ClientBridge::loadMod(const std::string& id, const ModFileSystem& files,
                                 const std::string& entry, const std::vector<std::string>& dependencies,
                                 const std::vector<std::string>& capabilities,const ModOptions& options,bool hotReload) {
    const bool duplicate = std::any_of(mods_.begin(), mods_.end(), [&](const auto& mod) { return mod->id == id; });
    if (!validId(id) || duplicate || mods_.size() >= 64) return "invalid_or_duplicate_mod";
    auto runtime = std::make_unique<Runtime>(*this, id);
    runtime->dependencies = dependencies;
    runtime->capabilities.insert(capabilities.begin(),capabilities.end());runtime->options=options;
    runtime->files=files.weak_from_this().lock();
    runtime->hotReload=hotReload&&files.editable()&&bool(runtime->files);
    runtime->entry=entry;
    runtime->file = "@" + files.source() + "/" + entry;
    auto& mod = *runtime;
    mods_.push_back(std::move(runtime)); // Stable address for allocator/extraspace.
    events_.addOwner(id,dependencies);
    for (const auto& dep : dependencies) if (!isEnabled(dep)) {
        disableMod(id, "dependencies", "dependency_error", "Required mod unavailable: " + dep, mod.file.substr(1));
        return "missing_dependency: " + dep;
    }
    std::vector<std::uint8_t> bytes;
    try { bytes = files.readBytes(entry); }
    catch (const std::exception& e) {
        disableMod(id, "entry", "file_error", e.what(), mod.file.substr(1));
        return e.what();
    }
    if (bytes.size() > 64 * 1024) {
        disableMod(id, "entry", "script_size_limit", "Script exceeds 64 KiB", mod.file.substr(1));
        return "script_size_limit";
    }
    mod.source.assign(bytes.begin(), bytes.end());
    auto error = initialize(mod);
    if (!error.empty()) {
        disableMod(id, "initialize", mod.faultType, error, mod.file.substr(1));
        return error;
    }
    mod.task = Runtime::load;
    error = invoke(mod);
    if (!error.empty()) {
        disableMod(id, "entry", mod.faultType, error, mod.file.substr(1));
        return error;
    }
    mod.enabled = true;
    lifecycle(mod,"load");
    if(mod.enabled) lifecycle(mod,"start");
    mod.starting=false;
    if(!mod.enabled) error="mod_disabled_during_startup";
    if (error.empty()){diagnostics::log(diagnostics::Level::info,"MOD","mod_active",{},id);std::cout << "[MOD] active " << id << " lua_bytes=" << mod.used << '\n';}
    return error;
}
LuaReloadResult ClientBridge::reloadChangedScripts() {
    LuaReloadResult result;
    if(state_||pumping_||shuttingDown_||minecraft_.snapshot().attached)return result;
    for(auto& active:mods_){
        if(!active->enabled||!active->hotReload)continue;
        auto reject=[&](const std::string& reason,const Runtime* candidate=nullptr){
            ++result.rejected;
            record({active->id,"hot_reload",candidate?candidate->faultType:"file_error",reason,
                active->file.substr(1),"Previous script remains active",0,
                candidate?candidate->lastTraceback:"",candidate?candidate->lastExcerpt:"","on_reload"});
            diagnostics::log(diagnostics::Level::warn,"LUA","hot_reload_rejected",reason,active->id);
        };
        std::string source;
        try{
            const auto bytes=active->files->readBytes(active->entry);
            if(bytes.size()>64*1024){reject("script_size_limit");continue;}
            source.assign(bytes.begin(),bytes.end());
        }catch(const std::exception& e){reject(e.what());continue;}
        if(source==active->source)continue;

        auto candidate=std::make_unique<Runtime>(*this,active->id);
        candidate->file=active->file;candidate->entry=active->entry;candidate->source=std::move(source);
        candidate->files=active->files;candidate->dependencies=active->dependencies;
        candidate->capabilities=active->capabilities;candidate->options=active->options;
        candidate->hotReload=true;candidate->stagingReload=true;
        auto previousEvents=events_;
        previousEvents.removeOwner(active->id);
        previousEvents.addOwner(active->id,active->dependencies);
        std::swap(events_,previousEvents);
        std::string error;
        try{
            error=initialize(*candidate);
            if(error.empty()){
                candidate->task=Runtime::load;
                error=invoke(*candidate);
            }
            if(error.empty()){
                candidate->task=Runtime::callback;
                candidate->callbackName="on_reload";
                error=invoke(*candidate);
            }
        }catch(...){
            std::swap(events_,previousEvents);
            closeVm(*candidate);
            throw;
        }
        if(!error.empty()){
            std::swap(events_,previousEvents);
            closeVm(*candidate);
            reject(error,candidate.get());
            continue;
        }
        closeVm(*active);
        candidate->enabled=true;candidate->starting=false;candidate->stagingReload=false;
        active=std::move(candidate);
        for(const auto& [id,label]:active->reloadLabels)
            if(!host_.label(active->id,label))
                diagnostics::log(diagnostics::Level::warn,"LUA","hot_reload_label_limit",id,active->id);
        active->reloadLabels.clear();
        ++result.updated;
        diagnostics::log(diagnostics::Level::info,"LUA","hot_reload_applied",{},active->id);
    }
    return result;
}
std::string ClientBridge::callMod(Runtime& mod, const char* callback, const char* argument, double number) {
    if (!mod.enabled) return {};
    mod.task = Runtime::callback;
    mod.callbackName = callback;
    mod.argument = argument;
    mod.number = number;
    const auto error = invoke(mod);
    if (!error.empty()) {
        if(mod.unloading) record({mod.id,callback,mod.faultType,error,mod.file.substr(1),mod.id});
        else disableMod(mod.id, callback, mod.faultType, error, mod.file.substr(1));
    }
    return error;
}
std::string ClientBridge::callAction(const char* action) {
    for (const auto& mod : mods_) callMod(*mod, "on_action", action, 0);
    events_.enqueue({std::string("action:")+action,{},{},{{"phase",std::string("pressed")}}});
    pumpEvents();
    return {}; // Mod failures are reported/retired; independent callbacks still run.
}
std::string ClientBridge::update(double deltaSeconds) {
    physicsEvents();
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0) return "invalid_delta_time";
    collectContacts();
    workspace_.flushPointer();
    for (const auto& mod : mods_) if(mod->enabled&&(!minecraft_.snapshot().attached||mod->capabilities.count("minecraft_runtime"))) lifecycle(*mod,"update",std::min(deltaSeconds,0.05));
    pumpEvents();
    resetFrameBudgets();
    return {};
}
ClientBridge::Runtime* ClientBridge::findRuntime(const std::string& id) {
    for(auto& mod:mods_) if(mod->id==id) return mod.get();
    return nullptr;
}
int ClientBridge::eventApi(lua_State* L,int op) {
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));
    auto* self=rt->bridge;
    self->error_=nullptr;
    const int argc=lua_gettop(L);
    if(rt->unloading&&op!=unsubscribeEvent) self->error_="mod_unloading";
    else if(op==unsubscribeEvent) {
        if(argc!=1||!lua_isinteger(L,1)||lua_tointeger(L,1)<=0) self->error_="invalid_subscription";
        else {
            const int ref=self->events_.unsubscribe(rt->id,static_cast<std::uint64_t>(lua_tointeger(L,1)));
            if(ref<0) self->error_="unknown_or_foreign_subscription";
            else { luaL_unref(L,LUA_REGISTRYINDEX,ref);lua_pushboolean(L,1);lua_pushnil(L);return 2; }
        }
    } else {
        if(lua_type(L,1)!=LUA_TSTRING) self->error_="invalid_event_name";
        else {
            std::size_t length=0;const char* name=lua_tolstring(L,1,&length);
            if(length>160||std::memchr(name,0,length)) self->error_="invalid_event_name";
            else {
                bool isPublic=false,consume=false,enabled=true;
                if(op==registerAction) {
                    if(argc!=2||!lua_istable(L,2)) self->error_="invalid_arguments";
                    else {
                        lua_pushliteral(L,"default_key");lua_rawget(L,2);
                        if(lua_type(L,-1)!=LUA_TSTRING) self->error_="invalid_key";
                        else {
                            std::size_t n=0;const char* key=lua_tolstring(L,-1,&n);
                            if(n>8||std::memchr(key,0,n)) self->error_="invalid_key";
                            else try { rt->pendingKey.assign(key,n); } catch(...) { self->engineFailure_=std::current_exception();self->error_="internal_error"; }
                        }
                        lua_pop(L,1);
                        for(auto option:{std::pair<const char*,bool*>{"consume",&consume},{"enabled",&enabled}}){lua_pushstring(L,option.first);lua_rawget(L,2);if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))self->error_="invalid_arguments";else *option.second=lua_toboolean(L,-1)!=0;}lua_pop(L,1);}
                        if(consume&&!rt->capabilities.count("input_capture"))self->error_="capability_required";
                    }
                } else if(op==inputActionEnabled) {
                    if(argc!=2||!lua_isboolean(L,2))self->error_="invalid_arguments";
                    else enabled=lua_toboolean(L,2)!=0;
                } else if(op==declareEvent) {
                    if(argc>2||(argc==2&&!lua_istable(L,2))) self->error_="invalid_arguments";
                    else if(argc==2) {
                        lua_pushliteral(L,"public");lua_rawget(L,2);
                        if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1)) self->error_="invalid_arguments";
                        isPublic=lua_toboolean(L,-1)!=0;lua_pop(L,1);
                    }
                } else if(op==subscribeEvent) {
                    if(argc!=2||!lua_isfunction(L,2)) self->error_="invalid_handler";
                } else if(op==emitEvent) {
                    if(argc>2||(argc==2&&!lua_istable(L,2))) self->error_="invalid_payload";
                }
                if(!self->error_) try {
                    if(op==registerAction) self->error_=self->events_.registerAction(rt->id,std::string(name,length),rt->pendingKey,rt->pendingName,consume,enabled);
                    else if(op==inputActionEnabled)self->error_=self->events_.enableAction(rt->id,std::string(name,length),enabled);
                    else if(op==declareEvent) self->error_=self->events_.declare(rt->id,std::string(name,length),isPublic,rt->pendingName);
                    else self->error_=self->events_.resolve(rt->id,std::string(name,length),rt->pendingName);
                } catch(...) {self->engineFailure_=std::current_exception();self->error_="internal_error";}
            }
        }
        if(!self->error_&&op==subscribeEvent) {
            lua_pushvalue(L,2);
            const int ref=luaL_ref(L,LUA_REGISTRYINDEX);
            std::uint64_t token=0;
            try { self->error_=self->events_.subscribe(rt->id,rt->pendingName,ref,token); }
            catch(...) {self->engineFailure_=std::current_exception();self->error_="internal_error";}
            if(self->error_) luaL_unref(L,LUA_REGISTRYINDEX,ref);
            else {lua_pushinteger(L,static_cast<lua_Integer>(token));lua_pushnil(L);return 2;}
        }
        if(!self->error_&&op==emitEvent) {
            rt->pendingData.clear();
            if(argc==2) {
                lua_pushnil(L);
                while(lua_next(L,2)!=0) {
                    if(rt->pendingData.size()>=16||lua_type(L,-2)!=LUA_TSTRING) self->error_="invalid_payload";
                    else {
                        std::size_t n=0;const char* key=lua_tolstring(L,-2,&n);
                        if(!validId(std::string_view(key,n))) self->error_="invalid_payload";
                        else try {
                            const std::string field(key,n);
                            if(lua_isboolean(L,-1)) rt->pendingData.emplace(field,lua_toboolean(L,-1)!=0);
                            else if(lua_isinteger(L,-1))rt->pendingData.emplace(field,static_cast<std::int64_t>(lua_tointeger(L,-1)));
                            else if(lua_type(L,-1)==LUA_TNUMBER&&std::isfinite(lua_tonumber(L,-1)))
                                rt->pendingData.emplace(field,static_cast<double>(lua_tonumber(L,-1)));
                            else if(lua_type(L,-1)==LUA_TSTRING) {
                                std::size_t bytes=0;const char* text=lua_tolstring(L,-1,&bytes);
                                if(bytes>256) self->error_="invalid_payload";
                                else rt->pendingData.emplace(field,std::string(text,bytes));
                            } else self->error_="invalid_payload";
                        } catch(...) {self->engineFailure_=std::current_exception();self->error_="internal_error";}
                    }
                    lua_pop(L,1);
                    if(self->error_) {lua_pop(L,1);break;}
                }
            }
            if(!self->error_) {
                if(--rt->frameEmits<0) self->error_="event_emit_limit";
                else try { self->error_=self->events_.emit(rt->id,rt->pendingName,std::move(rt->pendingData),self->pumping_?self->eventDepth_+1:0); }
                catch(...) {self->engineFailure_=std::current_exception();self->error_="internal_error";}
            }
        }
    }
    if(self->error_) {
        if(std::strstr(self->error_,"_limit")) {rt->faultType=self->error_;return luaL_error(L,"%s",self->error_);}
        lua_pushnil(L);lua_pushstring(L,self->error_);return 2;
    }
    if(op==registerAction||op==declareEvent) lua_pushlstring(L,rt->pendingName.data(),rt->pendingName.size());
    else lua_pushboolean(L,1);
    lua_pushnil(L);return 2;
}
void ClientBridge::pushEvent(lua_State* L,const LuaEvent& event) {
    lua_createtable(L,0,7);
    stringField(L,"name",event.name);stringField(L,"source",event.source);
    if(event.entity) {lua_pushinteger(L,event.entity);lua_setfield(L,-2,"entity");}
    if(event.other) {lua_pushinteger(L,event.other);lua_setfield(L,-2,"other");}
    if(event.removedId) {lua_pushinteger(L,event.removedId);lua_setfield(L,-2,"removed_id");}
    lua_createtable(L,0,static_cast<int>(event.data.size()));
    for(const auto& field:event.data) {
        if(const auto* b=std::get_if<bool>(&field.second)) lua_pushboolean(L,*b);
        else if(const auto* n=std::get_if<double>(&field.second)) lua_pushnumber(L,*n);
        else if(const auto* n=std::get_if<std::int64_t>(&field.second)) lua_pushinteger(L,*n);
        else {const auto& text=std::get<std::string>(field.second);lua_pushlstring(L,text.data(),text.size());}
        lua_setfield(L,-2,field.first.c_str());
    }
    lua_setfield(L,-2,"data");
}
void ClientBridge::deliver(Runtime& rt,const LuaEvent& event,int reference) {
    if(!rt.enabled) return;
    if(minecraft_.snapshot().attached&&!rt.capabilities.count("minecraft_runtime")&&!rt.unloading)return;
    rt.task=Runtime::eventCallback;rt.event=event;rt.eventReference=reference;
    const auto error=invoke(rt);
    if(!error.empty()) {
        if(rt.unloading) record({rt.id,event.name,rt.faultType,error,rt.file.substr(1),rt.id});
        else disableMod(rt.id,event.name,rt.faultType,error,rt.file.substr(1));
    }
}
void ClientBridge::lifecycle(Runtime& rt,const char* name,double dt) {
    const std::string callback="on_"+std::string(name);
    callMod(rt,callback.c_str(),nullptr,dt);
    if(!rt.enabled) return;
    LuaEvent event{"lifecycle:"+std::string(name),rt.id,{},{{"dt",dt}}};
    const auto subscriptions=events_.subscriptions(event.name,rt.id);
    for(const auto& sub:subscriptions)
        if(rt.enabled&&events_.stillSubscribed(sub.token)) deliver(rt,event,sub.reference);
}
void ClientBridge::collectContacts() {
    for(const auto& contact:world_.takeContacts()) {
        auto route=[&](ContactEndpoint self,ContactEndpoint other) {
            if(self.kind!=ContactKind::entity) return;
            const auto entity=world_.get(self.id);
            if(!entity||!events_.hasOwner(entity->owner)) return;
            const char* kinds[]={"entity","floor","ceiling","wall","player"};
            LuaEvent e{contact.begin?"physics:contact_begin":"physics:contact_end",entity->owner,{},
                {{"other_kind",std::string(kinds[static_cast<int>(other.kind)])}}};
            e.entity=self.id;
            if(other.kind==ContactKind::entity) {
                const auto peer=world_.get(other.id);
                if(peer&&peer->owner==entity->owner) e.other=other.id;
                if(!peer) e.data.emplace("other_removed",true);
            }
            if(events_.enqueue(std::move(e))) eventOverflow_.insert(entity->owner);
        };
        route(contact.a,contact.b);route(contact.b,contact.a);
    }
}
void ClientBridge::pumpEvents() {
    if(pumping_||shuttingDown_) return;
    pumping_=true;
    try {
        for(const auto& owner:std::vector<std::string>(eventOverflow_.begin(),eventOverflow_.end()))
            disableMod(owner,"events","event_queue_limit","Event queue capacity exceeded");
        std::size_t delivered=0,processed=0;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(4);
        LuaEvent event;
        while(processed++<256&&delivered<512&&events_.pop(event)) {
            if(event.entity) {
                const auto entity=world_.get(event.entity,event.target);
                if(!entity) continue;
            }
            if(event.other&&!world_.get(event.other,event.target)) {
                event.other=0;event.data["other_removed"]=true;
            }
            eventDepth_=event.depth;
            const auto subscribers=events_.subscriptions(event.name,event.target);
            bool resumed=false;
            for(const auto& sub:subscribers) {
                if(sub.token<=event.afterToken||sub.token>event.subscriptionCutoff) continue;
                if(!event.source.empty()&&!events_.hasOwner(event.source)) break;
                // Earlier handlers may remove either body during this same dispatch.
                if(event.entity&&!world_.get(event.entity,event.target)) break;
                if(event.other&&!world_.get(event.other,event.target)) {
                    event.other=0;event.data["other_removed"]=true;
                }
                auto* rt=findRuntime(sub.owner);
                if(rt&&rt->enabled&&events_.stillSubscribed(sub.token)) {
                    // Contacts can legitimately arrive in a burst after several
                    // fixed steps. Keep the per-frame limit and reserve handlers
                    // for lifecycle/input; continue this server event next frame.
                    const bool serverPhysicsEvent = event.source.empty() &&
                        (event.name=="physics:result" || event.name=="physics:contact_begin" || event.name=="physics:contact_end");
                    if(serverPhysicsEvent&&rt->frameHandlers<16){
                        events_.resume(std::move(event));resumed=true;break;
                    }
                    deliver(*rt,event,sub.reference);++delivered;
                }
                event.afterToken=sub.token;
                if(delivered>=512||std::chrono::steady_clock::now()>deadline) {
                    const bool remaining=std::any_of(subscribers.begin(),subscribers.end(),[&](const auto& candidate) {
                        return candidate.token>event.afterToken&&candidate.token<=event.subscriptionCutoff&&events_.stillSubscribed(candidate.token);
                    });
                    if(remaining&&(event.source.empty()||events_.hasOwner(event.source))) {
                        events_.resume(std::move(event));resumed=true;
                    }
                    break;
                }
            }
            if(resumed||std::chrono::steady_clock::now()>deadline) break;
        }
    } catch(...) {pumping_=false;eventDepth_=0;throw;}
    pumping_=false;eventDepth_=0;
}
void ClientBridge::resetFrameBudgets() {
    for(auto& rt:mods_) {rt->frameInstructions=1000000;rt->frameCommands=512;rt->frameHandlers=128;rt->frameEmits=128;rt->fileCalls=0;}
    if(test_) {test_->frameInstructions=1000000;test_->frameCommands=512;}
}
std::string ClientBridge::fixedUpdate(double dt) {
    if(!std::isfinite(dt)||dt<0) return "invalid_delta_time";
    collectContacts();
    pumpEvents();
    for(const auto& mod:mods_) if(mod->enabled&&(!minecraft_.snapshot().attached||mod->capabilities.count("minecraft_runtime"))) lifecycle(*mod,"fixed_update",std::min(dt,0.05));
    pumpEvents();
    if(scenarios_.active()&&!minecraft_.snapshot().attached){
        const auto player=host_.player?host_.player():PlayerContext{};
        scenarios_.fixedUpdate(std::min(dt,.05),player.feet,player.direction);
    }
    workspace_.fixedUpdate(dt);
    return {};
}
bool ClientBridge::keyEvent(const std::string& key,bool down) {
    const bool consumed=events_.key(key,down);pumpEvents();return consumed;
}
int ClientBridge::workspaceApi(lua_State* L,int op) {
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));auto* self=rt->bridge;
    const int argc=lua_gettop(L);auto& ws=self->workspace_;self->error_=nullptr;rt->workspaceResult=false;
    if(rt->unloading){lua_pushnil(L);lua_pushliteral(L,"mod_unloading");return 2;}
    if(!rt->capabilities.count("ui_overlay")){lua_pushnil(L);lua_pushliteral(L,"capability_required");return 2;}
    const bool query=rt->capabilities.count("world_query")||rt->capabilities.count("world_physics");
    // All string/spec storage belongs to Runtime. Lua allocation failures may
    // longjmp; no temporary owning C++ objects span allocating Lua operations.
    auto arg=[&](int i,std::string& out,std::size_t cap){if(lua_type(L,i)!=LUA_TSTRING)return false;size_t n=0;const char* s=lua_tolstring(L,i,&n);if(n>cap||!validUiText(s,n))return false;out.assign(s,n);return true;};
    auto str=[&](int i,const char* key,std::string& out,std::size_t cap,bool optional=false){lua_pushstring(L,key);lua_rawget(L,i);bool ok=optional&&lua_isnil(L,-1);if(!ok)ok=arg(-1,out,cap);lua_pop(L,1);return ok;};
    auto num=[&](int i,const char* key,double& out){lua_pushstring(L,key);lua_rawget(L,i);bool ok=lua_isnil(L,-1);if(!ok)ok=readNumber(L,-1,out)&&std::isfinite(out);lua_pop(L,1);return ok;};
    try {
        if(op==workspaceWindow){
            rt->workspaceWindow={};auto& w=rt->workspaceWindow;
            if(argc!=1||!lua_istable(L,1)||!str(1,"id",w.id,64)||!str(1,"title",w.title,160)||!num(1,"x",w.rect.x)||!num(1,"y",w.rect.y)||!num(1,"width",w.rect.w)||!num(1,"height",w.rect.h)||!num(1,"min_width",w.minWidth)||!num(1,"min_height",w.minHeight))self->error_="invalid_window";
            else rt->workspaceResult=ws.putWindow(rt->id,w);
        }else if(op==workspaceTool){
            rt->workspaceTool={};auto& t=rt->workspaceTool;
            if(argc!=1||!lua_istable(L,1)||!str(1,"id",t.id,64)||!str(1,"title",t.title,160)||!str(1,"icon",t.icon,240)||!str(1,"window",t.window,64,true)||!str(1,"interaction",t.interaction,64,true)||
               (t.icon.size()>8&&(!validSmokeTexture(t.icon)||t.icon.size()<5||t.icon.substr(t.icon.size()-4)!=".png")))self->error_="invalid_tool";
            else rt->workspaceResult=ws.putTool(rt->id,t);
        }else if(op==workspaceWidget){
            rt->workspaceWidget={};auto& w=rt->workspaceWidget;
            auto widgetText=[&]{lua_getfield(L,2,"text");bool ok=lua_isnil(L,-1);if(!ok&&lua_type(L,-1)==LUA_TSTRING){size_t n=0;const char* s=lua_tolstring(L,-1,&n);if(n<=(w.kind=="editor"?TextBuffer::limit:512)){w.text.assign(s,n);ok=validTextUtf8(w.text,w.kind=="editor");}}lua_pop(L,1);return ok;};
            if(argc!=2||!arg(1,rt->pendingName,64)||!lua_istable(L,2)||!str(2,"id",w.id,64)||!str(2,"kind",w.kind,16,true)||!str(2,"tone",w.tone,16,true)||!widgetText()||!num(2,"x",w.rect.x)||!num(2,"y",w.rect.y)||!num(2,"width",w.rect.w)||!num(2,"height",w.rect.h))self->error_="invalid_widget";
            else {lua_getfield(L,2,"selected");w.selected=lua_toboolean(L,-1);lua_pop(L,1);lua_getfield(L,2,"enabled");w.enabled=lua_isnil(L,-1)||lua_toboolean(L,-1);lua_pop(L,1);
                auto style=[&](const char* name,double fallback,double lo,double hi){
                    lua_getfield(L,2,name);
                    if(lua_isnumber(L,-1)){
                        double value=lua_tonumber(L,-1);
                        if(std::isfinite(value))fallback=std::clamp(value,lo,hi);
                    }
                    lua_pop(L,1);return fallback;
                };
                w.background=int(style("background",-1,0,0xffffff));
                w.foreground=int(style("foreground",-1,0,0xffffff));
                w.opacity=style("opacity",1,0,1);
                w.radius=style("radius",7,0,12);
                w.fontSize=style("font_size",0,8,32);
                w.textX=style("text_x",8,0,40);
                w.textY=style("text_y",5,0,30);
                lua_getfield(L,2,"ui_font");w.uiFont=lua_toboolean(L,-1);lua_pop(L,1);
                if(!str(2,"target",w.target,64,true))self->error_="invalid_widget_target";
            }
            if(!self->error_)rt->workspaceResult=ws.putWidget(rt->id,rt->pendingName,w);
        }else if(op==workspaceSelect||op==workspaceGrab){
            const bool withMode=op==workspaceGrab&&argc==2&&lua_isboolean(L,2);
            if(!query)self->error_="capability_required";
            else if((argc!=1&&!withMode)||!lua_isinteger(L,1)||lua_tointeger(L,1)<0)self->error_="invalid_entity";
            else if(op==workspaceSelect)rt->workspaceResult=ws.select(rt->id,lua_tointeger(L,1));
            else if(withMode&&lua_toboolean(L,2))rt->workspaceResult=ws.grabNearbyOwned(rt->id,lua_tointeger(L,1));
            else rt->workspaceResult=ws.grab(lua_tointeger(L,1));
        }else if(op==workspaceSelected||op==workspaceHit){
            if(!query)self->error_="capability_required";else if(argc)self->error_="invalid_arguments";else if(op==workspaceHit)rt->rayResult=ws.cursorHit();
        }else if(op==workspaceDrop||op==workspaceState){if(argc)self->error_="invalid_arguments";else{if(op==workspaceDrop)ws.drop();rt->workspaceResult=true;}}
        else if(argc!=((op==workspaceRemoveWidget||op==workspaceReadWidget)?2:1)||!arg(1,rt->pendingName,64)||((op==workspaceRemoveWidget||op==workspaceReadWidget)&&!arg(2,rt->pendingKey,64)))self->error_="invalid_arguments";
        else switch(op){
            case workspaceOpen:rt->workspaceResult=ws.openWindow(rt->id,rt->pendingName,true);break;
            case workspaceClose:rt->workspaceResult=ws.openWindow(rt->id,rt->pendingName,false);break;
            case workspaceDestroy:rt->workspaceResult=ws.destroyWindow(rt->id,rt->pendingName);break;
            case workspaceRemoveWidget:rt->workspaceResult=ws.removeWidget(rt->id,rt->pendingName,rt->pendingKey);break;
            case workspaceRemoveTool:rt->workspaceResult=ws.removeTool(rt->id,rt->pendingName);break;
            case workspaceInteraction:if(!query)self->error_="capability_required";else rt->workspaceResult=ws.registerInteraction(rt->id,rt->pendingName);break;
            case workspaceActivate:rt->workspaceResult=ws.activateInteraction(rt->id,rt->pendingName);break;
            case workspaceReadWidget:rt->workspaceResult=ws.widget(rt->id,rt->pendingName,rt->pendingKey)!=nullptr;break;
            case workspaceReadWindow:rt->workspaceResult=ws.window(rt->id,rt->pendingName)!=nullptr;break;
            default:self->error_="invalid_operation";
        }
    }catch(...){self->engineFailure_=std::current_exception();self->error_="internal_error";}
    if(self->error_){lua_pushnil(L);lua_pushstring(L,self->error_);return 2;}
    if(op==workspaceSelected){lua_pushinteger(L,ws.selected());return 1;}
    if(op==workspaceHit){lua_createtable(L,0,5);lua_pushboolean(L,rt->rayResult.hit);lua_setfield(L,-2,"hit");lua_pushinteger(L,rt->rayResult.entity);lua_setfield(L,-2,"entity");positionField(L,"position",rt->rayResult.position);positionField(L,"normal",rt->rayResult.normal);lua_pushnumber(L,rt->rayResult.distance);lua_setfield(L,-2,"distance");return 1;}
    if(op==workspaceState){lua_createtable(L,0,3);lua_pushboolean(L,ws.active());lua_setfield(L,-2,"active");lua_pushboolean(L,ws.expanded());lua_setfield(L,-2,"dock_expanded");lua_pushinteger(L,query?ws.held():0);lua_setfield(L,-2,"held");return 1;}
    if(!rt->workspaceResult){lua_pushnil(L);lua_pushliteral(L,"workspace_rejected");return 2;}
    if(op==workspaceReadWidget){const auto* w=ws.widget(rt->id,rt->pendingName,rt->pendingKey);lua_createtable(L,0,4);stringField(L,"text",w->text);stringField(L,"kind",w->kind);lua_pushinteger(L,w->editor.caret);lua_setfield(L,-2,"caret");return 1;}
    if(op==workspaceReadWindow){const auto* w=ws.window(rt->id,rt->pendingName);lua_createtable(L,0,5);for(auto n:{std::pair<const char*,double>{"x",w->rect.x},{"y",w->rect.y},{"width",w->rect.w},{"height",w->rect.h}}){lua_pushnumber(L,n.second);lua_setfield(L,-2,n.first);}lua_pushboolean(L,w->open);lua_setfield(L,-2,"open");lua_pushboolean(L,w->maximized);lua_setfield(L,-2,"maximized");return 1;}
    lua_pushboolean(L,1);return 1;
}
void ClientBridge::physicsEvents(){
    for(auto&rt:mods_)if(rt->enabled&&rt->capabilities.count("physics_models")){
        for(const auto&e:world_.physicsModels().events(rt->id,rt->physicsSequence)){
            if(diagnostics::debugging())diagnostics::log(diagnostics::Level::debug,"PHY",e.kind,{},rt->id,std::to_string(e.entity));
            EventData data;data["kind"]=e.kind;data["body"]=double(e.entity);data["other_body"]=double(e.other);data["model"]=double(e.model);data["tick"]=double(e.tick);data["source"]=e.source;
            for(const auto&v:e.values)data[v.first]=v.second;
            data["event_version"]=double(physics::eventSchemaVersion);
            data["presentation_seed"]=double(physics::presentationSeed(e.sequence));
            data["sequence"]=std::int64_t(e.sequence);
            if (!e.material.empty()) data["material"] = e.material;
            if (!e.otherMaterial.empty()) data["other_material"] = e.otherMaterial;
            if (e.kind.compare(0, 6, "slide_") == 0) {
                data["x"] = e.point.x; data["y"] = e.point.y; data["z"] = e.point.z;
                data["contact_normal_x"] = e.normal.x;
                data["contact_normal_y"] = e.normal.y;
                data["contact_normal_z"] = e.normal.z;
            }
            if(events_.enqueue({"physics:result",rt->id,{},std::move(data)}))eventOverflow_.insert(rt->id);rt->physicsSequence=e.sequence;
        }
    }
}
int ClientBridge::physicsApi(lua_State*L,int op){
    auto*rt=*static_cast<Runtime**>(lua_getextraspace(L));auto*self=rt->bridge;auto&server=self->world_.physicsModels();const int argc=lua_gettop(L);const char*error=nullptr;
    physics::Handle handle=0;EntityId entity=0;bool boolean=false;
    auto string=[&](int index,std::string&out){size_t n=0;const auto*p=lua_type(L,index)==LUA_TSTRING?lua_tolstring(L,index,&n):nullptr;if(!p||n>129||std::memchr(p,0,n))return false;out.assign(p,n);return true;};
    auto id=[&](int index,std::uint64_t&out){if(!lua_isinteger(L,index)||lua_tointeger(L,index)<=0)return false;out=std::uint64_t(lua_tointeger(L,index));return true;};
    std::optional<physics::ThermalBody> thermal;
    std::optional<physics::FluidSample> fluid;
    std::optional<physics::CircuitSample> circuit;
    const bool read=op==physicsGetCircuit||op==physicsGetFluid||op==physicsGetThermal||op==physicsList||op==physicsDefinition||op==physicsExists||op==physicsGet||op==physicsBody||op==physicsGetJoint||op==physicsQuery||op==physicsSnapshot||op==physicsDiagnostics||op==physicsEventsRead||op==physicsInstances||op==physicsJoints||op==physicsDebugBodies||op==physicsInspect;
    try{
        if((op==physicsDebugBodies||op==physicsInspect)?!rt->capabilities.count("physics_debug"):!rt->capabilities.count("physics_models"))error="capability_required";
        else if(rt->unloading&&!read&&op!=physicsSheetState)error="mod_unloading";
        else if(op >= physicsSheetSet) {
            if (!readId(L, 1, entity)) error = "invalid_entity_id";
            else if (op == physicsSheetSet)
                error = argc == 1 ? server.setSheet(rt->id, entity) : "invalid_arguments";
            else if (op == physicsSheetFinish)
                error = argc == 1 ? server.queueSheetFinish(rt->id, entity) : "invalid_arguments";
            else if (op == physicsSheetState) {
                if (argc != 1) error = "invalid_arguments";
                else {
                    rt->sheetEntity = self->world_.get(entity, rt->id);
                    if (!rt->sheetEntity || !rt->sheetEntity->sheet) error = "sheet_not_owned";
                }
            } else {
                physics::sheet::Pose pose;
                const int expected = op == physicsSheetBegin ? 7 : 4;
                if (argc != expected || !physics::readVector(L, 2, pose.heel) || !physics::readVector(L, 3, pose.tip))
                    error = "invalid_sheet_pose";
                else if (op == physicsSheetBegin) {
                    physics::sheet::Drive drive;
                    if (!readNumber(L, 4, drive.work) || !readNumber(L, 5, drive.force) ||
                        !readNumber(L, 6, drive.power) || !readNumber(L, 7, drive.kerf)) error = "invalid_sheet_drive";
                    else error = server.beginSheetCut(rt->id, entity, drive, pose);
                } else if (!lua_isboolean(L, 4)) error = "finish_flag_required";
                else error = server.sampleSheetCut(rt->id, entity, pose, lua_toboolean(L, 4));
            }
        }
        else if(op==physicsDebugBodies){if(argc)error="invalid_arguments";else{rt->physicsFrame=server.snapshot();
            std::set<EntityId> listed;for(const auto& b:rt->physicsFrame.bodies)listed.insert(b.id);
            unsigned history=0;for(auto it=rt->physicsFrame.events.rbegin();it!=rt->physicsFrame.events.rend()&&history<32;++it)
                for(auto id:{it->entity,it->other})if(id&&listed.insert(id).second){physics::ReplicaBody row;row.id=id;row.prefab="[removed / history]";rt->physicsFrame.bodies.push_back(row);++history;}
            rt->physicsFrame.events.clear();}}
        else if(op==physicsInspect){if(argc!=1||!readId(L,1,entity))error="invalid_entity_id";else rt->physicsInspection=server.inspect(entity);}
        else if(op==physicsInstances){if(argc)error="invalid_arguments";else rt->physicsInstances=server.models(rt->id);}
        else if(op==physicsJoints){if(argc)error="invalid_arguments";else rt->physicsJoints=server.joints(rt->id);}
        else if(op==physicsList){if(argc)error="invalid_arguments";else rt->physicsDefinitions=server.registry().list();}
        else if(op==physicsDefinition||op==physicsExists){if(argc!=1||!string(1,rt->pendingName)||!materials::validId(rt->pendingName))error="invalid_model_id";else{rt->physicsDefinition=server.registry().get(rt->pendingName);boolean=bool(rt->physicsDefinition);if(!boolean&&op==physicsDefinition)error="unknown_physics_model";}}
        else if(op==physicsCreateBody){
            if(!server.available())error="physics_models_unavailable";else if(argc!=1||lua_type(L,1)!=LUA_TTABLE)error="invalid_body_spec";
            else{
                rt->pendingName.clear();rt->pendingKey.clear();rt->physicsForce={};auto&p=rt->physicsForce.point;
                lua_pushnil(L);while(lua_next(L,1)){size_t n=0;const auto*k=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&n):nullptr;const auto key=k?std::string_view(k,n):std::string_view{};if(key!="prefab"&&key!="material"&&key!="position")error="unknown_body_field";lua_pop(L,1);}
                lua_pushliteral(L,"prefab");lua_rawget(L,1);
                if(!string(lua_gettop(L),rt->pendingName))error="body_requires_registered_prefab";
                else {
                    rt->pendingName=canonicalId(rt->pendingName);
                    if(!validId(rt->pendingName,true))error="body_requires_registered_prefab";
                }
                lua_pop(L,1);
                lua_pushliteral(L,"material");lua_rawget(L,1);if(!lua_isnil(L,-1)&&(!string(lua_gettop(L),rt->pendingKey)||!materials::validId(rt->pendingKey)))error="invalid_material_id";lua_pop(L,1);
                lua_pushliteral(L,"position");lua_rawget(L,1);if(!lua_isnil(L,-1)&&!physics::readVector(L,lua_gettop(L),p))error="invalid_position";lua_pop(L,1);
                if(!error){auto result=self->world_.spawn({rt->pendingName,p,rt->id});if(!result)error=errorName(result.error);else{entity=result.id;if(!rt->pendingKey.empty()){materials::Instance material;material.id=rt->pendingKey;error=self->world_.setMaterial(entity,material,rt->id);if(error)self->world_.remove(entity,rt->id);}}}
            }
        }else if(op==physicsAdd){
            if((argc!=2&&argc!=3)||!readId(L,1,entity)||!string(2,rt->pendingName)||!materials::validId(rt->pendingName))error="invalid_model_assignment";
            else{rt->physicsParameters.clear();if(argc==3)error=physics::readParameters(L,3,rt->physicsParameters);if(!error){const auto result=server.addModel(rt->id,entity,rt->pendingName,rt->physicsParameters);handle=result.handle;error=result.error;}}
        }else if(op==physicsRemove||op==physicsGet||op==physicsUpdate||op==physicsRemoveJoint||op==physicsGetJoint||op==physicsMotor){
            if(!id(1,handle))error="invalid_physics_handle";
            else if(op==physicsRemove){if(argc!=1)error="invalid_arguments";else error=server.removeModel(rt->id,handle);}
            else if(op==physicsRemoveJoint){if(argc!=1)error="invalid_arguments";else error=server.removeJoint(rt->id,handle);}
            else if(op==physicsGet){if(argc!=1)error="invalid_arguments";else{rt->physicsInstance=server.getModel(rt->id,handle);if(!rt->physicsInstance)error="stale_or_foreign_model";}}
            else if(op==physicsGetJoint){if(argc!=1)error="invalid_arguments";else{rt->physicsJoint=server.getJoint(rt->id,handle);if(!rt->physicsJoint)error="stale_or_foreign_joint";}}
            else if(op==physicsUpdate){if(argc!=2)error="invalid_arguments";else{error=physics::readParameters(L,2,rt->physicsParameters);if(!error)error=server.updateModel(rt->id,handle,rt->physicsParameters);}}
            else{double speed=0,maximum=0;if(argc!=4||!readNumber(L,2,speed)||!readNumber(L,3,maximum)||!lua_isboolean(L,4))error="invalid_motor";else error=server.motor(rt->id,handle,speed,maximum,lua_toboolean(L,4)!=0);}
        }else if(op==physicsForce||op==physicsTorque||op==physicsImpulse||op==physicsAngularImpulse){
            rt->physicsForce={};auto&f=rt->physicsForce;f.torque=op==physicsTorque||op==physicsAngularImpulse;f.impulse=op==physicsImpulse||op==physicsAngularImpulse;
            if((argc!=2&&argc!=3)||!readId(L,1,entity)||!physics::readVector(L,2,f.value))error="invalid_force";
            else{if(argc==3){f.atPoint=true;if(f.torque||!physics::readVector(L,3,f.point))error="invalid_force_point";}if(!error)error=server.apply(rt->id,entity,f);}
        }else if(op==physicsBody){if(argc!=1||!readId(L,1,entity))error="invalid_entity_id";else{rt->physicsBody=server.body(entity,rt->id);if(!rt->physicsBody)error="entity_not_owned";}}
        else if(op==physicsJoint){if(argc!=1)error="invalid_arguments";else{error=physics::readJoint(L,1,rt->jointDesc);if(!error){const auto result=server.createJoint(rt->id,rt->jointDesc);error=result.error;handle=result.handle;}}}
        else if(op==physicsQuery){if(argc!=1)error="invalid_arguments";else if(!server.available())error="physics_models_unavailable";else{error=physics::readQuery(L,1,rt->physicsQuery);if(!error)rt->physicsHits=server.query(rt->physicsQuery);}}
        else if(op==physicsSnapshot){if(argc)error="invalid_arguments";else rt->physicsFrame=server.snapshot(rt->id);}
        else if(op==physicsEventsRead){
            std::string source=rt->id;
            if(argc>2||(argc>=1&&(!lua_isinteger(L,1)||lua_tointeger(L,1)<0)))error="invalid_sequence";
            else if(argc==2){
                if(!string(2,source)||source.empty())error="invalid_physics_provider";
                else if(source!=rt->id){
                    const auto* provider=self->findRuntime(source);
                    if(std::find(rt->dependencies.begin(),rt->dependencies.end(),source)==rt->dependencies.end()||
                       !provider||!provider->enabled||!provider->files||!provider->files->exists("physics-metrics.json"))
                        error="physics_provider_not_shared";
                }
            }
            if(!error)rt->physicsResults=server.events(source,argc?std::uint64_t(lua_tointeger(L,1)):0);
        }
        else if (op == physicsSetContactRule) {
            std::string materialA, materialB;
            std::optional<physics::ContactCoefficients> rule;
            if (argc != 3 || !string(1, materialA) || !string(2, materialB))
                error = "invalid_contact_rule";
            else if (!(error = physics::readContactRule(L, 3, rule)))
                error = server.setContactRule(rt->id, std::move(materialA), std::move(materialB), rule);
        } else if (op == physicsObserveSliding) {
            if (argc != 2 || !readId(L, 1, entity) || !lua_isboolean(L, 2))
                error = "invalid_slide_observer";
            else
                error = server.observeSliding(rt->id, entity, lua_toboolean(L, 2));
        } else if (op == physicsSetThermal) {
            physics::ThermalBody spec;
            if ((argc != 2 && argc != 3 && argc != 6) || !readId(L, 1, entity))
                error = "invalid_thermal_body";
            else if (argc == 2 && lua_isnil(L, 2))
                error = server.setThermal(rt->id, entity, nullptr);
            else if (argc == 2 || !readNumber(L, 2, spec.kelvin) || !readNumber(L, 3, spec.specificHeat) ||
                     (argc == 6 && (!readNumber(L, 4, spec.softenStart) || !readNumber(L, 5, spec.softenEnd) ||
                                    !readNumber(L, 6, spec.minimumStrength))))
                error = "invalid_thermal_body";
            else
                error = server.setThermal(rt->id, entity, &spec);
        } else if (op == physicsGetThermal) {
            if (argc != 1 || !readId(L, 1, entity)) error = "invalid_entity_id";
            else if (!(thermal = server.thermal(rt->id, entity))) error = "thermal_body_not_owned";
        } else if (op == physicsLinkHeat) {
            EntityId other = 0;
            double conductance = 0;
            if (argc != 3 || !readId(L, 1, entity) || !readId(L, 2, other) || !readNumber(L, 3, conductance))
                error = "invalid_thermal_link";
            else error = server.linkHeat(rt->id, entity, other, conductance);
        } else if (op == physicsAddHeat) {
            double joules = 0;
            if (argc != 2 || !readId(L, 1, entity) || !readNumber(L, 2, joules)) error = "invalid_heat";
            else error = server.addHeat(rt->id, entity, joules);
        } else if (op == physicsSetFluid) {
            physics::FluidVolume volume;
            if (argc != 2 || !readId(L, 1, entity)) error = "invalid_fluid_volume";
            else if (lua_isnil(L, 2)) error = server.setFluid(rt->id, entity, nullptr);
            else if (!(error = physics::readFluid(L, 2, volume))) error = server.setFluid(rt->id, entity, &volume);
        } else if (op == physicsGetFluid) {
            if (argc != 1 || !readId(L, 1, entity)) error = "invalid_entity_id";
            else if (!(fluid = server.fluid(rt->id, entity))) error = "entity_not_owned";
        } else if (op == physicsSetCircuit || op == physicsGetCircuit) {
            EntityId other = 0;
            if (argc != (op == physicsSetCircuit ? 3 : 2) || !readId(L, 1, entity) || !readId(L, 2, other))
                error = "invalid_circuit_endpoints";
            else if (op == physicsGetCircuit) {
                if (!(circuit = server.circuit(rt->id, entity, other))) error = "circuit_edge_not_owned";
            } else if (lua_isnil(L, 3))
                error = server.setCircuit(rt->id, entity, other, nullptr);
            else {
                physics::CircuitBranch branch;
                if (!(error = physics::readCircuit(L, 3, branch)))
                    error = server.setCircuit(rt->id, entity, other, &branch);
            }
        } else if(op==physicsDiagnostics){if(argc)error="invalid_arguments";}
    }catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(error){logRejection(L,op,rt->id,error,"PHY",rt->source);lua_pushnil(L);lua_pushstring(L,error);return 2;}
    if(op==physicsDefinition)physics::pushDefinition(L,rt->physicsDefinition->definition());
    else if(op==physicsExists)lua_pushboolean(L,boolean);
    else if(op==physicsList){lua_createtable(L,int(rt->physicsDefinitions.size()),0);int i=0;for(const auto&d:rt->physicsDefinitions){physics::pushDefinition(L,d);lua_rawseti(L,-2,++i);}}
    else if(op==physicsAdd||op==physicsJoint)lua_pushinteger(L,lua_Integer(handle));
    else if(op==physicsCreateBody)lua_pushinteger(L,entity);
    else if(op==physicsInstances){lua_createtable(L,int(rt->physicsInstances.size()),0);int i=0;for(const auto& m:rt->physicsInstances){physics::pushInstance(L,m);lua_rawseti(L,-2,++i);}}
    else if(op==physicsJoints){lua_createtable(L,int(rt->physicsJoints.size()),0);int i=0;for(const auto& j:rt->physicsJoints){physics::pushJoint(L,j);lua_rawseti(L,-2,++i);}}
    else if(op==physicsGet)physics::pushInstance(L,*rt->physicsInstance);
    else if(op==physicsGetJoint)physics::pushJoint(L,*rt->physicsJoint);
    else if(op==physicsBody)physics::pushBody(L,*rt->physicsBody);
    else if(op==physicsSnapshot||op==physicsDebugBodies)physics::pushFrame(L,rt->physicsFrame);
    else if(op==physicsInspect)physics::pushInspection(L,rt->physicsInspection);
    else if (op == physicsSheetState) {
        const auto& shape = *rt->sheetEntity->sheet;
        const auto* cut = server.sheetCut(rt->id, entity);
        lua_createtable(L, 0, 9);
        lua_pushinteger(L, 1); lua_setfield(L, -2, "sheet_version");
        lua_pushinteger(L, shape.revision); lua_setfield(L, -2, "revision");
        lua_pushinteger(L, shape.parent); lua_setfield(L, -2, "parent");
        lua_pushinteger(L, shape.contours.size() - 1); lua_setfield(L, -2, "holes");
        lua_pushboolean(L, shape.dynamic); lua_setfield(L, -2, "detached");
        lua_pushnumber(L, physics::sheet::area(shape.contours)); lua_setfield(L, -2, "area_m2");
        lua_pushnumber(L, rt->sheetEntity->physics.mass); lua_setfield(L, -2, "mass_kg");
        lua_pushinteger(L, cut ? cut->partial.size() : 0); lua_setfield(L, -2, "partial_segments");
        lua_pushinteger(L, cut ? cut->through.size() : 0); lua_setfield(L, -2, "pending_segments");
        lua_pushnumber(L, cut ? cut->remaining : 0); lua_setfield(L, -2, "remaining_j");
    }
    else if (op == physicsGetThermal) {
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, thermal->kelvin); lua_setfield(L, -2, "temperature_k");
        lua_pushnumber(L, thermal->specificHeat); lua_setfield(L, -2, "specific_heat_j_kg_k");
        lua_pushnumber(L, thermal->strengthFactor()); lua_setfield(L, -2, "strength_factor");
    }
    else if (op == physicsGetFluid) {
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, fluid->volume); lua_setfield(L, -2, "volume_entity");
        lua_pushnumber(L, fluid->fraction); lua_setfield(L, -2, "submerged_fraction");
        if (fluid->volume) positionField(L, "center", fluid->center);
    }
    else if (op == physicsGetCircuit) {
        lua_createtable(L, 0, 5);
        lua_pushnumber(L, circuit->current); lua_setfield(L, -2, "current_a");
        lua_pushnumber(L, circuit->voltage); lua_setfield(L, -2, "voltage_v");
        lua_pushnumber(L, circuit->power); lua_setfield(L, -2, "power_w");
        lua_pushnumber(L, circuit->heat); lua_setfield(L, -2, "heat_w");
        lua_pushboolean(L, circuit->closed); lua_setfield(L, -2, "closed");
    }
    else if(op==physicsEventsRead){lua_createtable(L,int(rt->physicsResults.size()),0);int i=0;for(const auto&e:rt->physicsResults){physics::pushEvent(L,e);lua_rawseti(L,-2,++i);}}
    else if(op==physicsQuery){lua_createtable(L,int(rt->physicsHits.size()),0);int i=0;for(const auto&hit:rt->physicsHits){lua_createtable(L,0,3);lua_pushinteger(L,hit.entity);lua_setfield(L,-2,"entity");positionField(L,"position",hit.point);positionField(L,"normal",hit.normal);lua_pushnumber(L,hit.distance);lua_setfield(L,-2,"distance");lua_rawseti(L,-2,++i);}}
    else if(op==physicsDiagnostics){lua_createtable(L,0,5);stringField(L,"authority","server");lua_pushinteger(L,lua_Integer(server.tick()));lua_setfield(L,-2,"tick");lua_pushboolean(L,server.available());lua_setfield(L,-2,"available");lua_pushinteger(L,lua_Integer(server.dropped()));lua_setfield(L,-2,"dropped");lua_pushinteger(L,0);lua_setfield(L,-2,"experimental_version");}
    else lua_pushboolean(L,1);return 1;
}
int ClientBridge::materialsApi(lua_State* L,int op){
    auto*rt=*static_cast<Runtime**>(lua_getextraspace(L));auto*self=rt->bridge;
    const int argc=lua_gettop(L);const char*error=nullptr;bool exists=false;
    rt->materialErrorDetail.clear();
    auto text=[&](int index){size_t n=0;const char*p=lua_type(L,index)==LUA_TSTRING?lua_tolstring(L,index,&n):nullptr;if(!p||n>129||std::memchr(p,0,n))return false;rt->pendingName.assign(p,n);return materials::validId(rt->pendingName);};
    try{
        if(op==materialRegister||op==materialUpdate){
            if(rt->unloading)error="mod_unloading";
            else if(argc!=1)error="invalid_arguments";
            else error=materials::readDefinition(L,1,rt->materialDefinition,&rt->materialErrorDetail);
            if(!error)error=materials::readResources(rt->materialDefinition,rt->files,rt->materialDefinition.visual.resource);
            if(!error)error=self->world_.registerMaterial(rt->materialDefinition,rt->id,op==materialUpdate);
        }else if(op==materialList){if(argc)error="invalid_arguments";else rt->materialList=self->world_.materials().list();}
        else if(op==materialGet||op==materialExists||op==materialRemove){
            if(argc!=1||!text(1))error="invalid_material_id";
            else if(op==materialRemove)error=self->world_.removeMaterial(rt->pendingName,rt->id);
            else if(op==materialExists)exists=self->world_.materials().exists(rt->pendingName);
            else{rt->materialResult=self->world_.materials().get(rt->pendingName);if(!rt->materialResult)error="unknown_material";}
        }else{
            EntityId id=0;if(!readId(L,1,id))error="invalid_entity_id";
            const bool query=op==entityGetMaterial&&(rt->capabilities.count("world_query")||rt->capabilities.count("world_physics"));
            if(!error){rt->materialEntity=self->world_.get(id,(query||rt->capabilities.count("world_physics"))?std::string():rt->id);if(!rt->materialEntity)error=self->world_.get(id)?"forbidden":"unknown_entity";}
            if(!error){
                rt->materialInstance=rt->materialEntity->material;
                if(op==entityGetMaterial||op==entityClearMaterial){if(argc!=1)error="invalid_arguments";if(op==entityClearMaterial)rt->materialInstance={};}
                else if(op==entitySetMaterial){
                    if((argc!=2&&argc!=3)||!text(2))error="invalid_material_id";
                    else{rt->materialInstance={};rt->materialInstance.id=rt->pendingName;if(argc==3)error=materials::readOverrides(L,3,rt->materialInstance.overrides);}
                }else if(op==entityMaterialOverrides){if(argc!=2)error="invalid_arguments";else if(rt->materialInstance.id.empty())error="entity_has_no_material";else error=materials::readOverrides(L,2,rt->materialInstance.overrides,true);}
                if(!error&&op!=entityGetMaterial){if(rt->unloading)error="mod_unloading";else error=self->world_.setMaterial(id,rt->materialInstance,rt->capabilities.count("world_physics")?std::string():rt->id);}
            }
        }
    }catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(error){logRejection(L,op,rt->id,error,"MAT",rt->source,rt->materialErrorDetail);lua_pushnil(L);lua_pushstring(L,error);return 2;}
    if(op==materialGet){materials::pushDefinition(L,*rt->materialResult);return 1;}
    if(op==materialList){lua_createtable(L,int(rt->materialList.size()),0);int i=0;for(const auto&d:rt->materialList){materials::pushDefinition(L,d);lua_rawseti(L,-2,++i);}return 1;}
    if(op==materialExists){lua_pushboolean(L,exists);return 1;}
    if(op==entityGetMaterial){
        const auto&e=*rt->materialEntity;
        if(e.resolvedMaterial)materials::pushDefinition(L,*e.resolvedMaterial);else lua_createtable(L,0,5);
        stringField(L,"resolved_id",e.resolvedMaterial?e.resolvedMaterial->id:std::string());stringField(L,"id",e.material.id);
        lua_pushboolean(L,e.resolvedMaterial&&e.resolvedMaterial->id!=e.material.id);lua_setfield(L,-2,"fallback");
        lua_pushnumber(L,e.physics.mass);lua_setfield(L,-2,"mass");lua_pushnumber(L,e.physics.volume);lua_setfield(L,-2,"volume");return 1;
    }
    lua_pushboolean(L,1);return 1;
}
int ClientBridge::presentationApi(lua_State* L,int op) {
    auto*rt=*static_cast<Runtime**>(lua_getextraspace(L));auto*self=rt->bridge;
    const int argc=lua_gettop(L);const char*error=nullptr;
    if(op>=visualState&&op<=visualVariant){
        EntityId id=0;
        auto& command=rt->visualCommand;
        command.name.clear();
        command.loop=true;
        command.fade=0;
        command.scale=1;
        command.degrees={};
        const auto reject=[&](const char* reason){
            lua_pushnil(L);
            lua_pushfstring(L,"%s(%I, %s): %s",visualNames[op-visualState],lua_Integer(id),
                            command.name.c_str(),reason);
            return 2;
        };
        if(!rt->capabilities.count("visual_only_prefabs"))return reject("capability_required: visual_only_prefabs");
        if(!readId(L,1,id))return reject("invalid_entity_id");
        const auto& entities=self->world_.entities();
        const auto entity=entities.find(id);
        if(entity==entities.end()||entity->second.owner!=rt->id)return reject("visual_model_not_owned");
        if(!self->host_.worldVisual)return reject("world_visual_unavailable");
        if(op==visualState){
            if(argc!=1)return reject("expected id");
            command.operation=VisualOperation::state;
        }else if(op==visualTransform){
            command.operation=VisualOperation::transform;
            if(argc<2||argc>4||!physics::readVector(L,2,command.offset)||
               (argc>=3&&!physics::readVector(L,3,command.degrees))||
               (argc==4&&!readNumber(L,4,command.scale)))
                return reject("expected id, offset, [degrees, scale]");
        }else{
            size_t length=0;
            const auto* name=lua_type(L,2)==LUA_TSTRING?lua_tolstring(L,2,&length):nullptr;
            if(!name||!length||length>128||std::memchr(name,0,length))return reject("invalid_name");
            try{command.name.assign(name,length);}catch(...){return reject("name_allocation_failed");}
            if(op==visualVariant){
                if(argc!=2)return reject("expected id, prefab");
                command.operation=VisualOperation::variant;
                const auto now=std::chrono::steady_clock::now();
                if(now-rt->variantWindow>=std::chrono::seconds(1)){
                    rt->variantWindow=now;
                    rt->variantLoads=0;
                }
                if(rt->variantLoads>=4)return reject("model_swap_budget");
                ++rt->variantLoads;
            }else{
                command.operation=VisualOperation::play;
                if(argc>4||(argc>=3&&!readNumber(L,3,command.fade))||(argc==4&&!lua_isboolean(L,4)))
                    return reject("expected id, clip, [fade_seconds, loop]");
                if(argc==4)command.loop=lua_toboolean(L,4);
            }
        }
        try{error=self->host_.worldVisual(id,command,rt->visualResult);}
        catch(...){error="world_visual_failed";}
        if(error)return reject(error);
        if(op!=visualState){lua_pushboolean(L,1);return 1;}
        const auto& result=rt->visualResult;
        lua_createtable(L,0,11);
        stringField(L,"prefab",result.prefab);
        stringField(L,"clip",result.clip);
        positionField(L,"position",result.position);
        positionField(L,"offset",result.offset);
        positionField(L,"degrees",result.degrees);
        lua_createtable(L,0,4);
        const char* components[]={"w","x","y","z"};
        for(int i=0;i<4;++i){lua_pushnumber(L,result.rotation[i]);lua_setfield(L,-2,components[i]);}
        lua_setfield(L,-2,"rotation");
        lua_pushnumber(L,result.scale);lua_setfield(L,-2,"scale");
        lua_pushnumber(L,result.time);lua_setfield(L,-2,"time");
        lua_pushnumber(L,result.weight);lua_setfield(L,-2,"weight");
        lua_pushboolean(L,result.loop);lua_setfield(L,-2,"loop");
        lua_pushboolean(L,result.playing);lua_setfield(L,-2,"playing");
        return 1;
    }
    if(op==visualModelPose) {
        try {
            EntityId id=0;
            size_t kindLength=0,nameLength=0;
            const char* kind=lua_type(L,2)==LUA_TSTRING?lua_tolstring(L,2,&kindLength):nullptr;
            const char* name=lua_type(L,3)==LUA_TSTRING?lua_tolstring(L,3,&nameLength):nullptr;
            std::optional<ModelPoseKind> channel;
            const std::string_view kindName(kind?kind:"",kindLength);
            if(kindName=="morph")channel=ModelPoseKind::morph;
            if(kindName=="morph_offset")channel=ModelPoseKind::morphOffset;
            if(kindName=="bone")channel=ModelPoseKind::boneRotation;
            if(kindName=="bone_translation")channel=ModelPoseKind::boneTranslation;
            Position value{};
            const bool clear=argc==3;
            if(!rt->capabilities.count("visual_only_prefabs"))error="capability_required";
            else if(!readId(L,1,id)||!channel||!name||nameLength==0||nameLength>80||std::memchr(name,0,nameLength)||
                    (!clear&&(argc!=4||!physics::readVector(L,4,value))))error="invalid_model_pose";
            else {
                const double bound=*channel==ModelPoseKind::boneRotation?180.:2.;
                const bool morph=*channel==ModelPoseKind::morph||*channel==ModelPoseKind::morphOffset;
                const double minMorph=*channel==ModelPoseKind::morph?0.:-1.;
                if(!clear&&(morph?(value.x<minMorph||value.x>1||value.y!=0||value.z!=0):
                            (std::abs(value.x)>bound||std::abs(value.y)>bound||std::abs(value.z)>bound)))
                    error="invalid_model_pose";
                else {
                    const auto entity=self->world_.get(id,rt->id);
                    if(!entity||entity->owner!=rt->id||entity->physics.enabled)error="visual_model_not_owned";
                    else if(!self->host_.modelPose)error="model_pose_unavailable";
                    else error=self->host_.modelPose(id,*channel,std::string(name,nameLength),
                                                   clear?std::nullopt:std::optional<Position>(value));
                }
            }
        } catch(...) {error="model_pose_failed";}
        if(error){lua_pushnil(L);lua_pushstring(L,error);return 2;}
        lua_pushboolean(L,1);return 1;
    }
    auto field=[&](int table,const char*name){lua_pushstring(L,name);lua_rawget(L,table);};
    auto known=[&](int table,std::initializer_list<const char*> names){
        if(lua_type(L,table)!=LUA_TTABLE)return false;
        lua_pushnil(L);while(lua_next(L,table)){
            size_t n=0;const char*key=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&n):nullptr;bool found=false;
            if(key)for(auto name:names)if(std::string_view(key,n)==name)found=true;
            lua_pop(L,1);if(!found){lua_pop(L,1);return false;}
        }return true;
    };
    auto number=[&](int table,const char*name,double& value,double low,double high){field(table,name);bool ok=lua_isnil(L,-1)||(readNumber(L,-1,value)&&std::isfinite(value)&&value>=low&&value<=high);lua_pop(L,1);return ok;};
    try {
        const bool camera=op==cameraSet||op==cameraGet;
        if(camera?!rt->capabilities.count("camera_control"):!rt->capabilities.count("avatar_pose"))error="capability_required";
        else if(op==cameraGet||op==avatarClear){if(argc)error="invalid_arguments";}
        else if(argc!=1||lua_type(L,1)!=LUA_TTABLE)error="invalid_presentation_spec";
        if(!error&&(op==cameraSet||op==avatarSet)) {
            field(1,"experimental_version");const bool version=lua_isinteger(L,-1)&&lua_tointeger(L,-1)==0;lua_pop(L,1);
            if(!version)error="unsupported_presentation_version";
            else if(op==cameraSet){
                rt->cameraMode={};auto&d=rt->cameraMode;
                if(!known(1,{"experimental_version","mode","body_control","speed","position","target","distance"}))error="invalid_camera_spec";
                field(1,"mode");size_t n=0;const char*mode=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;
                if(!mode||n>16)error="invalid_camera_mode";else d.mode.assign(mode,n);lua_pop(L,1);
                if(d.mode!="free"&&d.mode!="fixed"&&d.mode!="player"&&d.mode!="follow")error="invalid_camera_mode";
                field(1,"body_control");if(!lua_isnil(L,-1)){if(!lua_isboolean(L,-1))error="invalid_camera_spec";else d.bodyControl=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
                if(!number(1,"speed",d.speed,.1,50)||!number(1,"distance",d.distance,0,7)||(d.bodyControl&&d.mode!="fixed"&&d.mode!="follow"))error="invalid_camera_spec";
                for(auto entry:{std::pair<const char*,std::optional<Position>*>{"position",&d.position},{"target",&d.target}}){field(1,entry.first);if(!lua_isnil(L,-1)){Position p;if(!physics::readVector(L,lua_absindex(L,-1),p)||!validPosition(p))error="invalid_camera_pose";else *entry.second=p;}lua_pop(L,1);}
                if(d.position.has_value()!=d.target.has_value()||(d.position&&(d.mode=="player"||d.mode=="follow"||physics::length(physics::sub(*d.position,*d.target))<.01)))error="invalid_camera_pose";
                if(rt->unloading&&d.mode!="player")error="mod_unloading";
            }else{
                rt->avatarPose={};auto&d=rt->avatarPose;
                if(!known(1,{"experimental_version","weight","floor_contact","arm_root_weight","support_bias","head_follows_torso","torso_base_pivot","head_pitch_weight","body_yaw","local_offset","root","head","torso","left_arm","right_arm"})||
                   !number(1,"weight",d.weight,0,1)||!number(1,"floor_contact",d.floorContact,0,1)||
                   !number(1,"arm_root_weight",d.armRootWeight,0,1)||
                   !number(1,"support_bias",d.supportBias,-1,1)||
                   !number(1,"head_follows_torso",d.headFollowsTorso,0,1)||
                   !number(1,"torso_base_pivot",d.torsoBasePivot,0,1)||
                   !number(1,"head_pitch_weight",d.headPitchWeight,0,1))error="invalid_avatar_pose";
                field(1,"body_yaw");
                if(!lua_isnil(L,-1)){
                    double yaw;
                    if(!readNumber(L,-1,yaw)||!std::isfinite(yaw)||std::abs(yaw)>360)error="invalid_avatar_pose";
                    else d.bodyYaw=yaw;
                }
                lua_pop(L,1);
                field(1,"local_offset");
                if(!lua_isnil(L,-1)){
                    const int table=lua_absindex(L,-1);
                    if(!known(table,{"x","y","z"})||!number(table,"x",d.localOffset.x,-.25,.25)||
                       !number(table,"y",d.localOffset.y,-.25,.25)||!number(table,"z",d.localOffset.z,-.25,.25))
                        error="invalid_avatar_pose";
                }
                lua_pop(L,1);
                for(auto part:{std::pair<const char*,Position*>{"root",&d.root},{"head",&d.head},{"torso",&d.torso},{"left_arm",&d.leftArm},{"right_arm",&d.rightArm}}){
                    field(1,part.first);if(!lua_isnil(L,-1)){
                        const int table=lua_absindex(L,-1);
                        if(!known(table,{"x","y","z"})||!number(table,"x",part.second->x,-180,180)||!number(table,"y",part.second->y,-180,180)||!number(table,"z",part.second->z,-180,180))error="invalid_avatar_pose";
                    }lua_pop(L,1);
                }
                if(rt->unloading)error="mod_unloading";
            }
        }
        if(!error){
            if(op==cameraGet){if(!self->host_.cameraGet)error="host_unavailable";else rt->cameraState=self->host_.cameraGet();}
            else if(op==cameraSet){if(!self->host_.cameraSet)error="host_unavailable";else if(!self->host_.cameraSet(rt->id,rt->cameraMode))error="camera_busy_or_unavailable";}
            else {if(!self->host_.avatarPose)error="host_unavailable";else if(!self->host_.avatarPose(rt->id,op==avatarClear?nullptr:&rt->avatarPose))error="avatar_pose_busy";}
        }
    }catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(error){lua_pushnil(L);lua_pushstring(L,error);return 2;}
    if(op==cameraGet){const auto&d=rt->cameraState;lua_createtable(L,0,6);stringField(L,"mode",d.mode);stringField(L,"owner",d.owner);positionField(L,"position",d.position);positionField(L,"direction",d.direction);lua_pushboolean(L,d.bodyControl);lua_setfield(L,-2,"body_control");lua_pushinteger(L,0);lua_setfield(L,-2,"experimental_version");}
    else lua_pushboolean(L,1);
    return 1;
}
int ClientBridge::lightingApi(lua_State* L,int op){
    auto*rt=*static_cast<Runtime**>(lua_getextraspace(L));auto*self=rt->bridge;
    const int argc=lua_gettop(L);const char*error=nullptr;rt->lightResult={};rt->lightStatus.reset();
    auto field=[&](int table,const char*name){lua_pushstring(L,name);lua_rawget(L,table);};
    auto handle=[&](){
        if(lua_type(L,1)!=LUA_TTABLE)return false;
        field(1,"id");bool ok=lua_isinteger(L,-1)&&lua_tointeger(L,-1)>0;rt->lightHandle.id=ok?lua_tointeger(L,-1):0;lua_pop(L,1);
        field(1,"generation");ok=ok&&lua_isinteger(L,-1)&&lua_tointeger(L,-1)>0;rt->lightHandle.generation=ok?lua_tointeger(L,-1):0;lua_pop(L,1);return ok;
    };
    if(!rt->capabilities.count("world_lighting"))error="capability_required";
    else if(rt->unloading&&op!=lightRemove&&op!=lightGet&&op!=lightCapabilities&&op!=lightProfileReset&&op!=lightProfileGet&&op!=lightList&&op!=lightFind)error="mod_unloading";
    else if(op==lightCapabilities||op==lightList||op==lightProfileGet||op==lightProfileReset){if(argc!=0)error="invalid_arguments";}
    else if(op==lightProfileSet){if(argc!=1||lua_type(L,1)!=LUA_TTABLE)error="invalid_profile";}
    else if(op==lightCreate||op==lightFind){size_t n=0;const char*s=lua_type(L,1)==LUA_TSTRING?lua_tolstring(L,1,&n):nullptr;
        if(argc!=(op==lightCreate?2:1)||!s||n>64||!validId(std::string_view(s,n)))error="invalid_light_id";else rt->pendingName.assign(s,n);
    }else if(argc!=((op==lightUpdate||op==lightPatch||op==lightColor)?2:1)||!handle())error="invalid_light_handle";
    if(!error&&(op==lightPatch||op==lightColor))try{if(!self->host_.lightGet)error="host_unavailable";else{rt->lightStatus=self->host_.lightGet(rt->id,rt->lightHandle);if(!rt->lightStatus)error="light_unavailable";}}catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(!error&&op==lightColor){
        color::Color value;
        if(!color::read(L,2,value))error="invalid_tagged_color";
        else try{value=color::convert(value,color::Space::linear);if(value.alpha!=1)error="light_color_must_be_opaque";
            else{rt->lightDesc=rt->lightStatus->light.desc;rt->lightDesc.linearColor=true;rt->lightDesc.color={float(value.x),float(value.y),float(value.z)};
                if(!lighting::validLight(rt->lightDesc))error="invalid_light_color";}}
        catch(const std::exception&){error="invalid_light_color";}
    }
    if(!error&&(op==lightCreate||op==lightUpdate||op==lightPatch)){
        rt->lightDesc=op==lightPatch?rt->lightStatus->light.desc:lighting::LightDesc{};auto&d=rt->lightDesc;bool ok=lua_type(L,2)==LUA_TTABLE;
        if(ok){
            // Raw reads only: a descriptor cannot execute __index callbacks during validation.
            field(2,"experimental_version");ok=lua_isinteger(L,-1)&&lua_tointeger(L,-1)==0;lua_pop(L,1);
            field(2,"units");size_t unitSize=0;const char*unit=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&unitSize):nullptr;if(!(op==lightPatch&&lua_isnil(L,-1))){d.candela=unit&&unitSize==2&&std::memcmp(unit,"cd",2)==0;ok=ok&&unit&&(d.candela||(unitSize==6&&std::memcmp(unit,"legacy",6)==0));}lua_pop(L,1);
            field(2,"color_space");if(!lua_isnil(L,-1)){size_t n=0;const char*value=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;
                const bool linear=value&&std::string_view(value,n)=="linear",srgb=value&&std::string_view(value,n)=="srgb";
                ok=ok&&(linear||srgb)&&!(d.candela&&srgb);d.linearColor=linear;}lua_pop(L,1);
            field(2,"kind");
            if(!lua_isnil(L,-1)){
                size_t n=0;
                const char* value=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;
                const auto kind=value?lighting::parseKind(std::string_view(value,n)):std::nullopt;
                if(!kind || (*kind!=gi::LightType::point&&!rt->capabilities.count("authored_lights")))ok=false;
                else d.kind=*kind;
            }
            lua_pop(L,1);
            for(auto p:{std::pair<const char*,float*>{"x",&d.position.x},{"y",&d.position.y},{"z",&d.position.z},{"r",&d.color.x},{"g",&d.color.y},{"b",&d.color.z},{"intensity",&d.intensity},{"range",&d.range}}){
                field(2,p.first);if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TNUMBER)ok=false;else *p.second=float(lua_tonumber(L,-1));}lua_pop(L,1);
            }
            for(auto p:{std::pair<const char*,bool*>{"enabled",&d.enabled},{"shadows",&d.shadows},{"gi",&d.gi},{"persistent",&d.persistent}}){field(2,p.first);if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TBOOLEAN)ok=false;else *p.second=lua_toboolean(L,-1)!=0;}lua_pop(L,1);}
            field(2,"priority");if(!lua_isnil(L,-1)){if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)<0||lua_tointeger(L,-1)>3)ok=false;else d.priority=unsigned(lua_tointeger(L,-1));}lua_pop(L,1);
            field(2,"entity");if(!lua_isnil(L,-1)){if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)<0)ok=false;else d.entity=lua_tointeger(L,-1);}lua_pop(L,1);
            for(auto p:{std::pair<const char*,float*>{"direction_x",&d.direction.x},{"direction_y",&d.direction.y},
                         {"direction_z",&d.direction.z},{"inner_cone",&d.innerCone},{"outer_cone",&d.outerCone}}){
                field(2,p.first);
                if(!lua_isnil(L,-1)){
                    if(d.kind==gi::LightType::point||lua_type(L,-1)!=LUA_TNUMBER) ok=false;
                    else *p.second=float(lua_tonumber(L,-1));
                }
                lua_pop(L,1);
            }
            static const char*names[]={"experimental_version","units","kind","color_space","x","y","z","r","g","b","intensity","range","priority","enabled","shadows","gi","persistent","entity","direction_x","direction_y","direction_z","inner_cone","outer_cone"};
            lua_pushnil(L);while(lua_next(L,2)){bool known=false;if(lua_type(L,-2)==LUA_TSTRING){size_t n=0;const char*k=lua_tolstring(L,-2,&n);for(auto name:names)if(std::strlen(name)==n&&std::memcmp(name,k,n)==0)known=true;}if(!known)ok=false;lua_pop(L,1);}
        }
        if(!ok||!lighting::validLight(d))error="invalid_light";
        else if(d.entity&&!self->world_.get(d.entity,rt->id))error="light_parent_not_owned";
    }
    if(!error&&op==lightProfileSet){
        auto&p=rt->profileDesc;p={};bool ok=true;
        field(1,"experimental_version");ok=lua_isinteger(L,-1)&&lua_tointeger(L,-1)==0;lua_pop(L,1);
        field(1,"units");size_t n=0;const char*u=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;ok=ok&&u&&n==6&&std::memcmp(u,"legacy",6)==0;lua_pop(L,1);
        for(auto f:{std::pair<const char*,float*>{"ambient",&p.ambient},{"ambient_r",&p.ambientColor.x},{"ambient_g",&p.ambientColor.y},{"ambient_b",&p.ambientColor.z},{"fog_r",&p.fogColor.x},{"fog_g",&p.fogColor.y},{"fog_b",&p.fogColor.z},{"fog_start",&p.fogStart},{"fog_end",&p.fogEnd},{"sun_intensity",&p.sunIntensity},{"sun_r",&p.sunColor.x},{"sun_g",&p.sunColor.y},{"sun_b",&p.sunColor.z}}){field(1,f.first);if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TNUMBER)ok=false;else *f.second=float(lua_tonumber(L,-1));}lua_pop(L,1);}
        field(1,"fog");if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TBOOLEAN)ok=false;else p.fog=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
        field(1,"hdr");if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TBOOLEAN)ok=false;else p.hdr=lua_toboolean(L,-1)!=0;}lua_pop(L,1);
        field(1,"exposure");if(!lua_isnil(L,-1)){if(lua_type(L,-1)!=LUA_TNUMBER)ok=false;else p.exposure=float(lua_tonumber(L,-1));}lua_pop(L,1);
        static const char*names[]={"experimental_version","units","ambient","ambient_r","ambient_g","ambient_b","fog","fog_r","fog_g","fog_b","fog_start","fog_end","sun_intensity","sun_r","sun_g","sun_b","hdr","exposure"};
        lua_pushnil(L);while(lua_next(L,1)){bool known=false;if(lua_type(L,-2)==LUA_TSTRING){size_t size=0;const char*k=lua_tolstring(L,-2,&size);for(auto name:names)if(std::strlen(name)==size&&std::memcmp(name,k,size)==0)known=true;}if(!known)ok=false;lua_pop(L,1);}
        if(!ok||!lighting::validProfile(p))error="invalid_profile";
    }
    if(!error&&(op==lightProfileSet||op==lightProfileReset)&&!rt->capabilities.count("world_geometry"))error="capability_required";
    if(!error)try{
        auto&h=self->host_;
        if(op==lightCreate){if(!h.lightCreate)error="host_unavailable";else{rt->lightResult=h.lightCreate(rt->id,rt->pendingName,rt->lightDesc);if(!rt->lightResult)error="light_rejected";}}
        if(op==lightUpdate||op==lightPatch||op==lightColor){if(!h.lightUpdate)error="host_unavailable";else if(!h.lightUpdate(rt->id,rt->lightHandle,rt->lightDesc))error="light_unavailable";}
        if(op==lightRemove){if(!h.lightRemove)error="host_unavailable";else if(!h.lightRemove(rt->id,rt->lightHandle))error="light_unavailable";}
        if(op==lightGet){if(!h.lightGet)error="host_unavailable";else{rt->lightStatus=h.lightGet(rt->id,rt->lightHandle);if(!rt->lightStatus)error="light_unavailable";}}
        if(op==lightCapabilities){if(!h.lightLimits)error="host_unavailable";else rt->lightLimits=h.lightLimits(rt->id);}
        if(op==lightList||op==lightFind){if(!h.lightList)error="host_unavailable";else{rt->lightListResult=h.lightList(rt->id);if(op==lightFind){auto i=std::find_if(rt->lightListResult.begin(),rt->lightListResult.end(),[&](const lighting::LogicalLight&l){return l.name==rt->pendingName;});if(i==rt->lightListResult.end())error="light_unavailable";else rt->lightResult.handle=i->handle;}}}
        if(op==lightProfileSet||op==lightProfileReset){if(!h.lightProfile)error="host_unavailable";else if(!h.lightProfile(rt->id,op==lightProfileSet?&rt->profileDesc:nullptr))error="profile_not_owned";}
        if(op==lightProfileGet){if(!h.lightProfileGet)error="host_unavailable";else rt->profileResult=h.lightProfileGet();}
    }catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(error){lua_pushnil(L);if(!rt->lightResult.error.empty())lua_pushlstring(L,rt->lightResult.error.data(),rt->lightResult.error.size());else lua_pushstring(L,error);return 2;}
    auto number=[&](const char*name,double v){lua_pushnumber(L,v);lua_setfield(L,-2,name);};
    auto boolean=[&](const char*name,bool v){lua_pushboolean(L,v);lua_setfield(L,-2,name);};
    if(op==lightCreate||op==lightFind){lua_createtable(L,0,2);lua_pushinteger(L,rt->lightResult.handle.id);lua_setfield(L,-2,"id");lua_pushinteger(L,rt->lightResult.handle.generation);lua_setfield(L,-2,"generation");return 1;}
    if(op==lightList){lua_createtable(L,int(rt->lightListResult.size()),0);for(std::size_t i=0;i<rt->lightListResult.size();++i){const auto&l=rt->lightListResult[i];lua_createtable(L,0,3);lua_pushinteger(L,l.handle.id);lua_setfield(L,-2,"id");lua_pushinteger(L,l.handle.generation);lua_setfield(L,-2,"generation");stringField(L,"name",l.name);lua_rawseti(L,-2,i+1);}return 1;}
    if(op==lightProfileGet){const auto&s=rt->profileResult;lua_createtable(L,0,5);stringField(L,"authority",s.authority);boolean("owned",s.authority==rt->id);boolean("active",s.profile.has_value());boolean("hdr_active",s.hdrActive);
        if(s.profile){stringField(L,"owner",s.profile->owner);const auto&p=s.profile->properties;lua_createtable(L,0,18);lua_pushinteger(L,0);lua_setfield(L,-2,"experimental_version");stringField(L,"units","legacy");number("ambient",p.ambient);number("ambient_r",p.ambientColor.x);number("ambient_g",p.ambientColor.y);number("ambient_b",p.ambientColor.z);boolean("fog",p.fog);number("fog_r",p.fogColor.x);number("fog_g",p.fogColor.y);number("fog_b",p.fogColor.z);number("fog_start",p.fogStart);number("fog_end",p.fogEnd);number("sun_intensity",p.sunIntensity);number("sun_r",p.sunColor.x);number("sun_g",p.sunColor.y);number("sun_b",p.sunColor.z);boolean("hdr",p.hdr);number("exposure",p.exposure);lua_setfield(L,-2,"properties");}return 1;}
    if(op==lightCapabilities){const auto&c=rt->lightLimits;lua_createtable(L,0,15);number("experimental_version",0);number("max_lights",lighting::LightRegistry::maxLights);number("max_owner_lights",lighting::LightRegistry::maxOwnerLights);number("registered",c.registered);number("owned",c.owned);number("direct_budget",c.direct);number("shadow_budget",c.shadow);number("gi_budget",c.transport);boolean("photometric",false);boolean("point_cd",false);boolean("hdr",false);boolean("point",true);boolean("spot",false);boolean("directional",false);boolean("persistent",true);boolean("profiles",true);stringField(L,"units","legacy");return 1;}
    if(op==lightGet){const auto&s=*rt->lightStatus;const auto&d=s.light.desc;lua_createtable(L,0,10);
        boolean("direct",s.allocation.direct);boolean("shadow",s.allocation.shadow);boolean("gi",s.allocation.transport);boolean("parent_available",s.light.parentAvailable);
        stringField(L,"name",s.light.name);boolean("restored",s.light.restored);
        stringField(L,"direct_reason",s.allocation.directReason);stringField(L,"shadow_reason",s.allocation.shadowReason);stringField(L,"gi_reason",s.allocation.giReason);
        number("world_x",s.light.worldPosition.x);number("world_y",s.light.worldPosition.y);number("world_z",s.light.worldPosition.z);
        lua_createtable(L,0,23);lua_pushinteger(L,0);lua_setfield(L,-2,"experimental_version");stringField(L,"units",d.candela?"cd":"legacy");stringField(L,"color_space",d.candela||d.linearColor?"linear":"srgb");stringField(L,"kind",lighting::kindName(d.kind));
        if(d.kind!=gi::LightType::point){
            number("direction_x",d.direction.x);number("direction_y",d.direction.y);number("direction_z",d.direction.z);
            number("inner_cone",d.innerCone);number("outer_cone",d.outerCone);
        }
        number("x",d.position.x);number("y",d.position.y);number("z",d.position.z);number("r",d.color.x);number("g",d.color.y);number("b",d.color.z);number("intensity",d.intensity);number("range",d.range);lua_pushinteger(L,d.priority);lua_setfield(L,-2,"priority");lua_pushinteger(L,d.entity);lua_setfield(L,-2,"entity");boolean("enabled",d.enabled);boolean("shadows",d.shadows);boolean("gi",d.gi);boolean("persistent",d.persistent);lua_setfield(L,-2,"properties");return 1;
    }
    lua_pushboolean(L,1);return 1;
}
int ClientBridge::scenarioApi(lua_State* L,int op){
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));
    auto* self=rt->bridge;
    const auto failure=[&](const char* error){
        lua_pushnil(L);
        lua_pushstring(L,error);
        return 2;
    };
    if(rt->unloading)return failure("mod_unloading");
    if(!rt->capabilities.count("cpp_scenario")||!rt->capabilities.count("session_files"))
        return failure("capability_required");
    if(op==scenarioStatus && lua_gettop(L)==0){
        const auto& status=self->scenarios_.status(rt->id);
        lua_createtable(L,0,6);
        lua_pushboolean(L,self->scenarios_.available());lua_setfield(L,-2,"available");
        stringField(L,"phase",status.phase);
        stringField(L,"file",status.file);
        stringField(L,"running_file",status.runningFile);
        stringField(L,"diagnostic",status.diagnostic);
        lua_pushinteger(L,status.ticks);lua_setfield(L,-2,"ticks");
        return 1;
    }
    rt->fileError.clear();
    try {
        if(op==scenarioExample && lua_gettop(L)==1 && lua_type(L,1)==LUA_TSTRING){
            size_t length=0;
            const auto* name=lua_tolstring(L,1,&length);
            if(length>64)return failure("Invalid example name.");
            rt->fileContent=self->scenarios_.example(std::string(name,length));
        }else if(op==scenarioStop && lua_gettop(L)==0){
            self->scenarios_.stop(rt->id);
        }else if(op==scenarioStart && lua_gettop(L)==1 && lua_type(L,1)==LUA_TSTRING){
            size_t length=0;
            const auto* path=lua_tolstring(L,1,&length);
            if(length<5||length>1024||std::memcmp(path+length-4,".cpp",4))
                return failure("Choose a .cpp source file.");
            std::string file(path,length);
            auto source=self->sessionFiles_.read(rt->id,file);
            rt->fileError=self->scenarios_.start(rt->id,std::move(file),std::move(source.text));
        }else return failure("invalid_arguments");
    }catch(const std::exception& e){rt->fileError=e.what();}
    if(!rt->fileError.empty())return failure(rt->fileError.c_str());
    if(op==scenarioExample){
        lua_pushlstring(L,rt->fileContent.data(),rt->fileContent.size());
        return 1;
    }
    lua_pushboolean(L,1);
    return 1;
}

int ClientBridge::filesApi(lua_State* L,int op){
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));auto* self=rt->bridge;rt->fileError.clear();
    const int argc=lua_gettop(L);
    auto arg=[&](int i,std::string& target,std::size_t max){if(lua_type(L,i)!=LUA_TSTRING)return false;size_t n=0;const char* s=lua_tolstring(L,i,&n);if(n>max)return false;target.assign(s,n);return true;};
    if(rt->unloading)rt->fileError="mod_unloading";
    else if(!rt->capabilities.count("session_files"))rt->fileError="capability_required";
    else if(!self->sessionFiles_.available())rt->fileError="no_active_session";
    else if(++rt->fileCalls>16)rt->fileError="file_operation_budget";
    else if(op==filesRoot?argc!=0:(!arg(1,rt->filePath,1024)||((op==filesWrite||op==filesRename)?argc<2:argc!=1)))rt->fileError="invalid_arguments";
    else if(op==filesWrite&&(argc>3||!arg(2,rt->fileContent,SessionFiles::maxText)||(argc==3&&!arg(3,rt->fileExpected,64))))rt->fileError="invalid_arguments";
    else if(op==filesRename&&(argc!=2||!arg(2,rt->fileTarget,1024)))rt->fileError="invalid_arguments";
    if(rt->fileError.empty()){
        const auto begin=std::chrono::steady_clock::now();
        try{switch(op){
            case filesRoot:rt->fileText.text="session~/"+rt->id;break;
            case filesList:rt->fileEntries=self->sessionFiles_.list(rt->id,rt->filePath);break;
            case filesRead:rt->fileText=self->sessionFiles_.read(rt->id,rt->filePath);break;
            case filesWrite:rt->fileText.revision=self->sessionFiles_.write(rt->id,rt->filePath,rt->fileContent,argc==3?&rt->fileExpected:nullptr);break;
            case filesMkdir:self->sessionFiles_.mkdir(rt->id,rt->filePath);break;
            case filesRename:self->sessionFiles_.rename(rt->id,rt->filePath,rt->fileTarget);break;
            case filesRemove:self->sessionFiles_.remove(rt->id,rt->filePath);break;
        }}catch(const std::exception& e){rt->fileError=e.what();}catch(...){rt->fileError="filesystem_error";}
        // Native I/O is bounded separately and isn't charged as Lua execution.
        rt->deadline+=std::chrono::steady_clock::now()-begin;
    }
    if(!rt->fileError.empty()){lua_pushnil(L);lua_pushlstring(L,rt->fileError.data(),rt->fileError.size());return 2;}
    if(op==filesRoot){lua_pushlstring(L,rt->fileText.text.data(),rt->fileText.text.size());return 1;}
    if(op==filesRead){lua_pushlstring(L,rt->fileText.text.data(),rt->fileText.text.size());lua_pushlstring(L,rt->fileText.revision.data(),rt->fileText.revision.size());return 2;}
    if(op==filesWrite){lua_pushlstring(L,rt->fileText.revision.data(),rt->fileText.revision.size());return 1;}
    if(op==filesList){lua_createtable(L,int(rt->fileEntries.size()),0);for(std::size_t i=0;i<rt->fileEntries.size();++i){const auto& e=rt->fileEntries[i];lua_createtable(L,0,3);stringField(L,"name",e.name);stringField(L,"kind",e.kind);lua_pushinteger(L,e.size);lua_setfield(L,-2,"size");lua_rawseti(L,-2,i+1);}return 1;}
    lua_pushboolean(L,1);return 1;
}
int ClientBridge::regionApi(lua_State* L,int op){
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));auto* self=rt->bridge;const int argc=lua_gettop(L);const char* error=nullptr;bool accepted=false;
    if(op==sessionState){
        if(argc){lua_pushnil(L);lua_pushliteral(L,"invalid_arguments");return 2;}
        const auto& context=self->sessionContext_;lua_createtable(L,0,6);stringField(L,"id",context.id);stringField(L,"world_type",context.worldType);stringField(L,"world_preset",context.worldPreset);lua_pushboolean(L,context.restored);lua_setfield(L,-2,"restored");
        if(context.renderDistanceChunks>0){lua_pushinteger(L,context.renderDistanceChunks);lua_setfield(L,-2,"render_distance_chunks");}
        lua_pushnumber(L,metrics::chunkSide);lua_setfield(L,-2,"chunk_size");return 1;
    }
    auto num=[&](int table,const char* key,double& value,double fallback){lua_getfield(L,table,key);bool ok=lua_isnil(L,-1)||lua_type(L,-1)==LUA_TNUMBER;value=lua_isnil(L,-1)?fallback:lua_tonumber(L,-1);lua_pop(L,1);return ok&&std::isfinite(value);};
    auto str=[&](int table,const char* key,std::string& value){lua_getfield(L,table,key);size_t n=0;const char* p=lua_type(L,-1)==LUA_TSTRING?lua_tolstring(L,-1,&n):nullptr;bool ok=p&&n<=128;if(ok)value.assign(p,n);lua_pop(L,1);return ok;};
    try{
        if(rt->unloading)error="mod_unloading";
        else if((op!=playerAnchor&&!rt->capabilities.count("world_geometry"))||
                ((op==playerTeleport||op==playerAnchor||op==worldShiftOrigin)&&!rt->capabilities.count("player_movement")))error="capability_required";
        else if(op==regionSet){
            rt->region={};auto& r=rt->region;
            if(argc!=1||!lua_istable(L,1)||!str(1,"id",r.id))error="invalid_region";
            for(const char* key:{"instances","boxes"}){
                if(error)break;lua_getfield(L,1,key);if(lua_isnil(L,-1)){lua_pop(L,1);continue;}
                const auto count=lua_rawlen(L,-1);bool instances=std::strcmp(key,"instances")==0;
                if(!lua_istable(L,-1)||count>(instances?768u:256u)){lua_pop(L,1);error="region_limit";break;}
                for(std::size_t i=1;i<=count&&!error;++i){lua_rawgeti(L,-1,i);if(!lua_istable(L,-1)){error="invalid_region";lua_pop(L,1);break;}const int t=lua_gettop(L);
                    if(instances){r.instances.emplace_back();auto& v=r.instances.back();if(!str(t,"prefab",v.prefab)||v.prefab.rfind(rt->id+".",0)!=0||!num(t,"x",v.position.x,0)||!num(t,"y",v.position.y,0)||!num(t,"z",v.position.z,0)||!num(t,"qw",v.rotation[0],1)||!num(t,"qx",v.rotation[1],0)||!num(t,"qy",v.rotation[2],0)||!num(t,"qz",v.rotation[3],0)||!num(t,"scale",v.scale,1)||!num(t,"scale_x",v.axisScale.x,1)||!num(t,"scale_y",v.axisScale.y,1)||!num(t,"scale_z",v.axisScale.z,1))error="invalid_instance";}
                    else {r.boxes.emplace_back();auto& b=r.boxes.back();if(!num(t,"x",b.offset.x,0)||!num(t,"y",b.offset.y,0)||!num(t,"z",b.offset.z,0)||!num(t,"sx",b.size.x,0)||!num(t,"sy",b.size.y,0)||!num(t,"sz",b.size.z,0))error="invalid_box";}
                    lua_pop(L,1);
                }lua_pop(L,1);
            }
            if(!error){
                lua_getfield(L,1,"triangles");
                if(!lua_isnil(L,-1)){
                    const auto count=lua_rawlen(L,-1);
                    if(!lua_istable(L,-1)||count>512)error="region_triangle_limit";
                    for(std::size_t i=1;i<=count&&!error;++i){
                        lua_rawgeti(L,-1,i);double xyz[9]{};
                        if(!lua_istable(L,-1)||lua_rawlen(L,-1)!=9)error="invalid_triangle";
                        for(int k=0;k<9&&!error;++k){lua_rawgeti(L,-1,k+1);
                            if(lua_type(L,-1)!=LUA_TNUMBER||!std::isfinite(xyz[k]=lua_tonumber(L,-1)))error="invalid_triangle";
                            lua_pop(L,1);
                        }
                        if(!error)r.triangles.push_back({Position{xyz[0],xyz[1],xyz[2]},Position{xyz[3],xyz[4],xyz[5]},Position{xyz[6],xyz[7],xyz[8]}});
                        lua_pop(L,1);
                    }
                }
                lua_pop(L,1);
            }
            if(!error){
                lua_getfield(L,1,"heightfield");
                if(!lua_isnil(L,-1)){
                    const int t=lua_gettop(L);
                    r.surface.emplace();
                    auto& s=*r.surface;
                    auto integer=[&](const char* key,unsigned& out,unsigned max){
                        lua_getfield(L,t,key);
                        const auto value=lua_tointeger(L,-1);
                        const bool ok=lua_isinteger(L,-1)&&value>=0&&value<=max;
                        if(ok)out=unsigned(value);
                        lua_pop(L,1);
                        return ok;
                    };
                    auto texture=[&](const char* key,std::string& path){
                        lua_getfield(L,t,key);const bool missing=lua_isnil(L,-1);lua_pop(L,1);
                        return missing||(str(t,key,path)&&validSmokeTexture(path));
                    };
                    auto heights=[&](){
                        lua_getfield(L,t,"heights");
                        const auto size=s.columns*s.rows;
                        bool ok=lua_istable(L,-1)&&lua_rawlen(L,-1)==size;
                        for(unsigned i=1;ok&&i<=size;++i){
                            lua_rawgeti(L,-1,i);double value=0;
                            ok=readNumber(L,-1,value)&&std::isfinite(value);
                            if(ok)s.heights.push_back(value);
                            lua_pop(L,1);
                        }
                        lua_pop(L,1);
                        return ok;
                    };
                    if(!lua_istable(L,t)||!integer("columns",s.columns,17)||!integer("rows",s.rows,17)||
                       !num(t,"x",s.origin.x,0)||!num(t,"y",s.origin.y,0)||!num(t,"z",s.origin.z,0)||
                       !num(t,"step",s.step,4)||!num(t,"texture_repeat",s.repeat,6)||
                       !num(t,"scatter_density",s.scatterDensity,0)||
                       !num(t,"scatter_blade_depth",s.scatterBladeDepth,0)||
                       !num(t,"ground_cover_density",s.groundCoverDensity,0)||
                       !texture("texture",s.texture)||!texture("scatter_texture",s.scatterTexture)||!heights())
                        error="invalid_heightfield";
                    if(!error){
                        lua_getfield(L,t,"seed");const bool seeded=!lua_isnil(L,-1);lua_pop(L,1);
                        unsigned seed=0;
                        if(seeded&&!integer("seed",seed,0xffffffffu))error="invalid_heightfield";
                        s.seed=seed;
                        lua_getfield(L,t,"collision");
                        if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_heightfield";
                        s.collision=lua_isnil(L,-1)||lua_toboolean(L,-1);
                        lua_pop(L,1);
                        lua_getfield(L,t,"cast_shadows");
                        if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_heightfield";
                        s.castShadows=lua_isnil(L,-1)||lua_toboolean(L,-1);
                        lua_pop(L,1);
                        lua_getfield(L,t,"scatter_shadows");
                        if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_heightfield";
                        s.scatterShadows=lua_toboolean(L,-1);
                        lua_pop(L,1);
                        lua_getfield(L,t,"scatter_falloff");
                        const int f=lua_gettop(L);
                        if(!lua_isnil(L,f)){
                            s.scatterFalloff.emplace();
                            auto& profile=*s.scatterFalloff;
                            if(!lua_istable(L,f)||!num(f,"x",profile.focus.x,0)||
                               !num(f,"z",profile.focus.z,0)||!num(f,"transition",profile.transition,2)){
                                error="invalid_scatter_falloff";
                            }else{
                                lua_getfield(L,f,"bands");
                                const std::size_t count=lua_rawlen(L,-1);
                                if(!lua_istable(L,-1)||count==0||count>6)error="invalid_scatter_falloff";
                                for(std::size_t i=1;!error&&i<=count;++i){
                                    lua_rawgeti(L,-1,i);
                                    const int band=lua_gettop(L);
                                    ScatterBand entry;
                                    if(!lua_istable(L,band)||!num(band,"radius",entry.radius,0)||
                                       !num(band,"fraction",entry.fraction,0))error="invalid_scatter_falloff";
                                    else profile.bands.push_back(entry);
                                    lua_pop(L,1);
                                }
                                lua_pop(L,1);
                            }
                        }
                        lua_pop(L,1);
                    }
                }
                lua_pop(L,1);
            }
            if(!error&&!validRegion(r))error="invalid_region";
            if(!error){if(!self->host_.region)error="host_unavailable";else accepted=self->host_.region(rt->id,r);}
        }else if(op==regionRemove){
            size_t n=0;const char* p=argc==1&&lua_type(L,1)==LUA_TSTRING?lua_tolstring(L,1,&n):nullptr;
            if(!p||n>64)error="invalid_region";else{rt->pendingName.assign(p,n);if(!validId(rt->pendingName))error="invalid_region";else if(!self->host_.removeRegion)error="host_unavailable";else accepted=self->host_.removeRegion(rt->id,rt->pendingName);}
        }else if(op==environmentSet){
            rt->environment={};auto& e=rt->environment;
            if(argc!=1||!lua_istable(L,1)||!num(1,"fog_r",e.fogColor.x,.82)||!num(1,"fog_g",e.fogColor.y,.78)||!num(1,"fog_b",e.fogColor.z,.57)||!num(1,"fog_start",e.fogStart,8)||!num(1,"fog_end",e.fogEnd,24)||!num(1,"ambient",e.ambient,.35))error="invalid_environment";
            if(!error&&(!num(1,"view_distance",e.viewDistance,0)||!num(1,"shadow_follow_radius",e.shadowFollowRadius,0)||
                         !num(1,"coordinate_x",e.coordinateOrigin.x,0)||!num(1,"coordinate_y",e.coordinateOrigin.y,0)||
                         !num(1,"coordinate_z",e.coordinateOrigin.z,0)))error="invalid_environment";
            if(!error){lua_getfield(L,1,"replace_room");if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_environment";e.replaceRoom=lua_isnil(L,-1)||lua_toboolean(L,-1);lua_pop(L,1);}
            if(!error){lua_getfield(L,1,"sky");if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_environment";e.sky=lua_toboolean(L,-1);lua_pop(L,1);lua_getfield(L,1,"sun_preset");if(!lua_isnil(L,-1)){if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)<0||lua_tointeger(L,-1)>2)error="invalid_environment";else e.sunPreset=int(lua_tointeger(L,-1));}lua_pop(L,1);}
            if(!error){
                lua_getfield(L,1,"mesh_lod");
                if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_environment";
                e.meshLod=lua_toboolean(L,-1);
                lua_pop(L,1);
                lua_getfield(L,1,"sun_fill_falloff");
                if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_environment";
                e.sunFillFalloff=lua_isnil(L,-1)||lua_toboolean(L,-1);
                lua_pop(L,1);
                lua_getfield(L,1,"sun_fill_minimum");
                if(!lua_isnil(L,-1)){
                    if(lua_type(L,-1)!=LUA_TNUMBER)error="invalid_environment";
                    else e.sunFillMinimum=lua_tonumber(L,-1);
                }
                lua_pop(L,1);
                lua_getfield(L,1,"clouds");
                if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))error="invalid_environment";
                e.clouds=lua_toboolean(L,-1);
                lua_pop(L,1);
            }
            e.worldGI=false;
            if(!error){
                lua_getfield(L,1,"gi");
                if(!lua_isnil(L,-1)){
                    if(!lua_istable(L,-1))error="invalid_environment_gi";
                    else{
                        lua_getfield(L,-1,"experimental_version");
                        if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)!=0)error="unsupported_environment_gi_version";
                        lua_pop(L,1);
                        auto field=[&](const char*name,double&out){lua_getfield(L,-1,name);bool ok=readNumber(L,-1,out);lua_pop(L,1);return ok;};
                        if(!error&&(!field("min_x",e.giMin.x)||!field("min_y",e.giMin.y)||!field("min_z",e.giMin.z)||
                            !field("max_x",e.giMax.x)||!field("max_y",e.giMax.y)||!field("max_z",e.giMax.z)))error="invalid_environment_gi";
                        e.worldGI=!error;
                    }
                }
                lua_pop(L,1);
            }
            if(!error&&!validEnvironment(e))error="invalid_environment";
            if(!error&&!self->host_.environment)error="host_unavailable";
            if(!error){
                const auto begin=std::chrono::steady_clock::now();
                const bool initialMapSetup=e.replaceRoom&&rt->starting&&!rt->initialEnvironmentApplied&&
                    rt->task==Runtime::callback&&std::strcmp(rt->callbackName,"on_start")==0&&begin<rt->deadline;
                accepted=self->host_.environment(rt->id,&e);
                if(initialMapSetup&&accepted){
                    // The initial room replacement may wait for renderer resources.
                    // Exclude one successful native transition, keeping Lua and repeated calls metered.
                    rt->initialEnvironmentApplied=true;
                    rt->deadline+=std::chrono::steady_clock::now()-begin;
                }
            }
        }else if(op==environmentReset){if(argc)error="invalid_arguments";else if(!self->host_.environment)error="host_unavailable";else accepted=self->host_.environment(rt->id,nullptr);}
        else if(op==worldShiftOrigin){Position d;if(argc!=3||!readNumber(L,1,d.x)||!readNumber(L,2,d.y)||!readNumber(L,3,d.z)||!validPosition(d)||std::abs(d.x)>512||std::abs(d.y)>512||std::abs(d.z)>512)error="invalid_origin_shift";
            else if(!self->host_.shiftOrigin)error="host_unavailable";else if((accepted=self->host_.shiftOrigin(rt->id,d)))self->playerEvent("world:origin_shift",{{"dx",d.x},{"dy",d.y},{"dz",d.z}});}
        else if(op==playerTeleport){Position p;if(argc!=3||!readNumber(L,1,p.x)||!readNumber(L,2,p.y)||!readNumber(L,3,p.z)||!validPosition(p))error="invalid_position";else if(!self->host_.teleport)error="host_unavailable";else accepted=self->host_.teleport(rt->id,p);}
        else if(op==playerAnchor){
            if(!lua_isinteger(L,1)||lua_tointeger(L,1)<0)error="invalid_entity";
            else{
                const auto id=static_cast<EntityId>(lua_tointeger(L,1));
                Position offset;
                double eye=.95,yaw=0;
                if(!id&&argc!=1)error="invalid_arguments";
                else if(id&&((argc!=5&&argc!=6)||!readNumber(L,2,offset.x)||!readNumber(L,3,offset.y)||
                    !readNumber(L,4,offset.z)||!readNumber(L,5,eye)||!validPosition(offset)||
                    std::abs(offset.x)>2||std::abs(offset.y)>2||std::abs(offset.z)>2||
                    !std::isfinite(eye)||eye<.4||eye>1.8||
                    (argc==6&&(!readNumber(L,6,yaw)||!std::isfinite(yaw)||std::abs(yaw)>360))))error="invalid_anchor";
                else if(!self->host_.anchor)error="host_unavailable";
                else accepted=self->host_.anchor(rt->id,id,offset,eye,argc==6?std::optional<double>{yaw}:std::nullopt);
            }
        }
    }catch(...){self->engineFailure_=std::current_exception();error="internal_error";}
    if(error||!accepted){lua_pushnil(L);lua_pushstring(L,error?error:"world_extension_rejected");return 2;}lua_pushboolean(L,1);return 1;
}
int ClientBridge::gameplayApi(lua_State* L,int op) {
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));auto* self=rt->bridge;const int argc=lua_gettop(L);
    self->error_=nullptr;
    if(rt->unloading){lua_pushnil(L);lua_pushliteral(L,"mod_unloading");return 2;}
    try {
        const bool query=rt->capabilities.count("world_query")||rt->capabilities.count("world_physics");
        if(op==getSetting){
            if(argc!=1||lua_type(L,1)!=LUA_TSTRING)self->error_="invalid_arguments";
            else {size_t n=0;const char* key=lua_tolstring(L,1,&n);if(n>64||std::memchr(key,0,n))self->error_="invalid_setting";
                else{rt->pendingName.assign(key,n);auto it=rt->options.find(rt->pendingName);if(it==rt->options.end())self->error_="unknown_setting";else rt->optionResult=it->second;}}
        }else if(op==playerState){if(argc)self->error_="invalid_arguments";else if(!self->host_.player)self->error_="host_unavailable";else rt->playerResult=self->host_.player();}
        else if(op==raycastWorld){
            double distance=0;if(!query)self->error_="capability_required";
            else if(argc!=1||!readNumber(L,1,distance)||!std::isfinite(distance)||distance<.1||distance>16)self->error_="invalid_distance";
            else if(!self->host_.raycast)self->error_="host_unavailable";else rt->rayResult=self->host_.raycast(distance);
        }else if(op==directionalRay){
            Position p;double distance=0;
            if(!query)self->error_="capability_required";
            else if(argc!=4||!readNumber(L,1,p.x)||!readNumber(L,2,p.y)||!readNumber(L,3,p.z)||!readNumber(L,4,distance)||!validPosition(p)||!std::isfinite(distance)||distance<.1||distance>16||std::abs(p.x)>1||std::abs(p.y)>1||std::abs(p.z)>1||p.x*p.x+p.y*p.y+p.z*p.z<.01)self->error_="invalid_ray";
            else if(!self->host_.aimRay)self->error_="host_unavailable";else rt->rayResult=self->host_.aimRay(p,distance);
        }else if(op==worldRayFrom){
            Position o,d;double range=0;EntityId ignored=0;const bool ignoreValid=argc==7||(argc==8&&lua_isinteger(L,8)&&lua_tointeger(L,8)>=0);if(argc==8&&ignoreValid)ignored=static_cast<EntityId>(lua_tointeger(L,8));
            if(!query)self->error_="capability_required";
            else if(!ignoreValid||!readNumber(L,1,o.x)||!readNumber(L,2,o.y)||!readNumber(L,3,o.z)||!readNumber(L,4,d.x)||!readNumber(L,5,d.y)||!readNumber(L,6,d.z)||!readNumber(L,7,range)||!validPosition(o)||!validPosition(d)||!std::isfinite(range)||range<.001||range>256||d.x*d.x+d.y*d.y+d.z*d.z<.001||std::abs(d.x)>1||std::abs(d.y)>1||std::abs(d.z)>1)self->error_="invalid_ray";
            else if(!self->host_.rayFrom)self->error_="host_unavailable";else rt->rayResult=self->host_.rayFrom(o,d,range,ignored);
        }else if(op==worldSphereFrom){
            Position o,d;double range=0,radius=0;EntityId ignored=0;const bool ignoreValid=argc==8||(argc==9&&lua_isinteger(L,9)&&lua_tointeger(L,9)>=0);if(argc==9&&ignoreValid)ignored=static_cast<EntityId>(lua_tointeger(L,9));
            if(!query)self->error_="capability_required";
            else if(!ignoreValid||!readNumber(L,1,o.x)||!readNumber(L,2,o.y)||!readNumber(L,3,o.z)||!readNumber(L,4,d.x)||!readNumber(L,5,d.y)||!readNumber(L,6,d.z)||!readNumber(L,7,range)||!readNumber(L,8,radius)||!validPosition(o)||!validPosition(d)||!std::isfinite(range)||range<.001||range>256||!std::isfinite(radius)||radius<.005||radius>.5||d.x*d.x+d.y*d.y+d.z*d.z<.001||std::abs(d.x)>1||std::abs(d.y)>1||std::abs(d.z)>1)self->error_="invalid_spherecast";
            else if(!self->host_.sphereFrom)self->error_="host_unavailable";else rt->rayResult=self->host_.sphereFrom(o,d,range,radius,ignored);
        }else if(op==modelSmoke){
            std::string slot,node,texture;Position c;bool valid=argc==6;
            if(valid){std::string* strings[]={&slot,&node,&texture};for(int i=0;i<3;++i){if(lua_type(L,i+1)!=LUA_TSTRING){valid=false;break;}size_t n=0;const auto* text=lua_tolstring(L,i+1,&n);if(n>200){valid=false;break;}strings[i]->assign(text,n);}}
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(!valid||(slot!="left"&&slot!="right")||node.empty()||node.size()>64||node.find('\0')!=std::string::npos||!validSmokeTexture(texture)||!readNumber(L,4,c.x)||!readNumber(L,5,c.y)||!readNumber(L,6,c.z)||!validPosition(c)||c.x<0||c.x>1||c.y<0||c.y>1||c.z<0||c.z>1)self->error_="invalid_model_smoke";
            else if(!self->host_.smoke)self->error_="host_unavailable";else if(!self->host_.smoke(rt->id,slot,node,texture,c))self->error_="model_smoke_unavailable";
        }else if(op==worldProjectile){
            Position p,d;std::string id,prefab;bool valid=argc==8&&lua_type(L,1)==LUA_TSTRING&&lua_type(L,2)==LUA_TSTRING;
            if(valid){size_t n=0;const char* t=lua_tolstring(L,1,&n);if(n<=32)id.assign(t,n);t=lua_tolstring(L,2,&n);if(n<=128)prefab.assign(t,n);valid=n<=128&&validId(id)&&(prefab.empty()||validId(prefab,true));}
            double* numbers[]={&p.x,&p.y,&p.z,&d.x,&d.y,&d.z};if(valid)for(int i=0;i<6;++i)if(!readNumber(L,i+3,*numbers[i])||!std::isfinite(*numbers[i]))valid=false;
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(!valid||!validPosition(p)||!validPosition(d)||(!prefab.empty()&&(d.x*d.x+d.y*d.y+d.z*d.z<.001||std::abs(d.x)>1||std::abs(d.y)>1||std::abs(d.z)>1)))self->error_="invalid_projectile";
            else if(!self->host_.projectile)self->error_="host_unavailable";else if(!self->host_.projectile(rt->id,id,prefab,p,d))self->error_="projectile_limit";
        }else if(op==visualBeam){
            BeamEffect b;double* numbers[]={&b.from.x,&b.from.y,&b.from.z,&b.to.x,&b.to.y,&b.to.z,&b.color.x,&b.color.y,&b.color.z,&b.width,&b.life};bool valid=argc==11;
            if(valid)for(int i=0;i<11;++i)if(!readNumber(L,i+1,*numbers[i])||!std::isfinite(*numbers[i]))valid=false;
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(!valid||!validPosition(b.from)||!validPosition(b.to)||b.color.x<0||b.color.x>1||b.color.y<0||b.color.y>1||b.color.z<0||b.color.z>1||b.width<.002||b.width>.3||b.life<.01||b.life>1)self->error_="invalid_beam";
            else if(!self->host_.beam)self->error_="host_unavailable";else if(!self->host_.beam(rt->id,b))self->error_="effect_limit";
        }else if(op==queryRadius){
            Position p;double radius=0;
            if(!query)self->error_="capability_required";
            else if(argc!=4||!readNumber(L,1,p.x)||!readNumber(L,2,p.y)||!readNumber(L,3,p.z)||!readNumber(L,4,radius)||!validPosition(p)||!std::isfinite(radius)||radius<.1||radius>16)self->error_="invalid_radius";
            else{rt->queryResult.clear();for(const auto& e:self->world_.entities()){const auto a=e.second.position;const double dx=a.x-p.x,dy=a.y-p.y,dz=a.z-p.z;if(dx*dx+dy*dy+dz*dz<=radius*radius){rt->queryResult.push_back(e.first);if(rt->queryResult.size()==32)break;}}}
        }else if(op==impulsePlayer){
            Position p;if(!rt->capabilities.count("player_impulse"))self->error_="capability_required";
            else if(argc!=3||!readNumber(L,1,p.x)||!readNumber(L,2,p.y)||!readNumber(L,3,p.z)||!validPosition(p)||std::abs(p.y)>1000)self->error_="invalid_impulse";
            else if(!self->host_.playerImpulse)self->error_="host_unavailable";else self->host_.playerImpulse(p);
        }else if(op==configureMotion||op==playerVelocity||op==resetMotion){
            if(!rt->capabilities.count("player_movement"))self->error_="capability_required";
            else if(op==resetMotion){if(argc)self->error_="invalid_arguments";else if(!self->host_.motion)self->error_="host_unavailable";else self->host_.motion(rt->id,0,0,0);}
            else{Position p;if(argc!=3||!readNumber(L,1,p.x)||!readNumber(L,2,p.y)||!readNumber(L,3,p.z)||!validPosition(p))self->error_="invalid_motion";
                else if(op==configureMotion){if(p.x<1||p.x>15||p.y<0||p.y>30||p.z<0||p.z>15)self->error_="invalid_motion";else if(!self->host_.motion)self->error_="host_unavailable";else if(!self->host_.motion(rt->id,p.x,p.y,p.z))self->error_="player_control_busy";}
                else{if(std::abs(p.x)>40||std::abs(p.z)>40||std::abs(p.y)>80)self->error_="invalid_velocity";else if(!self->host_.velocity)self->error_="host_unavailable";else if(!self->host_.velocity(rt->id,p))self->error_="player_control_busy";}}
        }else if(op==playerZoom){
            double factor=0;if(!rt->capabilities.count("player_movement"))self->error_="capability_required";
            else if(argc!=1||!readNumber(L,1,factor)||!std::isfinite(factor)||factor<.4||factor>1)self->error_="invalid_zoom";
            else if(!self->host_.zoom)self->error_="host_unavailable";else if(!self->host_.zoom(rt->id,factor))self->error_="player_control_busy";
        }else if(op==playerHealth){
            double amount=0;if(!rt->capabilities.count("player_movement"))self->error_="capability_required";
            else if(argc!=1||!readNumber(L,1,amount)||!std::isfinite(amount)||std::abs(amount)>100)self->error_="invalid_health";
            else if(!self->host_.health)self->error_="host_unavailable";else if(!self->host_.health(rt->id,amount))self->error_="player_control_busy";
        }else if(op==playSound){
            double volume=0;size_t n=0;const char* path=lua_type(L,1)==LUA_TSTRING?lua_tolstring(L,1,&n):nullptr;
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(argc!=2||!path||n>200||std::memchr(path,0,n)||!readNumber(L,2,volume)||!std::isfinite(volume)||volume<0||volume>1)self->error_="invalid_sound";
            else if(!self->host_.sound)self->error_="host_unavailable";else if(!self->host_.sound(rt->id,std::string(path,n),volume))self->error_="sound_unavailable";
        }else if(op==playerController){
            double gravity=0;if(!rt->capabilities.count("player_movement"))self->error_="capability_required";
            else if(argc!=1||!readNumber(L,1,gravity)||!std::isfinite(gravity)||gravity<0||gravity>80)self->error_="invalid_gravity";
            else if(!self->host_.controller)self->error_="host_unavailable";else if(!self->host_.controller(rt->id,gravity))self->error_="player_control_busy";
        }else if(op==equipSlot||op==playAnimation||op==hudLayout||op==hudWidget){
            auto stringArg=[&](int index,std::string& out,std::size_t limit){if(lua_type(L,index)!=LUA_TSTRING)return false;size_t n=0;const char* p=lua_tolstring(L,index,&n);if(n>limit||std::memchr(p,0,n))return false;out.assign(p,n);return true;};
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(op==hudWidget){HudUpdate u;
                if(argc!=7||!stringArg(1,u.id,32)||!validId(u.id)||!stringArg(2,u.text,240)||!validUiText(u.text.data(),u.text.size())||!readNumber(L,3,u.value)||!readNumber(L,4,u.color.x)||!readNumber(L,5,u.color.y)||!readNumber(L,6,u.color.z)||!readNumber(L,7,u.alpha)||!std::isfinite(u.value)||u.value<0||u.value>1||!validPosition(u.color)||u.color.x<0||u.color.x>1||u.color.y<0||u.color.y>1||u.color.z<0||u.color.z>1||!std::isfinite(u.alpha)||u.alpha<0||u.alpha>1)self->error_="invalid_widget";
                else if(!self->host_.widget)self->error_="host_unavailable";else if(!self->host_.widget(rt->id,u))self->error_="unknown_widget";
            }else{std::string first,second;
                if(argc!=(op==hudLayout?1:2)||!stringArg(1,first,200)||(op!=hudLayout&&!stringArg(2,second,100)))self->error_="invalid_arguments";
                else if(op==hudLayout){if(!self->host_.hud)self->error_="host_unavailable";else if(!self->host_.hud(rt->id,first))self->error_="hud_unavailable";}
                else if(first!="left"&&first!="right")self->error_="invalid_slot";
                else if(op==equipSlot){if(!second.empty()&&(!validId(second,true)||second.rfind(rt->id+".",0)!=0))self->error_="forbidden";else if(!self->host_.slot)self->error_="host_unavailable";else if(!self->host_.slot(rt->id,first,second))self->error_="model_unavailable";}
                else if(!validId(second))self->error_="invalid_animation";else if(!self->host_.animation)self->error_="host_unavailable";else if(!self->host_.animation(rt->id,first,second))self->error_="animation_unavailable";
            }
        }else if(op==worldLight||op==worldRemoveLight){
            std::string id;Position p,c;double intensity=0,range=0;
            if(lua_type(L,1)==LUA_TSTRING){size_t length=0;const char* text=lua_tolstring(L,1,&length);if(length<=32)id.assign(text,length);}
            if(!rt->capabilities.count("world_lighting"))self->error_="capability_required";
            else if(!validId(id))self->error_="invalid_light_id";
            else if(op==worldRemoveLight){if(argc!=1)self->error_="invalid_arguments";else if(!self->host_.removeLight)self->error_="host_unavailable";else if(!self->host_.removeLight(rt->id,id))self->error_="light_unavailable";}
            else if(argc!=9||!readNumber(L,2,p.x)||!readNumber(L,3,p.y)||!readNumber(L,4,p.z)||!readNumber(L,5,c.x)||!readNumber(L,6,c.y)||!readNumber(L,7,c.z)||!readNumber(L,8,intensity)||!readNumber(L,9,range)||!validPosition(p)||!validPosition(c)||c.x<0||c.x>1||c.y<0||c.y>1||c.z<0||c.z>1||!std::isfinite(intensity)||intensity<0||intensity>20000||!std::isfinite(range)||range<.25||range>128)self->error_="invalid_light";
            else if(!self->host_.light)self->error_="host_unavailable";else if(!self->host_.light(rt->id,id,p,c,intensity,range))self->error_="light_limit";
        }else if(op==emitParticles){
            ParticleEmission e;bool valid=argc==1&&lua_istable(L,1);std::set<std::string> allowed={"kind","position","velocity","spread","color","count","seed","size","lifetime","opacity","drag","gravity","expansion"};
            if(valid){lua_pushnil(L);while(lua_next(L,1)){if(lua_type(L,-2)!=LUA_TSTRING||!allowed.count(lua_tostring(L,-2)))valid=false;lua_pop(L,1);}}
            auto vector=[&](const char*key,Position& p){lua_getfield(L,1,key);
                if(std::strcmp(key,"color")==0&&color::tagged(L,lua_absindex(L,-1))){
                    color::Color c;if(!color::read(L,lua_absindex(L,-1),c))valid=false;
                    else try{c=color::convert(c,color::Space::srgb);p={c.x,c.y,c.z};e.opacity=c.alpha;}catch(...){valid=false;}
                }else if(!lua_isnil(L,-1))valid=physics::readVector(L,lua_absindex(L,-1),p)&&valid;lua_pop(L,1);};
            auto scalar=[&](const char*key,double& v,double lo,double hi){lua_getfield(L,1,key);if(!lua_isnil(L,-1)){double n=0;if(!readNumber(L,-1,n)||!std::isfinite(n)||n<lo||n>hi)valid=false;else v=n;}lua_pop(L,1);};
            if(valid){lua_getfield(L,1,"kind");if(lua_type(L,-1)==LUA_TSTRING)e.kind=lua_tostring(L,-1);else if(!lua_isnil(L,-1))valid=false;lua_pop(L,1);
                vector("position",e.position);vector("velocity",e.velocity);vector("spread",e.spread);vector("color",e.color);
                double count=e.count,seed=e.seed;scalar("count",count,1,96);scalar("seed",seed,0,4294967295.);if(count!=std::floor(count)||seed!=std::floor(seed))valid=false;e.count=unsigned(count);e.seed=unsigned(seed);
                scalar("size",e.size,.005,3);scalar("lifetime",e.life,.05,4);scalar("opacity",e.opacity,0,1);scalar("drag",e.drag,0,20);scalar("gravity",e.gravity,-20,40);scalar("expansion",e.expansion,0,8);
                valid=valid&&(e.kind=="dust"||e.kind=="grit"||e.kind=="spark"||e.kind=="ripple"||e.kind=="bubble")&&validPosition(e.position);
                for(auto v:{e.color.x,e.color.y,e.color.z})valid=valid&&v>=0&&v<=1;
                for(auto v:{e.spread.x,e.spread.y,e.spread.z})valid=valid&&v>=0&&v<=20;
                for(auto v:{e.velocity.x,e.velocity.y,e.velocity.z})valid=valid&&std::abs(v)<=100;
            }
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(!valid)self->error_="invalid_particle_emission";
            else if(!self->host_.particles)self->error_="host_unavailable";else if(!self->host_.particles(rt->id,e))self->error_="particle_budget";
        }else if(op==visualEffect){
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(argc!=7||lua_type(L,1)!=LUA_TSTRING)self->error_="invalid_arguments";
            else{size_t n=0;const char* name=lua_tolstring(L,1,&n);Position p,c;std::string kind(name,std::min(n,std::size_t(16)));
                if(n>16||(kind!="flash"&&kind!="sparks"&&kind!="revolver_hit"&&kind!="revolver_muzzle"&&kind!="shotgun_hit"&&kind!="shotgun_muzzle"&&kind!="shotgun_sparks"&&kind!="shotgun_smoke"&&kind!="debris_dust"&&kind!="slide_sparks"&&kind!="slide_dust"&&kind!="slide_haze"&&kind!="clear")||!readNumber(L,2,p.x)||!readNumber(L,3,p.y)||!readNumber(L,4,p.z)||!validPosition(p)||!readNumber(L,5,c.x)||!readNumber(L,6,c.y)||!readNumber(L,7,c.z)||!validPosition(c)||c.x<0||c.x>1||c.y<0||c.y>1||c.z<0||c.z>1)self->error_="invalid_effect";
                else if(!self->host_.effect)self->error_="host_unavailable";else if(!self->host_.effect(rt->id,kind,p,c))self->error_="effect_limit";}
        }else if(op==overlayMeter){
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if((argc!=7&&argc!=8)||lua_type(L,1)!=LUA_TSTRING||lua_type(L,2)!=LUA_TSTRING||lua_type(L,3)!=LUA_TSTRING)self->error_="invalid_arguments";
            else{OverlayLabel l;size_t n=0;const auto* id=lua_tolstring(L,1,&n);if(n<=32)l.id.assign(id,n);const auto* text=lua_tolstring(L,2,&n);if(n<=180)l.text.assign(text,n);const auto* anchor=lua_tolstring(L,3,&n);if(n<=16)l.anchor.assign(anchor,n);
                if(argc==8){if(lua_type(L,8)==LUA_TSTRING){const auto* style=lua_tolstring(L,8,&n);if(n<=16)l.style.assign(style,n);}if(l.style!="sidearm"&&l.style!="scatter"&&l.style!="coil"&&l.style!="segments"&&l.style!="rank")self->error_="invalid_meter_style";}
                if(self->error_){}else if(!validId(l.id)||l.text.empty()||!validUiText(l.text.data(),l.text.size())||(l.anchor!="bottom_left"&&l.anchor!="bottom_right"&&l.anchor!="top_right")||!readNumber(L,4,l.value)||!std::isfinite(l.value)||l.value<0||l.value>1||!readNumber(L,5,l.color.x)||!readNumber(L,6,l.color.y)||!readNumber(L,7,l.color.z)||!validPosition(l.color)||l.color.x<0||l.color.x>1||l.color.y<0||l.color.y>1||l.color.z<0||l.color.z>1)self->error_="invalid_meter";
                else if(!self->host_.label)self->error_="host_unavailable";else{l.panel=true;if(!self->host_.label(rt->id,l))self->error_="overlay_limit";}}
        }else if(op==equipModel){
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(argc!=1||lua_type(L,1)!=LUA_TSTRING)self->error_="invalid_arguments";
            else{size_t n=0;const char* model=lua_tolstring(L,1,&n);if(n>100)self->error_="invalid_prefab";else{const std::string prefab(model,n);
                if(!prefab.empty()&&(!validId(prefab,true)||prefab.rfind(rt->id+".",0)!=0))self->error_="forbidden";
                else if(!self->host_.equip)self->error_="host_unavailable";else if(!self->host_.equip(rt->id,prefab))self->error_="model_unavailable";}}
        }else if(op==overlayLabel){
            if(!rt->capabilities.count("ui_overlay"))self->error_="capability_required";
            else if(argc!=5||lua_type(L,1)!=LUA_TSTRING||lua_type(L,2)!=LUA_TSTRING||lua_type(L,3)!=LUA_TSTRING)self->error_="invalid_arguments";
            else{OverlayLabel label;size_t idLen=0,n=0,anchorLen=0;const char* id=lua_tolstring(L,1,&idLen);const char* text=lua_tolstring(L,2,&n);const char* anchor=lua_tolstring(L,3,&anchorLen);
                if(idLen>32||!validId(std::string(id,idLen))||n>240||!validUiText(text,n)||anchorLen>16||!readNumber(L,4,label.hold)||!readNumber(L,5,label.fade)||!std::isfinite(label.hold)||!std::isfinite(label.fade)||label.hold<0||label.hold>30||label.fade<0||label.fade>5)self->error_="invalid_label";
                else{label.id.assign(id,idLen);label.text.assign(text,n);label.anchor.assign(anchor,anchorLen);
                    if(label.anchor!="bottom_left"&&label.anchor!="bottom_right"&&label.anchor!="top_right"&&label.anchor!="center")self->error_="invalid_anchor";
                    else if(!self->host_.label)self->error_="host_unavailable";
                    else if(rt->stagingReload){
                        if(rt->reloadLabels.size()>=8&&!rt->reloadLabels.count(label.id))self->error_="overlay_limit";
                        else rt->reloadLabels.insert_or_assign(label.id,label);
                    }else if(!self->host_.label(rt->id,label))self->error_="overlay_limit";}}
        }else if(op==notifyPlayer){
            if(argc!=1||lua_type(L,1)!=LUA_TSTRING)self->error_="invalid_arguments";
            else{size_t n=0;const char* message=lua_tolstring(L,1,&n);if(n>180||!validUiText(message,n))self->error_="invalid_message";
                else if(!self->host_.notify)self->error_="host_unavailable";
                else if(std::chrono::steady_clock::now()-rt->lastNotice<std::chrono::milliseconds(400))self->error_="notification_rate_limit";
                else{self->host_.notify(rt->id+": "+std::string(message,n));rt->lastNotice=std::chrono::steady_clock::now();}}
        }else self->error_="unsupported_operation";
    }catch(...){self->engineFailure_=std::current_exception();self->error_="internal_error";}
    // All C++ temporaries have been destroyed before any Lua allocation can longjmp.
    if(self->error_){lua_pushnil(L);lua_pushstring(L,self->error_);return 2;}
    if(op==playerState){lua_createtable(L,0,15);positionField(L,"eye",rt->playerResult.eye);positionField(L,"direction",rt->playerResult.direction);positionField(L,"position",rt->playerResult.position);positionField(L,"velocity",rt->playerResult.velocity);positionField(L,"wish",rt->playerResult.wish);positionField(L,"bounds",rt->playerResult.bounds);positionField(L,"wall_normal",rt->playerResult.wallNormal);positionField(L,"feet",rt->playerResult.feet);positionField(L,"world_feet",rt->playerResult.worldFeet);lua_pushnumber(L,rt->playerResult.mass);lua_setfield(L,-2,"mass");auto flag=[&](const char* key,bool value){lua_pushboolean(L,value);lua_setfield(L,-2,key);};flag("crouched",rt->playerResult.crouched);flag("grounded",rt->playerResult.grounded);flag("jump",rt->playerResult.jump);flag("sprint",rt->playerResult.sprint);flag("primary",rt->playerResult.primary);flag("secondary",rt->playerResult.secondary);flag("cursor",rt->playerResult.cursor);lua_pushnumber(L,rt->playerResult.health);lua_setfield(L,-2,"health");lua_pushnumber(L,rt->playerResult.hardDamage);lua_setfield(L,-2,"hard_damage");}
    else if(op==raycastWorld||op==directionalRay||op==worldRayFrom||op==worldSphereFrom){lua_createtable(L,0,4);lua_pushboolean(L,rt->rayResult.hit);lua_setfield(L,-2,"hit");if(rt->rayResult.entity&&self->world_.get(rt->rayResult.entity)){lua_pushinteger(L,rt->rayResult.entity);lua_setfield(L,-2,"entity");}positionField(L,"position",rt->rayResult.position);positionField(L,"normal",rt->rayResult.normal);lua_pushnumber(L,rt->rayResult.distance);lua_setfield(L,-2,"distance");}
    else if(op==queryRadius){lua_createtable(L,static_cast<int>(rt->queryResult.size()),0);lua_Integer index=0;for(auto id:rt->queryResult)if(self->world_.get(id)){lua_pushinteger(L,id);lua_rawseti(L,-2,++index);}}
    else if(op==getSetting){if(std::holds_alternative<bool>(rt->optionResult))lua_pushboolean(L,std::get<bool>(rt->optionResult));else if(std::holds_alternative<double>(rt->optionResult))lua_pushnumber(L,std::get<double>(rt->optionResult));else{const auto& s=std::get<std::string>(rt->optionResult);lua_pushlstring(L,s.data(),s.size());}}
    else lua_pushboolean(L,1);
    lua_pushnil(L);return 2;
}
void ClientBridge::restoredEntities() {
    for(const auto& pair:world_.entities()) {
        const auto& e=pair.second;
        if(events_.enqueue({"entity:spawn",e.owner,{},{{"prefab_id",e.prefabId},{"x",e.position.x},{"y",e.position.y},{"z",e.position.z},{"restored",true}},e.id}))eventOverflow_.insert(e.owner);
    }
    pumpEvents();
}
void ClientBridge::playerEvent(const std::string& name,EventData data) {
    events_.enqueue({name,{},{},std::move(data)});
}
void ClientBridge::interact(EntityId id) {
    const auto entity=world_.get(id);
    playerEvent("player:interact",{{"target_available",entity.has_value()}});
    if(entity) events_.enqueue({"entity:interact",entity->owner,{}, {},id});
    pumpEvents();
}
void ClientBridge::save(){
    if(shuttingDown_)return;resetFrameBudgets();
    for(const auto& mod:mods_)if(mod->enabled)lifecycle(*mod,"save");pumpEvents();
}
void ClientBridge::shutdown() {
    if(shuttingDown_) return;
    save();
    shuttingDown_=true;
    for(auto it=mods_.rbegin();it!=mods_.rend();++it) {
        auto& rt=**it;
        if(rt.enabled) {rt.unloading=true;lifecycle(rt,"unload");diagnostics::log(diagnostics::Level::info,"MOD","mod_unloaded",{},rt.id);}
        rt.enabled=false;events_.removeOwner(rt.id);scenarios_.eraseOwner(rt.id);world_.disableMod(rt.id);close(rt);
    }
}

}


namespace nc {
int ClientBridge::minecraftApi(lua_State* L,int op){
    auto* rt=*static_cast<Runtime**>(lua_getextraspace(L));auto* self=rt->bridge;
    const char* error=nullptr;bool ok=false;
    try{
        if(!rt->capabilities.count("minecraft_runtime"))error="capability_required";
        else if(op==minecraftState){rt->minecraftResult=self->minecraft_.snapshot();ok=true;}
        else if(op==minecraftClose){
            if(rt->id!=self->minecraftOwner_)error="session_not_owned";
            else{self->minecraft_.close();self->minecraftOwner_.clear();ok=true;}
        }else if(rt->unloading)error="mod_unloading";
        else if(op==minecraftOpen){
            if(rt->id!="minecraft_bridge")error="bridge_owner_required";
            else if(self->minecraftEndpoint_.empty())error="host_unavailable";
            else if(!self->minecraftOwner_.empty())error="session_already_open";
            else{ok=self->minecraft_.open(self->minecraftEndpoint_);if(ok)self->minecraftOwner_=rt->id;else error="runtime_listener_failed";}
        }else if(op==minecraftCommand){
            if(lua_gettop(L)<1||lua_type(L,1)!=LUA_TSTRING)error="invalid_arguments";
            else{
                size_t n=0;const char* k=lua_tolstring(L,1,&n);
                if(n>24||std::memchr(k,0,n))error="invalid_command";
                else{rt->pendingName.assign(k,n);rt->pendingKey.clear();
                    if(!lua_isnoneornil(L,2)){if(lua_type(L,2)!=LUA_TSTRING)error="invalid_value";else{const char* v=lua_tolstring(L,2,&n);if(n>512||std::memchr(v,0,n))error="invalid_value";else rt->pendingKey.assign(v,n);}}
                    if(!error){const double a=luaL_optnumber(L,3,0),b=luaL_optnumber(L,4,0);ok=self->minecraft_.command(rt->pendingName,rt->pendingKey,a,b);if(!ok)error="runtime_unavailable_or_queue_full";}
                }
            }
        }
    }catch(...){error="bridge_error";}
    if(error){lua_pushnil(L);lua_pushstring(L,error);return 2;}
    if(op!=minecraftState){lua_pushboolean(L,ok);return 1;}
    const auto& s=rt->minecraftResult;lua_createtable(L,0,24);
    auto number=[&](const char* name,double v){lua_pushnumber(L,v);lua_setfield(L,-2,name);};
    auto boolean=[&](const char* name,bool v){lua_pushboolean(L,v);lua_setfield(L,-2,name);};
    boolean("listening",s.listening);boolean("attached",s.attached);boolean("playing",s.playing);boolean("screen",s.screen);boolean("companion",s.companion);boolean("ultrakill",s.ultrakill);
    stringField(L,"runtime_minecraft",s.minecraftVersion);stringField(L,"runtime_loader",s.loaderId);stringField(L,"runtime_version",s.loaderVersion);
    number("generation",double(s.generation));number("sequence",double(s.sequence));number("capabilities",s.capabilities);number("action_sequence",double(s.actionSequence));number("action_weapon",s.actionWeapon);stringField(L,"action",s.action);boolean("ground",s.ground);boolean("offhand",s.offhand);number("frames",double(s.frames));number("bytes",double(s.bytes));
    number("x",s.x);number("y",s.y);number("z",s.z);number("vx",s.vx);number("vy",s.vy);number("vz",s.vz);number("health",s.health);number("stamina",s.stamina);
    stringField(L,"phase",s.phase);stringField(L,"reason",s.reason);stringField(L,"dimension",s.dimension);stringField(L,"screen_id",s.screenId);stringField(L,"ability_reason",s.abilityReason);return 1;
}
}
