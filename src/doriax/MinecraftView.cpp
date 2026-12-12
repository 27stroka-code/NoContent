#include "WorldView.h"
#include "Doriax.h"
#include "component/UIComponent.h"
#include "texture/TextureData.h"
#include <fstream>
#include <cstdlib>
#include <iostream>
#include <chrono>
namespace nc {
namespace {
struct FrameProfile {
    using Clock=std::chrono::steady_clock;
    Clock::time_point started=Clock::now();
    minecraft::Snapshot state;bool frame=false;unsigned width=0,height=0;
    ~FrameProfile(){
        if(!state.attached||!std::getenv("NC_MC_PROFILE"))return;
        static std::ofstream out("minecraft-host-profile.csv");static auto previous=started;static bool header=false;
        if(!header){out<<"frame_ms,bridge_update_ms,received_frames,received_bytes,width,height,playing,ultrakill,uploaded,input_ack_ms,input_frame_ms,input_upload_ms\n";header=true;}
        out<<std::chrono::duration<double,std::milli>(started-previous).count()<<','<<std::chrono::duration<double,std::milli>(Clock::now()-started).count()<<','<<state.frames<<','<<state.bytes<<','<<width<<','<<height<<','<<state.playing<<','<<state.ultrakill<<','<<frame<<','<<state.inputAckMs<<','<<state.inputFrameMs<<','<<state.inputUploadMs<<'\n';previous=started;
    }
};
}
void WorldView::updateMinecraft(minecraft::BridgeSession& bridge){
    const auto next=bridge.snapshot();
    if(next.attached&&!cameraOwner_.empty())setCameraMode(cameraOwner_,{});
    if(next.attached&&!minecraftState_.attached){playerBody_->setLinearVelocity({0,0,0});playerBody_->setGravityFactor(0);}
    if(!next.attached&&minecraftState_.attached){playerBody_->setGravityFactor(1);if(minecraftImage_)minecraftImage_->setVisible(false);if(minecraftLayer_){doriax::Engine::setScene(&scene_);doriax::Engine::removeScene(&minecraftScene_);minecraftLayer_=false;}}
    minecraftState_=next;
}
void WorldView::presentMinecraft(minecraft::BridgeSession& bridge){
    const auto next=bridge.snapshot();
    FrameProfile profile;profile.state=next;profile.width=minecraftWidth_;profile.height=minecraftHeight_;
    auto frame=bridge.takeFrame();if(!frame)return;
    profile.frame=true;profile.width=frame->width;profile.height=frame->height;
    if(std::getenv("NC_MC_CAPTURE")){static bool saved=false;if(!saved){saved=true;std::ofstream raw("minecraft-frame.rgba",std::ios::binary);raw.write(reinterpret_cast<const char*>(frame->rgba.data()),frame->rgba.size());std::ofstream("minecraft-frame-size.txt")<<frame->width<<' '<<frame->height;}}
    if(!minecraftImage_){
        // This is a video surface. Input must reach the bridge, not Doriax UI hit testing.
        minecraftScene_.setEnableUIEvents(false);minecraftScene_.load();minecraftImage_=std::make_unique<doriax::Image>(&minecraftScene_);
        minecraftImage_->setSize(frame->width,frame->height);minecraftImage_->createImage();minecraftImage_->setColor(1,1,1,1);
        minecraftImage_->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);
        // A stable placeholder avoids borrowing the worker frame for deferred creation.
        static unsigned char white[4]={255,255,255,255};
        doriax::TextureData data(1,1,4,doriax::ColorFormat::RGBA,4,white);data.setDataOwned(false);
        minecraftImage_->setTexture("NoContent:MinecraftFrame",data);
        auto& texture=minecraftImage_->getComponent<doriax::UIComponent>().texture;
        texture.setReleaseDataAfterLoad(false);
        texture.load();minecraftTexture_=texture.getRender();
    }
    if(!minecraftLayer_){doriax::Engine::setScene(&minecraftScene_);minecraftLayer_=true;}
    if(!minecraftTexture_)return;
    if(minecraftWidth_!=frame->width||minecraftHeight_!=frame->height){
        minecraftTexture_->destroyTexture();
#ifdef NC_DORIAX_LEGACY
        minecraftTexture_->createDynamicTexture("Minecraft stream",frame->width,frame->height,true);
#else
        minecraftTexture_->createDynamicTexture("Minecraft stream",frame->width,frame->height,
            doriax::ColorFormat::RGBA,doriax::TextureFilter::LINEAR,doriax::TextureWrap::CLAMP_TO_EDGE);
#endif
        minecraftImage_->getComponent<doriax::UIComponent>().needUpdateTexture=true;
        minecraftWidth_=frame->width;minecraftHeight_=frame->height;
    }
    // Minecraft menus can leave framebuffer alpha at 0.25. The stream is an
    // opaque screen, not a translucent UI layer; keep its RGB bytes unchanged.
    for(std::size_t i=3;i<frame->rgba.size();i+=4)frame->rgba[i]=255;
    minecraftTexture_->updateTexture(frame->rgba.data(),frame->rgba.size());bridge.markFrameUploaded(*frame);profile.state=bridge.snapshot();
    minecraftImage_->setSize(unsigned(doriax::Engine::getCanvasWidth()),unsigned(doriax::Engine::getCanvasHeight()));
    minecraftImage_->setVisible(true);
    if(std::getenv("NC_MC_CAPTURE")&&next.frames%10==0){const auto& ui=minecraftImage_->getComponent<doriax::UIComponent>();std::cout<<"[MC_VIEW] loaded="<<ui.loaded<<" vertices="<<ui.vertexCount<<" visible="<<minecraftImage_->isVisible()<<" size="<<minecraftImage_->getWidth()<<'x'<<minecraftImage_->getHeight()<<" texture="<<minecraftTexture_->isCreated()<<std::endl;}
}
}
