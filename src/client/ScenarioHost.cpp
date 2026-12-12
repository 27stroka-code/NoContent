#include "ScenarioHost.h"
#include "server/World.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

#ifdef NC_SCENARIO_RUNTIME
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define WASM_RUNTIME_API_EXTERN
#include "wasm_export.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <future>
#include <random>
#include <vector>
#endif

namespace nc {
#ifdef NC_SCENARIO_RUNTIME
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
constexpr std::size_t maxModule = 256 * 1024;
constexpr std::size_t maxEntities = 64;

struct Handle {
    HANDLE value = nullptr;
    explicit Handle(HANDLE handle = nullptr) : value(handle) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

struct BuildDirectory {
    fs::path path;
    BuildDirectory() {
        std::random_device random;
        const auto root = fs::temp_directory_path();
        for (int i = 0; i < 5; ++i) {
            auto candidate = root / ("nc-scenario-" + std::to_string(random()) + "-" + std::to_string(random()));
            if (fs::create_directory(candidate)) { path = std::move(candidate); return; }
        }
        throw std::runtime_error("Failed to create the scenario build directory.");
    }
    ~BuildDirectory() { std::error_code ec; fs::remove_all(path, ec); }
};

struct BuildResult { std::vector<std::uint8_t> bytes; std::string diagnostic; };

std::wstring quote(const fs::path& path) {
    // Windows paths cannot contain quotes. None of these arguments ends in a slash.
    return L"\"" + path.native() + L"\"";
}

std::string compilerMessage(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::string message(8192, '\0');
    input.read(message.data(), static_cast<std::streamsize>(message.size()));
    message.resize(static_cast<std::size_t>(input.gcount()));
    return message.empty() ? "C++ compiler did not produce a module." : message;
}

BuildResult compile(const fs::path& tools, const std::string& source,
                    const std::shared_ptr<std::atomic_bool>& cancelled) {
    try {
        BuildDirectory build;
        const auto input = build.path / "scenario.cpp";
        const auto output = build.path / "scenario.wasm";
        const auto log = build.path / "compiler.log";
        if (!std::ofstream(input, std::ios::binary).write(source.data(), static_cast<std::streamsize>(source.size())))
            return {{}, "Could not write the scenario source snapshot."};
        fs::copy_file(tools / "nc_scenario.h", build.path / "nc_scenario.h");
        // Clang resolves user source and includes through these two file mappings.
        std::ofstream overlay(build.path / "inputs.json", std::ios::binary);
        overlay << R"json({
          "version": 0,
          "redirecting-with": "redirect-only",
          "use-external-names": false,
          "roots": [
            {"type":"file","name":"scenario.cpp","external-contents":"scenario.cpp"},
            {"type":"file","name":"nc_scenario.h","external-contents":"nc_scenario.h"}
          ]
        })json";
        overlay.close();
        if (!overlay) return {{}, "Could not write the compiler file manifest."};
        const auto compiler = tools / "zig" / "zig.exe";
        auto command = quote(compiler) + L" c++ -target wasm32-freestanding -std=c++17 -O1 "
            L"-g0 -nostdlib -nostdinc -ffreestanding -fno-exceptions -fno-rtti "
            L"-fno-threadsafe-statics -fno-use-cxa-atexit -fno-color-diagnostics "
            L"-ferror-limit=6 -ivfsoverlay inputs.json"
            L" -Wl,--no-entry -Wl,--export=nc_fixed_update -Wl,--max-memory=4194304 "
            L"scenario.cpp -o scenario.wasm";

        Handle job(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.JobMemoryLimit = 2ull * 1024 * 1024 * 1024;
        if (!job || !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return {{}, "Could not configure the compiler process."};

        SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        {
            Handle diagnostics(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                                           FILE_ATTRIBUTE_NORMAL, nullptr));
            Handle nullInput(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (!diagnostics || !nullInput) return {{}, "Could not open compiler diagnostics."};
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = nullInput.value;
            startup.hStdOutput = startup.hStdError = diagnostics.value;
            if (!CreateProcessW(compiler.c_str(), command.data(), nullptr, nullptr, TRUE,
                                CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, build.path.c_str(), &startup, &process))
                return {{}, "Could not start the C++ compiler."};
        }
        Handle worker(process.hProcess), thread(process.hThread);
        if (!AssignProcessToJobObject(job.value, worker.value) || ResumeThread(thread.value) == DWORD(-1)) {
            TerminateProcess(worker.value, 1);
            WaitForSingleObject(worker.value, 2000);
            return {{}, "Could not start the compiler job."};
        }
        const auto deadline = Clock::now() + std::chrono::seconds(35);
        while (WaitForSingleObject(worker.value, 30) == WAIT_TIMEOUT) {
            if (!cancelled->load() && Clock::now() < deadline) continue;
            TerminateJobObject(job.value, 1);
            WaitForSingleObject(worker.value, 2000);
            return {{}, cancelled->load() ? "Build cancelled." : "C++ compilation timed out."};
        }
        DWORD code = 1;
        if (!GetExitCodeProcess(worker.value, &code) || code != 0) return {{}, compilerMessage(log)};

        std::error_code ec;
        const auto size = fs::file_size(output, ec);
        if (ec || size < 8 || size > maxModule) return {{}, "Scenario module exceeds the allowed size or is unreadable."};
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        std::ifstream module(output, std::ios::binary);
        if (!module.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
            return {{}, "Could not read the compiled scenario."};
        return {std::move(bytes), {}};
    } catch (const std::exception& error) {
        return {{}, error.what()};
    }
}

// WAMR can invoke a start function during instantiation. Require the v1
// entry point instead, so every instruction executes with the per-step limit.
bool validSections(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < 8 || std::memcmp(bytes.data(), "\0asm\1\0\0\0", 8)) return false;
    std::size_t cursor = 8;
    while (cursor < bytes.size()) {
        const auto id = bytes[cursor++];
        std::uint64_t size = 0;
        unsigned shift = 0;
        for (;;) {
            if (cursor == bytes.size() || shift >= 35) return false;
            const auto b = bytes[cursor++];
            size |= std::uint64_t(b & 127u) << shift;
            if (!(b & 128u)) break;
            shift += 7;
        }
        if (id == 8 || size > bytes.size() - cursor) return false;
        cursor += static_cast<std::size_t>(size);
    }
    return true;
}

enum class Kind { Spawn, Move, Color, Impulse, Velocity, Remove, Face, Panel, Play, Stop };
struct Command {
    Kind kind;
    int id;
    Position value;
    std::array<char, 65> prefab{};
    int option = 0;
    std::vector<ScenarioRect> rectangles;
    std::vector<float> samples;
    Command() = default;
    Command(Kind type,int entity,Position parameters={}) : kind(type),id(entity),value(parameters) {}
};
struct Vm {
    std::string file;
    std::vector<std::uint8_t> bytes;
    wasm_module_t module = nullptr;
    wasm_module_inst_t instance = nullptr;
    wasm_exec_env_t exec = nullptr;
    wasm_function_inst_t tick = nullptr;
    Position player, view;
    const ScenarioMediaHost* media = nullptr;
    std::map<int, EntityId> entities;
    std::map<EntityId,unsigned> clicks;
    std::set<EntityId> interactivePanels;
    std::array<Command, 32> commands{};
    std::size_t count = 0, spawns = 0;
    bool queuedAudio = false;
    int next = 1;

    ~Vm() {
        if (exec) wasm_runtime_destroy_exec_env(exec);
        if (instance) wasm_runtime_deinstantiate(instance);
        if (module) wasm_runtime_unload(module);
    }
    void cleanup(World& world, const std::string& owner) {
        for (const auto& entity : entities) {
            if (media && media->erase) media->erase(entity.second);
            world.remove(entity.second, owner);
        }
        entities.clear();
    }
    std::string step(double dt, Position feet, Position look) {
        count = spawns = 0;
        queuedAudio = false;
        player = feet;
        view = look;
        wasm_runtime_set_instruction_count_limit(exec, 50000);
        wasm_val_t time{};
        time.kind = WASM_F64;
        time.of.f64 = dt;
        const bool succeeded=wasm_runtime_call_wasm_a(exec, tick, 0, nullptr, 1, &time);
        clicks.clear();
        if (!succeeded) {
            const auto* error = wasm_runtime_get_exception(instance);
            return error ? error : "Scenario execution failed.";
        }
        return {};
    }
    void apply(World& world, const std::string& owner, std::string& diagnostic) {
        for (std::size_t i = 0; i < count; ++i) {
            auto cmd = std::move(commands[i]);
            commands[i] = {};
            if (cmd.kind == Kind::Spawn) {
                auto spawned = world.spawn({cmd.prefab.data(), cmd.value, owner});
                if (spawned) entities.emplace(cmd.id, spawned.id);
                else diagnostic = std::string("Spawn ") + cmd.prefab.data() + ": " + errorName(spawned.error);
                continue;
            }
            auto entity = entities.find(cmd.id);
            if (entity == entities.end()) continue;
            auto error = EntityError::none;
            switch (cmd.kind) {
                case Kind::Spawn: break;
                case Kind::Move: error = world.setPosition(entity->second, cmd.value, owner); break;
                case Kind::Color: error = world.setColor(entity->second, {cmd.value.x, cmd.value.y, cmd.value.z}, owner); break;
                case Kind::Impulse: error = world.applyImpulse(entity->second, cmd.value, owner); break;
                case Kind::Velocity: error = world.setVelocity(entity->second, cmd.value, owner); break;
                case Kind::Remove:
                    if (media && media->erase) media->erase(entity->second);
                    interactivePanels.erase(entity->second);
                    error = world.remove(entity->second, owner);
                    entities.erase(entity);
                    break;
                case Kind::Face: {
                    const auto yaw = std::atan2(cmd.value.x,cmd.value.z) * .5;
                    error = world.setRotation(entity->second,{std::cos(yaw),0,std::sin(yaw),0},owner);
                    break;
                }
                case Kind::Panel:
                    if (!media || !media->rectangles || !media->rectangles(entity->second,cmd.option,cmd.rectangles))
                        diagnostic = "Could not draw the scenario panel.";
                    else if (cmd.option==0) {
                        if (cmd.rectangles.empty()) interactivePanels.erase(entity->second);
                        else interactivePanels.insert(entity->second);
                    }
                    break;
                case Kind::Play:
                    if (!media || !media->playPcm || !media->playPcm(entity->second,cmd.option,cmd.samples))
                        diagnostic = "Could not start synthesized audio.";
                    break;
                case Kind::Stop:
                    if (media && media->stop) media->stop(entity->second);
                    break;
            }
            if (error == EntityError::unknownEntity && cmd.kind != Kind::Remove) entities.erase(entity);
            if (error != EntityError::none) diagnostic = entityErrorName(error);
        }
    }
};

Vm& vm(wasm_exec_env_t exec) { return *static_cast<Vm*>(wasm_runtime_get_user_data(exec)); }

int spawnPrefab(wasm_exec_env_t exec, const char* name, std::uint32_t size, double x, double y, double z) {
    auto& state = vm(exec);
    if (!size || size > 64 || !validPosition({x,y,z}) ||
        state.count == state.commands.size() || state.entities.size() + state.spawns >= maxEntities ||
        state.next == 0x7fffffff) return 0;
    for (std::uint32_t i = 0; i < size; ++i) {
        const char c = name[i];
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '.') return 0;
    }
    auto& cmd = state.commands[state.count++];
    cmd = {Kind::Spawn, state.next++, {x,y,z}};
    std::memcpy(cmd.prefab.data(), name, size);
    ++state.spawns;
    return cmd.id;
}

double axisOf(Position p,int axis) {
    if (axis == 0) return p.x;
    if (axis == 1) return p.y;
    return axis == 2 ? p.z : 0.0;
}

double playerAxis(wasm_exec_env_t exec,int axis) { return axisOf(vm(exec).player,axis); }
double lookAxis(wasm_exec_env_t exec,int axis) { return axisOf(vm(exec).view,axis); }

int exists(wasm_exec_env_t exec, int id) { return vm(exec).entities.count(id) ? 1 : 0; }

template<Kind Action>
int queue(wasm_exec_env_t exec, int id, double x, double y, double z) {
    auto& state = vm(exec);
    if (id <= 0 || id >= state.next || state.count == state.commands.size() ||
        !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return 0;
    state.commands[state.count++] = {Action, id, {x,y,z}};
    return 1;
}

int removeEntity(wasm_exec_env_t exec, int id) { return queue<Kind::Remove>(exec, id, 0, 0, 0); }

int face(wasm_exec_env_t exec,int id,double x,double z) {
    if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x)>1 || std::abs(z)>1 ||
        x*x+z*z<.01) return 0;
    return queue<Kind::Face>(exec,id,x,0,z);
}

int clicked(wasm_exec_env_t exec,int handle) {
    auto& state=vm(exec);
    const auto entity=state.entities.find(handle);
    if (entity==state.entities.end()) return 0;
    const auto hit=state.clicks.find(entity->second);
    if (hit==state.clicks.end()) return 0;
    const auto count=hit->second;
    state.clicks.erase(hit);
    return static_cast<int>(count);
}

int drawPanel(wasm_exec_env_t exec,int handle,int layer,const void* buffer,std::uint32_t bytes) {
    auto& state=vm(exec);
    static_assert(sizeof(ScenarioRect)==20);
    const auto count=bytes/sizeof(ScenarioRect);
    if ((layer!=0 && layer!=1) || bytes%sizeof(ScenarioRect) || count>(layer==0?1024u:8u) ||
        handle<=0 || handle>=state.next || state.count==state.commands.size()) return 0;
    try {
        Command command(Kind::Panel,handle);
        command.option=layer;
        command.rectangles.resize(count);
        if (bytes) std::memcpy(command.rectangles.data(),buffer,bytes);
        for (const auto& rect:command.rectangles) {
            if (!(rect.left>=-8 && rect.right<=8 && rect.bottom>=-8 && rect.top<=8 &&
                  rect.left<rect.right && rect.bottom<rect.top && rect.rgb<=0xffffff)) return 0;
        }
        state.commands[state.count++]=std::move(command);
        return 1;
    } catch (...) { return 0; }
}

int playPcm(wasm_exec_env_t exec,int handle,int rate,const void* buffer,std::uint32_t bytes) {
    auto& state=vm(exec);
    const auto count=bytes/sizeof(float);
    if (state.queuedAudio || rate<16000 || rate>48000 || !count || bytes%sizeof(float) ||
        count>static_cast<unsigned>(rate)*8u || handle<=0 || handle>=state.next ||
        state.count==state.commands.size()) return 0;
    try {
        Command command(Kind::Play,handle);
        command.option=rate;
        command.samples.resize(count);
        std::memcpy(command.samples.data(),buffer,bytes);
        for (auto& sample:command.samples)
            sample=std::isfinite(sample)?std::clamp(sample,-.7f,.7f):0.f;
        state.commands[state.count++]=std::move(command);
        state.queuedAudio=true;
        return 1;
    } catch (...) { return 0; }
}

double pcmPosition(wasm_exec_env_t exec,int handle) {
    auto& state=vm(exec);
    const auto entity=state.entities.find(handle);
    return entity!=state.entities.end() && state.media && state.media->position ?
        state.media->position(entity->second) : -1.;
}

int pcmStop(wasm_exec_env_t exec,int handle) { return queue<Kind::Stop>(exec,handle,0,0,0); }

NativeSymbol natives[] = {
    {"spawn", reinterpret_cast<void*>(spawnPrefab), "(*~FFF)i", nullptr},
    {"player_axis", reinterpret_cast<void*>(playerAxis), "(i)F", nullptr},
    {"exists", reinterpret_cast<void*>(exists), "(i)i", nullptr},
    {"move", reinterpret_cast<void*>(queue<Kind::Move>), "(iFFF)i", nullptr},
    {"color", reinterpret_cast<void*>(queue<Kind::Color>), "(iFFF)i", nullptr},
    {"impulse", reinterpret_cast<void*>(queue<Kind::Impulse>), "(iFFF)i", nullptr},
    {"velocity", reinterpret_cast<void*>(queue<Kind::Velocity>), "(iFFF)i", nullptr},
    {"remove", reinterpret_cast<void*>(removeEntity), "(i)i", nullptr},
    {"look_axis", reinterpret_cast<void*>(lookAxis), "(i)F", nullptr},
    {"face", reinterpret_cast<void*>(face), "(iFF)i", nullptr},
    {"clicked", reinterpret_cast<void*>(clicked), "(i)i", nullptr},
    {"panel", reinterpret_cast<void*>(drawPanel), "(ii*~)i", nullptr},
    {"pcm_play", reinterpret_cast<void*>(playPcm), "(ii*~)i", nullptr},
    {"pcm_position", reinterpret_cast<void*>(pcmPosition), "(i)F", nullptr},
    {"pcm_stop", reinterpret_cast<void*>(pcmStop), "(i)i", nullptr},
};

bool ready() {
    static const bool initialized = wasm_runtime_init() &&
        wasm_runtime_register_natives("nc_v1", natives, sizeof(natives) / sizeof(natives[0]));
    return initialized;
}

std::string load(Vm& target) {
    if (!ready()) return "Could not initialize the scenario runtime.";
    if (!validSections(target.bytes)) return "Invalid scenario module or unexpected start function.";
    char error[512]{};
    target.module = wasm_runtime_load(target.bytes.data(), static_cast<std::uint32_t>(target.bytes.size()), error, sizeof(error));
    if (!target.module) return error;
    const auto imports = wasm_runtime_get_import_count(target.module);
    for (int i = 0; i < imports; ++i) {
        wasm_import_t item{};
        wasm_runtime_get_import_type(target.module, i, &item);
        if (item.kind != WASM_IMPORT_EXPORT_KIND_FUNC || !item.linked || std::strcmp(item.module_name, "nc_v1"))
            return "Scenario requested an import outside the NoContent v1 API.";
    }
    const auto exports = wasm_runtime_get_export_count(target.module);
    for (int i = 0; i < exports; ++i) {
        wasm_export_t item{};
        wasm_runtime_get_export_type(target.module, i, &item);
        if (std::strcmp(item.name, "memory") && std::strcmp(item.name, "nc_fixed_update"))
            return "Unexpected scenario export. Define only nc_fixed_update as an entry point.";
    }
    target.instance = wasm_runtime_instantiate(target.module, 64 * 1024, 0, error, sizeof(error));
    if (!target.instance) return error;
    target.tick = wasm_runtime_lookup_function(target.instance, "nc_fixed_update");
    if (!target.tick || wasm_func_get_param_count(target.tick,target.instance) != 1 ||
        wasm_func_get_result_count(target.tick,target.instance) != 0)
        return "Expected extern \"C\" void nc_fixed_update(double dt).";
    wasm_valkind_t parameter{};
    wasm_func_get_param_types(target.tick, target.instance, &parameter);
    if (parameter != WASM_F64) return "nc_fixed_update requires a double time step.";
    target.exec = wasm_runtime_create_exec_env(target.instance, 64 * 1024);
    if (!target.exec) return "Could not create the scenario execution context.";
    wasm_runtime_set_user_data(target.exec, &target);
    return {};
}
}
#endif

struct ScenarioHost::State {
    explicit State(World& value) : world(value) {}
    World& world;
    std::filesystem::path tools;
    std::string owner;
    ScenarioStatus status;
    const ScenarioMediaHost* media = nullptr;
#ifdef NC_SCENARIO_RUNTIME
    std::shared_ptr<std::atomic_bool> cancelled;
    std::future<BuildResult> build;
    std::unique_ptr<Vm> vm;
#endif
};

ScenarioHost::ScenarioHost(World& world) : state_(std::make_unique<State>(world)) {}
ScenarioHost::~ScenarioHost() {
#ifdef NC_SCENARIO_RUNTIME
    if (state_->cancelled) state_->cancelled->store(true);
#endif
}
void ScenarioHost::setTools(std::filesystem::path directory) { state_->tools = std::move(directory); }

bool ScenarioHost::available() const {
#ifdef NC_SCENARIO_RUNTIME
    std::error_code ec;
    return !state_->tools.empty() &&
        std::filesystem::is_regular_file(state_->tools / "zig" / "zig.exe", ec) &&
        std::filesystem::is_regular_file(state_->tools / "nc_scenario.h", ec);
#else
    return false;
#endif
}

std::string ScenarioHost::example(const std::string& name) const {
#ifdef NC_SCENARIO_RUNTIME
    if (!validId(name) || state_->tools.empty()) throw std::runtime_error("Invalid example name.");
    const auto path=state_->tools/"examples"/(name+".cpp");
    std::error_code ec;
    const auto size=std::filesystem::file_size(path,ec);
    if (ec || !size || size>128*1024) throw std::runtime_error("Example source is unavailable.");
    std::string text(static_cast<std::size_t>(size),'\0');
    if (!std::ifstream(path,std::ios::binary).read(text.data(),static_cast<std::streamsize>(text.size())))
        throw std::runtime_error("Could not read the example source.");
    return text;
#else
    (void)name;
    throw std::runtime_error("Scenario examples are unavailable in this build.");
#endif
}

std::string ScenarioHost::start(const std::string& owner, std::string file, std::string source) {
#ifdef NC_SCENARIO_RUNTIME
    auto& s = *state_;
    if (!available()) return "C++ compiler or scenario SDK is unavailable.";
    if (s.build.valid()) return "A scenario build is already in progress.";
    if (s.vm && s.owner != owner) return "Another mod has a running scenario.";
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    s.build = std::async(std::launch::async, compile, s.tools, std::move(source), cancelled);
    s.cancelled = std::move(cancelled);
    s.owner = owner;
    s.status.phase = "building";
    s.status.file = std::move(file);
    s.status.diagnostic.clear();
    return {};
#else
    (void)owner; (void)file; (void)source;
    return "C++ scenario runtime is unavailable in this build.";
#endif
}

bool ScenarioHost::stop(const std::string& owner) {
    auto& s = *state_;
    if (s.owner != owner) return false;
#ifdef NC_SCENARIO_RUNTIME
    if (s.cancelled) s.cancelled->store(true);
    if (s.vm) {
        s.vm->cleanup(s.world, s.owner);
        s.vm.reset();
    }
#endif
    s.status = {};
    return true;
}

const ScenarioStatus& ScenarioHost::status(const std::string& owner) const {
    static const ScenarioStatus idle;
    return state_->owner == owner ? state_->status : idle;
}

void ScenarioHost::eraseOwner(const std::string& owner) {
    if (stop(owner)) state_->owner.clear();
}

bool ScenarioHost::transient(EntityId id) const {
#ifdef NC_SCENARIO_RUNTIME
    if (state_->vm) {
        const auto& entities = state_->vm->entities;
        return std::any_of(entities.begin(), entities.end(), [id](const auto& e){return e.second == id;});
    }
#else
    (void)id;
#endif
    return false;
}

bool ScenarioHost::active() const {
#ifdef NC_SCENARIO_RUNTIME
    return state_->vm || state_->build.valid();
#else
    return false;
#endif
}

void ScenarioHost::setMediaHost(const ScenarioMediaHost* media) {
    state_->media=media;
#ifdef NC_SCENARIO_RUNTIME
    if (state_->vm) state_->vm->media=media;
#endif
}

bool ScenarioHost::worldClick(EntityId id) {
#ifdef NC_SCENARIO_RUNTIME
    auto* script=state_->vm.get();
    if (script && script->interactivePanels.count(id)) {
        auto& count=script->clicks[id];
        count=std::min(count+1,255u);
        return true;
    }
#else
    (void)id;
#endif
    return false;
}

void ScenarioHost::fixedUpdate(double dt, Position feet, Position look) {
#ifdef NC_SCENARIO_RUNTIME
    auto& s = *state_;
    if (s.build.valid() && s.build.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto result = s.build.get();
        const bool cancelled = s.cancelled->load();
        s.cancelled.reset();
        if (!cancelled) {
            std::string error = std::move(result.diagnostic);
            if (error.empty()) {
                auto candidate = std::make_unique<Vm>();
                candidate->bytes = std::move(result.bytes);
                candidate->file = s.status.file;
                candidate->media = s.media;
                error = load(*candidate);
                if (error.empty()) error = candidate->step(dt, feet, look);
                if (error.empty()) {
                    if (s.vm) s.vm->cleanup(s.world, s.owner);
                    s.vm = std::move(candidate);
                    s.status.phase = "running";
                    s.status.runningFile = s.vm->file;
                    s.status.ticks = 1;
                    s.vm->apply(s.world, s.owner, s.status.diagnostic);
                    return;
                }
            }
            s.status.phase = "error";
            s.status.diagnostic = std::move(error);
        }
    }
    if (s.vm) {
        for (auto it = s.vm->entities.begin(); it != s.vm->entities.end();) {
            if (!s.world.entities().count(it->second)) {
                if (s.media && s.media->erase) s.media->erase(it->second);
                s.vm->interactivePanels.erase(it->second);
                it = s.vm->entities.erase(it);
            } else ++it;
        }
        auto error = s.vm->step(dt, feet, look);
        if (!error.empty()) {
            s.vm->cleanup(s.world, s.owner);
            s.vm.reset();
            s.status.runningFile.clear();
            if (!s.build.valid()) s.status.phase = "error";
            s.status.diagnostic = std::move(error);
        } else {
            std::string diagnostic;
            s.vm->apply(s.world, s.owner, diagnostic);
            if (s.status.phase == "running" && !diagnostic.empty()) s.status.diagnostic = std::move(diagnostic);
            ++s.status.ticks;
        }
    }
#else
    (void)dt; (void)feet; (void)look;
#endif
}
}
