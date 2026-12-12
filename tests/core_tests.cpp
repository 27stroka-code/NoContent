#include "server/ReplicationPhysics.h"
#include <chrono>
#include "server/World.h"
#include "server/ChunkGrid.h"
#include "mods/ModRegistry.h"
#include "client/ClientBridge.h"
#include "miniz.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <cmath>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
void rejectsManifest(const std::string& text, const std::string& expected) {
    try { nc::parseManifest(text); }
    catch (const std::exception& e) {
        check(std::string(e.what()).find(expected) != std::string::npos, e.what()); return;
    }
    throw std::runtime_error("invalid manifest accepted");
}
std::string manifest(const std::string& id, const std::string& deps = "[]",
                     const std::string& content = "[]") {
    return "{\"id\":\"" + id + "\",\"version\":\"0.1.0\",\"apiVersion\":1,\"dependencies\":"
        + deps + ",\"clientEntry\":\"client/main.lua\",\"content\":" + content + "}";
}
void makeZip(const std::filesystem::path& path,
             const std::vector<std::pair<std::string, std::string>>& entries) {
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_file(&archive, path.string().c_str(), 0))
        throw std::runtime_error("could not create test zip");
    for (const auto& entry : entries) {
        if (!mz_zip_writer_add_mem(&archive, entry.first.c_str(), entry.second.data(),
            entry.second.size(), MZ_BEST_SPEED)) {
            mz_zip_writer_end(&archive);
            throw std::runtime_error("could not add test zip entry");
        }
    }
    if (!mz_zip_writer_finalize_archive(&archive)) {
        mz_zip_writer_end(&archive);
        throw std::runtime_error("could not finalize test zip");
    }
    mz_zip_writer_end(&archive);
}
void expectLoadError(const std::filesystem::path& root, const std::string& expected) {
    try { nc::ModRegistry::load(root, true); }
    catch (const std::exception& e) {
        check(std::string(e.what()).find(expected) != std::string::npos, e.what()); return;
    }
    throw std::runtime_error("bad mod graph accepted");
}
}
static int benchmarkReplication(){
    using namespace nc;
    using namespace nc::replication;
    using Clock=std::chrono::steady_clock;
    PrefabRegistry registry;
    PhysicsProperties visual;visual.enabled=false;visual.colliders.clear();
    if(!registry.add({"bench.entity","Replication fixture",visual}).empty())return 1;
    for(const std::size_t count:{16u,256u,2048u}){
        World world(registry);
        std::vector<EntityMetadata> entities(count);
        for(std::size_t i=0;i<count;++i){
            entities[i].id=static_cast<EntityId>(i+1);
            entities[i].prefabId="bench.entity";
            entities[i].owner="bench";
        }
        world.restore(entities);
        Replica replica;
        double capture=0, apply=0;
        for(int i=0;i<100;++i){
            auto begin=Clock::now();
            Update update{world.captureReplication(),Scope::full,0,{}};
            const auto formed=Clock::now();
            if(replica.apply(update)!=ApplyResult::applied)return 1;
            const auto finished=Clock::now();
            capture+=std::chrono::duration<double,std::micro>(formed-begin).count();
            apply+=std::chrono::duration<double,std::micro>(finished-formed).count();
        }
        std::cout<<"[REPLICATION] entities="<<count<<" capture_us="<<capture/100<<" apply_us="<<apply/100
                 <<" current_entity_storage_bytes="<<replica.latest().entities.capacity()*sizeof(EntityState)<<'\n';
    }
    return 0;
}

int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--replication-benchmark")return benchmarkReplication();
    try {
        check(nc::chunkAt({0, 0, 0}).x == 0 && nc::chunkAt({7.999, 0, 7.999}).z == 0,
            "one 16 metre chunk contains the room interior");
        check(nc::chunkAt({8, 0, -8}).x == 1 && nc::chunkAt({8, 0, -8}).z == 0,
            "positive and negative chunk boundaries");
        check(nc::chunkAt({-8.001, 0, -24.001}).x == -1 && nc::chunkAt({-8.001, 0, -24.001}).z == -2,
            "negative coordinates use floor rather than truncation");
        nc::ChunkGrid chunks;
        check(chunks.visible({{4, 4}, {4, 4}}, {0, 0}) && !chunks.visible({{5, 0}, {5, 0}}, {0, 0}),
            "render radius in horizontal chunks");
        check(chunks.visible(nc::chunksOverlapping({71.5, 0, 0}, {72.5, 0, 0}), {0, 0}),
            "object crossing last visible chunk is retained");
        chunks.setRadius(0);
        check(chunks.visible({{0, 0}, {0, 0}}, {0, 0}) && !chunks.visible({{1, 0}, {1, 0}}, {0, 0}),
            "zero radius draws only the current chunk");
        check(chunks.visible({{1, 0}, {1, 0}}, {1, 0}), "camera entering another chunk changes visibility");
        bool invalidRadius = false;
        try { chunks.setRadius(-1); } catch (const std::invalid_argument&) { invalidRadius = true; }
        check(invalidRadius && chunks.radius() == 0, "invalid radius preserves setting");
        bool invalidChunkPosition = false;
        try { nc::chunkAt({std::numeric_limits<double>::infinity(), 0, 0}); }
        catch (const std::invalid_argument&) { invalidChunkPosition = true; }
        check(invalidChunkPosition, "chunk coordinate conversion rejects infinity");
        nc::PrefabRegistry registry;
        check(registry.add({"chair.stool", "Stool"}).empty(), "register");
        check(registry.add({"chair.stool", "Duplicate"}) == "duplicate_prefab", "duplicate");
        check(registry.find("chair.stool")->label == "Stool", "duplicate must not overwrite");
        check(registry.add({"bad", "Bad"}) == "invalid_prefab", "qualified prefab id");
        check(!nc::validId("chair..stool", true), "double dot");
        check(!nc::validId("Chair.stool", true), "case-sensitive contract");
        nc::World world(registry, 2);
        check(world.spawn({"missing.prefab", {}}).error == nc::SpawnError::unknownPrefab, "unknown");
        check(world.spawn({"chair.stool", {std::numeric_limits<double>::quiet_NaN(), 0, 0}}).error == nc::SpawnError::invalidPosition, "NaN");
        check(world.spawn({"chair.stool", {0, std::numeric_limits<double>::infinity(), 0}}).error == nc::SpawnError::invalidPosition, "infinity");
        check(world.spawn({"chair.stool", {0, 0, 1001}}).error == nc::SpawnError::invalidPosition, "bounds");
        check(nc::validPosition({0,2300,0}) && nc::validPosition({0,4096,0}), "vertical maps accepted");
        check(!nc::validPosition({0,4096.01,0}) && !nc::validPosition({0,-1000.01,0}), "vertical limits remain finite");
        const auto first = world.spawn({"chair.stool", {1000, 0, -1000}});
        const auto second = world.spawn({"chair.stool", {}});
        check(first.id == 1 && second.id == 2, "rejects do not allocate IDs");
        check(world.spawn({"chair.stool", {}}).error == nc::SpawnError::worldLimit, "world limit");
        const auto before=world.captureReplication();
        check(before.version==nc::replication::snapshotVersion && before.entities.size()==2 &&
              before.entities.front().id==first.id && before.entities.back().id==second.id,
              "replication capture uses stable entity IDs");
        check(world.shiftOrigin({1,0,-1}),"shift replication origin");
        const auto shifted=world.captureReplication();
        check(shifted.sequence>before.sequence && shifted.origin.x==1 &&
              shifted.entities.front().position.x==999 && before.entities.front().position.x==1000,
              "replication uses owned values and preserves coordinate frame");
        check(world.shiftOrigin({-1,0,1}),"restore test origin");
        auto copy = world.get(first.id);
        check(copy && copy->position.x == 1000, "metadata");
        copy->position.x = 20;
        check(world.get(first.id)->position.x == 1000, "metadata is a copy");
        check(world.remove(first.id) == nc::EntityError::none
            && world.remove(first.id) == nc::EntityError::unknownEntity, "remove once");
        check(!world.get(first.id), "removed id missing");
        const auto after=world.captureReplication();
        check(after.entities.size()==1 && after.entities.front().id==second.id &&
              before.entities.size()==2, "replication snapshot represents removal without rewriting old frames");
        check(world.spawn({"chair.stool", {}}).id == 3, "no ID reuse");

        {
            using namespace nc::replication;
            nc::World authority(registry);
            const auto one=authority.spawn({"chair.stool",{}});
            const auto two=authority.spawn({"chair.stool",{2,0,0}});
            auto full=authority.captureReplication();full.timestampUs=10;
            Replica receiver;
            check(receiver.apply({full})==ApplyResult::applied,"replica initial full snapshot");
            check(authority.setPosition(one.id,{4,0,0})==nc::EntityError::none,"move authority");
            auto changed=authority.captureReplication();changed.timestampUs=20;
            const auto patch=delta(full,changed);
            check(patch.state.entities.size()==1 && receiver.apply(patch)==ApplyResult::applied &&
                  receiver.sample(one.id,15)->position.x==2,"delta and independent presentation sampling");
            check(receiver.apply(patch)==ApplyResult::stale,"duplicate delta ignored");
            check(authority.remove(two.id)==nc::EntityError::none,"remove replicated entity");
            auto removed=authority.captureReplication();removed.timestampUs=30;
            check(authority.shiftOrigin({1,0,0}),"shift authoritative frame");
            auto rebased=authority.captureReplication();rebased.timestampUs=40;
            check(delta(removed,rebased).scope==Scope::full,"origin relocation forces keyframe");
            Replica delayed;
            check(delayed.apply({full})==ApplyResult::applied &&
                  delayed.apply(delta(changed,removed))==ApplyResult::needsFull &&
                  delayed.apply({rebased})==ApplyResult::applied &&
                  delayed.apply(patch)==ApplyResult::stale,"loss, recovery, out-of-order");
            check(delayed.latest().entities.size()==1 && delayed.latest().origin.x==1,
                  "keyframe removes missing ID and carries origin");
            auto invalid=rebased;invalid.sequence++;
            auto forged=full.entities.back();forged.position.x=std::numeric_limits<double>::quiet_NaN();
            invalid.entities.push_back(forged);
            check(delayed.apply({invalid})==ApplyResult::invalid &&
                  delayed.latest().sequence==rebased.sequence,"validate before mutating replica");
            invalid.entities.back()=full.entities.back();
            check(delayed.apply({invalid})==ApplyResult::invalid,"retired ID cannot be resurrected");
            auto selective=select(removed,{one.id});
            check(receiver.apply(selective)==ApplyResult::applied &&
                  receiver.latest().entities.size()==2,"partial absence cannot delete entities");
            const auto omitted=authority.spawn({"chair.stool",{3,0,0}});
            const auto visible=authority.spawn({"chair.stool",{4,0,0}});
            auto newest=authority.captureReplication();newest.timestampUs=60;
            check(delayed.apply(select(newest,{visible.id}))==ApplyResult::applied,"selection reveals one new ID");
            newest.sequence++;newest.timestampUs++;
            check(delayed.apply({newest})==ApplyResult::applied && delayed.sample(omitted.id,61).has_value(),
                  "full recovery may reveal an ID omitted from selection");
            check(authority.remove(omitted.id)==nc::EntityError::none &&
                  authority.remove(visible.id)==nc::EntityError::none,"clear selective test fixtures");
            PhysicsEventCursor cursor;
            cursor.advanceTo(3);
            nc::physics::InteractionResult event;event.kind="impact";event.sequence=3;
            check(!cursor.accept(event),"joining skips old physics effects");
            event.sequence=4;
            check(cursor.accept(event) && !cursor.accept(event),"each physics effect is played once");
            event.sequence=5;event.values["damage"]=std::numeric_limits<double>::quiet_NaN();
            check(!cursor.accept(event),"invalid physics metric rejected");
            const auto physics=capturePhysics(authority.physicsModels(),0,true);
            check(physics.frame.bodies.size()==1 && physics.frame.events.empty(),
                  "joining reuses current authoritative physics state");
        }

        nc::PhysicsProperties visualPhysics;
        visualPhysics.enabled = false;
        visualPhysics.colliders.clear();
        check(registry.add({"chair.visual", "Visual stool", visualPhysics}).empty(), "register visual-only prefab");
        nc::World largeWorld(registry);
        const auto reserved = largeWorld.spawn({"chair.stool", {}});
        check(bool(reserved), "create saved body");
        largeWorld.reserveSavedEntities({{reserved.id, true}});
        check(largeWorld.remove(reserved.id) == nc::EntityError::none, "park saved body");
        for (std::size_t count = 1; count < nc::metrics::maxSessionPhysicsBodies; ++count)
            check(bool(largeWorld.spawn({"chair.stool", {}})), "physical capacity above 64");
        check(largeWorld.spawn({"chair.stool", {}}).error == nc::SpawnError::physicsBodyLimit, "reserved body counts against physical budget");
        check(largeWorld.physicalSpawnSlots()==0 && largeWorld.physicalSpawnSlots(reserved.id+1)==1,
              "replacement preflight accounts for the released body");
        for (std::size_t count = nc::metrics::maxSessionPhysicsBodies; count < largeWorld.entityLimit(); ++count)
            check(bool(largeWorld.spawn({"chair.visual", {}})), "visual entities have their own capacity");
        check(largeWorld.spawn({"chair.visual", {}}).error == nc::SpawnError::worldLimit, "parked ID retains its world slot");
        largeWorld.reserveSavedEntities({});
        check(bool(largeWorld.spawn({"chair.stool", {}})), "released reservation frees a body and entity slot");

        check(nc::parseManifest(manifest("chair")).apiVersion == 1, "manifest");
        nc::PrefabRegistry massRegistry;
        nc::PhysicsProperties automatic;
        automatic.motion = nc::BodyMotion::dynamic;
        automatic.colliders = {{nc::ColliderShape::box, {}, {1, 2, 3}}};
        check(massRegistry.add({"mass.box", "Auto box", automatic}).empty()
            && massRegistry.find("mass.box")->physics.mass == 240, "default density 40 and box volume");
        automatic.density = 10;
        automatic.colliders = {{nc::ColliderShape::sphere, {}, {2, 2, 2}}};
        check(massRegistry.add({"mass.sphere", "Sphere", automatic}).empty()
            && std::abs(massRegistry.find("mass.sphere")->physics.mass - 40.0 / 3 * 3.141592653589793) < 0.00001,
            "sphere uses physical volume rather than AABB");
        automatic.colliders = {{nc::ColliderShape::cylinder, {}, {2, 3, 2}}};
        automatic.mass = 7;
        check(massRegistry.add({"mass.cylinder", "Exact cylinder", automatic}).empty()
            && massRegistry.find("mass.cylinder")->physics.mass == 7
            && std::abs(massRegistry.find("mass.cylinder")->physics.density - 7 / (3 * 3.141592653589793)) < 0.00001,
            "explicit mass takes precedence and scales density");
        automatic.mass = std::numeric_limits<double>::quiet_NaN();
        check(massRegistry.add({"mass.invalid", "Invalid", automatic}) == "invalid_physics", "NaN mass rejected");
        automatic.mass = 0;
        automatic.density = -1;
        check(massRegistry.add({"mass.invalid", "Invalid", automatic}) == "invalid_physics", "negative density rejected");
        automatic.density = 40;
        automatic.colliders[0].size.x = 0;
        check(massRegistry.add({"mass.invalid", "Invalid", automatic}) == "invalid_collider", "zero collider rejected");
        automatic.colliders.assign(11, nc::ColliderPart{});
        check(massRegistry.add({"mass.invalid", "Invalid", automatic}) == "invalid_physics", "backend shape capacity enforced");
        rejectsManifest("{", "invalid_manifest_json");
        rejectsManifest(manifest("../chair"), "invalid_mod_id");
        rejectsManifest(manifest("chair", "[\"chair\"]"), "invalid_dependency");
        rejectsManifest(manifest("chair", "[\"base\",\"base\"]"), "duplicate_id");
        auto text = manifest("chair");
        text.replace(text.find("\"apiVersion\":1"), 14, "\"apiVersion\":2");
        rejectsManifest(text, "unsupported_api_version");
        text = manifest("chair");
        text.replace(text.find("client/main.lua"), 15, "../main.lua");
        rejectsManifest(text, "unsupported_client_entry");

        // A unique fixture directory under this test's working directory; no user mods are edited.
        const auto fixture = std::filesystem::current_path() / "nc-test-fixtures" / "folder-mods";
        std::filesystem::create_directories(fixture / "a/client");
        std::filesystem::create_directories(fixture / "b/client");
        std::ofstream(fixture / "a/client/main.lua") << "-- fixture";
        std::ofstream(fixture / "b/client/main.lua") << "-- fixture";
        std::ofstream(fixture / "a/manifest.json") << manifest("a", "[\"missing\"]");
        std::ofstream(fixture / "b/manifest.json") << manifest("b");
        expectLoadError(fixture, "missing_dependency");
        std::ofstream(fixture / "a/manifest.json") << manifest("a", "[\"b\"]");
        std::ofstream(fixture / "b/manifest.json") << manifest("b", "[\"a\"]");
        expectLoadError(fixture, "dependency_cycle");
        std::ofstream(fixture / "b/manifest.json") << manifest("b");
        const auto ordered = nc::ModRegistry::load(fixture);
        check(ordered.ordered[0].id == "b" && ordered.ordered[1].id == "a", "dependency order");

        const auto zipRoot = fixture.parent_path() / "zip-mods";
        std::filesystem::create_directories(zipRoot);
        const auto packAPrefabs = R"({"pack_a.ball":{"label":"Packed ball","parts":[{"shape":"sphere","radius":0.2,"color":[1,1,1],"texture":"textures/ball.svg"}]}})";
        const std::string packedTexture = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"2\" height=\"2\"><circle cx=\"1\" cy=\"1\" r=\"1\"/></svg>";
        makeZip(zipRoot / "community-pack.zip", {
            {"pack_a/manifest.json", manifest("pack_a", "[]", "[\"pack_a.ball\"]")},
            {"pack_a/client/main.lua", "return {}"},
            {"pack_a/server/prefabs.json", packAPrefabs},
            {"pack_a/textures/ball.svg", packedTexture},
            {"pack_b/manifest.json", manifest("pack_b", "[\"pack_a\"]")},
            {"pack_b/client/main.lua", "return {}"}});
        makeZip(zipRoot / "solo.zip", {
            {"manifest.json", manifest("solo")},
            {"client/main.lua", "return {}"}});
        const auto packed = nc::ModRegistry::load(zipRoot);
        check(packed.ordered.size() == 3 && packed.ordered[0].id == "pack_a"
            && packed.ordered[1].id == "pack_b" && packed.ordered[2].id == "solo"
            && packed.visuals.at("pack_a.ball").files->readBytes("textures/ball.svg").size() == packedTexture.size(),
            "ZIP modpack, standalone ZIP, dependencies, and texture read");
        const auto badZipRoot = fixture.parent_path() / "bad-zip";
        std::filesystem::create_directories(badZipRoot);
        makeZip(badZipRoot / "unsafe.zip", {{"../escape.txt", "no"}});
        expectLoadError(badZipRoot, "zip_path_forbidden");

        const auto schemaRoot = fixture.parent_path() / "physics-schema";
        std::filesystem::create_directories(schemaRoot / "schema/client");
        std::filesystem::create_directories(schemaRoot / "schema/server");
        std::ofstream(schemaRoot / "schema/manifest.json") << manifest("schema", "[]", "[\"schema.body\"]");
        std::ofstream(schemaRoot / "schema/client/main.lua") << "return {}";
        auto recipe = [&](const std::string& physics) {
            std::ofstream(schemaRoot / "schema/server/prefabs.json")
                << "{\"schema.body\":{\"label\":\"Schema body\",\"parts\":[{\"shape\":\"box\",\"size\":[2,2,2]}],\"physics\":" << physics << "}}";
        };
        recipe(R"({"type":"kinematic","density":12,"colliders":[{"shape":"sphere","radius":0.5}]})");
        const auto colliderSchema = nc::ModRegistry::load(schemaRoot);
        const auto* configured = colliderSchema.prefabs.find("schema.body");
        check(configured->physics.motion == nc::BodyMotion::kinematic
            && configured->physics.colliders[0].shape == nc::ColliderShape::sphere
            && std::abs(configured->physics.mass - 2 * 3.141592653589793) < 0.00001
            && colliderSchema.visuals.at("schema.body").parts[0].shape == nc::VisualShape::box,
            "separate collision geometry controls volume, not visual AABB");
        recipe(R"({"type":"dynamic","mass":0})");
        expectLoadError(schemaRoot, "invalid_mass");
        recipe(R"({"type":"dynamic","density":0})");
        expectLoadError(schemaRoot, "invalid_physics");
        recipe(R"({"type":"dynamic","friction":2})");
        expectLoadError(schemaRoot, "invalid_physics");
        recipe(R"({"type":"dynamic","colliders":[]})");
        expectLoadError(schemaRoot, "collider_limit");

        const auto mods = nc::ModRegistry::load(NC_TEST_MODS);
        check(mods.ordered.size() >= 12 && mods.visuals.at("chair.stool").parts.size() == 5
            && mods.prefabs.find("physics.bouncy_ball")->physics.isDynamic()
            && mods.visuals.at("physics.bouncy_ball").parts[0].texture == "textures/ball.svg",
            "folder mods, data prefabs, and texture resource");
        nc::World luaWorld(mods.prefabs, 2);
        nc::ClientBridge bridge(luaWorld);
        check(bridge.runText(R"(
            assert(io == nil and os == nil and debug == nil and package == nil)
            assert(Scene == nil and Engine == nil and load == nil and loadfile == nil)
            assert(pcall == nil and xpcall == nil and coroutine == nil)
            local function rejected(expected, value, err) assert(value == nil and err == expected, tostring(err)) end
            rejected('invalid_arguments', nc.spawn({}))
            rejected('invalid_arguments', nc.spawn('chair.stool', '0', 0, 0))
            rejected('invalid_arguments', nc.spawn('chair.stool', 0))
            rejected('invalid_prefab_id', nc.spawn('chair.stool\0oops'))
            rejected('unknown_prefab', nc.spawn('missing.prefab'))
            rejected('invalid_position', nc.spawn('chair.stool', 0/0, 0, 0))
            rejected('invalid_position', nc.spawn('chair.stool', 0, math.huge, 0))
            rejected('invalid_entity_id', nc.remove(-1))
            rejected('invalid_entity_id', nc.remove(1.5))
            rejected('invalid_entity_id', nc.get_entity('1'))
            rejected('invalid_arguments', nc.list_spawnables(true))
            local catalog = assert(nc.list_spawnables())
            assert(catalog[1].id == 'chair.stool')
            local a, err = nc.spawn('chair.stool'); assert(a == 1 and err == nil)
            local metadata = assert(nc.get_entity(a)); metadata.position.x = 99
            assert(nc.get_entity(a).position.x == 0)
            assert(nc.spawn('chair.stool') == 2)
            rejected('world_limit', nc.spawn('chair.stool'))
            assert(nc.remove(a))
            rejected('unknown_entity', nc.get_entity(a))
            rejected('unknown_entity', nc.remove(a))
        )").empty(), "Lua argument validation and authority");
        check(bridge.runText("while true do end").find("instruction_limit") != std::string::npos, "instruction budget");
        check(bridge.runText("local x = 1").empty(), "VM recovers after script error");
        check(bridge.runText("error({})") == "lua_error_non_string", "non-string error");
        check(bridge.runText("this is not lua").size() > 0, "syntax error");
        check(bridge.runText("for i=1,129 do nc.list_spawnables() end").find("command_limit") != std::string::npos, "command quota is fatal even if script ignores results");
        // This world intentionally has a two-entity limit. Run the fixtures
        // used by the headless assertions, while catalog tests cover all manifests.
        for(const auto& id:{"chair","physics","your_ui"}){
            const auto mod=std::find_if(mods.ordered.begin(),mods.ordered.end(),[&](const auto& m){return m.id==id;});
            check(mod!=mods.ordered.end(),"headless Lua fixture available");
            check(bridge.loadMod(mod->id,*mod->files,mod->clientEntry,mod->dependencies,mod->capabilities,nc::validatedOptions(*mod)).empty(),"mod entry load");
        }
        check(bridge.runText("assert(physics == nil and chair == nil and your_ui == nil)").empty(),
            "mod environments are isolated");
        check(bridge.callAction("interact").empty(), "Lua action handles unavailable headless physics");
        check(std::none_of(luaWorld.entities().begin(), luaWorld.entities().end(),
            [](const auto& item) { return item.second.prefabId == "physics.bouncy_ball"; }),
            "no fake physics fallback in headless build");
        const auto ballResult = luaWorld.spawn({"physics.bouncy_ball", {0, 1, 0}, "physics"});
        check(static_cast<bool>(ballResult), "metadata-only dynamic entity");
        const auto ballId = ballResult.id;
        check(bridge.update(1.0 / 60.0).empty(), "Lua update callback");
        const auto crossMod = "local v,e=nc.get_entity(" + std::to_string(ballId)
            + "); assert(v==nil and e=='forbidden'); v,e=nc.remove(" + std::to_string(ballId)
            + "); assert(v==nil and e=='forbidden'); v,e=nc.set_velocity(" + std::to_string(ballId)
            + ",1,0,0); assert(v==nil and e=='forbidden'); v,e=nc.wake(" + std::to_string(ballId)
            + "); assert(v==nil and e=='forbidden')";
        check(bridge.runText(crossMod).empty(), "mod entity ownership enforced");
        check(luaWorld.applyImpulse(ballId, {0, 1, 0}, "other") == nc::EntityError::forbidden,
            "cross-mod physics command rejected");
        check(luaWorld.applyImpulse(ballId, {0, 1, 0}, "physics") == nc::EntityError::physicsUnavailable,
            "headless physics unavailable is explicit");
        luaWorld.update(1.0 / 60.0);
        check(luaWorld.get(ballId)->position.y == 1, "World does not simulate a second gravity source");
        std::cout << "PASS " << checks << " C++ checks plus Lua contract assertions\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n'; return 1;
    }
}
