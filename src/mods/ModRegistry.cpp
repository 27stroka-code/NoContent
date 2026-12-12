#include "ModRegistry.h"
#include "json.hpp"
#include "diagnostics/Diagnostics.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <regex>
#include <set>
#include <stdexcept>
#include <fstream>
#include <sstream>

namespace nc {
namespace {
using Json = nlohmann::json;
constexpr std::size_t maxMods = 64;

void require(bool condition, const std::string& error) {
    if (!condition) throw std::runtime_error(error);
}
std::string readText(const ModFileSystem& files, const std::string& path,
                     std::size_t limit = 64 * 1024) {
    auto bytes = files.readBytes(path);
    require(bytes.size() <= limit, "file_limit: " + path);
    return {bytes.begin(), bytes.end()};
}
void unique(const std::vector<std::string>& ids) {
    require(std::set<std::string>(ids.begin(), ids.end()).size() == ids.size(), "duplicate_id");
}
Position position(const Json& value) {
    require(value.is_array() && value.size() == 3, "invalid_vector");
    for (const auto& n : value) require(n.is_number(), "invalid_vector_number");
    Position p{value[0].get<double>(), value[1].get<double>(), value[2].get<double>()};
    require(validPosition(p), "invalid_vector");
    return p;
}
bool safeResourcePath(const std::string& path,const char* prefix="textures/") {
    if (path.rfind(prefix, 0) != 0 || path.find('\\') != std::string::npos
        || path.find(':') != std::string::npos || path.empty()) return false;
    std::size_t begin = 0;
    while (begin < path.size()) {
        const auto end = path.find('/', begin);
        const auto part = path.substr(begin, end == std::string::npos ? end : end - begin);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return true;
}
VisualPart parseVisualPart(const Json& item, const ModFileSystem& files, bool collision = false) {
    require(item.is_object(), "invalid_visual_part");
    VisualPart part;
    const std::string kind = item.value("shape", std::string("box"));
    if (kind == "box") {
        part.shape = VisualShape::box;
        part.size = position(item.at("size"));
        require(part.size.x > 0 && part.size.y > 0 && part.size.z > 0, "invalid_box_size");
    } else if (kind == "sphere") {
        part.shape = VisualShape::sphere;
        const double radius = item.at("radius").get<double>();
        require(std::isfinite(radius) && radius > 0 && radius <= 10, "invalid_sphere_radius");
        part.size = {radius * 2, radius * 2, radius * 2};
    } else if (kind == "cylinder") {
        part.shape = VisualShape::cylinder;
        const double radius = item.at("radius").get<double>();
        const double height = item.at("height").get<double>();
        require(std::isfinite(radius) && radius > 0 && radius <= 10
            && std::isfinite(height) && height > 0 && height <= 20, "invalid_cylinder_size");
        part.size = {radius * 2, height, radius * 2};
    } else throw std::runtime_error("unsupported_visual_shape: " + kind);

    if (item.contains("offset")) part.offset = position(item.at("offset"));
    const auto color = position(item.value("color", Json::array({1, 1, 1})));
    require(color.x >= 0 && color.x <= 1 && color.y >= 0 && color.y <= 1
        && color.z >= 0 && color.z <= 1, "invalid_visual_color");
    part.color = {static_cast<float>(color.x), static_cast<float>(color.y), static_cast<float>(color.z)};
    require(!collision || !item.contains("texture"), "collider_texture_forbidden");
    if (item.contains("texture")) {
        part.texture = item.at("texture").get<std::string>();
        std::replace(part.texture.begin(), part.texture.end(), '\\', '/');
        require(safeResourcePath(part.texture), "invalid_texture_path");
        require(files.exists(part.texture), "missing_texture: " + part.texture);
    }
    return part;
}

void parsePrefabs(ModRegistry& result, const ModManifest& mod) {
    if(mod.files->exists("ui/hud.json"))readHudLayout(*mod.files,"ui/hud.json");
    if (mod.content.empty()) return;
    const std::string path = mod.files->exists("server/prefabs.json")
        ? "server/prefabs.json" : "prefabs.json";
    const auto data = Json::parse(readText(*mod.files, path, 2*1024*1024));
    require(data.is_object() && data.size() == mod.content.size(), "content_recipe_mismatch");
    std::map<std::string, const Json*> recipes;
    for (auto it=data.begin(); it!=data.end(); ++it)
        require(recipes.emplace(canonicalId(it.key()), &it.value()).second, "duplicate_content_recipe: " + it.key());
    std::map<std::string,std::shared_ptr<ViewModelResource>> modelResources;
    for (const auto& id : mod.content) {
        const auto entry = recipes.find(id);
        require(entry != recipes.end(), "missing_content_recipe: " + id);
        const auto& recipe = *entry->second;
        require(recipe.is_object(), "invalid_content_recipe: " + id);
        std::vector<VisualPart> parts;
        if (recipe.contains("parts")) {
            const auto& definitions = recipe.at("parts");
            require(definitions.is_array() && !definitions.empty() && definitions.size() <= 16,
                "visual_part_limit");
            for (const auto& item : definitions) parts.push_back(parseVisualPart(item, *mod.files));
        } else {
            const auto& boxes = recipe.at("boxes");
            require(boxes.is_array() && !boxes.empty() && boxes.size() <= 16, "box_limit");
            for (const auto& item : boxes) parts.push_back(parseVisualPart(item, *mod.files));
        }

        PhysicsProperties physics;
        physics.colliders.clear();
        auto addCollider = [&](const VisualPart& part) {
            const auto shape = part.shape == VisualShape::box ? ColliderShape::box
                : part.shape == VisualShape::sphere ? ColliderShape::sphere : ColliderShape::cylinder;
            physics.colliders.push_back({shape, part.offset, part.size});
        };
        bool explicitColliders = false;
        if (recipe.contains("physics")) {
            const auto& config = recipe.at("physics");
            require(config.is_object(), "invalid_physics_config");
            physics.enabled = config.value("enabled", true);
            require(physics.enabled || (std::find(mod.capabilities.begin(), mod.capabilities.end(), "visual_only_prefabs") != mod.capabilities.end()
                    && !config.contains("colliders")
                    && !config.contains("mass")), "invalid_visual_only_prefab");
            const auto type = config.value("type", std::string("static"));
            require(type == "static" || type == "dynamic" || type == "kinematic", "unsupported_physics_type");
            physics.motion = type == "dynamic" ? BodyMotion::dynamic
                : type == "kinematic" ? BodyMotion::kinematic : BodyMotion::staticBody;
            physics.mass = config.value("mass", 0.0);
            if(config.contains("mass")&&(!std::isfinite(physics.mass)||physics.mass<=0))
                throw std::runtime_error("invalid_mass: received="+std::to_string(physics.mass)+" kg; expected finite mass > 0 kg");
            physics.density = config.value("density", 40.0);
            physics.gravity = config.value("gravity", 1.0);
            physics.restitution = config.value("restitution", 0.45);
            physics.friction = config.value("friction", 0.5);
            physics.allowSleeping = config.value("allowSleeping", true);
            if (config.contains("colliders")) {
                const auto& colliders = config.at("colliders");
                require(colliders.is_array() && !colliders.empty() && colliders.size() <= 10, "collider_limit");
                for (const auto& item : colliders) {
                    if(item.value("shape",std::string("box"))=="convex_prism"){
                        ColliderPart part;part.shape=ColliderShape::convexPrism;part.size=position(item.at("size"));
                        if(item.contains("offset"))part.offset=position(item.at("offset"));
                        const auto& points=item.at("polygon");require(points.is_array()&&points.size()>=3&&points.size()<=32,"prism_polygon_limit");
                        for(const auto& point:points)part.polygon.push_back(position(point));
                        physics.colliders.push_back(std::move(part));
                    } else if (item.value("shape",std::string("box"))=="capsule" ||
                               item.value("shape",std::string("box"))=="convex_hull") {
                        require(std::find(mod.capabilities.begin(), mod.capabilities.end(), "authored_colliders") != mod.capabilities.end(),
                                "authored_colliders_capability_required");
                        ColliderPart part;
                        part.shape=item.at("shape")=="capsule"?ColliderShape::capsule:ColliderShape::convexHull;
                        part.size=position(item.at("size"));
                        if(item.contains("offset"))part.offset=position(item.at("offset"));
                        if(part.shape==ColliderShape::convexHull){
                            const auto& points=item.at("vertices");
                            require(points.is_array()&&points.size()>=4&&points.size()<=256,"hull_vertex_limit");
                            for(const auto& point:points)part.polygon.push_back(position(point));
                            part.hullVolume=item.at("volume");
                        }
                        physics.colliders.push_back(std::move(part));
                    }else addCollider(parseVisualPart(item, *mod.files, true));
                }
                explicitColliders = true;
            }
            // The old floor-only halfHeight field has no authority over collider geometry.
            if (config.contains("halfHeight"))
                std::cout << "[MOD] " << mod.id << ": legacy halfHeight ignored; collider geometry defines bounds\n";
        }
        if (physics.enabled && !explicitColliders) for (const auto& part : parts) addCollider(part);
        Prefab prefab{id,recipe.at("label").get<std::string>(),physics};
        if(recipe.contains("fracture")){
            const auto& pieces=recipe.at("fracture");require(pieces.is_array()&&pieces.size()>=4&&pieces.size()<=48,"fracture_piece_limit");
            for(const auto& item:pieces){FracturePieceRecipe piece;
                piece.fixed=item.at("fixed");piece.detached=item.at("detached");piece.backing=item.value("backing",std::string());piece.surface=item.value("surface",std::string());
                piece.position=position(item.at("position"));piece.zone=item.at("zone").get<unsigned>();piece.anchored=item.value("anchored",false);
                piece.neighbors=item.at("neighbors").get<std::vector<unsigned>>();require(piece.neighbors.size()<=12,"fracture_neighbors_limit");
                for(const auto& name:{piece.fixed,piece.detached,piece.backing,piece.surface})if(!name.empty())require(name.rfind(mod.id+".",0)==0&&validId(name,true),"foreign_fracture_piece");
                prefab.fracture.push_back(std::move(piece));
            }
        }
        if (recipe.contains("fracture_groups")) {
            const auto &groups = recipe.at("fracture_groups");
            require(!prefab.fracture.empty() && groups.is_array() && groups.size() <= 24, "fracture_group_limit");
            for (const auto &group : groups) {
                const auto &members = group.at("members");
                require(members.is_array() && members.size() >= 2 && members.size() <= 10, "fracture_group_member_limit");
                FractureGroupRecipe entry{group.at("detached").get<std::string>(), position(group.at("position")), {}};
                require(entry.detached.rfind(mod.id + ".", 0) == 0 && validId(entry.detached, true), "foreign_fracture_group");
                for (const auto &member : members) {
                    require(member.is_number_integer() && member >= 0 && member < prefab.fracture.size(), "invalid_fracture_group_member");
                    entry.members.push_back(member.get<unsigned>());
                }
                prefab.fractureGroups.push_back(std::move(entry));
            }
        }
        const auto error = result.prefabs.add(std::move(prefab));
        require(error.empty(), error + ": " + id);
        result.visuals.emplace(id, PrefabVisual{std::move(parts), mod.files});
        result.visuals.at(id).castShadows=recipe.value("cast_shadows",true);
        result.visuals.at(id).receiveShadows=recipe.value("receive_shadows",true);
        if(recipe.contains("material"))result.visuals.at(id).surfaceMaterial=readSurfaceMaterial(*mod.files,recipe.at("material").get<std::string>());
        if(recipe.contains("view_model"))result.visuals.at(id).viewModel=std::make_shared<ViewModelResource>(readViewModel(*mod.files,recipe.at("view_model").get<std::string>()));
        if(recipe.contains("world_model")){
            const std::string path=recipe.at("world_model");
            auto& resource=modelResources[path];
            if(!resource){
                try {resource=std::make_shared<ViewModelResource>(readViewModel(*mod.files,path));}
                catch(const std::exception& e){throw std::runtime_error(id+" world_model "+path+": "+e.what());}
            }
            result.visuals.at(id).worldModel=resource;
        }
        if(recipe.contains("world_animation")){
            auto& visual=result.visuals.at(id);visual.worldAnimation=recipe.at("world_animation").get<std::string>();
            require(visual.worldModel&&!visual.worldAnimation.empty()&&visual.worldModel->clips.count(visual.worldAnimation),"invalid_world_animation: "+id+" clip="+visual.worldAnimation);
        }
          {
              const auto effect=recipe.value("surface_effect",std::string("none"));
              require(effect=="none"||effect=="water","invalid_surface_effect: "+id);
              auto& visual=result.visuals.at(id);visual.waterSurface=effect=="water";
              require(!visual.waterSurface||bool(visual.worldModel),"water_surface_needs_world_model: "+id);
          }
        if(recipe.contains("view_mesh")){
            const auto path=recipe.at("view_mesh").get<std::string>();require(safeResourcePath(path,"models/"),"invalid_view_mesh_path");
            const auto bytes=mod.files->readBytes(path);require(bytes.size()<=3*1024*1024,"view_mesh_limit");
            const auto mesh=Json::parse(bytes);require(mesh.is_array()&&mesh.size()>=3&&mesh.size()<=24000&&mesh.size()%3==0,"invalid_view_mesh");
            auto& vertices=result.visuals.at(id).viewMesh;
            for(const auto& vertex:mesh){require(vertex.is_array()&&vertex.size()==6,"invalid_view_vertex");std::array<float,6> v{};for(int i=0;i<6;++i){v[i]=vertex[i].get<float>();require(std::isfinite(v[i])&&(i<3?std::abs(v[i])<=2:v[i]>=0&&v[i]<=1),"invalid_view_vertex");}vertices.push_back(v);}
        }
    }
}

std::string zipExtension(const std::filesystem::path& path) {
    return canonicalId(path.extension().u8string());
}
}

ModManifest parseManifest(const std::string& text) {
    require(text.size() <= 64 * 1024, "manifest_limit");
    try {
        const auto j = Json::parse(text);
        ModManifest m;
        const auto declaredId = j.at("id").get<std::string>();
        m.id = canonicalId(declaredId);
        m.version = j.at("version").get<std::string>();
        require(j.at("apiVersion").is_number_integer(), "invalid_api_version");
        require(j.at("apiVersion") == 1, "unsupported_api_version: requested="+j.at("apiVersion").dump()+" supported=1");
        m.apiVersion = 1;
        m.hotReload=j.value("hot_reload",false);
        m.dependencies = j.value("dependencies", std::vector<std::string>{});
        m.content = j.value("content", std::vector<std::string>{});
        for (auto& id : m.dependencies) id = canonicalId(id);
        for (auto& id : m.content) id = canonicalId(id);
        m.clientEntry = j.value("clientEntry", std::string("client/main.lua"));
        std::replace(m.clientEntry.begin(), m.clientEntry.end(), '\\', '/');
        m.clientEntry = canonicalId(m.clientEntry);
        require(validId(m.id), "invalid_mod_id: " + declaredId + " (start with an ASCII letter; use letters, digits or underscores)");
        require(m.version.size() <= 32 && std::regex_match(m.version,
            std::regex("(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)")), "invalid_version");
        require(m.dependencies.size() <= 16 && m.content.size() <= 256, "manifest_limit");
        unique(m.dependencies);
        unique(m.content);
        for (const auto& id : m.dependencies) require(validId(id) && id != m.id, "invalid_dependency");
        for (const auto& id : m.content)
            require(validId(id, true) && id.rfind(m.id + ".", 0) == 0, "invalid_content_id: " + id + " (expected <mod_id>.<lowercase_prefab_id>)");
        require(safeResourcePath(m.clientEntry, "client/") && m.clientEntry.size()>11
            && m.clientEntry.compare(m.clientEntry.size()-4,4,".lua")==0
            && m.clientEntry.find('\0')==std::string::npos, "unsupported_client_entry: expected client/<file>.lua");
        m.name=j.value("name",declaredId);m.description=j.value("description",std::string());
        m.controls=j.value("controls",std::string());require(m.controls.size()<=180,"controls_limit");
        require(!m.name.empty()&&m.name.size()<=120&&m.description.size()<=1200,"invalid_mod_metadata");
        m.capabilities=j.value("capabilities",std::vector<std::string>{});m.conflicts=j.value("conflicts",std::vector<std::string>{});
        for (auto& id : m.conflicts) id = canonicalId(id);
        if(auto author=j.find("author");author!=j.end()&&author->is_string())m.author=author->get<std::string>().substr(0,160);
        if(auto optional=j.find("optionalDependencies");optional!=j.end()&&optional->is_array()){
            for(const auto& item:*optional)if(item.is_string()&&m.optionalDependencies.size()<32){
                const auto id=canonicalId(item.get<std::string>());
                if(id!=m.id&&validId(id))m.optionalDependencies.push_back(id);
            }
        }
        m.retiredSettings=j.value("retired_settings",std::vector<std::string>{});require(m.retiredSettings.size()<=8,"retired_settings_limit");for(const auto& key:m.retiredSettings)require(validId(key),"invalid_retired_setting");
        require(m.capabilities.size()<=32&&m.conflicts.size()<=16,"manifest_limit");unique(m.capabilities);unique(m.conflicts);
        for(const auto& c:m.capabilities)require(c=="world_query"||c=="world_physics"||c=="player_impulse"||c=="player_movement"||c=="ui_overlay"||c=="world_lighting"||c=="minecraft_runtime"||c=="session_files"||c=="cpp_scenario"||c=="world_geometry"||c=="camera_control"||c=="avatar_pose"||c=="input_capture"||c=="materials"||c=="physics_models"||c=="physics_debug"||c=="visual_only_prefabs"||c=="authored_colliders"||c=="authored_lights","unknown_capability");
        for(const auto& c:m.conflicts)require(validId(c)&&c!=m.id,"invalid_conflict");
        if(j.contains("settings")) {
            require(j["settings"].is_array()&&j["settings"].size()<=8,"settings_limit");std::set<std::string> keys;
            for(const auto& item:j["settings"]){ModOption o;o.id=item.at("id");o.label=item.at("label");o.type=item.at("type");
                o.mapPublic=item.value("map_public",false);
                require(validId(o.id)&&keys.insert(o.id).second&&o.label.size()<=100,"invalid_setting");
                if(o.type=="number"){o.minimum=item.at("min");o.maximum=item.at("max");o.defaultValue=item.at("default").get<double>();require(std::isfinite(o.minimum)&&std::isfinite(o.maximum)&&o.minimum<=o.maximum&&std::abs(o.minimum)<=1e6&&std::abs(o.maximum)<=1e6,"invalid_setting_range");}
                else if(o.type=="boolean")o.defaultValue=item.at("default").get<bool>();
                else if(o.type=="choice"){o.choices=item.at("choices").get<std::vector<std::string>>();require(!o.choices.empty()&&o.choices.size()<=16,"invalid_choices");unique(o.choices);for(const auto& c:o.choices)require(!c.empty()&&c.size()<=80,"invalid_choice");o.defaultValue=item.at("default").get<std::string>();}
                else require(false,"unknown_setting_type");
                m.settings.push_back(std::move(o));
            }
        }
        if(j.contains("map_overrides")){
            const auto& entries=j.at("map_overrides");
            require(entries.is_array()&&entries.size()<=16,"map_override_limit");
            std::set<std::pair<std::string,std::string>> keys;
            for(const auto& entry:entries){
                MapOptionOverride change;
                change.preset=canonicalId(entry.at("preset").get<std::string>());
                change.setting=entry.at("setting").get<std::string>();
                require(validId(change.preset,true)&&validId(change.setting),"invalid_map_override");
                const auto owner=change.preset.substr(0,change.preset.find('.'));
                require(std::find(m.dependencies.begin(),m.dependencies.end(),owner)!=m.dependencies.end(),
                        "map_override_requires_dependency: "+owner);
                require(keys.emplace(change.preset,change.setting).second,"duplicate_map_override");
                const auto& value=entry.at("value");
                if(value.is_boolean())change.value=value.get<bool>();
                else if(value.is_number())change.value=value.get<double>();
                else if(value.is_string()){
                    auto str=value.get<std::string>();
                    require(!str.empty()&&str.size()<=80,"invalid_map_override_value");
                    change.value=std::move(str);
                }else require(false,"invalid_map_override_value");
                m.mapOverrides.push_back(std::move(change));
            }
        }
        validatedOptions(m);
        return m;
    } catch (const Json::exception& e) {
        throw std::runtime_error(std::string("invalid_manifest_json: ") + e.what());
    }
}

ModOptions validatedOptions(const ModManifest& mod,const ModOptions& overrides) {
    ModOptions result;
    for(const auto& option:mod.settings){auto it=overrides.find(option.id);const auto& v=it==overrides.end()?option.defaultValue:it->second;
        bool ok=false;
        if(option.type=="number"&&std::holds_alternative<double>(v)){double n=std::get<double>(v);ok=std::isfinite(n)&&n>=option.minimum&&n<=option.maximum;}
        if(option.type=="boolean")ok=std::holds_alternative<bool>(v);
        if(option.type=="choice"&&std::holds_alternative<std::string>(v))ok=std::find(option.choices.begin(),option.choices.end(),std::get<std::string>(v))!=option.choices.end();
        require(ok,"invalid_setting_value: "+mod.id+"."+option.id);result.emplace(option.id,v);
    }
    for(const auto& v:overrides)require(result.count(v.first)!=0||std::find(mod.retiredSettings.begin(),mod.retiredSettings.end(),v.first)!=mod.retiredSettings.end(),"unknown_setting: "+mod.id+"."+v.first);
    return result;
}
MapOptionResolution resolveMapOptions(const ModManifest& owner,const ModOptions& saved,
        const ModRegistry& catalog,const std::vector<std::string>& selected,const std::string& preset){
    MapOptionResolution result;
    result.values=validatedOptions(owner,saved);
    if(preset.empty()||preset.substr(0,preset.find('.'))!=owner.id)return result;
    for(const auto& mod:catalog.ordered){
        if(std::find(selected.begin(),selected.end(),mod.id)==selected.end())continue;
        for(const auto& change:mod.mapOverrides){
            if(change.preset!=preset)continue;
            const auto spec=std::find_if(owner.settings.begin(),owner.settings.end(),
                [&](const ModOption& option){return option.id==change.setting;});
            if(spec==owner.settings.end()||!spec->mapPublic){
                result.rejected.emplace_back(mod.id,"setting_not_public: "+preset+"/"+change.setting);
                continue;
            }
            try{
                validatedOptions(owner,{{change.setting,change.value}});
                result.values.at(change.setting)=change.value;
                result.sources[change.setting]=mod.id;
            }catch(const std::runtime_error& error){
                result.rejected.emplace_back(mod.id,error.what());
            }
        }
    }
    return result;
}
std::string optionText(const OptionValue& value){
    std::ostringstream stream;
    std::visit([&](const auto& item){stream<<std::boolalpha<<item;},value);
    return stream.str();
}
std::vector<std::string> disableSelection(const ModRegistry& catalog,const std::vector<std::string>& selected,const std::string& id) {
    std::set<std::string> removed{id};bool changed=true;
    while(changed){changed=false;for(const auto& mod:catalog.ordered)if(!removed.count(mod.id))for(const auto& dep:mod.dependencies)if(removed.count(dep)){removed.insert(mod.id);changed=true;break;}}
    std::vector<std::string> result;for(const auto& mod:selected)if(!removed.count(mod))result.push_back(mod);return result;
}
std::string modSourceKind(const ModManifest& mod){const auto marker=mod.source.find("!/");return marker==std::string::npos?"Folder":marker+2==mod.source.size()?"ZIP":"Modpack";}
std::vector<ModDiagnostic> readModDiagnostics(const std::filesystem::path& file){
    std::vector<ModDiagnostic> result;if(!std::filesystem::exists(file))return result;
    if(std::filesystem::file_size(file)>1024*1024)return {{"<log>","diagnostics","log_limit","Log exceeds 1 MiB; inspect file directly",file.u8string(),""}};
    std::ifstream f(file);std::string line;while(result.size()<256&&std::getline(f,line)){try{const auto j=Json::parse(line);result.push_back({j.value("mod_id",std::string("<unknown>")),j.value("stage",std::string()),j.value("type",std::string()),j.value("message",std::string()),j.value("file",std::string()),j.value("cause",std::string()),j.value("line",0),j.value("traceback",std::string()),j.value("source_excerpt",std::string()),j.value("function",std::string())});}catch(const std::exception&){if(!line.empty())result.push_back({"<log>","diagnostics","partial_log","Unreadable/incomplete diagnostic; refresh after game finishes",file.u8string(),""});}}
    return result;
}

ModRegistry ModRegistry::load(const std::filesystem::path& root, bool strict, const std::set<std::string>* enabled) {
    ModRegistry result;
    std::map<std::string, ModManifest> pending;
    std::map<std::string, std::string> claimed;
    std::set<std::string> rejected, selection;
    if (enabled) for (const auto& id : *enabled) selection.insert(canonicalId(id));
    auto reject = [&](const std::string& id, const std::string& stage, const std::string& reason,
                      const std::string& file, const std::string& cause = "", bool identified = true) {
        if (strict) throw std::runtime_error(reason);
        result.diagnostics.push_back({id, stage, stage == "dependencies" ? "dependency_error" : "load_error",
            reason.substr(0, 2048), file, cause});
        diagnostics::modFailure(result.diagnostics.back(),false,false);
        if (identified) rejected.insert(id);
    };
    auto add = [&](std::shared_ptr<const ModFileSystem> files, const std::string& container) {
        const auto source = files->source();
        ModManifest manifest;
        try {
            require(files->exists("manifest.json"), "missing_manifest");
            manifest = parseManifest(readText(*files, "manifest.json"));
        } catch (const std::exception& e) {
            reject(container, "manifest", e.what(), source + "/manifest.json", "", false);
            return;
        }
        const auto& id = manifest.id;
        if ((enabled && !selection.count(id)) || rejected.count(id)) return;
        const auto owner = claimed.emplace(id, source);
        if (!owner.second) {
            pending.erase(id);
            reject(id, "manifest", "duplicate_mod: " + id + " is declared by " + owner.first->second
                + " and " + source, source + "/manifest.json");
            return;
        }
        if (!files->exists(manifest.clientEntry)) {
            reject(id, "manifest", "missing_client_entry: " + manifest.clientEntry,
                source + "/" + manifest.clientEntry);
            return;
        }
        if (pending.size() >= maxMods) {
            reject(id, "manifest", "mod_limit", source + "/manifest.json");
            return;
        }
        manifest.source = source;
        manifest.files = std::move(files);
        pending.emplace(id, std::move(manifest));
    };
    if (!std::filesystem::is_directory(root)) {
        reject("<mods>", "discovery", "missing_mods_directory: " + root.u8string(), root.u8string());
        return result;
    }
    std::vector<std::filesystem::directory_entry> containers;
    for (const auto& entry : std::filesystem::directory_iterator(root)) containers.push_back(entry);
    std::sort(containers.begin(), containers.end(), [](const auto& a, const auto& b) { return a.path() < b.path(); });
    for (const auto& entry : containers) {
        // A malformed archive may be a modpack: its filename is NOT a mod ID.
        // Never retire an unrelated folder mod whose ID happens to match that name.
        const auto containerId = zipExtension(entry.path()) == ".zip"
            ? "<archive:" + entry.path().filename().u8string() + ">" : entry.path().filename().u8string();
        try {
            const auto status = entry.symlink_status();
            require(!std::filesystem::is_symlink(status), "mod_container_symlink_forbidden: " + entry.path().u8string());
            if (std::filesystem::is_directory(status)) {
                add(ModFileSystem::fromDirectory(entry.path()), containerId);
                continue;
            }
            if (!std::filesystem::is_regular_file(status)) continue;
            const auto extension = zipExtension(entry.path());
            if (extension == ".rar" || extension == ".7z")
                diagnostics::log(diagnostics::Level::warn, "MOD", "discover_archive",
                    "Unsupported archive. Extract it into mods or package it as ZIP.",
                    {}, entry.path().u8string(), "unsupported_mod_archive");
            if (extension != ".zip") continue;
            auto archive = openZipArchive(entry.path());
            const auto entries = archive->files();
            if (archive->contains("manifest.json")) {
                auto files = zipModRoot(archive, "");
                add(std::move(files), containerId);
                continue;
            }
            std::size_t found = 0;
            for (const auto& item : entries) {
                const auto folded = canonicalId(item);
                constexpr const char* suffix = "/manifest.json";
                if (item.size() <= std::char_traits<char>::length(suffix)
                    || folded.compare(item.size() - std::char_traits<char>::length(suffix),
                        std::char_traits<char>::length(suffix), suffix) != 0) continue;
                const auto directory = item.substr(0, item.size() - std::char_traits<char>::length(suffix));
                std::string id;
                if (directory.find('/') == std::string::npos) id = directory;
                else if (folded.rfind("mods/", 0) == 0
                    && directory.find('/', 5) == std::string::npos) id = directory.substr(5);
                else continue;
                auto files = zipModRoot(archive, directory);
                add(std::move(files), id);
                ++found;
            }
            require(found > 0, "zip_contains_no_mods: " + entry.path().u8string());
        } catch (const std::exception& e) {
            reject(containerId, "discovery", e.what(), entry.path().u8string(), "", false);
        }
    }
    for(const auto& [id,mod]:pending)diagnostics::manifest(mod,0);
    std::set<std::string> loaded;
    while (!pending.empty()) {
        bool progress = false;
        for (auto it = pending.begin(); it != pending.end();) {
            if (rejected.count(it->first)) { it = pending.erase(it); progress = true; continue; }
            bool ready = true;
            std::string unavailable;
            for (const auto& dep : it->second.dependencies) {
                if (rejected.count(dep) || (!loaded.count(dep) && !pending.count(dep))) unavailable = dep;
                if (!loaded.count(dep)) ready = false;
            }
            if (!unavailable.empty()) {
                reject(it->first, "dependencies", "missing_dependency: " + it->first + " -> " + unavailable,
                    it->second.source + "/manifest.json", unavailable);
                it = pending.erase(it);
                progress = true;
                continue;
            }
            if (!ready) { ++it; continue; }
            try {
                // Publish this mod only after ALL its recipes pass. A failed last recipe
                // must not leave the first recipe in the live registry.
                ModRegistry staged;
                staged.prefabs = result.prefabs;
                staged.visuals = result.visuals;
                parsePrefabs(staged, it->second);
                result.prefabs = std::move(staged.prefabs);
                result.visuals = std::move(staged.visuals);
                result.ordered.push_back(it->second);
                diagnostics::manifest(it->second,static_cast<unsigned>(result.ordered.size()));
                diagnostics::log(diagnostics::Level::info,"DEP","dependencies_resolved",it->second.version,it->first);
                loaded.insert(it->first);
            } catch (const std::exception& e) {
                reject(it->first, "prefabs", e.what(), it->second.source + "/server/prefabs.json");
            }
            it = pending.erase(it);
            progress = true;
        }
        if (!progress) {
            for (const auto& item : pending)
                reject(item.first, "dependencies", "dependency_cycle: cycle or required dependency on cycle",
                    item.second.source + "/manifest.json", "dependency_cycle");
            pending.clear();
        }
    }
    for (const auto& mod : result.ordered)
        std::cout << "[MOD] loaded " << mod.id << ' ' << mod.version << " from " << mod.source << '\n';
    for (const auto& prefab : result.prefabs.list()){
        diagnostics::log(diagnostics::Level::debug,"MOD","prefab_registered",{}, {},prefab.id);
        std::cout << "[PREFAB] registered " << prefab.id << '\n';
    }
    return result;
}
}
