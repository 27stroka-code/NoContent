#pragma once
#include "server/PhysicsBackend.h"
#include "JoltAccess.h"
namespace nc::physics {
// Standalone authority backend: no Scene, renderer, window or Lua dependency.
class HeadlessJolt final : public PhysicsBackend {
  public:
    explicit HeadlessJolt(unsigned workers = 1, bool auditConstraints = true);
    ~HeadlessJolt() override;
    void create(EntityId, const PhysicsProperties &, const PhysicsState &) override;
    void remove(EntityId) override;
    PhysicsState read(EntityId) const override;
    void teleport(EntityId, Position) override;
    void impulse(EntityId, Position) override;
    void velocity(EntityId, Position) override;
    void wake(EntityId) override;
    bool rotation(EntityId, std::array<double, 4>) override;
    bool shiftOrigin(Position) override;
    bool supportsMaterialProperties() const override { return true; }
    bool setMaterialProperties(EntityId, const PhysicsProperties &) override;
    Backend *models() override;
    void step(double dt);
    void setGravity(Position);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nc::physics
