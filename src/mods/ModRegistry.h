#pragma once
#include "server/PrefabRegistry.h"
#include "server/Spawn.h"
#include "mods/ModFileSystem.h"
#include "mods/ModDiagnostic.h"
#include <array>
#include <filesystem>
#include <memory>
#include <set>
#include "ModOptions.h"
#include "PresentationResources.h"
#include "MaterialResources.h"

namespace nc {
struct ModManifest {
    std::string id, version, clientEntry;
    int apiVersion = 0;
    std::vector<std::string> dependencies, content;
    std::string source;
    std::shared_ptr<const ModFileSystem> files;
    std::string name,description,controls;
    std::vector<std::string> capabilities,conflicts;
    std::vector<ModOption> settings;
    std::vector<std::string> retiredSettings;
    std::string author;
    std::vector<std::string> optionalDependencies;
    std::vector<MapOptionOverride> mapOverrides;
    bool hotReload=false;
};
struct ModRegistry;
ModOptions validatedOptions(const ModManifest& mod,const ModOptions& overrides={});
MapOptionResolution resolveMapOptions(const ModManifest& owner,const ModOptions& saved,
    const ModRegistry& catalog,const std::vector<std::string>& selected,const std::string& preset);
std::string optionText(const OptionValue&);
std::vector<std::string> disableSelection(const ModRegistry& catalog,const std::vector<std::string>& selected,const std::string& id);
std::vector<ModDiagnostic> readModDiagnostics(const std::filesystem::path& file);
std::string modSourceKind(const ModManifest& mod);
enum class VisualShape { box, sphere, cylinder };
struct VisualPart {
    VisualShape shape = VisualShape::box;
    Position offset, size;
    std::array<float, 3> color{1, 1, 1};
    std::string texture;
};
struct PrefabVisual {
    std::vector<VisualPart> parts;
    std::shared_ptr<const ModFileSystem> files;
    std::vector<std::array<float,6>> viewMesh;
    std::shared_ptr<const ViewModelResource> viewModel;
    std::shared_ptr<const ViewModelResource> worldModel;
    std::string worldAnimation;
    bool castShadows=true,receiveShadows=true;
    bool waterSurface=false;
    std::shared_ptr<const SurfaceMaterial> surfaceMaterial;
};
ModManifest parseManifest(const std::string& jsonText);

struct ModRegistry {
    PrefabRegistry prefabs;
    std::map<std::string, PrefabVisual> visuals;
    std::vector<ModManifest> ordered;
    std::vector<ModDiagnostic> diagnostics;
    // Builds a complete temporary registry; failed loads never publish half a mod.
    static ModRegistry load(const std::filesystem::path& root, bool strict = false, const std::set<std::string>* enabled = nullptr);
};
}
