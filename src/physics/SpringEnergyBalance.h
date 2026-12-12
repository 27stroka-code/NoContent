#pragma once
#include <algorithm>
#include <cmath>
namespace nc::physics {
// Backward-Euler identity for a CLOSED constant-coefficient axial oscillator.
// This diagnoses the existing Jolt step; it never applies forces or changes state.
struct SpringEnergyBalance {
    double physical = 0, numerical = 0, residual = 0;
    bool valid = false;
};
inline SpringEnergyBalance springEnergyBalance(double mass, double k, double c, double dt,
        double x0, double x1, double v0, double v1) {
    SpringEnergyBalance out;
    for(double value:{mass,k,c,dt,x0,x1,v0,v1}) if(!std::isfinite(value))return out;
    if(mass<=0 || k<=0 || c<0 || dt<=0)return out;
    const double dx=x1-x0, dv=v1-v0;
    out.physical=c*dt*v1*v1;
    out.numerical=.5*mass*dv*dv+.5*k*dx*dx;
    const double before=.5*mass*v0*v0+.5*k*x0*x0, after=.5*mass*v1*v1+.5*k*x1*x1;
    out.residual=before-after-out.physical-out.numerical;
    if(!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(out.physical) ||
       !std::isfinite(out.numerical) || !std::isfinite(out.residual))return {};
    const double positionScale=std::max({1.,std::abs(x0),std::abs(x1)});
    const double impulseScale=std::max({1.,std::abs(mass*dv),std::abs(dt*(k*x1+c*v1))});
    const double energyScale=std::max({1.,before,after,out.physical+out.numerical});
    out.valid=std::isfinite(out.residual) && std::isfinite(out.physical) && std::isfinite(out.numerical)
        && std::abs(dx-dt*v1)<=2e-6*positionScale
        && std::abs(mass*dv+dt*(k*x1+c*v1))<=2e-5*impulseScale
        && std::abs(out.residual)<=5e-5*energyScale;
    return out;
}
} // namespace nc::physics
