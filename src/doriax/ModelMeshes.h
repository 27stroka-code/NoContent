#pragma once

#include "Scene.h"
#include "component/MeshComponent.h"
#include "component/ModelComponent.h"
#include "object/Model.h"

namespace nc {

// Doriax places the geometry of hierarchical glTF models on child entities.
template<class Visitor>
void forEachModelMesh(doriax::Scene& scene, doriax::Model& model, Visitor&& visit) {
    const auto root = model.getEntity();
    if (scene.findComponent<doriax::MeshComponent>(root)) visit(model);
    for (const auto& node : model.getComponent<doriax::ModelComponent>().meshNodesMapping) {
        if (node.second == root || !scene.findComponent<doriax::MeshComponent>(node.second)) continue;
        doriax::Mesh mesh(&scene, node.second);
        visit(mesh);
    }
}

}
