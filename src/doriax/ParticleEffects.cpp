#include "color/Color.h"
#include "WorldView.h"
#include "component/MeshComponent.h"
#include "texture/TextureData.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace nc {
bool WorldView::emitParticles(const std::string &owner, const ParticleEmission &e) {
    if (e.count < 1 || e.count > 96 || !validPosition(e.position))
        return false;
    unsigned type = e.kind == "dust"     ? 1
                    : e.kind == "grit"   ? 2
                    : e.kind == "spark"  ? 3
                    : e.kind == "ripple" ? 4
                    : e.kind == "bubble" ? 5
                                         : 0;
    if (!type)
        return false;
    const auto used =
        std::count_if(particles_.begin(), particles_.end(), [&](const auto &p) { return p.owner == owner; });
    if (particles_.size() >= 256 || used >= 192)
        return false;
    auto seed = e.seed ? e.seed : particleSeed_;
    auto random = [&] {
        seed = 1664525 * seed + 1013904223;
        return float((seed >> 8) & 0xffff) / 65535.f;
    };
    for (unsigned i = 0; i < e.count && particles_.size() < 256 && used + i < 192; ++i) {
        Particle p;
        p.owner = owner;
        p.generic = type;
        p.color = e.color;
        p.position = {float(e.position.x), float(e.position.y), float(e.position.z)};
        p.velocity = {float(e.velocity.x + (random() * 2 - 1) * e.spread.x),
                      float(e.velocity.y + (random() * 2 - 1) * e.spread.y),
                      float(e.velocity.z + (random() * 2 - 1) * e.spread.z)};
        const float size = float(e.size) * (.65f + random() * .7f);
        p.size = {size, type == 2 ? size : 1, size};
        p.opacity = float(e.opacity) * (.75f + random() * .25f);
        p.total = p.life = float(e.life) * (.8f + random() * .4f);
        p.gravity = float(e.gravity);
        p.drag = float(e.drag);
        p.expansion = float(e.expansion);
        p.cameraOffset.x = random() * 6.2831853f;
        if (type == 4) {
            p.velocity = {0, 0, 0};
            p.gravity = 0;
            p.size.y = 1;
        }
        particles_.push_back(std::move(p));
    }
    particleSeed_ = seed;
    return true;
}
void WorldView::refreshGenericParticles() {
    if (!gritBatch_) {
        auto setup = [&](bool solid) {
            auto shape = std::make_unique<doriax::Shape>(&scene_);
            if (solid)
                shape->createBox(1, 1, 1);
            else
                shape->createPlane(1, 1);
            shape->setCastShadows(false);
            shape->setReceiveShadows(false);
            shape->setReceiveLights(solid);
            shape->setFaceCulling(false);
            shape->setTransparent(true);
            auto &mesh = shape->getComponent<doriax::MeshComponent>();
            mesh.submeshes[0].material.alphaMode = doriax::MaterialAlphaMode::BLEND;
            mesh.needReload = true;
            shape->createInstancedMesh();
            shape->setMaxInstances(256);
            return shape;
        };
        gritBatch_ = setup(true);
        rippleBatch_ = setup(false);
        bubbleBatch_ = setup(false);
        static auto pixels = [] {
            std::array<unsigned char, 64 * 64 * 4> out{};
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    float xx = (x - 31.5f) / 31.5f, yy = (y - 31.5f) / 31.5f;
                    const float r = std::sqrt(xx * xx + yy * yy),
                                a = std::exp(-std::pow((r - .72f) / .045f, 2));
                    auto i = (y * 64 + x) * 4;
                    out[i] = out[i + 1] = out[i + 2] = 255;
                    out[i + 3] = static_cast<unsigned char>(255 * a);
                }
            return out;
        }();
        doriax::TextureData ring(64, 64, unsigned(pixels.size()), doriax::ColorFormat::RGBA, 4,
                                 pixels.data());
        ring.setDataOwned(false);
        for (auto *shape : {rippleBatch_.get(), bubbleBatch_.get()}) {
            auto material = shape->getComponent<doriax::MeshComponent>().submeshes[0].material;
            material.baseColorTexture.setData("NoContent:procedural-particle-ring-v1", ring);
            material.alphaMode = doriax::MaterialAlphaMode::BLEND;
            shape->setMaterial(material);
        }
    }
    for (auto *batch : {gritBatch_.get(), rippleBatch_.get(), bubbleBatch_.get()})
        if (batch->getNumInstances())
            batch->clearInstances();
    for (const auto &p : particles_)
        if (p.generic) {
            const float age = p.total - p.life, a = p.life / p.total;
            float alpha = p.opacity * a * std::min(1.f, age / .035f), scale = 1 + age * p.expansion;
            auto normal = camera_.getPosition() - p.position;
            if (normal.squaredLength() < .001f)
                normal = {0, 0, 1};
            normal.normalize();
            auto right = camera_.getUp().crossProduct(normal);
            if (right.squaredLength() < .001f)
                right = {1, 0, 0};
            right.normalize();
            auto axis = right.crossProduct(normal);
            const auto x = right * std::cos(p.cameraOffset.x) + axis * std::sin(p.cameraOffset.x);
            doriax::Quaternion rotation(x, normal, x.crossProduct(normal));
            doriax::Shape *batch = impactSmokeBatch_.get();
            auto size = p.size * scale;
            if (p.generic == 2) {
                batch = gritBatch_.get();
                rotation = p.rotation;
                size = p.size;
            } else if (p.generic == 3) {
                batch = impactSparkBatch_.get();
                size.z *= 2;
            } else if (p.generic == 4) {
                batch = rippleBatch_.get();
                rotation = doriax::Quaternion::IDENTITY;
            } else if (p.generic == 5) {
                batch = bubbleBatch_.get();
            }
            if (batch)
                batch->addInstance(p.position, rotation, size,
                                   {float(color::decodeSRGB(p.color.x)), float(color::decodeSRGB(p.color.y)),
                                    float(color::decodeSRGB(p.color.z)), alpha});
        }
}
} // namespace nc
