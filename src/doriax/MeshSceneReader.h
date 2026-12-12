#pragma once
#include "lighting/SceneContract.h"
#include "Entity.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace doriax { struct MeshComponent; class Scene; }

namespace nc {
// Local, undeformed geometry only. Call on the scene owner thread, outside reloads.
// No material/transform/instance state is included in the geometry fingerprint.
struct MeshReadResult {
    std::shared_ptr<const lighting::Mesh> mesh;
    std::uint64_t fingerprint = 0;
    std::string diagnostic;
    bool unsupportedDeformation = false; // skin/morph streams present; base pose decoded
    bool hasUV = false, hasColor = false, hasNormal = false;
    bool valid = false; // also true for fingerprint-only reads
    explicit operator bool() const { return valid; }
};

// uvSet: 0 = TEXCOORD1, 1 = TEXCOORD2. Missing requested UV is an error when
// another UV stream exists; meshes with no UVs retain zero UVs. No silent fallback.
// A matching previous result reuses its immutable mesh (64-bit noncryptographic
// content fingerprint). Keep caches per source/submesh/UV selection.
// Only TRIANGLES; empty submeshes return invalid + diagnostic (Mesh::create cannot
// represent empty geometry). Limits: 4M vertices / 12M indices per submesh.
// Normals stay local and unnormalized; absent normals use Vertex's default +Y.
// Instances/billboards/materials and sparse overrides absent from loaded buffers
// are caller concerns. Skin/morph streams set the warning flag but do not deform.
MeshReadResult readMeshSubmesh(const doriax::MeshComponent& mesh,
    unsigned submesh, unsigned uvSet = 0, const MeshReadResult* previous = nullptr);

// Validates stream layouts and hashes referenced stream bytes without allocating
// a vertex/index copy. Does not validate decoded numeric values or index values.
MeshReadResult fingerprintMeshSubmesh(const doriax::MeshComponent& mesh,
    unsigned submesh, unsigned uvSet = 0);

struct MeshWorldTransformResult {
    lighting::Transform transform;
    std::string diagnostic;
    bool valid = false;
    explicit operator bool() const { return valid; }
};
// Reconstructs all ancestors from live TRS. Never reads/writes cached matrices.
// Missing entities/transforms, cycles and nonfinite results fail atomically.
MeshWorldTransformResult worldTransform(doriax::Scene& scene, doriax::Entity entity);

// Native synthetic-buffer checks; returns false and a diagnostic on first failure.
bool validateMeshSceneReader(std::string* diagnostic = nullptr);
} // namespace nc
