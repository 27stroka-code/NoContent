#include "ModelRegistry.h"
namespace nc::physics {
PhysicsModelRegistry::PhysicsModelRegistry() {
    for (auto &m : builtinModels())
        models_.emplace(m->definition().id, m);
}
const char *PhysicsModelRegistry::registerModel(std::shared_ptr<const IPhysicsModel> m,
                                                const std::string &owner) {
    if (!m)
        return "invalid_model";
    const auto &d = m->definition();
    if (!materials::validId(d.id) || d.owner != owner || d.id.substr(0, d.id.find(':')) != owner ||
        owner == "core")
        return "model_owner_forbidden";
    if (models_.count(d.id))
        return "model_id_conflict";
    if (models_.size() >= 128 || d.parameters.size() > 48 || d.description.size() > 512)
        return "model_registry_limit";
    models_.emplace(d.id, std::move(m));
    return nullptr;
}
void PhysicsModelRegistry::removeOwner(const std::string &owner) {
    if (owner == "core")
        return;
    for (auto i = models_.begin(); i != models_.end();)
        if (i->second->definition().owner == owner)
            i = models_.erase(i);
        else
            ++i;
}
std::shared_ptr<const IPhysicsModel> PhysicsModelRegistry::get(const PhysicsModelId &id) const {
    auto i = models_.find(id);
    return i == models_.end() ? nullptr : i->second;
}
std::vector<PhysicsModelDefinition> PhysicsModelRegistry::list() const {
    std::vector<PhysicsModelDefinition> r;
    for (const auto &m : models_)
        r.push_back(m.second->definition());
    return r;
}
const char *PhysicsModelRegistry::parameters(const PhysicsModelDefinition &d, const PhysicsModelParameters &p,
                                             PhysicsModelParameters &out) const {
    out.clear();
    if (!d.supported)
        return "model_not_supported";
    for (const auto &v : p)
        if (!d.parameters.count(v.first))
            return "unknown_model_parameter";
    for (const auto &v : d.parameters) {
        auto i = p.find(v.first);
        const auto &value = i == p.end() ? v.second.defaultValue : i->second;
        if (value.index() != v.second.defaultValue.index())
            return "invalid_parameter_type";
        if (auto n = std::get_if<double>(&value)) {
            if (!std::isfinite(*n) || *n < v.second.minimum || *n > v.second.maximum)
                return "parameter_out_of_range";
        }
        if (auto s = std::get_if<std::string>(&value))
            if (s->size() > 128 || s->find('\0') != std::string::npos)
                return "invalid_parameter_string";
        out.emplace(v.first, value);
    }
    return nullptr;
}
} // namespace nc::physics
