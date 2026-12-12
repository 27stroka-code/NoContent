#include "client/ClientBridge.h"
#include "diagnostics/Diagnostics.h"
#include "mods/ModRegistry.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include "miniz.h"
namespace {
int checks = 0;
void check(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
class Script final : public nc::ModFileSystem {
    std::string source_, text_;
public:
    explicit Script(std::string text) : source_("fixture/client"), text_(std::move(text)) {}
    bool exists(const std::string& path) const override { return path == "client/main.lua"; }
    std::vector<std::uint8_t> readBytes(const std::string&) const override { return {text_.begin(), text_.end()}; }
    std::vector<std::string> files() const override { return {"client/main.lua"}; }
    const std::string& source() const override { return source_; }
};
std::string load(nc::ClientBridge& bridge, const std::string& id, const std::string& source,
                 const std::vector<std::string>& deps = {}) {
    return bridge.loadMod(id, Script(source), "client/main.lua", deps);
}
std::string manifest(const std::string& id, const std::string& deps = "[]", const std::string& content = "[]") {
    return "{\"id\":\"" + id + "\",\"version\":\"0.1.0\",\"apiVersion\":1,\"dependencies\":" + deps
        + ",\"content\":" + content + ",\"clientEntry\":\"client/main.lua\"}";
}
void writeMod(const std::filesystem::path& root, const std::string& id,
              const std::string& deps = "[]", const std::string& content = "[]") {
    std::filesystem::create_directories(root / id / "client");
    std::ofstream(root / id / "manifest.json") << manifest(id, deps, content);
    std::ofstream(root / id / "client/main.lua") << "return {}";
}
void zip(const std::filesystem::path& path, const std::vector<std::pair<std::string,std::string>>& entries) {
    mz_zip_archive archive{};
    check(mz_zip_writer_init_file(&archive, path.string().c_str(), 0) != 0, "zip fixture create");
    for (const auto& entry : entries)
        check(mz_zip_writer_add_mem(&archive, entry.first.c_str(), entry.second.data(), entry.second.size(), MZ_BEST_SPEED) != 0,
            "zip fixture entry");
    check(mz_zip_writer_finalize_archive(&archive) != 0, "zip fixture finalize");
    mz_zip_writer_end(&archive);
}
class BrokenBackend final : public nc::PhysicsBackend {
public:
    void create(nc::EntityId, const nc::PhysicsProperties&, const nc::PhysicsState&) override { throw std::runtime_error("ENGINE_INVARIANT"); }
    void remove(nc::EntityId) override {}
    nc::PhysicsState read(nc::EntityId) const override { return {}; }
    void teleport(nc::EntityId,nc::Position) override {}
    void impulse(nc::EntityId,nc::Position) override {}
    void velocity(nc::EntityId,nc::Position) override {}
    void wake(nc::EntityId) override {}
};
}
int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--accessibility") {
            const auto files = std::filesystem::current_path() / "nc-accessibility-fixtures";
            std::filesystem::create_directories(files / "GameOfLife" / "client");
            std::filesystem::create_directories(files / "GameOfLife" / "server");
            std::ofstream(files / "GameOfLife/manifest.json") << R"({
                "id":"GameOfLife","name":"Клетки Конвея","version":"1.0.0","apiVersion":1,
                "capabilities":["materials"],"content":["GameOfLife.Cell"]})";
            std::ofstream(files / "GameOfLife/server/prefabs.json") << R"({
                "gameOfLife.Cell":{"label":"Ячейка","parts":[{"size":[0.8,0.1,0.8]}],
                "physics":{"motion":"static"}}})";
            std::ofstream(files / "GameOfLife/client/main.lua") << R"(
                assert(nc.materials.register({id='gameoflife:alive',visual={base_color={.8,.8,.8}}}))
                assert(nc.materials.register({id='gameoflife:dead',visual={base_color={.1,.1,.1}}}))
                assert(select('#', nc.spawn('missing.cell'))==2)
                local ids, state = {}, {}
                for y=1,5 do for x=1,5 do
                    local i=(y-1)*5+x
                    local result=table.pack(nc.spawn('GameOfLife.Cell',x,.05,y))
                    assert(result.n==1 and result[1],result[2])
                    local id=result[1]
                    ids[i]=id
                    state[i]=(y==3 and x>=2 and x<=4)
                    assert(nc.entity.set_material(id,state[i] and 'gameoflife:alive' or 'gameoflife:dead'))
                end end
                local bad, reason=nc.materials.register({id='gameoflife:typo',physics={dinsity=100}})
                assert(bad==nil and reason)
                local action=assert(nc.input.register_action('generation',{default_key='L'}))
                assert(nc.events.on(action,function(event)
                    if event.data.phase~='pressed' then return end
                    local nextState, changes = {}, 0
                    for y=1,5 do for x=1,5 do
                        local i=(y-1)*5+x
                        local neighbours=0
                        for dy=-1,1 do for dx=-1,1 do
                            if (dx~=0 or dy~=0) and x+dx>=1 and x+dx<=5 and y+dy>=1 and y+dy<=5
                               and state[(y+dy-1)*5+x+dx] then neighbours=neighbours+1 end
                        end end
                        nextState[i]=neighbours==3 or (state[i] and neighbours==2)
                        if nextState[i]~=state[i] then
                            changes=changes+1
                            assert(nc.entity.set_material(ids[i],nextState[i] and 'gameoflife:alive' or 'gameoflife:dead'))
                        end
                    end end
                    assert(changes==4)
                    print("Game of Life: four cells updated")
                    state=nextState
                end))
            )";
            const std::set<std::string> enabled{"gameoflife"};
            const auto registry = nc::ModRegistry::load(files, false, &enabled);
            check(registry.diagnostics.empty() && registry.ordered.size()==1,
                "mixed-case mod package, defaults and canonical selection");
            const auto& mod=registry.ordered.front();
            check(mod.id=="gameoflife" && mod.name==u8"Клетки Конвея", "display name remains UTF-8");
            const auto logRoot=files.parent_path()/"nc-accessibility-logs";
            nc::diagnostics::start({logRoot,{},"headless","qa",true});
            nc::World world(registry.prefabs);
            nc::ClientBridge bridge(world);
            check(bridge.loadMod(mod.id,*mod.files,mod.clientEntry,mod.dependencies,mod.capabilities).empty(),
                "declarative Lua entry without a return value");
            check(world.entities().size()==25, "twenty-five static cells");
            const auto initial=world.entities();
            bridge.keyEvent("L",true);bridge.keyEvent("L",false);
            check(bridge.isEnabled(mod.id), "first generation");
            unsigned changed=0;
            for (const auto& [id,before] : initial) {
                const auto after=world.get(id);
                check(after && after->physics.motion==nc::BodyMotion::staticBody, "stable static cell identity");
                if(after->material.id!=before.material.id)++changed;
            }
            check(changed==4 && world.entities().size()==25, "only changed cells receive another material");
            bridge.update(.016);
            bridge.keyEvent("L",true);bridge.keyEvent("L",false);
            check(bridge.isEnabled(mod.id), "second generation");
            for(const auto& [id,before]:initial)check(world.get(id)->material.id==before.material.id,"period two");
            check(!load(bridge,"bad_contract","return 123").empty() && bridge.isEnabled(mod.id),
                "invalid explicit return remains isolated");
            nc::diagnostics::stop();
            std::string logId;
            std::ifstream(logRoot/"latest-qa.txt") >> logId;
            std::ifstream events(logRoot/logId/"events.jsonl");
            const std::string log{std::istreambuf_iterator<char>(events),{}};
            check(log.find("did you mean physics.density?")!=std::string::npos
                && log.find("client/main.lua")!=std::string::npos, "typo diagnosed at Lua call site");

            const auto archiveRoot=files.parent_path()/"nc-accessibility-archive";
            std::filesystem::create_directories(archiveRoot);
            zip(archiveRoot/"bundle.ZIP", {
                {u8"Mods/Клетки Конвея/MANIFEST.JSON", R"({"id":"CAMEL","version":"1.0.0","apiVersion":1,"clientEntry":"Client\\Main.lua"})"},
                {u8"Mods/Клетки Конвея/Client/main.lua", "return {}"}});
            const auto archive=nc::ModRegistry::load(archiveRoot);
            check(archive.diagnostics.empty() && archive.ordered.size()==1 && archive.ordered.front().id=="camel",
                "Unicode archive paths and Windows separators resolve");
            std::cout << "PASS Game of Life " << checks << " checks\n";
            return 0;
        }

        const auto json = nc::diagnosticJson({"test", "entry", "runtime_error",
            std::string("Ошибка \"мода\"\n") + '\xff', "test.lua", "test"});
        check(json.find("Ошибка") != std::string::npos && json.find("\\\"мода\\\"") != std::string::npos
            && json.find("\\u000a") != std::string::npos, "diagnostics preserve UTF-8 and escape JSON controls");
        check(json.find("\\ufffd") != std::string::npos && json.find('\xff') == std::string::npos,
            "binary/truncated Lua error text cannot break JSONL UTF-8");
        nc::PrefabRegistry prefabs;
        check(prefabs.add({"test.box", "Fixture box"}).empty(), "fixture prefab");
        check(prefabs.add({"bad.box", "Bad provider box"}).empty(), "bad provider prefab");
        {
            nc::World world(prefabs);
            nc::ClientBridge bridge(world);
            check(load(bridge, "bad", "this is not valid Lua").size() > 0, "syntax rejected");
            check(!bridge.isEnabled("bad") && bridge.memoryUsed() == 0, "syntax VM reclaimed");
            check(bridge.diagnostics().back().type == "syntax_error"
                && bridge.diagnostics().back().stage == "entry" && bridge.diagnostics().back().line == 1,
                "syntax file/line/stage/type reported");
            check(load(bridge, "dependent", "error('MUST NOT RUN')", {"bad"}).find("missing_dependency") != std::string::npos,
                "failed mandatory dependency prevents entry");
            check(load(bridge, "healthy", "return {on_update=function() assert(nc.spawn('test.box')) end}").empty(),
                "independent load after syntax failure");
            check(bridge.update(.016).empty() && bridge.isEnabled("healthy") && world.entities().size() == 1,
                "healthy update after syntax failure");
        }
        {
            nc::World world(prefabs);
            nc::ClientBridge bridge(world);
            check(load(bridge, "poison", R"(
                assert(getmetatable(_G) == nil and _G._G == _G)
                shared_marker = 'owned'; math.abs = function() return -99 end
                getmetatable('').__index.sub = function() return 'broken' end
                nc.get_entity = function() return 'broken' end
                return {}
            )").empty(), "own VM mutation allowed");
            check(load(bridge, "healthy", R"(
                assert(shared_marker == nil and math.abs(-5) == 5 and ('abcd'):sub(1,2) == 'ab')
                assert(io == nil and os == nil and debug == nil and package == nil and require == nil)
                assert(load == nil and dofile == nil and loadfile == nil and coroutine == nil and pcall == nil)
                assert(type(nc.get_entity) == 'function')
                return {on_action=function() assert(nc.spawn('test.box')) end}
            )").empty(), "global/library/string-metatable/API isolation");
            bridge.callAction("interact");
            check(world.entities().size() == 1, "other VM not poisoned");
        }
        {
            nc::World world(prefabs);
            nc::ClientBridge bridge(world);
            check(load(bridge, "bad", R"(
                local n=0
                return {on_start=function() assert(nc.spawn('bad.box')) end,
                    on_update=function() n=n+1; if n==2 then error('BROKEN_UPDATE') end end}
            )").empty(), "runtime mod starts");
            check(load(bridge, "dependent", R"(
                return {on_start=function() assert(nc.spawn('test.box')) end,
                    on_update=function() assert(nc.spawn('test.box')) end}
            )", {"bad"}).empty(), "dependent starts");
            check(load(bridge, "transitive", "return {on_start=function() assert(nc.spawn('test.box')) end}", {"dependent"}).empty(),
                "transitive dependency starts");
            check(load(bridge, "healthy", R"(
                local id
                return {on_start=function() id=assert(nc.spawn('test.box')); assert(nc.spawn('bad.box')) end,
                    on_update=function() local e=assert(nc.get_entity(id)); assert(nc.set_position(id,e.position.x+1,0,0)) end,
                    on_action=function() assert(nc.set_color(id,.2,.3,.4)) end}
            )").empty(), "independent owns separate entities and provider content");
            bridge.update(.016);
            check(world.entities().size() == 6, "first callbacks ran");
            bridge.update(.016);
            check(!bridge.isEnabled("bad") && !bridge.isEnabled("dependent") && !bridge.isEnabled("transitive")
                && bridge.isEnabled("healthy") && world.entities().size() == 1, "transitive retirement and resource cleanup");
            check(world.entities().begin()->second.position.x == 2, "healthy callback runs in failed frame");
            check(world.spawn({"bad.box", {}, "healthy"}).error == nc::SpawnError::unavailablePrefab,
                "disabled provider cannot be spawned");
            bridge.callAction("interact");
            check(world.entities().begin()->second.color[0] == .2, "healthy action still runs");
            check(bridge.diagnostics().size() == 3, "one structured record per disabled mod");
            bridge.disableMod("healthy", "manual", "disabled", "test");
            check(world.entities().empty() && bridge.memoryUsed() == 0, "all memory and entities reclaimed");
        }
        const std::vector<std::pair<std::string,std::string>> failures = {
            {"script_size", std::string(64 * 1024 + 1, ' ')},
            {"initialize_runtime", "error('ENTRY_FAILURE')"},
            {"on_start", "return {on_start=function() nc.spawn('test.box'); error('START_FAILURE') end}"},
            {"on_action", "return {on_start=function() nc.spawn('test.box') end,on_action=function() error('ACTION_FAILURE') end}"},
            {"instructions", "return {on_start=function() while true do end end}"},
            {"commands", "return {on_start=function() for i=1,129 do nc.list_spawnables() end end}"},
            {"memory", "return {on_start=function() local x=string.rep('x',16*1024*1024) end}"},
            {"table_memory", "return {on_start=function() local t={} for i=1,100000 do t[i]={i,i,i} end end}"},
            {"log", "return {on_start=function() print(string.rep('x',4096)) end}"},
            {"gc", "return setmetatable({}, {__gc=function() while true do end end})"},
            {"late_gc", "local mt={} local a=setmetatable({},mt); mt.__gc=function() while true do end end; return setmetatable(a,mt)"},
            {"close", "return setmetatable({}, {__close=function() while true do end end})"},
            {"contract", "return {on_start=123}"},
            {"lookup", "return setmetatable({}, {__index=function() while true do end end})"},
            {"non_string", "return {on_update=function() error({}) end}"},
            {"reply_memory", "return {on_start=function() local t={} for i=1,128 do t[i]=nc.list_spawnables() end end}"}
        };
        for (const auto& test : failures) {
            nc::World world(prefabs);
            nc::LuaLimits limits;
            if (test.first == "table_memory") limits.memoryBytes = 64 * 1024;
            // The current Lua API tables alone use about 35 KiB. Leave enough
            // space for both mods to start and still exhaust the retained replies.
            if (test.first == "reply_memory") limits.memoryBytes = 48 * 1024;
            nc::ClientBridge bridge(world, limits);
            check(load(bridge, "healthy", "return {on_update=function() assert(nc.spawn('test.box')) end}").empty(), "limit fixture healthy starts");
            load(bridge, "bad", test.second);
            bridge.callAction("interact");
            bridge.update(.016);
            if (test.first == "lookup") check(bridge.isEnabled("bad"), "callback lookup ignores hostile __index");
            else {
                check(!bridge.isEnabled("bad") && !bridge.diagnostics().empty(), test.first.c_str());
                if (test.first == "memory" || test.first == "table_memory" || test.first == "reply_memory")
                    check(bridge.diagnostics().back().type == "memory_limit", "allocator failure classified");
            }
            check(bridge.isEnabled("healthy") && world.entities().size() == 1, "healthy continues after each failure");
        }
        for (std::size_t cap : {std::size_t(1), std::size_t(12000)}) {
            nc::World world(prefabs);
            nc::LuaLimits limits; limits.memoryBytes = cap;
            nc::ClientBridge bridge(world, limits);
            check(!load(bridge, "bad", "return {}").empty() && bridge.memoryUsed() == 0,
                "allocation failure during state/bootstrap is protected and fully reclaimed");
            check(bridge.diagnostics().back().type == "memory_limit", "bootstrap allocator diagnostic");
        }
        {
            nc::World world(prefabs);
            nc::LuaLimits limits; limits.instructions = 2000000000;
            nc::ClientBridge bridge(world, limits);
            check(!load(bridge, "slow", "return {on_start=function() while true do end end}").empty(), "elapsed time limit stops Lua loop");
            check(bridge.diagnostics().back().type == "time_limit" && bridge.memoryUsed() == 0,
                "time limit classified and VM reclaimed");
        }
        {
            nc::World world(prefabs);
            nc::ClientBridge bridge(world);
            load(bridge, "bad", "return {on_start=function() error('instruction_limit') end}");
            check(bridge.diagnostics().back().type == "runtime_error", "mod text cannot spoof quota type");
            const auto count = bridge.diagnostics().size();
            bridge.disableMod("bad", "manual", "disabled", "again");
            check(bridge.diagnostics().size() == count && bridge.memoryUsed() == 0, "retirement is idempotent");
        }
        {
            nc::World world(prefabs);
            nc::LuaLimits limits; limits.totalMemoryBytes = 80 * 1024;
            nc::ClientBridge bridge(world, limits);
            bool denied = false;
            for (char c='a'; c<='z'; ++c) {
                if (!load(bridge, std::string("mod") + c, "return {}").empty()) { denied = true; break; }
            }
            check(denied && bridge.isEnabled("moda") && bridge.memoryUsed() <= limits.totalMemoryBytes,
                "aggregate memory cap affects new offender, not prior independent states");
            check(bridge.update(.016).empty() && bridge.isEnabled("moda"), "aggregate limit recovers");
        }
        const auto root = std::filesystem::current_path() / "nc-stage-II-fixtures";
        {
            BrokenBackend backend;
            nc::World world(prefabs);
            world.attachPhysics(backend);
            nc::ClientBridge bridge(world);
            bool critical = false;
            try { load(bridge, "bad", "return {on_start=function() nc.spawn('test.box') end}"); }
            catch (const std::runtime_error& e) { critical = std::string(e.what()) == "ENGINE_INVARIANT"; }
            check(critical && world.entities().empty() && bridge.diagnostics().empty(),
                "engine invariants remain fatal and cannot masquerade as isolated mod errors");
            world.detachPhysics();
        }
        {
            const auto files = root / "archives";
            writeMod(files,"healthy");
            writeMod(files,"broken"); // Independent ID equal to a malformed archive's filename.
            writeMod(files,"dependent","[\"pack_bad\"]");
            std::ofstream(files / "broken.zip",std::ios::binary) << "broken archive";
            zip(files / "pack.zip", {{"pack_bad/manifest.json","invalid json"},
                {"pack_bad/client/main.lua","return {}"}, {"pack_ok/manifest.json",manifest("pack_ok")},
                {"pack_ok/client/main.lua","return {}"}});
            const auto registry = nc::ModRegistry::load(files);
            check(registry.ordered.size() == 3 && registry.diagnostics.size() == 3,
                "bad ZIP container and bad mod inside valid pack leave independent pack/folder mods usable");
        }
        {
            const auto files = root / "duplicates";
            writeMod(files,"dupe"); writeMod(files,"dependent","[\"dupe\"]"); writeMod(files,"healthy");
            zip(files / "dupe.zip", {{"manifest.json",manifest("DUPE")},{"client/main.lua","return {}"}});
            const auto registry = nc::ModRegistry::load(files);
            check(registry.ordered.size() == 1 && registry.ordered[0].id == "healthy" && registry.diagnostics.size() == 2,
                "both duplicate sources and their consumer are rejected deterministically");
        }
        {
            const auto files = root / "container-label";
            writeMod(files,"healthy");
            writeMod(files,"different_folder");
            std::ofstream(files/"healthy/manifest.json") << "invalid json";
            std::ofstream(files/"different_folder/manifest.json") << manifest("healthy");
            const auto registry=nc::ModRegistry::load(files);
            check(registry.ordered.size()==1 && registry.ordered.front().id=="healthy"
                && registry.diagnostics.size()==1, "an invalid filename guess does not claim a mod ID");
        }
        {
            const auto files = root / "mixed";
            writeMod(files,"bad", "[]", "[\"bad.first\",\"bad.last\"]");
            std::filesystem::create_directories(files / "bad/server");
            std::ofstream(files / "bad/server/prefabs.json") << R"({
                "bad.first":{"label":"valid first","parts":[{"size":[1,1,1]}]},
                "bad.last":{"label":"invalid last","parts":[{"size":[0,1,1]}]}})";
            writeMod(files,"dependent","[\"bad\"]");
            writeMod(files,"healthy");
            writeMod(files,"broken");
            std::ofstream(files / "broken/manifest.json") << "invalid json";
            const auto registry = nc::ModRegistry::load(files);
            check(registry.ordered.size() == 1 && registry.ordered[0].id == "healthy", "mixed malformed manifests and prefab failures isolated");
            check(!registry.prefabs.find("bad.first") && registry.visuals.empty(), "no partial prefab commit");
            check(registry.diagnostics.size() == 3, "loader diagnoses root failures and dependents");
        }
        {
            const auto files = root / "cycles";
            writeMod(files,"a","[\"b\"]"); writeMod(files,"b","[\"a\"]");
            writeMod(files,"c","[\"a\"]"); writeMod(files,"healthy");
            const auto registry = nc::ModRegistry::load(files);
            check(registry.ordered.size() == 1 && registry.ordered[0].id == "healthy" && registry.diagnostics.size() == 3,
                "cycle and consumers disabled; independent graph loads");
        }
        std::cout << "PASS stage_II " << checks << " isolation/failure/resource/memory checks\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL stage_II: " << e.what() << '\n'; return 1; }
}
