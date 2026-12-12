#include "DoriaxLinux.h"
#include <exception>
#include <cstdio>
namespace nc { int applicationExitCode(); }
int main(int argc,char** argv){
    try{const int code=DoriaxLinux::init(argc,argv);return code?code:nc::applicationExitCode();}
    catch(const std::exception& e){std::fprintf(stderr,"NoContent startup failed: %s\n",e.what());return 1;}
}
