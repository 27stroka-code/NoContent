#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <string_view>

#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <cpuid.h>
#endif
#include "platform/GraphicsCapabilities.h"
#include "platform/ModLocalization.h"
#include "diagnostics/Diagnostics.h"
#include "diagnostics/Platform.h"
#include "Jolt/Jolt.h"
#include "lua.h"
#include "Doriax.h"
#include "client/ClientBridge.h"
#include "doriax/WorldView.h"
#include "tests/PhysicsChecks.h"
#include "tests/WorkspaceChecks.h"
#include "doriax/BrowserWorkspace.h"
#include "tests/TerminalScenario.h"
#include "tests/MusicScenario.h"
#include "tests/GIChecks.h"
#include "tests/GraphicsCapture.h"
#include "tests/NativeSessionMetrics.h"
#include "tests/VisualChecks.h"
#include "tests/LightingSceneChecks.h"
#include "tests/LightingToolsScenario.h"
#include "tests/PlayerAvatarChecks.h"
#include "tests/CameraAnimationChecks.h"
#include "tests/MaterialsChecks.h"
#include "pool/ShaderPool.h"
#include "platform/Launcher.h"
#include "subsystem/AudioSystem.h"
#include "sokol_gfx.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <chrono>
#include <thread>

#ifndef NC_PROJECT_ROOT
#define NC_PROJECT_ROOT "."
#endif

namespace {
namespace diag=nc::diagnostics;
using Level=diag::Level;
nc::GameSettings gameSettings;
std::optional<nc::gi::Config> giOverride;
bool giTest=false,giDynamic=false,giTurn=false,giCaptureQueued=false;
double giElapsed=0;
bool lightingPreview=false,lightingNoShadows=false;
double previewRoomSize=0;
double previewShadowBias=-1;
std::optional<nc::Session> activeSession;
std::unique_ptr<nc::SessionStore> sessionStore;
bool sessionTest=false,pauseRequested=false,restartMenu=false,sessionSavedOnExit=false;
int sessionTestFrames=100;
bool handoffTest=false;
std::uint32_t launcherProcessId=0;
bool displayModeChanged=false;
#ifdef _WIN32
HANDLE sessionLock=INVALID_HANDLE_VALUE;
#else
int sessionLock=-1;
#endif
bool forceLegacy=false,workspaceSmoke=false,terminalSmoke=false;
nc::TerminalRuntimeCheck terminalRuntimeCheck;
nc::MusicScenarioCheck musicScenarioCheck;
std::filesystem::path executablePath;
std::filesystem::path packagedRoot;
std::filesystem::path sessionModsRoot(){return (packagedRoot.empty()?std::filesystem::path(NC_PROJECT_ROOT):packagedRoot)/"mods";}
auto lastSave=std::chrono::steady_clock::now();
struct App {
    nc::ModRegistry mods;
    nc::World world;
    nc::ClientBridge client;
    std::unique_ptr<nc::WorldView> view;
    std::string networkPhase;
    std::set<nc::EntityId> parkedEntities;
    ~App(){client.shutdown();} // Host callbacks must finish while the view is still alive, including startup failures.
    static nc::ModRegistry loadMods(const std::filesystem::path& root, bool physicsTest) {
        std::set<std::string> enabled;
        if(activeSession)enabled.insert(activeSession->mods.begin(),activeSession->mods.end());
        if(terminalSmoke)enabled={"terminal"};
        auto result = nc::ModRegistry::load(giTest?root/"gi-fixtures":!packagedRoot.empty()?packagedRoot/"mods":activeSession?sessionModsRoot():root/"mods",false,(activeSession||terminalSmoke)?&enabled:nullptr);
        if(workspaceSmoke)result.ordered.erase(std::remove_if(result.ordered.begin(),result.ordered.end(),[](const auto& mod){return mod.id=="terminal";}),result.ordered.end());
        if (physicsTest) nc::addPhysicsRenderFixtures(result);
        if(workspaceSmoke)nc::addWorkspaceFixtures(result);
        if(lightingPreview&&!giTest)nc::addLightingRenderFixtures(result);
        if(nc::BrowserWorkspace::supported()&&std::any_of(result.ordered.begin(),result.ordered.end(),
            [](const auto& mod){return mod.id==nc::BrowserWorkspace::modId;})){
            const auto physics=nc::BrowserWorkspace::panelPhysics();
            if(result.prefabs.add({nc::BrowserWorkspace::prefab,"Your Browser",physics}).empty()){
                nc::PrefabVisual fallback;
                fallback.parts.push_back({nc::VisualShape::box,{},nc::BrowserWorkspace::panelSize,{.08f,.1f,.14f},""});
                result.visuals.emplace(nc::BrowserWorkspace::prefab,std::move(fallback));
            }
        }
        return result;
    }
    App(const std::filesystem::path& root, bool physicsTest)
        : mods(loadMods(root, physicsTest)), world(mods.prefabs), client(world, {}, [root](const nc::ModDiagnostic& d) {
            std::ofstream(nc::SessionStore::logPath("mod-diagnostics.jsonl",packagedRoot.empty()?root:packagedRoot), std::ios::app) << nc::diagnosticJson(d) << '\n';
        }) {
        diag::log(Level::info,"MOD","catalog_ready",std::to_string(mods.ordered.size())+" enabled candidates");
        for (const auto& diagnostic : mods.diagnostics) {
            std::cout << "[MOD_ERROR] " << nc::diagnosticJson(diagnostic) << '\n';
            std::ofstream(nc::SessionStore::logPath("mod-diagnostics.jsonl",packagedRoot.empty()?root:packagedRoot), std::ios::app) << nc::diagnosticJson(diagnostic) << '\n';
            // A broken container's display name can equal another package's valid ID.
            if (nc::validId(diagnostic.modId) && std::none_of(mods.ordered.begin(), mods.ordered.end(),
                [&](const nc::ModManifest& mod){ return mod.id == diagnostic.modId; }))
                world.disableMod(diagnostic.modId);
        }
        if(activeSession&&activeSession->hasSnapshot) {
            std::vector<nc::EntityMetadata> snapshot;
            for(const auto& e:activeSession->entities)if(std::find(activeSession->mods.begin(),activeSession->mods.end(),e.owner)!=activeSession->mods.end())snapshot.push_back(e);
            world.restore(snapshot);
            std::map<nc::EntityId, bool> reservations;
            for(const auto& e:snapshot) {
                const auto* prefab = world.prefabs().find(e.prefabId);
                reservations.emplace(e.id, !prefab || prefab->physics.enabled);
            }
            world.reserveSavedEntities(std::move(reservations));
            world.physicsModels().restore(activeSession->physics);
        }
    }
    void finishSessionRestore() {
        if (!activeSession || !activeSession->hasSnapshot) return;
        std::map<nc::EntityId, bool> reservations;
        for (const auto& e : activeSession->entities) {
            const bool selected = std::find(activeSession->mods.begin(), activeSession->mods.end(), e.owner)
                != activeSession->mods.end();
            if (selected && !world.entities().count(e.id)
                && (!client.isEnabled(e.owner) || !world.isPrefabAvailable(e.prefabId))) {
                parkedEntities.insert(e.id);
                const auto* prefab = world.prefabs().find(e.prefabId);
                reservations.emplace(e.id, !prefab || prefab->physics.enabled);
            }
        }
        // Keep slots for the original snapshots while their mods are inactive.
        world.reserveSavedEntities(std::move(reservations));
    }
    nc::physics::Save savePhysics() const {
        auto snapshot = world.physicsModels().save();
        if (parkedEntities.empty()) return snapshot;
        const auto& previous = activeSession->physics;
        const auto parked = [&](nc::EntityId id) { return parkedEntities.count(id) != 0; };
        const auto keepPair = [&](nc::EntityId a, nc::EntityId b) {
            const auto exists = [&](nc::EntityId id) { return !id || parked(id) || world.entities().count(id); };
            return (parked(a) || parked(b)) && exists(a) && exists(b);
        };
        const auto keepBodies = [&](auto& into, const auto& from) {
            for (const auto& entry : from) if (parked(entry.first)) into.insert(entry);
        };
        const auto keepPairs = [&](auto& into, const auto& from) {
            for (const auto& entry : from)
                if (keepPair(entry.first.first, entry.first.second)) into.insert(entry);
        };
        keepBodies(snapshot.debris, previous.debris);
        keepBodies(snapshot.thermalBodies, previous.thermalBodies);
        keepBodies(snapshot.fluidVolumes, previous.fluidVolumes);
        keepBodies(snapshot.sheetCuts, previous.sheetCuts);
        keepPairs(snapshot.thermalLinks, previous.thermalLinks);
        keepPairs(snapshot.circuit, previous.circuit);
        for (const auto& model : previous.models)
            if (parked(model.entity)) snapshot.models.push_back(model);
        for (const auto& joint : previous.joints)
            if (keepPair(joint.description.a, joint.description.b)) snapshot.joints.push_back(joint);
        return snapshot;
    }
    void syncView() {
        for (int attempt = 0; attempt <= 64; ++attempt) {
            try { view->sync(world); return; }
            catch (const nc::ModResourceError& e) { client.disableMod(e.modId, "render", "resource_error", e.what(), e.file); }
        }
        throw std::runtime_error("mod_resource_cleanup_did_not_converge");
    }
    void updateWorld(double dt) {
        for (int attempt = 0; attempt <= 64; ++attempt) {
            try {
                if(!diag::debugging()){world.update(dt);return;}
                const auto start=std::chrono::steady_clock::now();
                world.update(dt);
                const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                if(ms>=2.0||diag::tracing())diag::log(Level::debug,"PHY","world_update_cpu_ms",std::to_string(ms));
                return;
            }
            catch (const nc::ModWorldError& e) { client.disableMod(e.owner, "world_update", "world_bounds", e.what()); }
        }
        throw std::runtime_error("mod_world_cleanup_did_not_converge");
    }
};

std::unique_ptr<App>& currentApp() {
    // First constructed during init: its atexit destructor then runs before Engine statics,
    // including when Doriax terminates early on a missing shader instead of calling shutdown.
    static std::unique_ptr<App> owner;
    return owner;
}
bool smoke = false, failed = false, smokePassed = false;
bool renderSmoke=false,renderQueued=false;
bool workspaceCapture=false;int workspaceStage=0;std::uint64_t workspaceFrame=0;
bool eventSmoke = false;
nc::EntityId eventDemoEntity = 0;
bool eventDemoHitWall = false;
bool physicsSmoke = false;
bool sandboxSmoke = false;
bool ultrakillSmoke = false;
std::string previewKey;
std::string previewWeapon;
bool previewFire=false,previewSlide=false,previewReload=false,previewImpact=false,previewReloadCapture=false;
double previewShotAge=0;
int previewShotFrame=-1;
bool graphicsCapture = false;
bool minecraftSmoke=false,minecraftWorldSmoke=false,minecraftCompanionSmoke=false,minecraftCaptureQueued=false,minecraftInputSent=false,minecraftDiagnosticCapture=false;double minecraftSmokeTime=0,minecraftReadyTime=0;
int minecraftControlsStage=0;
int minecraftQaStage=0;std::uint64_t minecraftQaFrame=0,minecraftQaAction=0;
bool minecraftQaResumed=false,minecraftBenchmark=false,minecraftAttachSmoke=false,minecraftModeSmoke=false,minecraftUiSmoke=false,minecraftOffhandSmoke=false;
std::string minecraftScreenBefore;std::uint64_t minecraftInputFrame=0;double minecraftStartX=0,minecraftStartZ=0;
unsigned frames = 0;
bool smokeJumpStarted = false, smokeLanded = false;
double smokeJumpElapsed = 0;
bool gameStarted = false;
bool gameStartRequested = false;
bool mouseCaptured = false;
bool minecraftMouseKnown=false;float minecraftMouseX=0,minecraftMouseY=0;
std::filesystem::path runtimeRoot;
void keyDown(int key, bool repeat, int mods);
void keyUp(int key, bool repeat, int mods);
void mouseMove(float x,float y,int modifiers);
void mouseScroll(float x,float y,int modifiers);

void checked(const std::string& error) {
    if (!error.empty()) throw std::runtime_error(error);
}
void fail(const std::string& reason,std::string_view code={}) {
    if(!failed)diag::engineFailure(reason,gameStarted,code);
    failed = true;
    std::cerr << "[ERROR] " << reason << '\n';
    doriax::System::instance().quit();
}
void setGameplayMouseCaptured(bool captured) {
    mouseCaptured = captured;
    minecraftMouseKnown=false;
    auto& app = currentApp();
    if (captured && app && app->view) app->view->resetMouseLook();
    if(app&&app->view)app->view->setCursorFree(!captured);
    doriax::Engine::setMouseMode(captured
        ? doriax::MouseMode::CAPTURED : doriax::MouseMode::NORMAL);
}
#ifdef _WIN32
LRESULT CALLBACK workspaceRawMouse(HWND window,UINT message,WPARAM wParam,LPARAM lParam,
                                   UINT_PTR subclass,DWORD_PTR) {
    if (message==WM_NCDESTROY) RemoveWindowSubclass(window,workspaceRawMouse,subclass);
    if (message==WM_INPUT && !mouseCaptured && GetForegroundWindow()==window) {
        auto& app=currentApp();
        if (app&&app->view&&!failed) {
            auto& workspace=app->client.workspace();
            if (workspace.carryControlsActive()&&!app->view->minecraftAttached()&&!app->view->cameraDetached()) {
                RAWINPUT data{};
                UINT bytes=sizeof(data);
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam),RID_INPUT,
                                    &data,&bytes,sizeof(RAWINPUTHEADER))!=UINT(-1)
                    && data.header.dwType==RIM_TYPEMOUSE && !(data.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE)) {
                    workspace.addCarryMouseDelta(data.data.mouse.lLastX,data.data.mouse.lLastY);
                }
            }
        }
    }
    // Keep the engine's normal cursor messages and WM_INPUT cleanup intact.
    return DefSubclassProc(window,message,wParam,lParam);
}

BOOL CALLBACK observeWorkspaceMouse(HWND window,LPARAM) {
    wchar_t type[64]{};
    if (GetClassNameW(window,type,64)&&std::wstring_view(type)==L"DoriaxGameWindow") {
        if (!SetWindowSubclass(window,workspaceRawMouse,1,0))
            std::cerr<<"[INPUT] Workspace raw mouse unavailable; using base edge turn.\n";
        else std::cout<<"[INPUT] Workspace raw mouse observer ready.\n";
        return FALSE;
    }
    return TRUE;
}
#endif

void saveSession(bool preview) {
    auto& app=currentApp();if(!activeSession||!sessionStore||!app||!app->view)return;
    app->updateWorld(0);
    app->client.save();
    auto& entities = activeSession->entities;
    entities.erase(std::remove_if(entities.begin(), entities.end(),
        [&](const nc::EntityMetadata& e) { return !app->parkedEntities.count(e.id); }), entities.end());
    for(const auto& item:app->world.entities())
        if(!app->client.isScenarioEntity(item.first)&&item.second.owner!=nc::BrowserWorkspace::owner)
            entities.push_back(item.second);
    std::sort(entities.begin(), entities.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    activeSession->player=app->view->savePlayer();activeSession->hasSnapshot=true;
    activeSession->lighting=app->view->saveLighting();
    activeSession->physics=app->savePhysics();
    sessionStore->save(*activeSession);
    const auto path=sessionStore->directory(activeSession->id)/"preview.png";
    if(preview&&!std::filesystem::exists(path))nc::captureSessionPreview(path);
    lastSave=std::chrono::steady_clock::now();
    std::cout<<"[SESSION] saved="<<activeSession->id<<" entities="<<activeSession->entities.size()<<'\n';
}
void waitForFrameDeadline(std::chrono::steady_clock::time_point deadline) {
#ifdef _WIN32
    // The scheduler's ordinary sleep resolution can turn a 60 FPS cap into 30 FPS.
    struct FrameTimer {
        HANDLE handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_MODIFY_STATE|SYNCHRONIZE);
        ~FrameTimer(){if(handle)CloseHandle(handle);}
    };
    static FrameTimer timer;
    if(timer.handle){
        const auto remaining=deadline-std::chrono::steady_clock::now();
        if(remaining<=std::chrono::steady_clock::duration::zero())return;
        using TimerTicks=std::chrono::duration<LONGLONG,std::ratio<1,10000000>>;
        LARGE_INTEGER due{};
        due.QuadPart=-std::chrono::ceil<TimerTicks>(remaining).count();
        if(SetWaitableTimer(timer.handle,&due,0,nullptr,nullptr,FALSE)&&WaitForSingleObject(timer.handle,INFINITE)==WAIT_OBJECT_0)return;
    }
#endif
    std::this_thread::sleep_until(deadline);
}
void applyRenderScale(nc::WorldView& view) {
    const auto rect=doriax::Engine::getViewRect();
    const int width=rect.getWidth()>0?int(rect.getWidth()):gameSettings.width;
    const int height=rect.getHeight()>0?int(rect.getHeight()):gameSettings.height;
    const int scale=gameSettings.performance.renderScale;
    const auto& launchArgs = doriax::System::instance().args;
    // Bound the supersampled target to the pixel budget of a 4K frame.
    const bool supersample = gameSettings.supersampling && scale == 100 && width > 0 && height > 0
        && int64_t(width) * height <= 1920 * 1080
        && std::find(launchArgs.begin(), launchArgs.end(), "--ssaa-off") == launchArgs.end();
    if (supersample) {
        const bool high = std::find(launchArgs.begin(), launchArgs.end(), "--ssaa-4x") != launchArgs.end();
        const int numerator = high ? 4 : 3;
        view.setScaledResolution((width * numerator + 1) / 2, (height * numerator + 1) / 2);
    } else if (scale < 100) {
        view.setScaledResolution(std::max(1,width*scale/100),std::max(1,height*scale/100));
    } else {
#ifdef _WIN32
        view.setInternalResolution(width, height, false);
#else
        view.setInternalResolution(gameSettings.width, gameSettings.height, gameSettings.fullscreen);
#endif
    }
}
// Fit the reference UI to the shorter axis and give the longer axis the remaining space.
constexpr int uiWidth=1000,uiHeight=562;
void checkLegacyLogSize() {
    constexpr long limit=8*1024*1024;
    for(auto* stream:{stdout,stderr}){
        if(std::ftell(stream)<limit)continue;
        diag::log(Level::warn,"CORE","legacy_text_cap","Legacy text output capped for this process");
#ifdef _WIN32
        FILE* ignored=nullptr;
        freopen_s(&ignored,"NUL","w",stream);
#else
        std::freopen("/dev/null","w",stream);
#endif
    }
}
void startGame() {
    if (gameStarted || failed) return;
    try {
        const auto& launchArgs=doriax::System::instance().args;
        if(gameSettings.graphicsPreset=="modern"&&std::find(launchArgs.begin(),launchArgs.end(),"--legacy")==launchArgs.end())forceLegacy=false;
        if(std::find(launchArgs.begin(),launchArgs.end(),"--modern")!=launchArgs.end()){forceLegacy=false;gameSettings.graphicsPreset="modern";}
        if(giOverride)gameSettings.worldGI=int(giOverride->quality);
        std::optional<nc::ReflectionQuality> reflectionOverride;
        const auto reflectionArg=std::find(launchArgs.begin(),launchArgs.end(),"--reflection-quality");
        if(reflectionArg!=launchArgs.end()){
            const std::array<std::string,5> names{"off","low","medium","high","ultra"};
            const auto match=std::next(reflectionArg)==launchArgs.end()?names.end():
                std::find(names.begin(),names.end(),*std::next(reflectionArg));
            if(match==names.end())throw std::runtime_error("Reflection quality must be off, low, medium, high or ultra");
            reflectionOverride=static_cast<nc::ReflectionQuality>(match-names.begin());
        }
        diag::log(Level::info,"GFX","graphics_initializing");
        try{nc::configureGraphics(gameSettings,forceLegacy,reflectionOverride);}
        catch(const std::bad_alloc&){throw;}
        catch(const std::exception& e){fail(e.what(),"NC-GFX-001");return;}
        if(diag::debugging())sg_enable_stats();
        diag::environment("graphics_preset",gameSettings.graphicsPreset);
        diag::environment("render_scale_percent",std::to_string(gameSettings.performance.renderScale));
        diag::environment("shadow_size",std::to_string(nc::graphicsPolicy().shadowSize));
        diag::environment("reflections",std::to_string(int(nc::graphicsPolicy().reflections)));
        diag::environment("vsync",gameSettings.vsync?"on":"off");
        diag::environment("fullscreen",gameSettings.fullscreen?"on":"off");
        diag::log(Level::info,"GFX","graphics_ready");
        if(terminalSmoke){sessionStore=std::make_unique<nc::SessionStore>(runtimeRoot/"terminal-qa");nc::Session s;s.name="Terminal acceptance test";s.mods={"terminal"};sessionStore->save(s);activeSession=s;}
        auto app = std::make_unique<App>(runtimeRoot, physicsSmoke||eventSmoke);
        auto room=activeSession?activeSession->room:nc::RoomOptions{};
        if((graphicsCapture||lightingPreview)&&previewRoomSize>0)room={previewRoomSize,previewRoomSize,previewRoomSize};
        app->view = std::make_unique<nc::WorldView>(app->mods, app->world,room,gameSettings.sensitivity);
        if(gameSettings.performance.renderDistanceChunks>0)
            app->view->setRenderDistanceChunks(gameSettings.performance.renderDistanceChunks);
#ifndef _WIN32
        if(!gameSettings.fullscreen)doriax::System::instance().setWindowSize(gameSettings.width,gameSettings.height);
        app->view->setInternalResolution(gameSettings.width,gameSettings.height,gameSettings.fullscreen);
#endif
        applyRenderScale(*app->view);
        auto giConfig=giOverride.value_or(nc::gi::Config::preset(static_cast<nc::gi::Quality>(gameSettings.worldGI)));giConfig.smoothing=unsigned(gameSettings.giSmoothing);
        giConfig.lightRays=unsigned(gameSettings.giLightRays);giConfig.execution=gameSettings.giExecution=="gpu_rt"?nc::gi::Execution::hardwareRT:nc::gi::Execution::cpu;
        for(const auto& option:std::vector<std::string>{"--gi-device","--gi-light-rays"}){
            auto it=std::find(launchArgs.begin(),launchArgs.end(),option);if(it==launchArgs.end())continue;
            if(std::next(it)==launchArgs.end())throw std::runtime_error("Missing GI device/sampling value");
            const auto value=*std::next(it);
            if(option=="--gi-device"){if(value!="cpu"&&value!="gpu_rt")throw std::runtime_error("GI device must be cpu or gpu_rt");giConfig.execution=value=="gpu_rt"?nc::gi::Execution::hardwareRT:nc::gi::Execution::cpu;}
            else {if(value.empty()||value.find_first_not_of("0123456789")!=std::string::npos)throw std::runtime_error("Invalid light ray count");auto count=std::stoul(value);if(count<1||count>8000)throw std::runtime_error("Light ray count must be 1..8000");giConfig.lightRays=unsigned(count);}
        }
        if(const char* s=std::getenv("NC_GI_SMOOTHING")){std::string value(s);if(value.size()!=1||value[0]<'0'||value[0]>'3')throw std::runtime_error("NC_GI_SMOOTHING must be 0, 1, 2 or 3");giConfig.smoothing=unsigned(value[0]-'0');}
        if(nc::graphicsPolicy().legacy||(!nc::graphicsCapabilities().floatSample&&nc::graphicsCapabilities().gl))giConfig=nc::gi::Config::preset(nc::gi::Quality::off);
        app->view->configureGI(giConfig);
        diag::environment("gi_quality",std::to_string(int(giConfig.quality)));
        diag::environment("gi_light_rays",std::to_string(giConfig.lightRays));
        diag::environment("gi_smoothing",std::to_string(giConfig.smoothing));
        diag::environment("gi_requested_execution",giConfig.execution==nc::gi::Execution::hardwareRT?"gpu_rt":"cpu");
        diag::log(Level::info,"GFX","gi_configured");
        const bool taaEnabled=std::find(launchArgs.begin(),launchArgs.end(),"--taa-off")==launchArgs.end()&&(gameSettings.taa||std::find(launchArgs.begin(),launchArgs.end(),"--taa-smoke")!=launchArgs.end());
        app->view->configureTAA(taaEnabled);
        if(sessionTest&&graphicsCapture){
            const char* scale=std::getenv("NC_CAPTURE_SUPERSAMPLE");
            if(scale&&std::string_view(scale)=="2"){
                app->view->setScaledResolution(unsigned(gameSettings.width)*2,unsigned(gameSettings.height)*2);
                std::cout<<"[GRAPHICS] capture_supersample=2\n";
            }
        }
        if(activeSession&&activeSession->hasSnapshot)app->view->restorePlayer(activeSession->player);
        app->view->setPlayerEventSink([client=&app->client](const std::string& name,nc::EventData data) {client->playerEvent(name,std::move(data));});
        auto* view=app->view.get();
        if(activeSession)view->restoreLighting(activeSession->lighting,nc::SessionStore::lightingAuthority(*activeSession));
        auto gameplay=view->gameplayHost();
        if(activeSession&&activeSession->hasSnapshot&&activeSession->worldType=="mod"){
            // The room is a fallback until the world mod claims the environment.
            // Apply the saved position again after that room has been removed.
            auto setEnvironment=std::move(gameplay.environment);
            gameplay.environment=[view,setEnvironment=std::move(setEnvironment),
                                  saved=std::optional<nc::PlayerSave>(activeSession->player)]
                                  (const std::string& owner,const nc::WorldEnvironment* environment) mutable {
                if(!setEnvironment(owner,environment))return false;
                if(saved&&environment&&environment->replaceRoom){
                    view->restorePlayer(*saved);
                    saved.reset();
                }
                return true;
            };
        }
        gameplay.effect=[view](const std::string& owner,const std::string& kind,nc::Position position,nc::Position color){if(previewSlide&&kind=="slide_sparks")std::cout<<"[PREVIEW] slide_sparks="<<position.x<<","<<position.y<<","<<position.z<<'\n';return view->visualEffect(owner,kind,position,color);};
        auto playAnimation=gameplay.animation;
        gameplay.animation=[playAnimation](const std::string& owner,const std::string& slot,const std::string& clip){const bool ok=playAnimation(owner,slot,clip);if(ok&&previewFire&&slot=="right"&&(clip=="fire"||clip=="alternate")&&previewShotFrame<0)previewShotFrame=frames;return ok;};
        app->client.setGameplayHost(std::move(gameplay));
        app->client.setMinecraftEndpoint(nc::SessionStore::defaultRoot()/"minecraft"/"endpoint.json");
        app->client.setScenarioTools((packagedRoot.empty()?std::filesystem::path(NC_PROJECT_ROOT):packagedRoot)/"tools/scenario");
        if(activeSession&&sessionStore)app->client.setSessionDirectory(sessionStore->directory(activeSession->id));
        if(activeSession)app->client.setSessionContext({activeSession->id,activeSession->worldType,activeSession->worldPreset,activeSession->hasSnapshot,
            nc::graphicsPolicy().legacy&&gameSettings.performance.renderDistanceChunks>0?std::min(4,gameSettings.performance.renderDistanceChunks):gameSettings.performance.renderDistanceChunks});
        if (physicsSmoke) nc::verifyPhysics(*app->view);
        if(sandboxSmoke)nc::verifySandbox(*app->view);
        if(ultrakillSmoke)nc::verifyUltrakill(*app->view);
        if(sessionTest)nc::verifySessionWorld(*app->view,activeSession->room,gameSettings.sensitivity);
        if (eventSmoke) nc::verifyContactEvents(*app->view);
        if (graphicsCapture&&!sessionTest) nc::prepareGraphicsCapture(*app->view);
        if(lightingPreview&&!giTest)nc::prepareLightingCapture(*app->view,!lightingNoShadows,previewShadowBias);
        if(giTest)nc::prepareGICapture(*app->view);
        for (const auto& mod : app->mods.ordered) {
            const auto saved=activeSession?activeSession->modOptions[mod.id]:nc::ModOptions{};
            if(activeSession&&activeSession->worldType=="mod"){
                const auto effective=nc::resolveMapOptions(mod,saved,app->mods,activeSession->mods,activeSession->worldPreset);
                for(const auto& [key,source]:effective.sources)
                    diag::log(Level::info,"MOD","map_option_override",key+"="+nc::optionText(effective.values.at(key)),source,activeSession->worldPreset);
                for(const auto& [source,reason]:effective.rejected)
                    diag::log(Level::warn,"MOD","map_option_ignored",reason,source,activeSession->worldPreset);
                app->client.loadMod(mod.id,*mod.files,mod.clientEntry,mod.dependencies,mod.capabilities,effective.values,mod.hotReload);
            }else app->client.loadMod(mod.id,*mod.files,mod.clientEntry,mod.dependencies,mod.capabilities,nc::validatedOptions(mod,saved),mod.hotReload);
        }
        app->view->enableHud();
        app->view->attachWorkspace(app->client.workspace());
        if(activeSession&&activeSession->hasSnapshot) {
            app->client.restoredEntities();
        }else if(activeSession&&activeSession->worldType=="mod") {
            std::vector<std::string> warnings;for(const auto& preset:nc::SessionStore::presets(app->mods,warnings))if(preset.id==activeSession->worldPreset)
                for(const auto& object:preset.objects){const auto result=app->world.spawn(object);if(!result)throw std::runtime_error(nc::errorName(result.error));}
            app->client.pumpEvents();
        }
        doriax::AudioSystem::setGlobalVolume(gameSettings.volume/100.f);
        app->syncView();
        app->finishSessionRestore();
        if(sessionTest&&activeSession&&activeSession->hasSnapshot)std::cout<<"[SESSION_TEST] restored="<<app->world.entities().size()<<'\n';

        currentApp() = std::move(app);
        lastSave=std::chrono::steady_clock::now();
        gameStarted = true;
        diag::ready();


        doriax::System::instance().setWindowTitle("NoContent | WASD: move | Space: jump | Shift: sprint | Ctrl: crouch | E: mod item | F: boost | Q: workspace | Esc: pause");
        if (doriax::Engine::isViewLoaded()) {
            if(gameSettings.fullscreen)doriax::System::instance().requestFullscreen();
            setGameplayMouseCaptured(true);
        }
        std::cout << "[BOOT] game ready\n";
    } catch (const std::bad_alloc&) {
        diag::engineFailure("Allocation failed while creating the game world",false,"NC-MEM-002");
        failed=true;doriax::System::instance().quit();
    } catch (const std::exception& e) { fail(e.what()); }
}
void update() {
    if(pauseRequested&&!smoke) {
        pauseRequested=false;
        try {
            // Capture the game before the pause window covers it.
            saveSession(false);
            const auto preview=sessionStore->directory(activeSession->id)/"preview.png";
            const auto pending=sessionStore->directory(activeSession->id)/"preview.pending.png";
            const bool captured=!std::filesystem::exists(preview)&&nc::captureSessionPreview(pending);
            setGameplayMouseCaptured(false);doriax::Engine::systemPause();
            const auto choice=nc::showPause(gameSettings);doriax::Engine::systemResume();
            if(choice!=nc::PauseChoice::resume){if(captured)std::filesystem::rename(pending,preview);restartMenu=choice==nc::PauseChoice::menu;sessionSavedOnExit=true;doriax::System::instance().quit();return;}
            if(captured)std::filesystem::remove(pending);
            setGameplayMouseCaptured(!currentApp()->client.workspace().active());
        }catch(const std::exception& e){doriax::Engine::systemResume();nc::reportError("NoContent",e.what());setGameplayMouseCaptured(!currentApp()->client.workspace().active());}
    }
    if (gameStartRequested && !gameStarted && !failed) {
        gameStartRequested = false;
        startGame();
    }
    auto& app = currentApp();
    if (!app || failed) return;
    try {
#ifdef _WIN32
        if(frames==15&&std::getenv("NC_DIAGNOSTICS_QA")){
            const auto& args=doriax::System::instance().args;
            if(std::find(args.begin(),args.end(),"--diagnostics-crash-test")!=args.end())
                RaiseException(0xE04E4344,EXCEPTION_NONCONTINUABLE,0,nullptr);
        }
#endif
        const float dt = doriax::Engine::getDeltatime();
        app->view->startModelPoseFrame();
        if((previewReload||previewImpact)&&previewShotFrame>=0)previewShotAge+=dt;
        app->view->updateMinecraft(app->client.minecraftBridge());
        const auto remote=app->client.minecraftBridge().snapshot();
        if(remote.phase!=app->networkPhase){
            app->networkPhase=remote.phase;
            diag::log(Level::info,"NET","minecraft_bridge_state",remote.phase);
        }
        if(remote.attached)app->client.workspace().setActive(false);
        if(remote.attached&&mouseCaptured==remote.screen)setGameplayMouseCaptured(!remote.screen);
        if(!remote.attached)app->updateWorld(dt);
        else app->world.physicsModels().suspend();
        checked(app->client.update(dt));
        if(diag::debugging()&&frames%120==1){
            const auto stats=sg_query_stats().prev_frame;
            diag::log(Level::debug,"PERF","frame_sample",
                "frame_wall_ms="+std::to_string(dt*1000.f)+" draw_calls="+std::to_string(stats.num_draw+stats.num_draw_ex)+
                " world_entities="+std::to_string(app->world.entities().size())+
                " physics_models_joints="+std::to_string(app->world.physicsModels().joints({}).size())+
                " working_set_bytes="+std::to_string(diag::workingSet()));
        }
        app->view->updatePlayer(dt);
        static bool fixedCameraInputChecked=false;
        if(!fixedCameraInputChecked&&std::getenv("NC_FIXED_CAMERA_INPUT_QA")&&frames>=45){
            fixedCameraInputChecked=true;nc::verifyFixedCameraInput(*app->view,app->client);
        }
        if(sessionTest&&std::getenv("NC_CAMERA_ANIMATION_CHECK"))nc::verifyCameraAnimationMods(*app->view,app->client,frames);
        if(frames==42&&std::getenv("NC_MEADOW_MODS_CHECK"))nc::verifyMeadowMods(*app->view,app->client);
        if(sessionTest&&std::getenv("NC_MATERIALS_CHECK"))nc::verifyMaterials(*app->view,app->client,frames);
        if(sessionTest&&std::getenv("NC_PLAYER_AVATAR_CHECK")) {
            if(frames==20)nc::verifyPlayerAvatar(*app->view);
            if(const char* pose=std::getenv("NC_PLAYER_AVATAR_POSE"))nc::preparePlayerAvatarCapture(*app->view,pose);
        }
        if(sessionTest)nc::verifyShadowStability(*app->view,frames);
        if(sessionTest)nc::verifyStationaryJump(*app->view,frames);
        if(std::getenv("NC_NATIVE_SESSION_QA")&&std::getenv("NC_VISUAL_CHECK"))nc::visualCheck(app->client.workspace(),runtimeRoot);
        app->view->updateWorkspace();
        if(sessionTest&&std::getenv("NC_BROWSER_QA")){
            if(frames==40&&!app->client.workspace().active()){keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);}
            nc::verifyBrowserNative(app->client.workspace(),app->world,*app->view,frames);
        }
        if(terminalSmoke){
            if(workspaceStage==0&&frames>=8&&app->view->ready()){
                keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);
                app->view->updateWorkspace();workspaceFrame=frames;workspaceStage=20;return;
            }else if(workspaceStage==20&&frames>=workspaceFrame+3&&app->view->ready()){
                nc::verifyWorkspaceNativeDock(app->client);
                nc::verifyTerminalScenario(app->client,sessionStore->directory(activeSession->id),nc::workspaceNativeClick);
                auto& ws=app->client.workspace();auto* w=ws.window("terminal","files");auto* c=ws.widget("terminal","files","source");ws.move(w->rect.x+c->rect.x+12,w->rect.y+32+c->rect.y+12);ws.button(0,true);ws.button(0,false);app->client.pumpEvents();
                keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);if(!ws.active()||mouseCaptured)throw std::runtime_error("terminal_typing_Q_closed_workspace");
                ws.text('q');ws.key(259,true);app->client.pumpEvents();ws.key(83,true,2);app->client.pumpEvents();
                const auto before=app->view->playerContext().direction;mouseMove(400,280,0);if(app->view->playerContext().direction.x!=before.x)throw std::runtime_error("terminal_mouse_leaked");
                if(std::getenv("NC_TERMINAL_SCREEN_CHECK")){
                    ws.key(269,true,2);ws.key(257,true);
                    for(unsigned char c:std::string("+entity"))ws.text(c);
                    ws.key(257,true);
                    app->client.pumpEvents();
                    if(!ws.terminalScreen())throw std::runtime_error("terminal_screen_spawn");
                    if(std::getenv("NC_TERMINAL_RESIZE_CHECK")){
                        const auto id=ws.terminalScreen();
                        const auto body=*app->world.get(id);
                        const auto size=body.physics.colliders.front().size;
                        const auto q=body.rotation;
                        const doriax::Quaternion rotation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
                        const auto savedRay=ws.cursorRay;
                        ws.cursorRay=[&](double x,double){
                            const auto offset=rotation*doriax::Vector3(float(size.x*.498+(x-600)*.004),0,2);
                            const auto normal=rotation*doriax::Vector3(0,0,-1);
                            return nc::CursorRay{{body.position.x+offset.x,body.position.y+offset.y,body.position.z+offset.z},
                                                 {normal.x,normal.y,normal.z}};
                        };
                        ws.move(600,350);ws.button(0,true);
                        ws.move(650,350);ws.button(0,false);
                        ws.cursorRay=savedRay;app->client.pumpEvents();
                        if(app->world.get(id)->physics.colliders.front().size.x<=size.x+.15)
                            throw std::runtime_error("terminal_screen_resize");
                        std::cout<<"[TERMINAL] physical_screen_resize=PASS\n";
                    }
                    app->syncView();app->view->updateWorkspace();
                    workspaceStage=1;workspaceFrame=frames;
                    std::cout<<"[TERMINAL] physical_screen_spawn=PASS\n";
                    return;
                }
                app->view->updateWorkspace();
                workspaceStage=std::getenv("NC_TERMINAL_MUSIC_CHECK")?22:std::getenv("NC_TERMINAL_SCENARIO_CHECK")?21:1;
                workspaceFrame=frames;
            }else if(workspaceStage==22){
                app->syncView();
                if(musicScenarioCheck.update(app->client,*app->view,app->world)){
                    workspaceStage=1;workspaceFrame=frames;
                }
            }else if(workspaceStage==21&&terminalRuntimeCheck.update(app->client,app->world,sessionStore->directory(activeSession->id))){
                app->view->updateWorkspace();workspaceStage=1;workspaceFrame=frames;
            }else if(workspaceStage==1&&std::getenv("NC_TERMINAL_MUSIC_CHECK")&&
                     (!workspaceCapture||!nc::graphicsCaptureSucceeded())){
                app->syncView();
            }else if(workspaceCapture&&nc::graphicsCaptureSucceeded()){
                const auto source=sessionStore->directory(activeSession->id)/"terminal/scripts/scenario.cpp";
                if(std::getenv("NC_TERMINAL_MUSIC_CHECK")){
                    app->syncView();
                    if(!musicScenarioCheck.finish(app->client,*app->view,app->world))return;
                }
                if(std::getenv("NC_TERMINAL_SCENARIO_CHECK"))terminalRuntimeCheck.verifyStop(app->client,app->world);
                app->client.disableMod("terminal","test","test","acceptance test cleanup");app->view->updateWorkspace();
                for(const auto& item:app->world.entities())
                    if(item.second.owner=="terminal")throw std::runtime_error("terminal_entity_cleanup");
                if(!app->client.workspace().windows().empty()||!app->client.workspace().tools().empty()||!std::filesystem::exists(source))throw std::runtime_error("terminal_cleanup_or_persistence");
                std::cout<<"[TERMINAL_SMOKE] real_session_disk_GUI_editor_Q_input_render_cleanup=PASS\n";smokePassed=true;doriax::System::instance().quit();
            }return;
        }
        if(workspaceSmoke){
            if(workspaceStage==0&&frames>=8&&app->view->ready()){
                keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);
                app->view->updateWorkspace();workspaceFrame=frames;workspaceStage=10;return;
            }else if(workspaceStage==10&&frames>=workspaceFrame+3&&app->view->ready()){
                nc::verifyWorkspaceNativeDock(app->client);
                if(mouseCaptured||doriax::Engine::getMouseMode()!=doriax::MouseMode::NORMAL)throw std::runtime_error("workspace_cursor_toggle");
                const auto direction=app->view->playerContext().direction;mouseMove(300,200,0);
                const auto after=app->view->playerContext().direction;
                if(direction.x!=after.x||direction.y!=after.y||direction.z!=after.z)throw std::runtime_error("workspace_mouse_changed_camera");
                doriax::Engine::systemKeyDown(D_KEY_W,false,0);doriax::Engine::systemKeyDown(D_KEY_SPACE,false,0);
                const auto masked=app->view->playerContext();
                doriax::Engine::systemKeyUp(D_KEY_W,false,0);doriax::Engine::systemKeyUp(D_KEY_SPACE,false,0);
                if(masked.jump||masked.wish.x||masked.wish.z)throw std::runtime_error("workspace_keyboard_leaked_to_gameplay");
                nc::verifyWorkspaceUI(app->client);nc::verifyWorkspacePhysics(*app->view,app->client.workspace());app->syncView();app->view->updateWorkspace();workspaceFrame=frames;workspaceStage=1;
            }else if(workspaceCapture&&nc::graphicsCaptureSucceeded()){
                keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);
                if(!mouseCaptured||app->client.workspace().active())throw std::runtime_error("workspace_cursor_restore");
                app->client.disableMod("workspace_a","test","test","temporary fixture cleanup");app->client.disableMod("workspace_b","test","test","temporary fixture cleanup");app->view->updateWorkspace();
                nc::verifyWorkspaceCleanup(*app->view);
                if(!app->client.workspace().windows().empty()||!app->client.workspace().tools().empty())throw std::runtime_error("workspace_unload_resources");
                std::cout<<"[WORKSPACE_SMOKE] toggle_capture_layer_readback_unload=PASS\n";smokePassed=true;doriax::System::instance().quit();
            }
            return;
        }
        if(minecraftSmoke){
            minecraftSmokeTime+=dt;
            if(frames==3){app->client.keyEvent("F8",true);app->client.keyEvent("F8",false);}
            const auto mc=app->client.minecraftBridge().snapshot();
            if(minecraftOffhandSmoke){
                auto key=[](int code){keyDown(code,false,0);keyUp(code,false,0);};
                auto next=[&]{++minecraftQaStage;minecraftQaFrame=mc.frames;};
                std::string phase;double x=.5,y=.5;if(const auto path=std::getenv("NC_MC_UI_QA")){std::ifstream input(path);input>>phase>>x>>y;}
                auto move=[&]{const auto rect=doriax::Engine::getViewRect();doriax::Engine::systemMouseMove(rect.getX()+float(x)*rect.getWidth(),rect.getY()+float(y)*rect.getHeight(),0);};
                if(frames%300==0)std::cout<<"[MINECRAFT_OFFHAND_QA] stage="<<minecraftQaStage<<" phase="<<phase<<" screen="<<mc.screenId<<std::endl;
                if(minecraftQaStage==0&&!minecraftQaResumed&&mc.frames>15&&mc.screenId.find("PauseScreen")!=std::string::npos){minecraftQaResumed=true;key(D_KEY_ESCAPE);}
                if(minecraftQaStage==0&&mc.playing&&!mc.screen&&mc.companion&&(mc.capabilities&64)&&mc.frames>=300&&phase=="initial"){key(D_KEY_V);next();}
                else if(minecraftQaStage==1&&mc.ultrakill&&mc.frames>=minecraftQaFrame+15){keyDown(D_KEY_Z,false,0);next();}
                else if(minecraftQaStage==2&&phase=="dirt"){mouseScroll(0,-.4f,0);next();}
                else if(minecraftQaStage==3&&mc.frames>=minecraftQaFrame+10&&phase=="dirt"){mouseScroll(0,-.4f,0);next();}
                else if(minecraftQaStage==4&&mc.frames>=minecraftQaFrame+10&&phase=="dirt"){mouseScroll(0,-.2f,0);next();}
                else if(minecraftQaStage==5&&phase=="pickaxe"){mouseScroll(0,-1,0);next();}
                else if(minecraftQaStage==6&&phase=="log"){mouseScroll(0,1,0);next();}
                else if(minecraftQaStage==7&&phase=="pickaxe"){keyUp(D_KEY_Z,false,0);key(D_KEY_E);next();}
                else if(minecraftQaStage==8&&mc.screenId.find("InventoryScreen")!=std::string::npos&&mc.frames>=minecraftQaFrame+10){move();next();}
                else if(minecraftQaStage==9&&mc.frames>=minecraftQaFrame+10){key(D_KEY_Z);next();}
                else if(minecraftQaStage==10&&phase=="log"){key(D_KEY_ESCAPE);next();}
                else if(minecraftQaStage==11&&!mc.screen){key(D_KEY_E);next();}
                else if(minecraftQaStage==12&&mc.screenId.find("InventoryScreen")!=std::string::npos&&mc.frames>=minecraftQaFrame+10){move();next();}
                else if(minecraftQaStage==13&&mc.frames>=minecraftQaFrame+10){key(D_KEY_Z);next();}
                else if(minecraftQaStage==14&&phase=="initial"){key(D_KEY_ESCAPE);next();}
                else if(minecraftQaStage==15&&!mc.screen&&mc.ultrakill){std::cout<<"[MINECRAFT_OFFHAND_SMOKE] native_Z_fractional_wheel_reverse_inventory_hover_restore=PASS"<<std::endl;smokePassed=true;doriax::System::instance().quit();}
                if(minecraftSmokeTime>60)throw std::runtime_error("minecraft_offhand_timeout_stage_"+std::to_string(minecraftQaStage));return;
            }
            if(minecraftUiSmoke){
                auto key=[](int code){keyDown(code,false,0);keyUp(code,false,0);};
                auto next=[&]{++minecraftQaStage;minecraftQaFrame=mc.frames;};
                std::string targetPhase;double targetX=-1,targetY=-1;
                if(const auto path=std::getenv("NC_MC_UI_QA")){std::ifstream input(path);input>>targetPhase>>targetX>>targetY;}
                auto phase=[&](const char* name){return targetPhase==name&&std::isfinite(targetX)&&std::isfinite(targetY)&&targetX>=0&&targetX<=1&&targetY>=0&&targetY<=1;};
                if(frames%300==0)std::cout<<"[MINECRAFT_UI_QA] stage="<<minecraftQaStage<<" frames="<<mc.frames<<" since="<<(mc.frames-minecraftQaFrame)<<" screen="<<mc.screenId<<" target="<<targetPhase<<" x="<<targetX<<" y="<<targetY<<std::endl;
                auto click=[&]{const auto rect=doriax::Engine::getViewRect();float x=rect.getX()+float(targetX)*rect.getWidth(),y=rect.getY()+float(targetY)*rect.getHeight();doriax::Engine::systemMouseMove(x,y,0);doriax::Engine::systemMouseDown(D_MOUSE_BUTTON_LEFT,x,y,0);doriax::Engine::systemMouseUp(D_MOUSE_BUTTON_LEFT,x,y,0);};
                if(minecraftQaStage==0&&!minecraftQaResumed&&mc.frames>15&&mc.screenId.find("PauseScreen")!=std::string::npos){minecraftQaResumed=true;key(D_KEY_ESCAPE);}
                if(minecraftQaStage==0&&mc.playing&&!mc.screen&&mc.companion&&(mc.capabilities&64)&&mc.frames>=300){key(D_KEY_V);next();}
                else if(minecraftQaStage==1&&mc.ultrakill&&mc.frames>=minecraftQaFrame+15){key(D_KEY_ESCAPE);next();}
                else if(minecraftQaStage==2&&mc.screenId.find("PauseScreen")!=std::string::npos&&phase("resume")&&mc.frames>=minecraftQaFrame+70){click();next();}
                else if(minecraftQaStage==3&&!mc.screen&&mc.frames>=minecraftQaFrame+5){key(D_KEY_E);next();}
                else if(minecraftQaStage==4&&mc.screenId.find("InventoryScreen")!=std::string::npos&&phase("offhand")){click();next();}
                else if(minecraftQaStage==5&&phase("carried")){click();next();}
                else if(minecraftQaStage==6&&phase("placed")){key(D_KEY_ESCAPE);next();}
                else if(minecraftQaStage==7&&!mc.screen){key(D_KEY_ESCAPE);next();}
                else if(minecraftQaStage==8&&mc.screenId.find("PauseScreen")!=std::string::npos&&phase("resume")&&mc.frames>=minecraftQaFrame+5){click();next();}
                else if(minecraftQaStage==9&&!mc.screen&&mc.ultrakill){std::cout<<"[MINECRAFT_UI_SMOKE] native_mouse_pause_resume_inventory_pick_place_resume=PASS"<<std::endl;smokePassed=true;doriax::System::instance().quit();}
                if(minecraftSmokeTime>60)throw std::runtime_error("minecraft_ui_timeout_stage_"+std::to_string(minecraftQaStage));
                return;
            }
            if(frames%300==0)std::cout<<"[MINECRAFT_SMOKE] phase="<<mc.phase<<" frames="<<mc.frames<<" reason="<<mc.reason<<" screen="<<mc.screenId<<std::endl;
            if(minecraftModeSmoke){
                if(minecraftQaStage==1&&mc.ultrakill&&!app->client.isEnabled("ultrakill"))throw std::runtime_error("minecraft_ultrakill_mod_unavailable");
                if(!minecraftQaResumed&&mc.frames>15&&mc.screenId.find("PauseScreen")!=std::string::npos){minecraftQaResumed=true;app->client.minecraftBridge().command("key","256",1);app->client.minecraftBridge().command("key","256",0);}
                if(minecraftBenchmark&&minecraftQaStage==1&&mc.ultrakill){
                    app->client.minecraftBridge().command("mouse","relative",.25,0);
                    const auto elapsed=mc.frames-minecraftQaFrame;
                    auto control=[&](int code,bool down){app->client.minecraftBridge().command("key",std::to_string(code),down?1:0);};
                    if(minecraftControlsStage==0&&elapsed>=30){control(87,true);++minecraftControlsStage;}
                    else if(minecraftControlsStage==1&&elapsed>=70){control(87,false);++minecraftControlsStage;}
                    else if(minecraftControlsStage==2&&elapsed>=95){control(68,true);++minecraftControlsStage;}
                    else if(minecraftControlsStage==3&&elapsed>=125){control(68,false);++minecraftControlsStage;}
                    else if(std::getenv("NC_MC_MECHANICS_QA")){
                        if(minecraftControlsStage==4&&elapsed>=140){control(341,true);++minecraftControlsStage;}
                        else if(minecraftControlsStage==5&&elapsed>=150){keyDown(D_KEY_F,false,0);keyUp(D_KEY_F,false,0);++minecraftControlsStage;}
                        else if(minecraftControlsStage==6&&elapsed>=165){control(88,true);control(88,false);++minecraftControlsStage;}
                        else if(minecraftControlsStage==7&&elapsed>=200){control(341,false);++minecraftControlsStage;}
                        else if(minecraftControlsStage==8&&elapsed>=250){control(340,true);++minecraftControlsStage;}
                        else if(minecraftControlsStage==9&&elapsed>=252){control(32,true);++minecraftControlsStage;}
                        else if(minecraftControlsStage==10&&elapsed>=255){control(32,false);control(340,false);++minecraftControlsStage;}
                    }
                    else if(minecraftControlsStage==4&&elapsed>=155){control(340,true);++minecraftControlsStage;}
                    else if(minecraftControlsStage==5&&elapsed>=157){control(32,true);++minecraftControlsStage;}
                    else if(minecraftControlsStage==6&&elapsed>=160){control(32,false);control(340,false);++minecraftControlsStage;}
                    if(std::getenv("NC_MC_CAPTURE")&&!minecraftCaptureQueued&&mc.frames>=minecraftQaFrame+(std::getenv("NC_MC_MECHANICS_QA")?180:120)){minecraftCaptureQueued=true;nc::queueGraphicsCapture();}
                }
                auto toggle=[](){keyDown(D_KEY_V,false,0);keyUp(D_KEY_V,false,0);};
                if(minecraftQaStage==0&&mc.playing&&!mc.screen&&mc.companion&&(mc.capabilities&64)&&mc.frames>=(std::getenv("NC_MC_MECHANICS_QA")?300:20)){
                    if(mc.ultrakill)throw std::runtime_error("minecraft_mode_enabled_without_V");
                    toggle();minecraftQaStage=1;minecraftQaFrame=mc.frames;
                }else if(minecraftQaStage==1&&mc.ultrakill&&mc.frames>=minecraftQaFrame+(minecraftBenchmark?360:10)){
                    if(minecraftBenchmark){
                        if(mc.frameWidth!=1920||mc.frameHeight!=1080||mc.inputAckMs<=0||mc.inputUploadMs<=0||minecraftControlsStage!=(std::getenv("NC_MC_MECHANICS_QA")?11:7))throw std::runtime_error("minecraft_full_hd_or_input_ack_missing");
                        if(std::getenv("NC_MC_MECHANICS_QA")&&!mc.offhand)throw std::runtime_error("minecraft_real_offhand_missing");
                        std::cout<<"[MINECRAFT_LATENCY_SMOKE] FullHD="<<mc.frameWidth<<'x'<<mc.frameHeight<<" input_ack_ms="<<mc.inputAckMs<<" input_frame_ms="<<mc.inputFrameMs<<" input_upload_ms="<<mc.inputUploadMs<<" frames="<<mc.frames<<std::endl;
                    }
                    toggle();minecraftQaStage=2;minecraftQaFrame=mc.frames;
                }else if(minecraftQaStage==2&&!mc.ultrakill&&mc.frames>=minecraftQaFrame+5){
                    std::cout<<"[MINECRAFT_MODE_SMOKE] V_toggle_on_off_no_operator_commands=PASS capabilities="<<mc.capabilities<<std::endl;
                    smokePassed=true;doriax::System::instance().quit();
                }
                if(minecraftSmokeTime>90)throw std::runtime_error("minecraft_mode_toggle_timeout_stage_"+std::to_string(minecraftQaStage));
                return;
            }
            if(minecraftAttachSmoke){
                if(mc.attached&&mc.frames>=20&&app->view->minecraftAttached()){
                    std::cout<<"[MINECRAFT_ATTACH_SMOKE] actual_runtime_frames="<<mc.frames<<" bytes="<<mc.bytes<<" no_gameplay_commands=PASS"<<std::endl;
                    smokePassed=true;doriax::System::instance().quit();
                }
                if(minecraftSmokeTime>45)throw std::runtime_error("minecraft_attach_timeout");
                return;
            }
            if((minecraftWorldSmoke||minecraftCompanionSmoke)&&!minecraftQaResumed&&mc.frames>15&&(mc.screenId.find("PauseScreen")!=std::string::npos||mc.screenId.find("ChatScreen")!=std::string::npos)){
                minecraftQaResumed=true;app->client.minecraftBridge().command("key","256",1);app->client.minecraftBridge().command("key","256",0);
            }
            if(minecraftCompanionSmoke){
                auto& bridge=app->client.minecraftBridge();
                auto key=[&](int code){bridge.command("key",std::to_string(code),1);bridge.command("key",std::to_string(code),0);};
                auto next=[&]{++minecraftQaStage;minecraftQaFrame=mc.frames;std::cout<<"[MINECRAFT_COMPANION_SMOKE] stage="<<minecraftQaStage<<" active="<<mc.ultrakill<<" capabilities="<<mc.capabilities<<std::endl;};
                minecraftReadyTime=mc.playing&&!mc.screen&&mc.ground?minecraftReadyTime+dt:0;
                if(minecraftQaStage==0&&minecraftReadyTime>=1){
                    minecraftQaResumed=true;
                    if(mc.ultrakill)throw std::runtime_error("minecraft_unrequested_abilities");
                    key(84);next();
                }else if(minecraftQaStage==1&&mc.screenId.find("ChatScreen")!=std::string::npos&&mc.frames>=minecraftQaFrame+3){for(char c:std::string("/ncbridge allow @s"))bridge.command("char","",unsigned(c));key(257);next();}
                else if(minecraftQaStage==2&&mc.frames>=minecraftQaFrame+15){if(mc.screen){key(257);minecraftQaFrame=mc.frames;}else{bridge.command("companion","",1);next();}}
                else if(minecraftQaStage==3&&!mc.capabilities&&mc.frames>=minecraftQaFrame+30){bridge.command("companion","",1);minecraftQaFrame=mc.frames;}
                else if(minecraftQaStage==3&&(mc.capabilities&64)&&!mc.screen&&mc.frames>=minecraftQaFrame+(minecraftBenchmark?450:0)){app->client.keyEvent("V",true);app->client.keyEvent("V",false);next();}
                else if(minecraftQaStage==4&&mc.ultrakill&&mc.frames>=minecraftQaFrame+(minecraftBenchmark?450:10)){bridge.command("key","341",1);next();}
                else if(minecraftQaStage==5&&mc.frames>=minecraftQaFrame+6){if(mc.eyeHeight>=1.5)throw std::runtime_error("minecraft_server_crouch_camera");bridge.command("key","341",0);next();}
                else if(minecraftQaStage==6&&mc.frames>=minecraftQaFrame+6){if(mc.eyeHeight<1.5)throw std::runtime_error("minecraft_server_stand_camera");minecraftStartX=mc.x;minecraftStartZ=mc.z;bridge.command("key","87",1);bridge.command("key","340",1);next();}
                else if(minecraftQaStage==7&&mc.frames>=minecraftQaFrame+3){key(32);bridge.command("key","340",0);next();}
                else if(minecraftQaStage==8&&mc.frames>=minecraftQaFrame+10){
                    std::cout<<"[MINECRAFT_COMPANION_SMOKE] dash_jump_distance="<<std::hypot(mc.x-minecraftStartX,mc.z-minecraftStartZ)<<" height="<<mc.y<<" active="<<mc.ultrakill<<std::endl;
                    bridge.command("key","87",0);if(!mc.ultrakill||std::hypot(mc.x-minecraftStartX,mc.z-minecraftStartZ)<2||mc.y<151.3)throw std::runtime_error("minecraft_authoritative_dash_jump");
                    minecraftQaAction=mc.actionSequence;bridge.command("attack","fire",1);next();
                }else if(minecraftQaStage==9&&mc.actionSequence>minecraftQaAction&&mc.action=="fire"){
                    minecraftQaAction=mc.actionSequence;bridge.command("attack","punch",0);next();
                }else if(minecraftQaStage==10&&mc.actionSequence>minecraftQaAction&&mc.action=="punch"){
                    key(69);next();
                }else if(minecraftQaStage==11&&mc.screen){key(256);bridge.command("ultrakill","",0);nc::queueGraphicsCapture();next();}
                else if(minecraftQaStage==12&&!mc.ultrakill&&!mc.screen&&mc.frames>=minecraftQaFrame+(minecraftBenchmark?450:10)){
                    if(minecraftBenchmark){bridge.command("disconnect");next();}else{
                    std::cout<<"[MINECRAFT_COMPANION_SMOKE] grant_dash_jump_fire_punch_inventory_revoke=PASS"<<std::endl;smokePassed=true;doriax::System::instance().quit();
                    }
                }else if(minecraftQaStage==13&&!mc.playing&&mc.frames>=minecraftQaFrame+60){
                    std::cout<<"[MINECRAFT_COMPANION_SMOKE] grant_dash_jump_fire_punch_inventory_revoke=PASS"<<std::endl;smokePassed=true;doriax::System::instance().quit();
                }
                if(minecraftSmokeTime>180)throw std::runtime_error("minecraft_companion_timeout_stage_"+std::to_string(minecraftQaStage));return;
            }
            if(minecraftWorldSmoke){
                minecraftReadyTime=mc.playing&&!mc.screen&&mc.ground?minecraftReadyTime+dt:0;
                if(minecraftReadyTime>=1&&!minecraftDiagnosticCapture){minecraftDiagnosticCapture=true;nc::queueGraphicsCapture();}
                if(minecraftReadyTime>=1&&!minecraftInputSent){minecraftInputSent=true;minecraftInputFrame=mc.frames;minecraftStartX=mc.x;minecraftStartZ=mc.z;std::cout<<"[MINECRAFT_WORLD_SMOKE] start="<<mc.x<<','<<mc.y<<','<<mc.z<<" yaw="<<mc.yaw<<std::endl;app->client.minecraftBridge().command("key","87",1);}
                if(minecraftInputSent&&mc.frames>=minecraftInputFrame+60){app->client.minecraftBridge().command("key","87",0);if(std::hypot(mc.x-minecraftStartX,mc.z-minecraftStartZ)<.5)throw std::runtime_error("minecraft_world_input_did_not_move");if(!minecraftCaptureQueued){minecraftCaptureQueued=true;nc::queueGraphicsCapture();}}
                if(minecraftCaptureQueued&&mc.frames>=minecraftInputFrame+80){std::cout<<"[MINECRAFT_WORLD_SMOKE] actual_world_movement="<<std::hypot(mc.x-minecraftStartX,mc.z-minecraftStartZ)<<" frames="<<mc.frames<<std::endl;smokePassed=true;doriax::System::instance().quit();}
                if(minecraftSmokeTime>180)throw std::runtime_error("minecraft_world_timeout");return;
            }
            if(mc.frames>=10&&mc.frames<13)app->client.minecraftBridge().command("disconnect");
            if(mc.frames>=20&&!minecraftCaptureQueued){minecraftCaptureQueued=true;nc::queueGraphicsCapture();}
            if(mc.frames>=30&&!minecraftInputSent){minecraftScreenBefore=mc.screenId;minecraftInputFrame=mc.frames;minecraftInputSent=true;app->client.minecraftBridge().command("mouse","",.5,.49);app->client.minecraftBridge().command("button","0",1);app->client.minecraftBridge().command("button","0",0);}
            if(minecraftInputSent&&mc.screenId!=minecraftScreenBefore&&mc.frames>=minecraftInputFrame+20){std::cout<<"[MINECRAFT_SMOKE] input_screen_transition="<<minecraftScreenBefore<<" -> "<<mc.screenId<<'\n';std::cout<<"[MINECRAFT_SMOKE] actual_runtime_frames="<<mc.frames<<" bytes="<<mc.bytes<<" phase="<<mc.phase<<'\n';smokePassed=true;doriax::System::instance().quit();}
            if(minecraftSmokeTime>90)throw std::runtime_error("minecraft_runtime_attach_timeout");
            return;
        }
        if(renderSmoke){
            if(renderQueued){
                if(!nc::graphicsCaptureSucceeded())throw std::runtime_error("render_smoke_readback_or_GL_error");
                std::cout<<"[RENDER_SMOKE] room_materials_shadows_readback_GL=PASS\n";
                smokePassed=true;doriax::System::instance().quit();
            }
            return;
        }
        if(lightingPreview)nc::updateLightingCaptureCamera(*app->view);
        if(giTest){giElapsed+=dt;app->syncView();if(giTurn&&giElapsed>8)nc::turnGICamera(*app->view);if(giDynamic&&frames==10){app->client.keyEvent("T",true);app->client.keyEvent("T",false);}
            if(giElapsed>14){nc::verifyGICapture(*app->view,giOverride.value_or(nc::gi::Config{}).quality!=nc::gi::Quality::off);if(!app->client.isEnabled("gi_check"))throw std::runtime_error("GI Lua fixture disabled");if(giDynamic&&app->world.entities().size()!=1)throw std::runtime_error("GI Lua cleanup failed");smokePassed=true;doriax::System::instance().quit();}return;}
        if(!previewKey.empty()&&(frames==10||(!(previewReload||previewImpact)&&frames==(previewSlide?130:120)))){app->client.keyEvent(previewKey,true);app->client.keyEvent(previewKey,false);}
        if(!previewWeapon.empty()&&frames==((previewWeapon=="T"||previewWeapon=="F")?98:12)){if(previewWeapon=="F")app->client.callAction("use");else {app->client.keyEvent(previewWeapon,true);app->client.keyEvent(previewWeapon,false);}}
        if(previewFire&&frames==98)doriax::Engine::systemMouseDown(D_MOUSE_BUTTON_LEFT,0,0,0);
        if(previewFire&&frames==118)doriax::Engine::systemMouseUp(D_MOUSE_BUTTON_LEFT,0,0,0);
        if(previewSlide&&frames==90){auto p=app->view->savePlayer();p.crouched=true;p.position.y=.52;app->view->restorePlayer(p);doriax::Engine::systemKeyDown(D_KEY_LEFT_CONTROL,false,0);doriax::Engine::systemKeyDown(D_KEY_W,false,0);}
        if(previewSlide&&frames>90&&frames<125){doriax::Engine::systemKeyDown(D_KEY_LEFT_CONTROL,false,0);doriax::Engine::systemKeyDown(D_KEY_W,false,0);}
        if(previewSlide&&frames==100){const auto p=app->view->playerContext();std::cout<<"[PREVIEW] camera="<<p.eye.x<<","<<p.eye.y<<","<<p.eye.z<<" direction="<<p.direction.x<<","<<p.direction.y<<","<<p.direction.z<<'\n';}
        if(previewSlide&&frames==125){doriax::Engine::systemKeyUp(D_KEY_LEFT_CONTROL,false,0);doriax::Engine::systemKeyUp(D_KEY_W,false,0);}
        if(eventSmoke&&frames==10) {
            keyDown(D_KEY_G,false,0);keyUp(D_KEY_G,false,0);
            for(const auto& item:app->world.entities()) if(item.second.prefabId=="event_demo.orb") eventDemoEntity=item.first;
            if(!eventDemoEntity) throw std::runtime_error("event_smoke_G_did_not_spawn");
        }
        if(eventSmoke&&frames==12) {
            const auto before=app->world.get(eventDemoEntity)->velocity;
            keyDown(D_KEY_G,false,0);keyUp(D_KEY_G,false,0);
            const auto after=app->world.get(eventDemoEntity)->velocity;
            if(after.y<before.y+2.9||after.z>before.z-4.9) throw std::runtime_error("event_smoke_G_did_not_apply_impulse");
            std::cout<<"[EVENT_SMOKE] key_action_spawn_impulse=ok\n";
        }
        if(eventSmoke&&eventDemoEntity) {
            const auto entity=app->world.get(eventDemoEntity);
            eventDemoHitWall=eventDemoHitWall||(entity&&entity->color[0]>0.99&&entity->color[1]<0.3);
        }
        // Frame-count smoke checks run on the same update thread as gameplay and rendering.
        if (smoke && frames == 6) {
            if (!mouseCaptured || doriax::Engine::getMouseMode() != doriax::MouseMode::CAPTURED)
                throw std::runtime_error("smoke_mouse_not_captured_at_game_start");
            keyDown(D_KEY_Q, false, 0);
            if (mouseCaptured || doriax::Engine::getMouseMode() != doriax::MouseMode::NORMAL)
                throw std::runtime_error("smoke_q_did_not_release_mouse");
            keyUp(D_KEY_Q, false, 0);
            if(mouseCaptured)throw std::runtime_error("smoke_q_release_closed_workspace");
            keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);
            if (!mouseCaptured || doriax::Engine::getMouseMode() != doriax::MouseMode::CAPTURED)
                throw std::runtime_error("smoke_q_did_not_restore_mouse");
            std::cout << "[SMOKE] q_workspace_toggle_and_restore=ok\n";
        }
        if (smoke && frames == 5) {
            const float standingMass = app->view->playerMass();
            const float standingHeight = app->view->playerColliderHeight();
            app->view->setCrouched(true);
            if (!app->view->isCrouched()
                || app->view->playerMass() >= standingMass
                || app->view->playerColliderHeight() >= standingHeight)
                throw std::runtime_error("smoke_crouch_did_not_reduce_hitbox_and_mass");
            app->view->setCrouched(false);
            std::cout << "[SMOKE] crouch_hitbox_and_mass=ok\n";
        }
        if (smoke && frames == (previewKey.empty()?30:8)) {
            if (!app->view->jump() || app->view->playerVerticalSpeed() <= 0.0f)
                throw std::runtime_error("smoke_jump_failed");
            std::cout << "[SMOKE] jump=ok\n";
            smokeJumpStarted = true;
            smokeJumpElapsed = 0;
        }
        if (smoke && frames == 40) {
            checked(app->client.callAction("interact"));
            if (app->world.entities().empty()) throw std::runtime_error("smoke_mod_action_did_not_spawn");
            std::cout << "[SMOKE] mod_action_spawn=ok\n";
            if (physicsSmoke) nc::spawnPhysicsRenderFixtures(*app->view);
        }
        if (smokeJumpStarted && !smokeLanded) {
            smokeJumpElapsed += dt;
            smokeLanded = smokeJumpElapsed > 0.05 && app->view->isGrounded();
            if (smokeJumpElapsed > 3 && !smokeLanded)
                throw std::runtime_error("smoke_player_did_not_land");
        }
        app->syncView();
        // Opt-in, isolated native acceptance tests. No injected OS input, focus
        // changes, desktop capture or dependency on a particular mod.
        if(std::getenv("NC_NATIVE_SESSION_QA")&&std::filesystem::exists(runtimeRoot/"native-qa-exit.request")){
            std::filesystem::remove(runtimeRoot/"native-qa-exit.request");
            saveSession(false);
            nc::nativeSessionMetrics().save(runtimeRoot/"native-qa-metrics.txt");
            std::ofstream(runtimeRoot/"native-qa-saved.ok")<<activeSession->id;
            sessionSavedOnExit=true;doriax::System::instance().quit();return;
        }
        if(sessionTest&&frames==25&&std::getenv("NC_LIGHTING_TOOLS_CHECK")){keyDown(D_KEY_Q,false,0);keyUp(D_KEY_Q,false,0);nc::verifyLightingToolsNative(app->client);app->view->updateWorkspace();}
        if(sessionTest&&frames==40&&app->world.entities().empty())checked(app->client.callAction("interact"));
        if(sessionTest&&frames==60)lastSave-=std::chrono::minutes(activeSession->autosaveMinutes);
        if(sessionTest&&frames==320)nc::verifyLightingPersistence(*app->view);
        if(sessionTest&&frames==600)nc::verifyHdrPipeline(*app->view);
        if(activeSession&&std::chrono::steady_clock::now()-lastSave>=std::chrono::minutes(activeSession->autosaveMinutes)) {
            try{saveSession(false);}catch(const std::exception& e){
                diag::log(Level::error,"FS","autosave_failed",e.what(),{},{},"NC-FS-001");
                std::cerr<<"[SAVE] "<<e.what()<<'\n';lastSave=std::chrono::steady_clock::now();
            }
        }
        if(sessionTest&&graphicsCapture&&frames>=sessionTestFrames+100&&!nc::graphicsCaptureSucceeded())throw std::runtime_error("session_framebuffer_capture_failed");
        if(sessionTest&&frames>=sessionTestFrames&&(!graphicsCapture||nc::graphicsCaptureSucceeded())) {
            if(std::getenv("NC_CAMERA_ANIMATION_CHECK"))nc::verifyCameraAnimationMods(*app->view,app->client,-1);
            if(std::getenv("NC_MATERIALS_CHECK"))nc::verifyMaterials(*app->view,app->client,-1);
            if(std::getenv("NC_CUSTOM_GI_CHECK"))nc::verifyCustomGICapture(*app->view);
            if(std::getenv("NC_SURFACE_SDK_CHECK"))nc::verifySurfaceSDK(*app->view,std::getenv("NC_SURFACE_SDK_EXPECT_FALLBACK")!=nullptr);
            // Test processes start hidden; grant their own game focus for compositor readback.
#ifdef _WIN32
            HWND h=FindWindowW(L"DoriaxGameWindow",nullptr);DWORD pid=0;GetWindowThreadProcessId(h,&pid);
            if(pid==GetCurrentProcessId()) {
                const DWORD current=GetCurrentThreadId(),foreground=GetWindowThreadProcessId(GetForegroundWindow(),nullptr);
                const BOOL attached=foreground!=current&&AttachThreadInput(current,foreground,TRUE);
                ShowWindow(h,SW_RESTORE);BringWindowToTop(h);SetForegroundWindow(h);SetFocus(h);
                if(attached)AttachThreadInput(current,foreground,FALSE);
            }
#endif
            if(!activeSession->hasSnapshot&&app->world.entities().empty())checked(app->client.callAction("interact"));
            saveSession(true);
            const auto restored=sessionStore->read(activeSession->id);
            if(!restored.hasSnapshot||restored.entities.size()!=activeSession->entities.size())throw std::runtime_error("session_snapshot_roundtrip_failed");
#ifndef NC_DORIAX_LEGACY
            const auto& renderStats=doriax::Engine::getFrameStats();
            std::cout<<"[DORIAX_RENDER] draws="<<renderStats.drawCalls<<" triangles="<<renderStats.triangles<<'\n';
#endif
            std::ofstream(runtimeRoot/"session-smoke.ok")<<restored.id;
            sessionSavedOnExit=true;restartMenu=launcherProcessId!=0;doriax::System::instance().quit();return;
        }
        if (smoke && frames >= 150 && smokeLanded && (!previewReload||previewShotAge>=.85) && (!previewImpact||previewShotAge>=.45)) {
            const std::size_t expected = (physicsSmoke ? 3 : 1)+(eventSmoke?1:0)+(lightingPreview?3:0);
            if (app->world.entities().size() != expected || app->view->visibleEntities() != expected || !app->view->ready())
                throw std::runtime_error("smoke_mod_scene_not_ready");
            if (physicsSmoke) nc::verifyPhysicsRendering(*app->view);
            if(!lightingNoShadows)nc::verifyRoomGraphics(*app->view);
            if(eventSmoke) {
                if(!eventDemoHitWall) throw std::runtime_error("event_smoke_wall_contact_not_delivered");
                const auto subscriptionsBefore=app->client.events().subscriptionCount(),actionsBefore=app->client.events().actionCount();
                app->client.disableMod("event_demo","manual","disabled","Event smoke controlled unload");
                app->syncView();
                if(app->world.get(eventDemoEntity)||app->world.entities().size()!=expected-1
                    ||app->client.events().actionCount()!=actionsBefore-1||app->client.events().subscriptionCount()!=subscriptionsBefore-4)
                    throw std::runtime_error("event_smoke_unload_did_not_clean_resources");
                nc::verifyRoomGraphics(*app->view);
                std::cout<<"[EVENT_SMOKE] real_wall_contact_unload_subscriptions_physics_visuals=ok\n";
            }
            if (graphicsCapture && !nc::graphicsCaptureSucceeded())
                throw std::runtime_error("graphics_framebuffer_capture_failed");
            std::cout << "[SMOKE] mod_texture_physics_render=ok\n";
            smokePassed = true;
            doriax::System::instance().quit();
        }
    } catch (const std::exception& e) { fail(e.what()); }
}
void keyDown(int key, bool repeat, int modifiers) {
    auto& app = currentApp();
    if (!app || failed) return;
    try {
        const auto& args=doriax::System::instance().args;
        if(key==D_KEY_F9&&(modifiers&D_MODIFIER_CONTROL)&&!app->view->minecraftAttached()&&
           std::find(args.begin(),args.end(),"--dev-lua-reload")!=args.end()){
            if(!repeat){
                const auto report=app->client.reloadChangedScripts();
                const auto text=!report.updated&&!report.rejected?std::string("Lua: no changed scripts"):
                    "Lua reloaded: "+std::to_string(report.updated)+(report.rejected?
                        " | kept previous: "+std::to_string(report.rejected)+" (see logs)":"");
                app->view->showLabel("engine.lua_reload",{"status",text,"top_right",5,1});
            }
            return;
        }
        if(repeat){if(app->client.workspace().active()&&key!=D_KEY_Q){if(key==D_KEY_M&&(modifiers&(D_MODIFIER_CONTROL|D_MODIFIER_ALT))==(D_MODIFIER_CONTROL|D_MODIFIER_ALT))return;app->client.workspace().key(key,true,modifiers);app->client.pumpEvents();return;}if(app->view&&app->view->minecraftAttached())app->client.minecraftBridge().command("key",std::to_string(key),2,modifiers);return;}
        if(app->view->minecraftAttached()){
            if(key==D_KEY_F10){app->client.minecraftBridge().command("focus","",0);pauseRequested=true;return;}
            if(key!=D_KEY_F8)app->client.minecraftBridge().command("key",std::to_string(key),1,modifiers);
            if(key>=D_KEY_A&&key<=D_KEY_Z)app->client.keyEvent(std::string(1,char(key)),true);
            if(key>=D_KEY_0&&key<=D_KEY_9)app->client.keyEvent(std::string(1,char(key)),true);
            if(key>=D_KEY_F1&&key<=D_KEY_F12)app->client.keyEvent("F"+std::to_string(key-D_KEY_F1+1),true);
            if(key==D_KEY_F)checked(app->client.callAction("use"));
            return;
        }
        if(key==D_KEY_Q&&!app->client.workspace().inputFocused()){
            // Explicit input_capture actions may consume Q before the Workspace default.
            // An already open Workspace keeps its normal keyboard/focus behavior.
            if(!app->client.workspace().active()&&app->client.keyEvent("Q",true))return;
            auto& ws=app->client.workspace();ws.setActive(!ws.active());setGameplayMouseCaptured(!ws.active());
            if(ws.active())app->client.releaseGameplayKeys();app->client.pumpEvents();return;
        }
        if(app->client.workspace().active()){
            if(key==D_KEY_F10){app->client.workspace().drop();pauseRequested=true;return;}
            app->client.workspace().key(key,true,modifiers);app->client.pumpEvents();return;
        }
        bool consumed=false;
        if(key>=D_KEY_A&&key<=D_KEY_Z) consumed=app->client.keyEvent(std::string(1,static_cast<char>('A'+key-D_KEY_A)),true);
        if(key>=D_KEY_0&&key<=D_KEY_9) consumed=app->client.keyEvent(std::string(1,static_cast<char>('0'+key-D_KEY_0)),true);
        if(key>=D_KEY_F1&&key<=D_KEY_F12) consumed=app->client.keyEvent("F"+std::to_string(key-D_KEY_F1+1),true);
        if(consumed)return;
        if (key == D_KEY_SPACE) app->view->jump();
        if (!app->view->cameraDetached()&&key == D_KEY_E) checked(app->client.callAction("interact"));
        if (!app->view->cameraDetached()&&key == D_KEY_E) app->client.interact(app->view->interactionTarget());
        if (!app->view->cameraDetached()&&key == D_KEY_F) checked(app->client.callAction("use"));
        if (key == D_KEY_ESCAPE) {if(smoke)doriax::System::instance().quit();else pauseRequested=true;}
    } catch (const std::exception& e) { fail(e.what()); }
}
void keyUp(int key, bool repeat, int modifiers) {
    auto& app=currentApp();
    if(!app||repeat||failed) return;
    try {
        if(app->view->minecraftAttached()&&key!=D_KEY_F8)app->client.minecraftBridge().command("key",std::to_string(key),0,modifiers);
        if(!app->view->minecraftAttached()&&app->client.workspace().active()){
            app->client.workspace().key(key,false,modifiers);app->client.pumpEvents();return;
        }
        bool consumed=false;
        if(key>=D_KEY_A&&key<=D_KEY_Z) consumed=app->client.keyEvent(std::string(1,static_cast<char>('A'+key-D_KEY_A)),false);
        if(key>=D_KEY_0&&key<=D_KEY_9) consumed=app->client.keyEvent(std::string(1,static_cast<char>('0'+key-D_KEY_0)),false);
        if(key>=D_KEY_F1&&key<=D_KEY_F12) consumed=app->client.keyEvent("F"+std::to_string(key-D_KEY_F1+1),false);
        if(!consumed&&(key==D_KEY_E||key==D_KEY_F)) {
            app->client.playerEvent(key==D_KEY_E?"action:interact":"action:use",{{"phase",std::string("released")}});
            app->client.pumpEvents();
        }
    } catch(const std::exception& e) {fail(e.what());}
}
void mouseMove(float x, float y, int) {
    auto& app = currentApp();
    if (!app || failed || !app->view) return;
    if(app->view->minecraftAttached()){
        const auto state=app->client.minecraftBridge().snapshot();
        if(state.screen)app->client.minecraftBridge().command("mouse","absolute",x/doriax::Engine::getCanvasWidth(),y/doriax::Engine::getCanvasHeight());
        else if(minecraftMouseKnown){
            // Captured raw input has already been transformed into UI coordinates.
            // Restore physical deltas so sensitivity does not depend on UI scale.
            const auto rect=doriax::Engine::getViewRect();
            app->client.minecraftBridge().command("mouse","relative",(x-minecraftMouseX)*rect.getWidth()/doriax::Engine::getCanvasWidth(),(y-minecraftMouseY)*rect.getHeight()/doriax::Engine::getCanvasHeight());
        }
        minecraftMouseX=x;minecraftMouseY=y;minecraftMouseKnown=true;return;
    }
    minecraftMouseKnown=false;
    if(app->client.workspace().active()){app->client.workspace().move(x,y);return;}
    if(!mouseCaptured)return;
    app->view->look(x, y);
}
void mouseScroll(float x,float y,int){
    auto& app=currentApp();if(!app||failed||!app->view||!std::isfinite(x)||!std::isfinite(y))return;
    if(app->view->minecraftAttached())app->client.minecraftBridge().command("scroll","",x,y);
    else if(app->client.workspace().active()){app->client.workspace().scroll(x,y);app->client.pumpEvents();return;}
    else if(!mouseCaptured)return;
    try{app->client.playerEvent("input:scroll",{{"x",double(std::clamp(x,-32.f,32.f))},{"y",double(std::clamp(y,-32.f,32.f))}});}catch(const std::exception&e){fail(e.what());}
}
void releaseView() {
    auto& app = currentApp();
    if (app) {
        if(!sessionSavedOnExit&&!failed)try{saveSession(true);}catch(const std::exception& e){std::cerr<<"[SAVE] final save failed: "<<e.what()<<'\n';}
        app->client.shutdown();app->view.reset();
    }
    std::cout << "[STOP] view released\n";
}
void stopApp() {
    diag::log(Level::info,"CORE","subsystems_stopping");

    auto& app = currentApp();
    app.reset(); // VM closes before World; World dies before its registry.
    std::cout << "[STOP] world and lua released\n";
    if (smoke && !failed && smokePassed) {
        std::ofstream(runtimeRoot / "smoke.ok") << "requested smoke checks completed; clean shutdown OK\n";
    }
#ifdef _WIN32
    if(displayModeChanged){ChangeDisplaySettingsW(nullptr,0);displayModeChanged=false;}
    if(sessionLock!=INVALID_HANDLE_VALUE){CloseHandle(sessionLock);sessionLock=INVALID_HANDLE_VALUE;}
#else
    if(sessionLock>=0){::close(sessionLock);sessionLock=-1;}
#endif
    if(restartMenu){
        if(nc::focusLauncher(launcherProcessId))std::cout<<"[MENU] returned_to_existing_launcher\n";
        else if(!nc::launchExecutable(executablePath))nc::reportError("NoContent","Could not reopen main menu. Start NoContent again.");
    }
    diag::stop();
}
}

namespace nc {int applicationExitCode(){return failed?1:0;}}
DORIAX_INIT void init() {
    // Set awareness before the launcher creates any HWND; Windows will reject changing it later.
#ifdef _WIN32
    using SetDpi=BOOL(WINAPI*)(HANDLE);
    if(auto setDpi=reinterpret_cast<SetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext")))setDpi(reinterpret_cast<HANDLE>(-4));
#endif
    doriax::Engine::setCanvasSize(uiWidth,uiHeight);
    const auto& args = doriax::System::instance().args;
    runtimeRoot = std::filesystem::absolute(args.at(0)).parent_path();
    executablePath=std::filesystem::absolute(args.at(0));
#ifndef _WIN32
    executablePath=std::filesystem::read_symlink("/proc/self/exe");runtimeRoot=executablePath.parent_path();
#endif
    packagedRoot=nc::packageRoot(runtimeRoot);
    std::filesystem::current_path(packagedRoot.empty()?runtimeRoot:packagedRoot);
    const auto has=[&](std::string_view flag){return std::find(args.begin(),args.end(),flag)!=args.end();};
    const bool debug=has("--debug")||has("--trace");
    const bool launcherOnly=std::all_of(args.begin()+1,args.end(),[](const auto& arg){
        return arg=="--debug"||arg=="--trace"||arg=="--dump";
    });
    const auto install=(packagedRoot.empty()?runtimeRoot:packagedRoot);
    const auto logFolder=nc::SessionStore::logPath("nocontent.log",install).parent_path();
    std::error_code logError;
    auto helper=install/"NoContentDiagnostics.exe";
    if(!std::filesystem::exists(helper,logError))helper=runtimeRoot/"NoContentDiagnostics.exe";
    diag::start({logFolder,helper,doriax::ShaderPool::getSuggestedCliBackend(),launcherOnly?"launcher":"game",
        debug,has("--trace"),has("--diagnostics-quiet")||std::getenv("NC_DIAGNOSTICS_QUIET")!=nullptr,has("--dump")});
    diag::environment("nocontent_version","NoContent development / mod API 1");
    diag::environment("nocontent_build",__DATE__ " " __TIME__);
#ifdef NC_DORIAX_BUILD
    diag::environment("doriax_build","Engine.cpp SHA256 prefix: " NC_DORIAX_BUILD);
#endif
#ifdef NC_DORIAX_VERSION
    diag::environment("doriax_version",NC_DORIAX_VERSION);
#endif
    diag::environment("lua_version",LUA_RELEASE);
    diag::environment("jolt_version",std::to_string(JPH_VERSION_MAJOR)+"."+std::to_string(JPH_VERSION_MINOR)+"."+std::to_string(JPH_VERSION_PATCH));
    diag::environment("api_versions","mod=1, diagnostics=1, materials=experimental, physics=experimental, workspace=experimental");
    diag::recordHost();
#ifdef _WIN32
    if(has("--diagnostics-init-crash-test")&&std::getenv("NC_DIAGNOSTICS_QA")){
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        RaiseException(0xE04E4344,EXCEPTION_NONCONTINUABLE,0,nullptr);
    }
#endif
    const auto& logRoot=logFolder;
    // MSVC freopen_s locks out readers; standard freopen allows an editor to tail these logs.
#pragma warning(suppress: 4996)
    std::freopen((logRoot/(launcherOnly?"launcher.log":"nocontent.log")).string().c_str(), "w", stdout);
#pragma warning(suppress: 4996)
    std::freopen((logRoot/(launcherOnly?"launcher-errors.log":"nocontent-errors.log")).string().c_str(), "w", stderr);
    setvbuf(stdout, nullptr, _IONBF, 0); // Keep Doriax's printf diagnostics even on early exit.
    setvbuf(stderr, nullptr, _IONBF, 0);
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    if(!launcherOnly)std::ofstream(nc::SessionStore::logPath("mod-diagnostics.jsonl",install), std::ios::trunc);
    forceLegacy=std::find(args.begin(),args.end(),"--legacy")!=args.end();
#if NC_LEGACY_DEFAULT
    forceLegacy=true;
#endif
#ifndef _WIN32
    unsigned eax=0,ebx=0,ecx=0,edx=0;__get_cpuid(1,&eax,&ebx,&ecx,&edx);
    if(!(edx&bit_SSE2))throw std::runtime_error("NoContent requires x86-64 with SSE2");
    std::cout<<"[CPU] baseline=x86-64/SSE2 sse2="<<bool(edx&bit_SSE2)<<" sse4.1="<<bool(ecx&bit_SSE4_1)<<" avx="<<bool(ecx&bit_AVX)<<" logical="<<std::thread::hardware_concurrency()<<'\n';
#endif
    physicsSmoke = std::find(args.begin(), args.end(), "--physics-smoke") != args.end();
    auto giArg=std::find(args.begin(),args.end(),"--gi");
    if(giArg!=args.end()&&std::next(giArg)!=args.end()){
        const std::vector<std::string> names{"off","low","medium","high","ultra"};auto q=std::find(names.begin(),names.end(),*std::next(giArg));
        if(q==names.end())throw std::runtime_error("Invalid GI preset");giOverride=nc::gi::Config::preset(static_cast<nc::gi::Quality>(q-names.begin()));
    }
    for(const auto& option:std::vector<std::string>{"--gi-rays","--gi-spacing","--gi-update-hz","--gi-cpu-ms","--gi-gpu-ms"}){
        auto it=std::find(args.begin(),args.end(),option);if(it==args.end())continue;if(std::next(it)==args.end())throw std::runtime_error("Missing GI option value");
        if(!giOverride)giOverride=nc::gi::Config::preset(nc::gi::Quality::medium);float value=std::stof(*std::next(it));if(!std::isfinite(value)||value<=0)throw std::runtime_error("Invalid GI option value");
        if(option=="--gi-rays")giOverride->rays=unsigned(std::clamp(value,32.f,512.f));else if(option=="--gi-spacing")giOverride->spacing=value;else if(option=="--gi-update-hz")giOverride->updateHz=value;else if(option=="--gi-cpu-ms")giOverride->jobMs=value;else giOverride->targetGpuMs=value;
        giOverride->validate();
    }
    giTest=std::find(args.begin(),args.end(),"--gi-smoke")!=args.end()||std::find(args.begin(),args.end(),"--gi-preview")!=args.end();giDynamic=std::find(args.begin(),args.end(),"--gi-dynamic")!=args.end();giTurn=std::find(args.begin(),args.end(),"--gi-turn")!=args.end();
    const bool lightingCapture=std::find(args.begin(),args.end(),"--lighting-preview")!=args.end()||std::find(args.begin(),args.end(),"--gi-preview")!=args.end();
    lightingPreview=giTest||lightingCapture||std::find(args.begin(),args.end(),"--lighting-smoke")!=args.end();
    renderSmoke=std::find(args.begin(),args.end(),"--render-smoke")!=args.end();
    graphicsCapture = renderSmoke||lightingCapture||std::find(args.begin(), args.end(), "--graphics-capture") != args.end();
    lightingNoShadows=lightingPreview&&std::find(args.begin(),args.end(),"--preview-no-shadows")!=args.end();
    const auto biasPreview=std::find(args.begin(),args.end(),"--preview-shadow-bias");
    if(lightingPreview&&biasPreview!=args.end()&&std::next(biasPreview)!=args.end()){
        previewShadowBias=std::stod(*std::next(biasPreview));
        if(!std::isfinite(previewShadowBias)||previewShadowBias<0||previewShadowBias>.01)throw std::runtime_error("preview_bias_out_of_range");
    }
    const auto roomPreview=std::find(args.begin(),args.end(),"--preview-room");
    if((graphicsCapture||lightingPreview)&&roomPreview!=args.end()&&std::next(roomPreview)!=args.end()){
        previewRoomSize=std::stod(*std::next(roomPreview));
        if(!std::isfinite(previewRoomSize)||previewRoomSize<4||previewRoomSize>32)throw std::runtime_error("preview_room_size_out_of_range");
    }
    eventSmoke = std::find(args.begin(), args.end(), "--events-smoke") != args.end();
    sandboxSmoke=std::find(args.begin(),args.end(),"--sandbox-smoke")!=args.end();
    ultrakillSmoke=std::find(args.begin(),args.end(),"--ultrakill-smoke")!=args.end();
    const auto preview=std::find(args.begin(),args.end(),"--preview-key");
    const bool previewAllowed=graphicsCapture||std::find(args.begin(),args.end(),"--smoke")!=args.end();
    if(previewAllowed&&preview!=args.end()&&std::next(preview)!=args.end())previewKey=*std::next(preview);
    const auto weaponPreview=std::find(args.begin(),args.end(),"--preview-weapon");if(previewAllowed&&weaponPreview!=args.end()&&std::next(weaponPreview)!=args.end())previewWeapon=*std::next(weaponPreview);
    previewFire=previewAllowed&&std::find(args.begin(),args.end(),"--preview-fire")!=args.end();previewSlide=previewAllowed&&std::find(args.begin(),args.end(),"--preview-slide")!=args.end();
    previewReload=previewFire&&std::find(args.begin(),args.end(),"--preview-reload")!=args.end();
    previewImpact=previewFire&&!previewReload&&std::find(args.begin(),args.end(),"--preview-impact")!=args.end();
    handoffTest=std::find(args.begin(),args.end(),"--handoff-smoke")!=args.end();
    sessionTest=handoffTest||std::find(args.begin(),args.end(),"--session-smoke")!=args.end();
    const auto smokeFrames=std::find(args.begin(),args.end(),"--session-smoke-frames");
    if(sessionTest&&smokeFrames!=args.end()&&std::next(smokeFrames)!=args.end())sessionTestFrames=std::clamp(std::stoi(*std::next(smokeFrames)),100,2000);
    minecraftWorldSmoke=std::find(args.begin(),args.end(),"--minecraft-world-smoke")!=args.end();
    minecraftCompanionSmoke=std::find(args.begin(),args.end(),"--minecraft-companion-smoke")!=args.end();
    minecraftBenchmark=std::find(args.begin(),args.end(),"--minecraft-benchmark")!=args.end();
    minecraftAttachSmoke=std::find(args.begin(),args.end(),"--minecraft-attach-smoke")!=args.end();
    minecraftModeSmoke=std::find(args.begin(),args.end(),"--minecraft-mode-smoke")!=args.end();
    minecraftUiSmoke=std::find(args.begin(),args.end(),"--minecraft-ui-smoke")!=args.end();
    minecraftOffhandSmoke=std::find(args.begin(),args.end(),"--minecraft-offhand-smoke")!=args.end();
    minecraftSmoke=minecraftOffhandSmoke||minecraftUiSmoke||minecraftModeSmoke||minecraftAttachSmoke||minecraftWorldSmoke||minecraftCompanionSmoke||std::find(args.begin(),args.end(),"--minecraft-smoke")!=args.end();
    workspaceSmoke=std::find(args.begin(),args.end(),"--workspace-smoke")!=args.end();
    terminalSmoke=std::find(args.begin(),args.end(),"--terminal-smoke")!=args.end();
    smoke = terminalSmoke || workspaceSmoke || minecraftSmoke || ultrakillSmoke || sandboxSmoke || eventSmoke || physicsSmoke || lightingPreview || (graphicsCapture&&!sessionTest) || std::find(args.begin(), args.end(), "--smoke") != args.end();
    if(smoke&&forceLegacy){gameSettings.width=1280;gameSettings.height=720;gameSettings.fullscreen=false;}
    if(smoke)if(const char* value=std::getenv("NC_TEST_SIZE")){
        int w=0,h=0;char trailing=0;
        if(std::sscanf(value,"%dx%d%c",&w,&h,&trailing)!=2||w<(renderSmoke?64:640)||h<(renderSmoke?64:360)||
           w>(workspaceSmoke?3840:1920)||h>(workspaceSmoke?2160:1080))
            throw std::runtime_error("NC_TEST_SIZE is outside this smoke test's supported resolution range");
        gameSettings.width=w;gameSettings.height=h;gameSettings.fullscreen=false;
    }
    if(renderSmoke&&forceLegacy)gameSettings.graphicsPreset="legacy";
    if (smoke) std::filesystem::remove(runtimeRoot / "smoke.ok");
    std::cout << "[BOOT] backend=" << doriax::ShaderPool::getSuggestedCliBackend() << " mode=trusted-development\n";
    doriax::Engine::onViewDestroyed.add("nc_release_view", releaseView);
    doriax::Engine::onShutdown.add("nc_shutdown", stopApp);
    doriax::Engine::onUpdate.add("nc_update", update);
#ifndef NC_DORIAX_LEGACY
    doriax::Engine::onPostUpdate.add("nc_model_reactions",[]{
        auto& app=currentApp();
        if(app&&app->view&&!failed)app->view->blendAnimatedModelPoses();
    });
#endif
    doriax::Engine::setUpdateTime(1.0f / 60.0f);
    doriax::Engine::onFixedUpdate.add("nc_fixed_player", [] {
        auto& app = currentApp();
        if (app && app->view && !failed) {
            try {
                app->updateWorld(0);
#ifdef _WIN32
                if (!mouseCaptured && app->client.workspace().active() && !app->view->minecraftAttached()) {
                    const bool carrying=app->client.workspace().carryControlsActive()&&!app->view->cameraDetached();
                    const auto mode=carrying?doriax::MouseMode::CONFINED:doriax::MouseMode::NORMAL;
                    if (doriax::Engine::getMouseMode()!=mode) doriax::Engine::setMouseMode(mode);
                }
#endif
                app->view->updateWorkspaceCarryLook(doriax::Engine::getUpdateTime());
                checked(app->client.fixedUpdate(doriax::Engine::getUpdateTime()));
                if(!app->client.minecraftBridge().snapshot().attached)app->world.beforePhysicsStep(doriax::Engine::getUpdateTime());
                app->view->fixedUpdatePlayer(doriax::Engine::getUpdateTime());
            }
            catch (const std::exception& e) { fail(e.what()); }
        }
    });
    doriax::Engine::onViewChanged.add("nc_render_scale",[]{
        const auto viewport=doriax::Engine::getViewRect();
        if(viewport.getWidth()>0&&viewport.getHeight()>0){
            using Scaling=doriax::Scaling;
            const auto fit=viewport.getWidth()*uiHeight>viewport.getHeight()*uiWidth
                ? Scaling::FITHEIGHT : Scaling::FITWIDTH;
            if(doriax::Engine::getScalingMode()!=fit){
                doriax::Engine::setScalingMode(fit);
                // Refresh camera and layout bounds for every layer after changing canvas axes.
                doriax::Engine::systemViewChanged();
                return;
            }
            diag::environment("viewport_pixels",std::to_string(int(viewport.getWidth()))+"x"+std::to_string(int(viewport.getHeight())));
            diag::environment("canvas_scale",std::to_string(double(viewport.getWidth())/doriax::Engine::getCanvasWidth()));
        }
        if(auto& app=currentApp();app&&app->view&&!failed)applyRenderScale(*app->view);
    });
    doriax::Engine::onDraw.add("nc_frame", [] {
        if(auto& app=currentApp();app&&app->view&&!failed)app->view->presentMinecraft(app->client.minecraftBridge());
        if (gameStarted) ++frames;
        if(gameStarted&&frames%600==0)checkLegacyLogSize();
        if(gameStarted&&(gameSettings.performance.frameLimit>0||gameSettings.performance.showFps)){
            using Clock=std::chrono::steady_clock;
            static Clock::time_point nextFrame, sampleStart;
            static std::uint64_t sampleFrame=0;
            auto now=Clock::now();
            const int limit=gameSettings.performance.frameLimit;
            if(limit>0){
                const auto period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0/limit));
                if(now<nextFrame){waitForFrameDeadline(nextFrame);now=Clock::now();}
                // Compensate normal scheduler jitter while limiting catch-up after a stall.
                nextFrame=std::max(nextFrame,now-period/8)+period;
            }
            if(gameSettings.performance.showFps){
                const double elapsed=std::chrono::duration<double>(now-sampleStart).count();
                if(elapsed>=.5){
                    if(sampleFrame>0)
                        if(auto& app=currentApp();app&&app->view&&!failed){
                            auto label=std::to_string(std::lround((frames-sampleFrame)/elapsed))+" FPS";
#ifndef NC_DORIAX_LEGACY
                            if(diag::debugging()){
                                const auto& stats=doriax::Engine::getFrameStats();
                                label+=" | "+std::to_string(stats.drawCalls)+" draws / "+std::to_string(stats.triangles)+" tris";
                            }
#endif
                            app->view->showLabel("engine.performance",{"fps",label,"top_right"});
                        }
                    sampleStart=now;
                    sampleFrame=frames;
                }
            }
        }
        if(gameStarted&&std::getenv("NC_NATIVE_SESSION_QA"))
            if(auto& app=currentApp();app)nc::nativeSessionMetrics().frame(app->world.entities().size());
        if(gameStarted&&std::getenv("NC_NATIVE_SESSION_QA")&&std::filesystem::exists(runtimeRoot/"native-qa-capture.request")){
            std::filesystem::remove(runtimeRoot/"native-qa-capture.request");nc::queueGraphicsCapture();
        }
        if(sessionTest&&graphicsCapture){if(frames==sessionTestFrames)nc::queueGraphicsCapture();return;}
        if(workspaceSmoke||terminalSmoke){auto& app=currentApp();if(workspaceStage==1&&!workspaceCapture&&frames>=workspaceFrame+4&&app&&app->view->ready()){workspaceCapture=true;nc::queueGraphicsCapture();}return;}
        if(renderSmoke){auto& app=currentApp();if(!renderQueued&&frames>=2&&app&&app->view->ready()){renderQueued=true;nc::queueGraphicsCapture();}return;}
        if(giTest){if(graphicsCapture&&giElapsed>13&&!giCaptureQueued){giCaptureQueued=true;nc::queueGraphicsCapture();}return;}
        if(previewReload||previewImpact){if(graphicsCapture&&previewShotFrame>=0&&previewShotAge>=(previewReload?.64:.18)&&!previewReloadCapture){previewReloadCapture=true;nc::queueGraphicsCapture();}return;}
        if (graphicsCapture && ((!previewFire&&frames==(previewSlide?118:previewKey.empty()?20:100))||(previewFire&&previewShotFrame>=0&&frames==previewShotFrame+2))) nc::queueGraphicsCapture();
    });
    doriax::Engine::onKeyDown.add("nc_key", keyDown);
    doriax::Engine::onKeyUp.add("nc_key_up", keyUp);
    doriax::Engine::onMouseMove.add("nc_mouse_look", mouseMove);
    doriax::Engine::onMouseScroll.add("nc_mouse_scroll",mouseScroll);
    auto bridgeButton=[](int button,float x,float y,int modifiers,bool down){auto& app=currentApp();if(!app||!app->view||failed)return;
        try{if(app->view->minecraftAttached()){
            // Keep the click's position ordered with its edge, including a menu
            // that opened between two 20 Hz snapshots or without mouse motion.
            app->client.minecraftBridge().command("mouse","absolute",x/doriax::Engine::getCanvasWidth(),y/doriax::Engine::getCanvasHeight());
            app->client.minecraftBridge().command("button",std::to_string(button),down?1:0,modifiers);
        }
        else if(app->client.workspace().active()){app->client.workspace().move(x,y);app->client.workspace().button(button,down);app->client.pumpEvents();}}
        catch(const std::exception& e){fail(e.what());}};
    doriax::Engine::onMouseDown.add("mc_down",[bridgeButton](int b,float x,float y,int m){bridgeButton(b,x,y,m,true);});
    doriax::Engine::onMouseUp.add("mc_up",[bridgeButton](int b,float x,float y,int m){bridgeButton(b,x,y,m,false);});
    doriax::Engine::onCharInput.add("mc_char",[](wchar_t ch){auto& app=currentApp();if(!app||!app->view||failed)return;try{if(app->view->minecraftAttached())app->client.minecraftBridge().command("char","",unsigned(ch));else if(app->client.workspace().active()){app->client.workspace().text(unsigned(ch));app->client.pumpEvents();}}catch(const std::exception& e){fail(e.what());}});
    doriax::Engine::onResume.add("mc_resume",[]{auto& app=currentApp();if(app)app->client.minecraftBridge().command("focus","",1);});
    doriax::Engine::onPause.add("mc_pause",[]{auto& app=currentApp();if(app){app->client.workspace().drop();app->client.workspace().cancelPointer();app->client.workspace().key(D_KEY_E,false);app->client.minecraftBridge().command("focus","",0);}});
    // init precedes native window creation: quit() has no window to close on a startup error.
    doriax::Engine::onViewLoaded.add("nc_window_ready", [] {
        if (failed) doriax::System::instance().quit();
        else if (gameStarted||gameStartRequested) {
            doriax::System::instance().setWindowTitle("NoContent | WASD: move | Space: jump | Shift: sprint | Ctrl: crouch | E: mod item | F: boost | Q: workspace | Esc: pause");
            doriax::System::instance().setWindowSize(gameSettings.width,gameSettings.height);
            if(gameSettings.fullscreen)doriax::System::instance().requestFullscreen();
#ifdef _WIN32
            EnumThreadWindows(GetCurrentThreadId(),observeWorkspaceMouse,0);
            if(sessionTest||terminalSmoke||workspaceSmoke){HWND h=FindWindowW(L"DoriaxGameWindow",nullptr);DWORD pid=0;GetWindowThreadProcessId(h,&pid);if(pid==GetCurrentProcessId()){ShowWindow(h,SW_RESTORE);SetForegroundWindow(h);}}
#endif
            setGameplayMouseCaptured(true);
        }
    });
    try {
        const auto parent=std::find(args.begin(),args.end(),"--launcher-pid");
        if(parent!=args.end()&&std::next(parent)!=args.end())launcherProcessId=static_cast<std::uint32_t>(std::stoul(*std::next(parent)));
        if (smoke) {
            gameStartRequested=true;
        } else {
            sessionStore=std::make_unique<nc::SessionStore>(nc::SessionStore::defaultRoot());
            try{gameSettings=sessionStore->settings();}catch(const std::exception& e){nc::reportError("NoContent",e.what());}
            nc::modLocalization::configure(std::filesystem::current_path(),gameSettings.language,gameSettings.modAutoTranslate);
            auto catalog=nc::ModRegistry::load(sessionModsRoot());
            if(launcherOnly)for(const auto& diagnostic:catalog.diagnostics)
                std::cerr<<"[MOD_ERROR] "<<nc::diagnosticJson(diagnostic)<<'\n';
            if(std::find(args.begin(),args.end(),"--launcher-smoke")!=args.end()) {
                nc::verifyLauncher(*sessionStore,catalog,sessionModsRoot(),executablePath,runtimeRoot/"launcher-qa");
                std::ofstream(runtimeRoot/"launcher-smoke.ok")<<"create edit settings language windows OK\n";std::exit(0);
            }
            const auto sessionArg=std::find(args.begin(),args.end(),"--session");
            if(sessionArg!=args.end()&&std::next(sessionArg)!=args.end())activeSession=sessionStore->read(*std::next(sessionArg));
            else if(sessionTest){nc::Session s;s.name="Session smoke";for(const auto& mod:catalog.ordered)s.mods.push_back(mod.id);s.room={20,6,24};s.worldType="custom";
                if(std::find(args.begin(),args.end(),"--open-room")!=args.end())s.room.ceiling=false;
                const auto sun=std::find(args.begin(),args.end(),"--sun-preset");if(sun!=args.end()&&std::next(sun)!=args.end())s.room.sunPreset=std::stoi(*std::next(sun));
                if(std::find(args.begin(),args.end(),"--world-smoke")!=args.end()){
                    std::vector<std::string> warnings;auto presets=nc::SessionStore::presets(catalog,warnings);if(presets.empty())throw std::runtime_error("No mod world fixture");
                    auto selected=presets.begin();const auto requested=std::find(args.begin(),args.end(),"--world-preset");
                    if(requested!=args.end()&&std::next(requested)!=args.end()){selected=std::find_if(presets.begin(),presets.end(),[&](const auto& p){return p.id==*std::next(requested);});if(selected==presets.end())throw std::runtime_error("Requested mod world fixture not found");}
                    s.mods={selected->owner};s.worldType="mod";s.worldPreset=selected->id;s.room=selected->room;
                }
                sessionStore->save(s);activeSession=s;gameSettings.fullscreen=false;gameSettings.width=960;gameSettings.height=540;
                if(const char* value=std::getenv("NC_TEST_SIZE")){
                    int w=0,h=0;char trailing=0;
                    if(std::sscanf(value,"%dx%d%c",&w,&h,&trailing)!=2||w<640||w>1920||h<360||h>1080)
                        throw std::runtime_error("NC_TEST_SIZE must be 640x360 .. 1920x1080");
                    gameSettings.width=w;gameSettings.height=h;
                }
            }
            else {activeSession=nc::runLauncher(*sessionStore,gameSettings,catalog,sessionModsRoot(),executablePath);if(activeSession)catalog=nc::ModRegistry::load(sessionModsRoot());}
            if(!activeSession){diag::log(Level::info,"CORE","launcher_closed");std::exit(0);}
            activeSession->mods=nc::SessionStore::resolveMods(catalog,activeSession->mods);
#ifndef _WIN32
            if(gameSettings.backend!="gl"){std::cout<<"[GRAPHICS] Vulkan is optional; this Linux distribution uses OpenGL\n";gameSettings.backend="gl";}
#endif
            const std::string currentBackend=doriax::ShaderPool::getSuggestedCliBackend()=="vulkan"?"vk":"gl";
            if((!sessionTest||handoffTest)&&gameSettings.backend!=currentBackend){if(!nc::launchExecutable(nc::backendExecutable(executablePath,gameSettings.backend),activeSession->id,handoffTest))throw std::runtime_error("Renderer restart failed");std::exit(0);}
#ifdef _WIN32
            _putenv_s("NC_VSYNC",gameSettings.vsync?"1":"0");
#else
            setenv("NC_VSYNC",gameSettings.vsync?"1":"0",1);
#endif
            std::cout<<"[DISPLAY] vsync="<<(gameSettings.vsync?"on":"off")<<" resolution="<<gameSettings.width<<'x'<<gameSettings.height<<'\n';
#ifdef _WIN32
            sessionLock=CreateFileW((sessionStore->directory(activeSession->id)/"session.lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(sessionLock==INVALID_HANDLE_VALUE)throw std::runtime_error("This session is already running or cannot be locked");
            if(gameSettings.fullscreen){DEVMODEW mode{};mode.dmSize=sizeof(mode);mode.dmPelsWidth=gameSettings.width;mode.dmPelsHeight=gameSettings.height;mode.dmFields=DM_PELSWIDTH|DM_PELSHEIGHT;
                if(ChangeDisplaySettingsW(&mode,CDS_FULLSCREEN)==DISP_CHANGE_SUCCESSFUL)displayModeChanged=true;
                else MessageBoxW(nullptr,L"Selected fullscreen resolution is unavailable. Using the current desktop resolution.",L"NoContent",MB_OK|MB_ICONWARNING);}
#else
            sessionLock=::open((sessionStore->directory(activeSession->id)/"session.lock").c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
            if(sessionLock<0||flock(sessionLock,LOCK_EX|LOCK_NB)!=0)throw std::runtime_error("This session is already running or cannot be locked");
#endif
            gameStartRequested=true;
        }
    } catch (const std::exception& e) { fail(e.what()); }
}
