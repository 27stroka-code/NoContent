#pragma once
#include "SceneContract.h"

namespace nc::lighting {
struct TransportDiagnostic {
    InstanceKey instance;
    std::string code;
};
struct TransportCapture {
    std::shared_ptr<const gi::Snapshot> scene;
    std::vector<TransportDiagnostic> diagnostics;
};
// Experimental bridge to the existing diffuse solver. It deliberately does not
// advertise physical light units, specular transport, alpha or deformation support.
// Non-local influence currently uses the solver's conservative remote refresh.
class LegacyTransport {
public:
    const TransportCapture& capture(const Commit&, const std::vector<gi::Light>&);
private:
    std::shared_ptr<const Snapshot> visual_;
    TransportCapture result_;
    std::uint64_t revision_=0;
};
}
