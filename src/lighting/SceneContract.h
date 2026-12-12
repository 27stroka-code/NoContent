#pragma once
#include "gi/WorldGI.h"
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Experimental v0; internal C++ contract, no stable v1 or transport capability promise.
// Metres, +Y up, linear factors/colours. No camera or renderer state belongs here.
namespace nc::lighting {
inline constexpr unsigned sceneContractVersion = 0;
// Experimental source admission limits, independent of backend transport budgets.
inline constexpr std::size_t maxMeshVertices = 1u << 20;
inline constexpr std::size_t maxMeshIndices = 3u << 20;
inline constexpr std::size_t maxTextureTexels = 4u << 20;
inline constexpr std::size_t maxSceneInstances = 65536;
using Vec3 = gi::Vec;
struct Vec2 { float x=0, y=0; };
struct Color { float r=1, g=1, b=1, a=1; };
struct Bounds { Vec3 min{}, max{}; };
struct Vertex { Vec3 position{}, normal{0,1,0}; Vec2 uv{}; Color color{}; };

// One material per instance. Split glTF primitives/submeshes into separate instances.
class Mesh final {
public:
    Mesh(const Mesh&)=delete;
    Mesh& operator=(const Mesh&)=delete;
    // Copies input: subsequent caller edits cannot mutate a published mesh.
    static std::shared_ptr<const Mesh> create(const std::vector<Vertex>&,
        const std::vector<std::uint32_t>& indices, std::string* error=nullptr);
    const std::vector<Vertex>& vertices() const { return vertices_; }
    const std::vector<std::uint32_t>& indices() const { return indices_; }
    const Bounds& bounds() const { return bounds_; }
private:
    Mesh(std::vector<Vertex>, std::vector<std::uint32_t>, Bounds);
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    Bounds bounds_;
};

// Row-major affine matrix, column-vector points: world = linear * local + translation.
// Includes scale (do not apply scale again). Singular/reflected transforms are allowed;
// consumers must explicitly handle normals for singular transforms.
struct Transform {
    std::array<float,12> m{1,0,0,0, 0,1,0,0, 0,0,1,0};
    Vec3 point(Vec3) const;
};
enum class AlphaMode { opaque, mask, blend };
struct PbrMaterial {
    Color baseColor{};
    float metallic=1, roughness=1;
    Vec3 emission{}; // Linear RGB factor; no implicit photometric calibration.
    float normalScale=1, occlusionStrength=1;
    AlphaMode alphaMode=AlphaMode::opaque;
    float alphaCutoff=.5f;
    bool doubleSided=false;
    // RGB-only v0 storage: colour maps already decoded to linear, numeric maps linear.
    // gi::Texture cannot represent texture alpha; alpha factors/modes remain explicit.
    // metallicRoughness: G roughness/B metallic; occlusion: R; tangent-space normal: RGB.
    std::shared_ptr<const gi::Texture> baseColorTexture, metallicRoughnessTexture,
        normalTexture, occlusionTexture, emissionTexture;
    bool unlit=false; // Preserve authored unlit intent; transport fallback belongs to adapters.
};
enum class Mobility { staticGeometry, dynamicGeometry, deforming };
struct Participation {
    bool visible=true, castsShadows=true, receivesShadows=true, transport=true;
};
struct InstanceKey {
    std::uint64_t id=0, generation=0;
    bool operator==(const InstanceKey& b) const { return id==b.id && generation==b.generation; }
    bool operator!=(const InstanceKey& b) const { return !(*this==b); }
};
struct Instance {
    std::shared_ptr<const Mesh> mesh;
    Transform transform{};
    PbrMaterial material{};
    std::uint64_t geometryRevision=0, materialRevision=0;
    Participation participation{};
    Mobility mobility=Mobility::staticGeometry;
    // Adapter provenance only. Assign a distinct, stable uint64 id to each source/submesh
    // pair; retain that mapping across frames/reloads. Do not use collision-prone hashes.
    std::uint64_t sourceId=0, submeshId=0;
};
struct SceneInstance { InstanceKey key; Instance instance; Bounds bounds; };
struct Snapshot {
    std::uint64_t revision=0;
    std::vector<SceneInstance> instances; // Ascending instance ID, including offscreen data.
};
struct Change {
    std::uint64_t revision=0;
    std::optional<SceneInstance> before, after; // Includes keys, bounds, transforms, revisions.
    bool geometryChanged=false, transformChanged=false, materialChanged=false,
        participationChanged=false, metadataChanged=false;
    // Bounds are only seeds. Consumers must propagate transport dependencies beyond
    // both boxes (or conservatively invalidate a wider region), including on removal.
    bool requiresDependentTransportInvalidation=false;
};
struct UpdateResult {
    bool accepted=false;
    InstanceKey key{};
    std::string error;
    explicit operator bool() const { return accepted; }
};
struct Commit {
    std::shared_ptr<const Snapshot> snapshot;
    std::vector<Change> changes; // One per ID, ascending; initial/final state only.
};
// Single-writer registry. Published snapshots can be shared with readers indefinitely.
// Successful mutations stage one batch; commit publishes it. Invalid updates leave all
// state unchanged. No-op commits reuse the same snapshot and do not advance revision.
class SceneRegistry {
public:
    SceneRegistry();
    UpdateResult upsert(std::uint64_t id, const Instance&);
    bool remove(InstanceKey); // Stale generation cannot remove a replacement.
    Commit commit();
    std::shared_ptr<const Snapshot> snapshot() const { return snapshot_; }
private:
    std::map<std::uint64_t, SceneInstance> staged_;
    std::map<std::uint64_t, std::uint64_t> generations_;
    std::shared_ptr<const Snapshot> snapshot_;
};
} // namespace nc::lighting
