// Optional OpenGL render readback for visual QA; never captures other applications.
#include "platform/GLPlatform.h"

#include "GraphicsCapture.h"
#include "doriax/WorldView.h"
#include "doriax/WorldGIBridge.h"
#include "render/SystemRender.h"
#include "stb_image_write.h"
#include "platform/Launcher.h"
#include <cmath>
#include <iostream>
#include <vector>
#if defined(_WIN32) && !defined(SOKOL_GLCORE)
#include <d3d11.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <thread>
#include <chrono>
#ifdef small
#undef small
#endif
#endif

namespace nc {
namespace {
bool captureSucceeded = false;
#if defined(_WIN32) && !defined(SOKOL_GLCORE)
bool captureWindow(HWND window){
    // WGC binds to one explicit HWND, including when another app is foreground.
    // Never fall back to capturing a monitor or a crop of the desktop.
    const HRESULT apartment=RoInitialize(RO_INIT_MULTITHREADED);
    struct Apartment {bool owned;~Apartment(){if(owned)RoUninitialize();}} guard{SUCCEEDED(apartment)};
    try{
        if(FAILED(apartment)&&apartment!=RPC_E_CHANGED_MODE)winrt::check_hresult(apartment);
        winrt::com_ptr<ID3D11Device> device;winrt::com_ptr<ID3D11DeviceContext> context;
        winrt::check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
        auto dxgi=device.as<IDXGIDevice>();winrt::com_ptr<IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(),inspectable.put()));
        auto direct=inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        auto factory=winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{nullptr};
        winrt::check_hresult(factory->CreateForWindow(window,winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),winrt::put_abi(item)));
        auto pool=winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(direct,winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
        auto session=pool.CreateCaptureSession(item);session.IsCursorCaptureEnabled(false);session.StartCapture();
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{nullptr};
        for(int i=0;i<80&&!frame;++i){frame=pool.TryGetNextFrame();if(!frame)std::this_thread::sleep_for(std::chrono::milliseconds(10));}
        bool saved=false;
        if(frame){
            auto access=frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();winrt::com_ptr<ID3D11Texture2D> texture;
            winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D),texture.put_void()));D3D11_TEXTURE2D_DESC description{};texture->GetDesc(&description);
            description.Usage=D3D11_USAGE_STAGING;description.BindFlags=0;description.MiscFlags=0;description.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            winrt::com_ptr<ID3D11Texture2D> staging;winrt::check_hresult(device->CreateTexture2D(&description,nullptr,staging.put()));context->CopyResource(staging.get(),texture.get());
            D3D11_MAPPED_SUBRESOURCE mapped{};winrt::check_hresult(context->Map(staging.get(),0,D3D11_MAP_READ,0,&mapped));
            const auto width=unsigned(frame.ContentSize().Width),height=unsigned(frame.ContentSize().Height);std::vector<unsigned char> pixels(std::size_t(width)*height*4);std::size_t visible=0;
            for(unsigned y=0;y<height;++y){const auto* input=static_cast<unsigned char*>(mapped.pData)+std::size_t(y)*mapped.RowPitch;for(unsigned x=0;x<width;++x){auto i=(std::size_t(y)*width+x)*4;pixels[i]=input[x*4+2];pixels[i+1]=input[x*4+1];pixels[i+2]=input[x*4];pixels[i+3]=255;if(unsigned(pixels[i])+pixels[i+1]+pixels[i+2]>30)++visible;}}
            context->Unmap(staging.get(),0);saved=visible>std::size_t(width)*height/100&&stbi_write_png("room-preview.png",int(width),int(height),4,pixels.data(),int(width*4))!=0;
            std::cout<<"[GRAPHICS] own_hwnd_wgc=1 visible_pixels="<<visible<<'/'<<std::size_t(width)*height<<'\n';
            frame.Close();
        }
        session.Close();pool.Close();return saved;
    }catch(const winrt::hresult_error& e){std::cerr<<"[GRAPHICS] own_hwnd_capture_failed="<<std::hex<<unsigned(e.code())<<std::dec<<'\n';return false;}
}
#endif
void capture(void*) {
#ifdef SOKOL_GLCORE
    using BindFramebuffer = void (APIENTRY*)(GLenum, GLuint);
    auto bindFramebuffer = reinterpret_cast<BindFramebuffer>(nc::glProc("glBindFramebuffer"));
    if(!bindFramebuffer)return;
    const auto [width,height]=nc::glDrawableSize();
    if (width <= 0 || height <= 0) return;
    GLint previousFramebuffer = 0, previousReadBuffer = 0;
    glGetIntegerv(0x8CAA /* GL_READ_FRAMEBUFFER_BINDING */, &previousFramebuffer);
    glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
    bool clean=true;
    for(unsigned i=0;i<16;++i){const auto error=glGetError();if(error==GL_NO_ERROR)break;clean=false;std::cerr<<"[GRAPHICS] frame_gl_error="<<error<<'\n';}
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
    bindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, 0);
#ifdef _WIN32
    glReadBuffer(GL_BACK);
#else
    // The render queue runs before GLX swaps. Read the completed back buffer;
    // indirect GLX/Xvfb may expose an empty front buffer after presentation.
    glReadBuffer(GL_BACK);
#endif
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    const auto readError=glGetError();
    if(readError!=GL_NO_ERROR){clean=false;std::cerr<<"[GRAPHICS] readback_gl_error="<<readError<<'\n';}
    std::size_t visible=0;
    for(std::size_t i=0;i<pixels.size();i+=4)if(unsigned(pixels[i])+pixels[i+1]+pixels[i+2]>30)++visible;
    std::cout<<"[GRAPHICS] visible_pixels="<<visible<<'/'<<std::size_t(width)*height<<'\n';
    if(visible<std::size_t(width)*height/100)clean=false;
    bindFramebuffer(0x8CA8, static_cast<GLuint>(previousFramebuffer));
    glReadBuffer(static_cast<GLenum>(previousReadBuffer));
    stbi_flip_vertically_on_write(1);
    captureSucceeded = clean&&stbi_write_png("room-preview.png", width, height, 4, pixels.data(), width * 4) != 0;
    stbi_flip_vertically_on_write(0);
    if (captureSucceeded) std::cout << "[GRAPHICS] framebuffer_capture=room-preview.png\n";
#elif defined(_WIN32)
    // Capture this process's HWND directly. A desktop crop can contain stale
    // compositor content from another application immediately after activation.
    HWND window=nullptr;
    EnumWindows([](HWND h,LPARAM data)->BOOL{DWORD pid=0;GetWindowThreadProcessId(h,&pid);wchar_t cls[64]{};GetClassNameW(h,cls,64);if(pid==GetCurrentProcessId()&&std::wstring(cls)==L"DoriaxGameWindow"){*reinterpret_cast<HWND*>(data)=h;return FALSE;}return TRUE;},reinterpret_cast<LPARAM>(&window));
    if(window)captureSucceeded=captureWindow(window);
    std::cout<<"[GRAPHICS] own_window_preview="<<captureSucceeded<<" window="<<bool(window)<<'\n';
#endif
}
}
void prepareGraphicsCapture(WorldView& view) {
    view.playerBody_->setPosition({5, view.playerColliderHeight() * 0.5f, 6});
    view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
    view.yaw_ = std::atan2(-5.0f, -6.0f);
    view.pitch_ = 0.06f;
    view.updateCamera();
}
void prepareLightingCapture(WorldView& view,bool shadows,double bias){
    for(const auto& item:std::vector<std::pair<std::string,Position>>{{"check.shadow_cube",{-4,.5,1}},{"check.shadow_pillar",{3.5,1.5,-.5}},{"check.shadow_plate",{0,1.4,-3}}}){
        const auto result=view.world_.spawn({item.first,item.second,"check"});
        if(!result)throw std::runtime_error("lighting_capture_fixture_failed");
    }
    view.ceilingLight_->setShadows(shadows);
    if(bias>=0)view.ceilingLight_->setBias(float(bias));
    const float x=view.roomHalfWidth*.65f,z=view.roomHalfDepth*.72f;
    view.playerBody_->setPosition({x,view.playerColliderHeight()*.5f,z});view.playerBody_->setLinearVelocity(doriax::Vector3::ZERO);
    view.yaw_=std::atan2(-x,-z);view.pitch_=-.05f;view.updateCamera();
}
void updateLightingCaptureCamera(WorldView& view){
    if(std::getenv("NC_GI_RESIZE_TEST")){static unsigned frames=0;++frames;if(frames==1){doriax::System::instance().exitFullscreen();doriax::System::instance().restoreWindow();}if(frames==200||frames==400){const bool small=frames==200;doriax::System::instance().setWindowSize(small?1280:1920,small?720:1080);std::cout<<"[GI_FILTER_RESIZE] requested="<<(small?"1280x720":"1920x1080")<<'\n';}}
    if(std::getenv("NC_GI_LOOK_UP")){view.camera_.setPosition(view.roomHalfWidth*.65f,1.8f,view.roomHalfDepth*.65f);view.camera_.setTarget(0,view.roomHeight,0);return;}
    // Identical camera in paired shadow on/off frames, independent of window
    // focus, mouse capture and the crouch/landing springs exercised by smoke.
    view.camera_.setPosition(view.roomHalfWidth*.65f,1.8f,view.roomHalfDepth*.72f);
    view.camera_.setTarget(0,1.2f,0);
}
void queueGraphicsCapture() {
#ifdef SOKOL_GLCORE
    gi::bridge::afterFrame=[] {gi::bridge::afterFrame=nullptr;doriax::SystemRender::addQueueCommand(capture,nullptr);};
#else
    doriax::SystemRender::addQueueCommand(capture,nullptr);
#endif
}
bool graphicsCaptureSucceeded() { return captureSucceeded; }
}
