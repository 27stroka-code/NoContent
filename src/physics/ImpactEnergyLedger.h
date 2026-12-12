#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
namespace nc::physics {
// Experimental, step/contact-island accounting, not a material calorimeter.
// kineticAfter is measured BEFORE creating debris. damageAllocation is an
// envelope, not a third expense in addition to fractureWork + fragmentMotion.
struct ImpactEnergyLedger {
    std::uint64_t id = 0;
    double kineticBefore = 0, kineticAfter = 0, externalWork = 0, dampingLoss = 0;
    double damageAllocation = 0, fractureWork = 0, fragmentMotion = 0;
    double potentialBefore = 0, potentialAfter = 0, jointDampingLoss = 0, motorWork = 0;
    double torqueWork = 0, supportWork = 0, contactSupportWork = 0, jointSupportWork = 0;
    unsigned jointSolverSamples = 0, jointContactRemainderSamples = 0;
    double jointSolverVelocityWork = 0, jointSolverWarmWork = 0, jointSolverPositionWork = 0, jointContactRemainderWork = 0;
    unsigned jointContactPartitions = 0;
    double jointContactMidpointWork = 0, jointSpringChannelBalance = 0; // Diagnostic only.
    double solverLoss = 0; // Verified discrete spring loss; never material fracture.
    bool complete = true, estimated = true;
    unsigned limitations = 0; // Bitmask documented by Physics Debug API.
    double balance() const { return kineticBefore + potentialBefore + externalWork - kineticAfter - potentialAfter - dampingLoss - jointDampingLoss - solverLoss; }
    double available() const { return complete ? std::max(0., balance()) : 0.; }
    double motionAllowance() const { return std::max(0., damageAllocation - fractureWork - fragmentMotion); }
    double otherLoss() const { return std::max(0., available() - damageAllocation); }
    double allocate(double share, double fraction) {
        const auto amount = std::min(std::max(0., available() - damageAllocation),
                                     std::max(0., share) * std::clamp(fraction, 0., 1.));
        damageAllocation += amount;
        return amount;
    }
    void surfaceWork(double amount) {
        fractureWork += std::clamp(amount, 0., std::max(0., damageAllocation - fractureWork - fragmentMotion));
    }
    void motion(double amount) {
        fragmentMotion += std::clamp(amount, 0., std::max(0., damageAllocation - fractureWork - fragmentMotion));
    }
    std::map<std::string, double> values() const {
        return {{"impact_ledger_id", double(id)}, {"kinetic_before", kineticBefore},
                {"kinetic_after", kineticAfter}, {"external_work", externalWork},
                {"damping_loss", dampingLoss}, {"potential_before", potentialBefore},
                {"potential_after", potentialAfter}, {"joint_damping_loss", jointDampingLoss}, {"solver_loss", solverLoss}, {"joint_contact_midpoint_work", jointContactMidpointWork}, {"joint_contact_partition_samples", double(jointContactPartitions)},
                {"joint_spring_channel_balance", jointSpringChannelBalance},
                {"joint_solver_work_samples",double(jointSolverSamples)},
                {"joint_solver_velocity_work",jointSolverVelocityWork}, {"joint_solver_warm_start_work",jointSolverWarmWork},
                {"joint_solver_position_kinetic_work",jointSolverPositionWork},
                {"joint_contact_remainder_samples",double(jointContactRemainderSamples)}, {"joint_contact_remainder_work",jointContactRemainderWork},
                {"torque_work", torqueWork}, {"support_work", supportWork},
                {"contact_support_work", contactSupportWork}, {"joint_support_work", jointSupportWork},
                {"motor_work", motorWork}, {"damage_allocation", damageAllocation},
                {"fracture_work", fractureWork}, {"fragment_motion", fragmentMotion},
                {"other_loss", otherLoss()},
                {"unresolved_loss", std::max(0., balance() - otherLoss() - fractureWork - fragmentMotion)},
                {"numerical_gain", std::max(0., -balance())},
                {"energy_complete", complete ? 1. : 0.}, {"energy_estimated", estimated ? 1. : 0.},
                {"energy_limitations", double(limitations)}};
    }
};
}
