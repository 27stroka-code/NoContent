#include "GLPlatform.h"
#ifdef SOKOL_GLCORE
#ifndef _WIN32
#include <GL/glx.h>
#endif
namespace nc {
GLProc glProc(const char* name){
#ifdef _WIN32
    const auto p=wglGetProcAddress(name);const auto value=reinterpret_cast<std::intptr_t>(p);
    if(p&&value!=1&&value!=2&&value!=3&&value!=-1)return reinterpret_cast<GLProc>(p);
    return reinterpret_cast<GLProc>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"),name));
#else
    return glXGetProcAddressARB(reinterpret_cast<const GLubyte*>(name));
#endif
}
bool glHasContext(){
#ifdef _WIN32
    return wglGetCurrentContext()!=nullptr;
#else
    return glXGetCurrentContext()!=nullptr;
#endif
}
std::pair<int,int> glDrawableSize(){
    if(!glHasContext())return {0,0};
#ifdef _WIN32
    RECT r{};if(!GetClientRect(WindowFromDC(wglGetCurrentDC()),&r))return {0,0};return {r.right-r.left,r.bottom-r.top};
#else
    unsigned w=0,h=0;glXQueryDrawable(glXGetCurrentDisplay(),glXGetCurrentDrawable(),GLX_WIDTH,&w);glXQueryDrawable(glXGetCurrentDisplay(),glXGetCurrentDrawable(),GLX_HEIGHT,&h);return {int(w),int(h)};
#endif
}
}
#endif
