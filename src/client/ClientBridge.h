#pragma once
#include "server/World.h"
#include "server/ReplicationHost.h"
#include "mods/ModFileSystem.h"
#include "mods/ModDiagnostic.h"
#include <memory>
#include <exception>
#include "EventHub.h"
#include "GameplayHost.h"
#include "Workspace.h"
#include "session/SessionFiles.h"
#include "ScenarioHost.h"
#include "mods/ModOptions.h"
#include "minecraft/BridgeSession.h"

struct lua_State;
struct lua_Debug;
namespace nc {
struct LuaLimits {
    std::size_t memoryBytes = 8 * 1024 * 1024;
    std::size_t totalMemoryBytes = 128 * 1024 * 1024;
    int instructions = 100000, commands = 128;
    std::size_t logBytes = 4096;
};
struct LuaReloadResult { unsigned updated=0,rejected=0; };
class ClientBridge {
public:
    explicit ClientBridge(World& world, LuaLimits limits = {}, DiagnosticSink sink = {});
    ~ClientBridge();
    ClientBridge(const ClientBridge&) = delete;
    ClientBridge& operator=(const ClientBridge&) = delete;
    std::string loadMod(const std::string& id, const ModFileSystem& files, const std::string& entry,
                        const std::vector<std::string>& dependencies = {},const std::vector<std::string>& capabilities = {},
                        const ModOptions& options = {},bool hotReload = false);
    LuaReloadResult reloadChangedScripts();
    void setGameplayHost(GameplayHost host){
        host_=std::move(host);
        scenarios_.setMediaHost(&host_.scenarioMedia);
    }
    Workspace& workspace(){return workspace_;}
    void setSessionDirectory(std::filesystem::path path){sessionFiles_.setSession(std::move(path));}
    void setScenarioTools(std::filesystem::path path){scenarios_.setTools(std::move(path));}
    bool isScenarioEntity(EntityId id) const { return scenarios_.transient(id); }
    void setSessionContext(SessionContext context){sessionContext_=std::move(context);}
    minecraft::BridgeSession& minecraftBridge(){return minecraft_;}
    void setMinecraftEndpoint(std::filesystem::path path){minecraftEndpoint_=std::move(path);}
    // Trusted contract-test facility; its VM is separate from actual mods.
    std::string runText(const std::string& text, const char* name = "test");
    std::string callAction(const char* action);
    std::string update(double deltaSeconds);
    std::string fixedUpdate(double deltaSeconds);
    bool keyEvent(const std::string& key, bool down);
    void releaseGameplayKeys(){events_.releaseKeys();pumpEvents();}
    void playerEvent(const std::string& name, EventData data = {});
    void interact(EntityId entity);
    void pumpEvents();
    void shutdown();
    void save(); // Mod-owned persistent state, before the session snapshot/unload.
    const EventHub& events() const { return events_; }
    // Native host API. Call on the game thread after updating the local player.
    replication::Snapshot captureReplication();
    std::vector<replication::DataValue> capturePublicData() const { return publicData_.values(); }
    void restoredEntities();
    void disableMod(const std::string& id, const std::string& stage, const std::string& type,
                    const std::string& reason, const std::string& file = {});
    bool isEnabled(const std::string& id) const;
    std::size_t memoryUsed() const { return totalMemoryUsed_; }
    const std::vector<ModDiagnostic>& diagnostics() const { return diagnostics_; }
private:
    struct Runtime;
    static void* allocate(void* userdata, void* pointer, std::size_t oldSize, std::size_t newSize) noexcept;
    static int protectedCall(lua_State* state);
    static int dispatch(lua_State* state) noexcept;
    static int dispatchOperation(lua_State* state,int operation) noexcept;
    template<int Operation> static int directDispatch(lua_State* state) noexcept { return dispatchOperation(state,Operation); }
    static void instructionHook(lua_State* state, lua_Debug* debug);
    static int boundedPrint(lua_State* state);
    static int safeSetMetatable(lua_State* state);
    static int eventApi(lua_State* state, int operation);
    static int gameplayApi(lua_State* state,int operation);
    static int minecraftApi(lua_State* state,int operation);
    static int workspaceApi(lua_State* state,int operation);
    static int scenarioApi(lua_State* state,int operation);
    static int filesApi(lua_State* state,int operation);
    static int regionApi(lua_State* state,int operation);
    static int lightingApi(lua_State* state,int operation);
    static int presentationApi(lua_State* state,int operation);
    static int materialsApi(lua_State* state,int operation);
    static int replicationApi(lua_State* state);
    static int physicsApi(lua_State* state,int operation);
    void physicsEvents();
    static void pushEvent(lua_State* state, const LuaEvent& event);
    Runtime* findRuntime(const std::string& id);
    void deliver(Runtime& runtime, const LuaEvent& event, int reference);
    void lifecycle(Runtime& runtime, const char* name, double dt = 0);
    void collectContacts();
    void resetFrameBudgets();
    void execute(lua_State* state, int operation, const std::string& owner);
    void pushApi();
    int pushResult(lua_State* state, int operation);
    std::string invoke(Runtime& runtime);
    std::string initialize(Runtime& runtime);
    void close(Runtime& runtime);
    void closeVm(Runtime& runtime);
    std::string callMod(Runtime& runtime, const char* callback, const char* argument, double number);
    void record(ModDiagnostic diagnostic);
    World& world_;
    replication::PublicData publicData_;
    LuaLimits limits_;
    DiagnosticSink sink_;
    lua_State* state_ = nullptr; // Current protected call; never Doriax's VM.
    std::vector<Prefab> spawnables_;
    std::vector<std::unique_ptr<Runtime>> mods_;
    std::unique_ptr<Runtime> test_;
    std::vector<ModDiagnostic> diagnostics_;
    std::set<std::string> disabledIds_;
    std::optional<EntityMetadata> replyEntity_;
    EntityId replyId_ = 0;
    const char* error_ = nullptr;
    int instructions_ = 0, commands_ = 0;
    std::size_t totalMemoryUsed_ = 0;
    std::exception_ptr engineFailure_;
    EventHub events_;
    Workspace workspace_;
    SessionFiles sessionFiles_;
    ScenarioHost scenarios_;
    SessionContext sessionContext_;
    std::uint64_t worldObserver_ = 0;
    unsigned eventDepth_ = 0;
    bool pumping_ = false, shuttingDown_ = false;
    std::set<std::string> eventOverflow_;
    GameplayHost host_;
    minecraft::BridgeSession minecraft_;
    std::filesystem::path minecraftEndpoint_;
    std::string minecraftOwner_;
};
}
