#pragma once
#include "Types.h"
namespace nc::physics {
class PhysicsModelRegistry {
  public:
    PhysicsModelRegistry();
    const char *registerModel(std::shared_ptr<const IPhysicsModel>, const std::string &owner);
    void removeOwner(const std::string &);
    std::shared_ptr<const IPhysicsModel> get(const PhysicsModelId &) const;
    std::vector<PhysicsModelDefinition> list() const;
    const char *parameters(const PhysicsModelDefinition &, const PhysicsModelParameters &,
                           PhysicsModelParameters &) const;

  private:
    std::map<PhysicsModelId, std::shared_ptr<const IPhysicsModel>> models_;
};
std::vector<std::shared_ptr<const IPhysicsModel>> builtinModels();
} // namespace nc::physics
