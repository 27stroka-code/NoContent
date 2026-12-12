#include "lighting/PostprocessProfile.h"
#include <limits>
#include <iostream>
int main(){
    using namespace nc::lighting;
    PostprocessProfile p;
    if(p.enabled||!validPostprocessProfile(p)) return 1;
    p.enabled=true; p.contrast=1.2f; p.vibrance=.3f; p.bloomStrength=.15f;
    if(!validPostprocessProfile(p)) return 2;
    p.bloomStrength=1.01f; if(validPostprocessProfile(p)) return 3;
    p.bloomStrength=0; p.bloomKnee=0; if(validPostprocessProfile(p)) return 4;
    p.bloomKnee=.5f; p.vibrance=std::numeric_limits<float>::quiet_NaN();
    if(validPostprocessProfile(p)) return 5;
    std::cout << "Experimental postprocess profile validation PASS\n";
}
