#include "PresentationResources.h"
#include "json.hpp"
#include "server/PrefabRegistry.h"
#include <cmath>
#include <cstring>
#include <functional>
#include <stdexcept>
namespace nc {
namespace {
using Json=nlohmann::json;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
std::uint32_t word(const std::vector<std::uint8_t>& b,std::size_t p){check(p+4<=b.size(),"truncated_glb");return b[p]|std::uint32_t(b[p+1])<<8|std::uint32_t(b[p+2])<<16|std::uint32_t(b[p+3])<<24;}
double number(const Json& j,const char* key,double fallback,double low,double high){double n=j.value(key,fallback);check(std::isfinite(n)&&n>=low&&n<=high,"invalid_hud_number");return n;}
}
bool presentationPath(const std::string& path,const char* prefix){
    if(path.rfind(prefix,0)!=0||path.size()>200||path.find('\\')!=std::string::npos||path.find(':')!=std::string::npos||path.find('\0')!=std::string::npos)return false;
    for(std::size_t p=0;p<path.size();){auto end=path.find('/',p);auto part=path.substr(p,end==std::string::npos?end:end-p);if(part.empty()||part=="."||part=="..")return false;if(end==std::string::npos)return true;p=end+1;}return false;
}
ViewModelResource readViewModel(const ModFileSystem& files,const std::string& path){
    check(presentationPath(path,"models/")&&path.size()>4&&path.substr(path.size()-4)==".glb","invalid_view_model_path");
    ViewModelResource result;result.bytes=files.readBytes(path);const auto& b=result.bytes;
    check(b.size()>=28&&b.size()<=16*1024*1024,"view_model_size_limit");
    check(word(b,0)==0x46546c67&&word(b,4)==2&&word(b,8)==b.size(),"invalid_glb_header");
    const auto size=word(b,12);check(size<=2*1024*1024&&20ull+size+8<=b.size()&&word(b,16)==0x4e4f534a,"invalid_glb_json");
    const auto j=Json::parse(b.begin()+20,b.begin()+20+size);const auto bin=20+size;
    check(word(b,bin+4)==0x004e4942&&bin+8ull+word(b,bin)==b.size(),"invalid_glb_bin");
    check(j.at("asset").at("version")=="2.0"&&j.at("buffers").size()==1,"invalid_gltf_version");
    check(!j.at("buffers")[0].contains("uri")&&j.at("buffers")[0].at("byteLength").get<std::size_t>()<=word(b,bin),"external_gltf_buffer");
    check(!j.contains("extensionsRequired"),"required_gltf_extension");
    const auto& views=j.at("bufferViews");check(views.size()<=2048,"gltf_buffer_limit");
    for(const auto& v:views){const auto offset=v.value("byteOffset",std::size_t(0)),length=v.at("byteLength").get<std::size_t>();check(v.at("buffer")==0&&offset<=word(b,bin)&&length<=word(b,bin)-offset,"invalid_gltf_buffer_range");}
    auto viewIndex=[&](int i){check(i>=0&&std::size_t(i)<views.size(),"invalid_gltf_buffer_view");};
    const auto& access=j.at("accessors");check(access.size()<=2048,"gltf_accessor_limit");
    std::size_t totalValues=0;
    for(const auto& a:access){check(!a.contains("sparse"),"sparse_view_model_unsupported");int vi=a.at("bufferView");viewIndex(vi);int type=a.at("componentType");auto shape=a.at("type").get<std::string>();
        int bytes=type==5126||type==5125?4:type==5123?2:type==5121?1:0;int dims=shape=="SCALAR"?1:shape=="VEC2"?2:shape=="VEC3"?3:shape=="VEC4"?4:shape=="MAT4"?16:0;
        std::size_t count=a.at("count"),offset=a.value("byteOffset",std::size_t(0)),length=views[vi].at("byteLength"),stride=views[vi].value("byteStride",std::size_t(bytes*dims));
        check(bytes&&dims&&count>0&&count<=200000&&stride>=std::size_t(bytes*dims)&&stride<=256&&offset<=length,"invalid_gltf_accessor");
        check((count-1)*stride+bytes*dims<=length-offset,"gltf_accessor_out_of_range");
        totalValues+=count*dims;check(totalValues<=2000000,"gltf_decoded_value_limit");
        if(type==5126){const auto start=bin+8+views[vi].value("byteOffset",std::size_t(0))+offset;for(std::size_t i=0;i<count;++i)for(int k=0;k<dims;++k){float value;std::memcpy(&value,b.data()+start+i*stride+k*4,4);check(std::isfinite(value)&&std::abs(value)<=1e9f,"invalid_gltf_float");}}
    }
    auto accessorIndex=[&](int i){check(i>=0&&std::size_t(i)<access.size(),"invalid_gltf_accessor_index");};
    const auto& nodes=j.at("nodes");check(nodes.size()<=512,"gltf_node_limit");
    std::vector<int> marks(nodes.size()),parents(nodes.size());
    std::function<void(int)> visit=[&](int i){check(i>=0&&std::size_t(i)<nodes.size(),"invalid_gltf_node");check(marks[i]!=1,"cyclic_gltf_nodes");if(marks[i]==2)return;marks[i]=1;for(int child:nodes[i].value("children",Json::array())){check(child>=0&&std::size_t(child)<nodes.size()&&++parents[child]<=1,"invalid_gltf_parent");visit(child);}marks[i]=2;};
    for(std::size_t i=0;i<nodes.size();++i)visit(int(i));
    const auto skins=j.value("skins",Json::array());check(skins.size()<=16,"gltf_skin_limit");
    for(const auto& skin:skins){
        const auto& joints=skin.at("joints");
        check(joints.is_array()&&!joints.empty()&&joints.size()<=64,"gltf_joint_limit_1_to_64");
        std::set<int> unique;
        for(int joint:joints)check(joint>=0&&std::size_t(joint)<nodes.size()&&unique.insert(joint).second,"invalid_gltf_joint");
        const int index=skin.at("inverseBindMatrices");
        accessorIndex(index);
        const auto& bind=access[index];
        check(bind.at("type")=="MAT4"&&bind.at("componentType")==5126&&bind.at("count")>=joints.size(),
              "invalid_inverse_bind_matrices_expected_float_mat4_per_joint");
    }
    const auto meshes=j.at("meshes");check(meshes.size()<=32,"gltf_mesh_limit");
    for(const auto& n:nodes){if(n.contains("mesh")){int index=n["mesh"];check(index>=0&&std::size_t(index)<meshes.size(),"invalid_gltf_mesh_index");}if(n.contains("skin")){int index=n["skin"];check(index>=0&&std::size_t(index)<skins.size(),"invalid_gltf_skin_index");}check(!n.contains("extensions"),"unsupported_gltf_node_extension");for(const char* field:{"translation","rotation","scale","matrix"})if(n.contains(field)){const auto& values=n[field];const int size=std::strcmp(field,"rotation")==0?4:std::strcmp(field,"matrix")==0?16:3;check(values.is_array()&&values.size()==size,"invalid_gltf_transform");for(const auto& x:values){double v=x;check(std::isfinite(v)&&std::abs(v)<=100000,"invalid_gltf_transform");}}}
    for(const auto& mesh:meshes){check(mesh.at("primitives").size()<=16,"gltf_primitive_limit");for(const auto& p:mesh.at("primitives")){check(p.value("mode",4)==4&&!p.contains("extensions"),"unsupported_gltf_primitive");accessorIndex(p.at("indices"));for(const auto& a:p.at("attributes").items())accessorIndex(a.value());}}
    for(const auto& image:j.value("images",Json::array())){check(!image.contains("uri")&&image.at("mimeType")=="image/png","external_gltf_image");int v=image.at("bufferView");viewIndex(v);const auto offset=bin+8+views[v].value("byteOffset",0u);check(views[v].at("byteLength").get<unsigned>()>=24&&offset+24<=b.size(),"invalid_gltf_image");auto be=[&](unsigned p){return std::uint32_t(b[p])<<24|std::uint32_t(b[p+1])<<16|std::uint32_t(b[p+2])<<8|b[p+3];};check(be(offset)==0x89504e47&&be(offset+16)>0&&be(offset+16)<=2048&&be(offset+20)>0&&be(offset+20)<=2048,"view_model_texture_limit");}
    for(const auto& animation:j.value("animations",Json::array())){std::string name=animation.at("name");check(!name.empty()&&name.size()<=64&&result.clips.size()<32&&!result.clips.count(name),"invalid_gltf_clip");double duration=0;
        for(const auto& s:animation.at("samplers")){int input=s.at("input"),output=s.at("output");accessorIndex(input);accessorIndex(output);check(access[input].at("type")=="SCALAR"&&access[input].at("componentType")==5126,"invalid_gltf_time");double end=access[input].at("max")[0];check(std::isfinite(end)&&end>=0&&end<=60,"gltf_animation_duration");duration=std::max(duration,end);}
        for(const auto& c:animation.at("channels")){int n=c.at("target").at("node"),s=c.at("sampler");check(n>=0&&std::size_t(n)<nodes.size()&&s>=0&&std::size_t(s)<animation.at("samplers").size(),"invalid_gltf_channel");}result.clips[name]=duration;}
    if(nodes.size()==1&&meshes.size()==1&&skins.empty()&&result.clips.empty()){
        const auto& node=nodes[0];const auto& primitives=meshes[0].at("primitives");
        result.batchableProjectile=node.value("mesh",-1)==0&&!node.contains("matrix")&&!node.contains("translation")&&!node.contains("rotation")&&!node.contains("scale")&&primitives.size()==1&&!primitives[0].contains("targets");
        if(result.batchableProjectile){const auto& attrs=primitives[0].at("attributes");result.batchableProjectile=attrs.size()==3&&attrs.contains("POSITION")&&attrs.contains("NORMAL")&&attrs.contains("TEXCOORD_0");}
        if(result.batchableProjectile){const int material=primitives[0].value("material",-1);const auto materials=j.value("materials",Json::array());result.batchableProjectile=material>=0&&std::size_t(material)<materials.size();if(result.batchableProjectile){const auto& mat=materials[material];const auto pbr=mat.value("pbrMetallicRoughness",Json::object());result.batchableProjectile=mat.value("extensions",Json::object()).contains("KHR_materials_unlit")&&pbr.contains("baseColorTexture")&&!pbr.contains("metallicRoughnessTexture")&&!mat.contains("normalTexture")&&!mat.contains("occlusionTexture")&&!mat.contains("emissiveTexture");}}
    }
    return result;
}
std::vector<HudElement> readHudLayout(const ModFileSystem& files,const std::string& path){
    check(presentationPath(path,"ui/"),"invalid_hud_path");auto bytes=files.readBytes(path);check(bytes.size()<=64*1024,"hud_layout_limit");auto j=Json::parse(bytes);check(j.is_array()&&j.size()<=32,"hud_widget_limit");std::vector<HudElement> result;std::set<std::string> ids;
    for(const auto& item:j){HudElement e;e.id=item.at("id");e.type=item.at("type");e.anchor=item.value("anchor",std::string("bottom_left"));e.text=item.value("text",std::string());e.texture=item.value("texture",std::string());
        check(validId(e.id)&&e.id.size()<=32&&ids.insert(e.id).second&&(e.type=="image"||e.type=="text")&&(e.anchor=="bottom_left"||e.anchor=="top_right"||e.anchor=="center"||e.anchor=="stretch"),"invalid_hud_widget");
        check(e.text.size()<=256&&e.text.find('\0')==std::string::npos,"invalid_hud_text");if(!e.texture.empty())check(presentationPath(e.texture,"textures/")&&files.exists(e.texture),"invalid_hud_texture");
        e.x=number(item,"x",0,-1920,1920);e.y=number(item,"y",0,-1080,1080);e.width=number(item,"width",1,1,1920);e.height=number(item,"height",1,1,1080);e.fontSize=number(item,"font_size",18,8,96);e.fill=item.value("fill",false);
        e.fillDirection=item.value("fill_direction",std::string("horizontal"));check(e.fillDirection=="horizontal"||e.fillDirection=="bottom_up","invalid_hud_fill_direction");e.rotation=number(item,"rotation",0,-45,45);
        if(item.contains("world_position")){
            const auto& point=item["world_position"];check(point.is_array()&&point.size()==3,"invalid_hud_world_position");
            std::array<double,3> value{};for(int i=0;i<3;++i){check(point[i].is_number(),"invalid_hud_world_position");value[i]=point[i];check(std::isfinite(value[i])&&std::abs(value[i])<=1000000,"invalid_hud_world_position");}
            e.worldPosition=value;
        }
        e.worldOcclusion=item.value("world_occlusion",true);
        e.worldEntranceDuration=number(item,"world_entrance_duration",0,0,5);
        e.worldEntranceX=number(item,"world_entrance_x",0,-1920,1920);
        e.worldEntranceY=number(item,"world_entrance_y",0,-1080,1080);
        if(item.contains("color")){check(item["color"].is_array()&&item["color"].size()==4,"invalid_hud_color");for(int i=0;i<4;++i){e.color[i]=item["color"][i];check(std::isfinite(e.color[i])&&e.color[i]>=0&&e.color[i]<=1,"invalid_hud_color");}}result.push_back(e);
    }return result;
}
}
