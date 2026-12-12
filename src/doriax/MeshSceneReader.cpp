#include "MeshSceneReader.h"
#include "Scene.h"
#include "component/MeshComponent.h"
#include "component/Transform.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace nc {
namespace {
using AT = doriax::AttributeType;
using DT = doriax::AttributeDataType;
constexpr std::size_t maxVertices = 4000000, maxIndices = 12000000;
struct Stream {
    const doriax::Buffer* buffer = nullptr;
    doriax::Attribute attribute;
    std::size_t step = 0, bytes = 0;
};
struct Layout {
    std::map<AT, Stream> streams;
    Stream position, normal, uv, color, index;
    bool hasNormal = false, hasUV = false, hasColor = false, indexed = false;
    bool deforming = false;
    std::size_t vertices = 0, indices = 0;
};
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::size_t width(DT type) {
    switch (type) {
    case DT::BYTE: case DT::UNSIGNED_BYTE: return 1;
    case DT::SHORT: case DT::UNSIGNED_SHORT: return 2;
    case DT::INT: case DT::UNSIGNED_INT: case DT::FLOAT: return 4;
    default: throw std::runtime_error("Unsupported attribute component type");
    }
}
Stream checked(Stream s, unsigned minElements, unsigned maxElements, bool index = false) {
    const auto& a = s.attribute;
    require(s.buffer && s.buffer->getData(), "Missing CPU buffer data");
    require(!a.getPerInstance() && !s.buffer->isInstanceBuffer(), "Per-instance stream is not local mesh geometry");
    require(a.getElements() >= minElements && a.getElements() <= maxElements, "Invalid attribute component count");
    const auto component = width(a.getDataType());
    s.bytes = component * a.getElements();
    // Index bindings have no stride; they are tightly packed by their index type.
    s.step = index ? component : s.buffer->getStride();
    require(s.step >= s.bytes, "Invalid or overlapping attribute stride");
    const auto size = s.buffer->getSize(), offset = a.getOffset();
    require(offset <= size, "Attribute offset exceeds buffer");
    if (a.getCount()) {
        require(s.bytes <= size - offset, "Attribute element exceeds buffer");
        require(std::size_t(a.getCount() - 1) <= (size - offset - s.bytes) / s.step,
            "Attribute count/stride exceeds buffer");
    }
    return s;
}
bool deformation(AT a) {
    return a == AT::BONEIDS || a == AT::BONEWEIGHTS ||
        (a >= AT::MORPHTARGET0 && a <= AT::MORPHTARGET7) ||
        (a >= AT::MORPHNORMAL0 && a <= AT::MORPHNORMAL3) ||
        (a >= AT::MORPHTANGENT0 && a <= AT::MORPHTANGENT1);
}
Layout resolve(const doriax::MeshComponent& mesh, unsigned submesh, unsigned uvSet) {
    require(submesh < mesh.numSubmeshes && submesh < mesh.submeshes.size(), "Submesh index out of bounds");
    require(uvSet <= 1, "UV selection must be 0 or 1");
    const auto& sub = mesh.submeshes[submesh];
    require(sub.primitiveType == doriax::PrimitiveType::TRIANGLES, "Only triangle lists are supported");
    std::map<std::string, const doriax::Buffer*> buffers;
    if (mesh.buffer.getSize()) buffers["vertices"] = &mesh.buffer;
    if (mesh.indices.getSize()) buffers["indices"] = &mesh.indices;
    require(mesh.numExternalBuffers <= mesh.eBuffers.size(), "External buffer count out of bounds");
    for (unsigned i = 0; i < mesh.numExternalBuffers; ++i)
        buffers[mesh.eBuffers[i].getName()] = &mesh.eBuffers[i];
    Layout l;
    // Same order as RenderSystem: implicit buffer attributes, then submesh overrides.
    for (const auto& b : buffers) if (b.second->isRenderAttributes())
        for (const auto& a : b.second->getAttributes())
            l.streams[a.first] = {b.second, a.second};
    for (const auto& a : sub.attributes) {
        auto b = buffers.find(a.second.getBufferName());
        require(b != buffers.end(), "Submesh attribute names a missing buffer");
        l.streams[a.first] = {b->second, a.second};
    }
    l.deforming = sub.hasSkinning || sub.hasMorphTarget;
    for (const auto& a : l.streams) l.deforming = l.deforming || deformation(a.first);
    auto get = [&](AT a, Stream& s) {
        auto it = l.streams.find(a);
        if (it == l.streams.end()) return false;
        s = it->second;
        return true;
    };
    require(get(AT::POSITION, l.position), "Missing POSITION attribute");
    l.position = checked(l.position, 3, 3);
    l.vertices = l.position.attribute.getCount();
    require(l.vertices && l.vertices <= maxVertices, "Empty POSITION or vertex limit exceeded");
    l.hasNormal = get(AT::NORMAL, l.normal);
    l.hasUV = get(uvSet ? AT::TEXCOORD2 : AT::TEXCOORD1, l.uv);
    require(l.hasUV || (!l.streams.count(AT::TEXCOORD1) && !l.streams.count(AT::TEXCOORD2)),
        "Requested UV set is missing");
    l.hasColor = get(AT::COLOR, l.color);
    auto vertexStream = [&](Stream& s, unsigned lo, unsigned hi) {
        s = checked(s, lo, hi);
        require(s.attribute.getCount() >= l.vertices, "Vertex attribute is shorter than POSITION");
    };
    if (l.hasNormal) vertexStream(l.normal, 3, 3);
    if (l.hasUV) vertexStream(l.uv, 2, 2);
    if (l.hasColor) vertexStream(l.color, 3, 4);
    l.indexed = get(AT::INDEX, l.index);
    if (l.indexed) {
        auto type = l.index.attribute.getDataType();
        require(type == DT::UNSIGNED_BYTE || type == DT::UNSIGNED_SHORT || type == DT::UNSIGNED_INT,
            "Index attribute must use unsigned integers");
        // Doriax's managed IndexBuffer inherits Attribute's normalized=true default.
        // Index binding ignores normalization, so always read raw integer indices.
        l.index = checked(l.index, 1, 1, true);
        l.indices = l.index.attribute.getCount();
    } else l.indices = l.vertices;
    require(l.indices != 0, "Empty submesh (no triangles)");
    require(l.indices <= maxIndices && l.indices % 3 == 0, "Incomplete triangle list or index limit exceeded");
    return l;
}
const unsigned char* address(const Stream& s, std::size_t i) {
    return s.buffer->getData() + s.attribute.getOffset() + i * s.step;
}
template<class T> T load(const unsigned char* p) {
    T v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}
float scalar(const Stream& s, std::size_t i, unsigned component) {
    const auto type = s.attribute.getDataType();
    const auto* p = address(s, i) + component * width(type);
    const bool n = s.attribute.getNormalized();
    switch (type) {
    case DT::FLOAT: return load<float>(p);
    case DT::BYTE: {auto v=load<std::int8_t>(p); return n ? std::max(-1.f,v/127.f) : float(v);}
    case DT::UNSIGNED_BYTE: {auto v=load<std::uint8_t>(p); return n ? v/255.f : float(v);}
    case DT::SHORT: {auto v=load<std::int16_t>(p); return n ? std::max(-1.f,v/32767.f) : float(v);}
    case DT::UNSIGNED_SHORT: {auto v=load<std::uint16_t>(p); return n ? v/65535.f : float(v);}
    case DT::INT: {auto v=load<std::int32_t>(p); return n ? float(std::max(-1.0,double(v)/2147483647.0)) : float(v);}
    case DT::UNSIGNED_INT: {auto v=load<std::uint32_t>(p); return n ? float(double(v)/4294967295.0) : float(v);}
    default: throw std::runtime_error("Unsupported component type");
    }
}
void hashBytes(std::uint64_t& h, const void* bytes, std::size_t count) {
    auto p = static_cast<const unsigned char*>(bytes);
    while (count--) {h ^= *p++; h *= 1099511628211ull;}
}
template<class T> void hashValue(std::uint64_t& h, const T& v) { hashBytes(h, &v, sizeof(v)); }
std::uint64_t fingerprint(const Layout& l, unsigned uvSet) {
    std::uint64_t h = 14695981039346656037ull;
    const unsigned version = 1;
    hashValue(h, version); hashValue(h, uvSet); hashValue(h, l.deforming);
    auto stream = [&](const Stream& s, std::size_t count, bool present) {
        hashValue(h, present);
        if (!present) return;
        const auto type=s.attribute.getDataType(); const auto elements=s.attribute.getElements();
        const auto normalized=s.attribute.getNormalized();
        hashValue(h,type); hashValue(h,elements); hashValue(h,normalized); hashValue(h,count);
        // Hash actual elements, excluding padding and unrelated accessors in the same view.
        for (std::size_t i=0; i<count; ++i) hashBytes(h,address(s,i),s.bytes);
    };
    stream(l.position,l.vertices,true); stream(l.normal,l.vertices,l.hasNormal);
    stream(l.uv,l.vertices,l.hasUV); stream(l.color,l.vertices,l.hasColor);
    stream(l.index,l.indices,l.indexed);
    return h;
}
MeshReadResult describe(const Layout& l, unsigned uvSet) {
    MeshReadResult r;
    r.fingerprint=fingerprint(l,uvSet); r.unsupportedDeformation=l.deforming;
    r.hasUV=l.hasUV; r.hasColor=l.hasColor; r.hasNormal=l.hasNormal; r.valid=true;
    if (l.deforming) r.diagnostic="Skin/morph deformation is unsupported; decoded undeformed base geometry";
    return r;
}
MeshReadResult read(const doriax::MeshComponent& mesh, unsigned submesh, unsigned uvSet,
                    const MeshReadResult* previous, bool hashOnly) {
    MeshReadResult r;
    try {
        const auto l=resolve(mesh,submesh,uvSet);
        r=describe(l,uvSet);
        if (hashOnly) return r;
        if (previous && previous->valid && previous->mesh && previous->fingerprint==r.fingerprint) {
            r.mesh=previous->mesh;
            return r;
        }
        std::vector<lighting::Vertex> vertices(l.vertices);
        for (std::size_t i=0;i<l.vertices;++i) {
            auto& v=vertices[i];
            v.position={scalar(l.position,i,0),scalar(l.position,i,1),scalar(l.position,i,2)};
            if(l.hasNormal) v.normal={scalar(l.normal,i,0),scalar(l.normal,i,1),scalar(l.normal,i,2)};
            if(l.hasUV) v.uv={scalar(l.uv,i,0),scalar(l.uv,i,1)};
            if(l.hasColor) v.color={scalar(l.color,i,0),scalar(l.color,i,1),scalar(l.color,i,2),
                l.color.attribute.getElements()==4 ? scalar(l.color,i,3) : 1.f};
        }
        std::vector<std::uint32_t> indices(l.indices);
        for(std::size_t i=0;i<l.indices;++i) {
            std::uint32_t value=static_cast<std::uint32_t>(i);
            if(l.indexed) {
                const auto* p=address(l.index,i);
                switch(l.index.attribute.getDataType()) {
                case DT::UNSIGNED_BYTE: value=load<std::uint8_t>(p); break;
                case DT::UNSIGNED_SHORT: value=load<std::uint16_t>(p); break;
                case DT::UNSIGNED_INT: value=load<std::uint32_t>(p); break;
                default: throw std::runtime_error("Invalid index type");
                }
            }
            require(value<l.vertices,"Index exceeds POSITION count");
            indices[i]=value;
        }
        std::string error;
        r.mesh=lighting::Mesh::create(vertices,indices,&error);
        require(bool(r.mesh),error.c_str());
    } catch(const std::exception& e) {
        r.valid=false; r.mesh.reset(); r.diagnostic=e.what();
    }
    return r;
}
} // namespace

MeshReadResult readMeshSubmesh(const doriax::MeshComponent& mesh, unsigned submesh,
    unsigned uvSet, const MeshReadResult* previous) { return read(mesh,submesh,uvSet,previous,false); }
MeshReadResult fingerprintMeshSubmesh(const doriax::MeshComponent& mesh, unsigned submesh,
    unsigned uvSet) { return read(mesh,submesh,uvSet,nullptr,true); }

MeshWorldTransformResult worldTransform(doriax::Scene& scene, doriax::Entity entity) {
    MeshWorldTransformResult r;
    try {
        std::set<doriax::Entity> visited;
        std::vector<doriax::Matrix4> chain;
        require(entity!=NULL_ENTITY,"Cannot read null entity transform");
        while(entity!=NULL_ENTITY) {
            require(visited.insert(entity).second,"Transform hierarchy cycle");
            require(chain.size()<4096,"Transform hierarchy depth limit exceeded");
            require(scene.isEntityCreated(entity),"Missing hierarchy entity");
            const auto* t=scene.findComponent<doriax::Transform>(entity);
            require(t!=nullptr,"Missing hierarchy Transform");
            const float components[]={t->position.x,t->position.y,t->position.z,
                t->scale.x,t->scale.y,t->scale.z,t->rotation.w,t->rotation.x,t->rotation.y,t->rotation.z};
            for(float x:components) require(std::isfinite(x),"Nonfinite hierarchy TRS");
            chain.push_back(doriax::Matrix4::translateMatrix(t->position) *
                t->rotation.getRotationMatrix() * doriax::Matrix4::scaleMatrix(t->scale));
            entity=t->parent;
        }
        doriax::Matrix4 world;
        for(auto it=chain.rbegin();it!=chain.rend();++it) world=world * *it;
        lighting::Transform result;
        for(unsigned row=0;row<3;++row) for(unsigned col=0;col<4;++col) {
            const auto v=world.get(col,row);
            require(std::isfinite(v),"Nonfinite composed hierarchy matrix");
            result.m[row*4+col]=v;
        }
        r.transform=result; r.valid=true;
    } catch(const std::exception& e) {r.diagnostic=e.what();}
    return r;
}

bool validateMeshSceneReader(std::string* diagnostic) {
    try {
        // View data starts before each accessor. Nonzero offsets and padded strides
        // exercise the same addressing used by interleaved glTF external buffers.
        doriax::MeshComponent mesh;
        mesh.numSubmeshes=1; mesh.numExternalBuffers=4;
        std::vector<unsigned char> positions(4+3*16), uvs(2+3*8), colors(1+3*4), indices(2+3*2);
        const float p[3][3]={{0,0,0},{2,0,0},{0,3,0}};
        const std::uint16_t uv[3][2]={{0,0},{65535,0},{0,65535}};
        const unsigned char color[3][4]={{255,0,0,255},{0,255,0,128},{0,0,255,255}};
        const std::uint16_t ix[3]={0,1,2};
        for(unsigned i=0;i<3;++i) {
            std::memcpy(positions.data()+4+i*16,p[i],12);
            std::memcpy(uvs.data()+2+i*8,uv[i],4);
            std::memcpy(colors.data()+1+i*4,color[i],4);
        }
        std::memcpy(indices.data()+2,ix,6);
        auto bind=[&](unsigned slot,const char* name,std::vector<unsigned char>& bytes,unsigned stride,
                     AT semantic,DT type,unsigned elements,std::size_t offset,bool normalized) {
            auto& b=mesh.eBuffers[slot]; b.setName(name); b.setData(bytes.data(),bytes.size());
            b.setStride(stride); b.setRenderAttributes(false);
            mesh.submeshes[0].attributes[semantic]=doriax::Attribute(type,name,elements,offset,3,normalized,false);
        };
        bind(0,"p",positions,16,AT::POSITION,DT::FLOAT,3,4,false);
        bind(1,"uv",uvs,8,AT::TEXCOORD1,DT::UNSIGNED_SHORT,2,2,true);
        bind(2,"c",colors,4,AT::COLOR,DT::UNSIGNED_BYTE,4,1,true);
        bind(3,"i",indices,2,AT::INDEX,DT::UNSIGNED_SHORT,1,2,false);
        auto first=readMeshSubmesh(mesh,0);
        require(first.valid && first.mesh,"Selfcheck: external decode failed");
        require(first.mesh->vertices()[1].position.x==2 && first.mesh->vertices()[2].uv.y==1 &&
            first.mesh->vertices()[1].color.g==1 && std::abs(first.mesh->vertices()[1].color.a-128.f/255)<1e-6f &&
            first.mesh->bounds().max.y==3,"Selfcheck: attribute conversion/bounds failed");
        require(fingerprintMeshSubmesh(mesh,0).fingerprint==first.fingerprint,"Selfcheck: fingerprint mismatch");
        require(readMeshSubmesh(mesh,0,0,&first).mesh==first.mesh,"Selfcheck: cache did not reuse mesh");
        positions[4+12]=123; // Padding must not invalidate immutable geometry.
        require(fingerprintMeshSubmesh(mesh,0).fingerprint==first.fingerprint,"Selfcheck: padding was hashed");
        float changed=4; std::memcpy(positions.data()+4+16,&changed,4);
        auto second=readMeshSubmesh(mesh,0,0,&first);
        require(second.valid && second.mesh!=first.mesh && second.fingerprint!=first.fingerprint &&
            first.mesh->vertices()[1].position.x==2,"Selfcheck: invalidation/immutability failed");
        mesh.submeshes[0].attributes[AT::INDEX].setOffset(indices.size());
        require(!readMeshSubmesh(mesh,0),"Selfcheck: truncated index stream accepted");
        mesh.submeshes[0].attributes[AT::INDEX].setOffset(2);
        std::uint16_t bad=3; std::memcpy(indices.data()+2,&bad,2);
        require(!readMeshSubmesh(mesh,0),"Selfcheck: out-of-range index accepted");
        std::memcpy(indices.data()+2,ix,6);
        mesh.submeshes[0].attributes[AT::INDEX].setCount(0);
        require(!readMeshSubmesh(mesh,0),"Selfcheck: empty indices fell back to vertices");
        mesh.submeshes[0].attributes.erase(AT::INDEX);
        require(readMeshSubmesh(mesh,0).valid,"Selfcheck: nonindexed triangle failed");
        require(!readMeshSubmesh(mesh,0,1),"Selfcheck: missing requested UV set accepted");
        mesh.submeshes[0].attributes[AT::TEXCOORD2]=mesh.submeshes[0].attributes.at(AT::TEXCOORD1);
        const auto secondary=readMeshSubmesh(mesh,0,1);
        require(secondary.valid && secondary.mesh->vertices()[2].uv.y==1,"Selfcheck: secondary UV failed");
        mesh.submeshes[0].attributes.erase(AT::TEXCOORD2);
        // Signed normalized UVs, including the signed minimum's saturation to -1.
        const std::int16_t signedUV[3][2]={{-32768,0},{32767,0},{0,32767}};
        for(unsigned i=0;i<3;++i) std::memcpy(uvs.data()+2+i*8,signedUV[i],4);
        mesh.submeshes[0].attributes[AT::TEXCOORD1].setDataType(DT::SHORT);
        auto signedRead=readMeshSubmesh(mesh,0);
        require(signedRead.valid && signedRead.mesh->vertices()[0].uv.x==-1 &&
            signedRead.mesh->vertices()[1].uv.x==1,"Selfcheck: signed normalization failed");
        std::vector<unsigned char> wideIndices(4+12), byteIndices{99,0,1,2};
        const std::uint32_t wide[3]={0,1,2};
        std::memcpy(wideIndices.data()+4,wide,12);
        bind(3,"i",wideIndices,4,AT::INDEX,DT::UNSIGNED_INT,1,4,false);
        require(readMeshSubmesh(mesh,0).valid,"Selfcheck: uint32 indices failed");
        std::uint32_t huge=0xffffffffu; std::memcpy(wideIndices.data()+4,&huge,4);
        require(!readMeshSubmesh(mesh,0),"Selfcheck: uint32 index overflow accepted");
        bind(3,"i",byteIndices,1,AT::INDEX,DT::UNSIGNED_BYTE,1,1,false);
        require(readMeshSubmesh(mesh,0).valid,"Selfcheck: uint8 indices failed");
        float nan=std::numeric_limits<float>::quiet_NaN();
        std::memcpy(positions.data()+4,&nan,4);
        require(!readMeshSubmesh(mesh,0),"Selfcheck: NaN position accepted");
        std::memcpy(positions.data()+4,p[0],12);
        mesh.submeshes[0].attributes[AT::BONEIDS]=mesh.submeshes[0].attributes.at(AT::COLOR);
        auto base=readMeshSubmesh(mesh,0);
        require(base.valid && base.unsupportedDeformation,"Selfcheck: deformation flag missing");
        mesh.submeshes[0].attributes.erase(AT::BONEIDS);
        mesh.submeshes[0].attributes[AT::COLOR].setOffset(std::numeric_limits<std::size_t>::max());
        require(!readMeshSubmesh(mesh,0),"Selfcheck: overflowing offset accepted");
        require(!readMeshSubmesh(mesh,1),"Selfcheck: invalid submesh accepted");
        // Managed buffer fallback, with explicit submesh INDEX overriding the full buffer.
        doriax::MeshComponent managed;
        managed.numSubmeshes=1;
        managed.buffer.addAttribute(AT::POSITION,3);
        for(const auto& vertex:p) managed.buffer.addVector3(AT::POSITION,{vertex[0],vertex[1],vertex[2]});
        for(auto index:ix) managed.indices.addUInt16(AT::INDEX,index);
        const auto managedRead=readMeshSubmesh(managed,0);
        if(!managedRead) throw std::runtime_error("Selfcheck: managed buffers: "+managedRead.diagnostic);
        managed.submeshes[0].attributes[AT::INDEX]=doriax::Attribute(DT::UNSIGNED_SHORT,"indices",1,0,0,false,false);
        require(!readMeshSubmesh(managed,0),"Selfcheck: explicit empty index override ignored");
        if(diagnostic) diagnostic->clear();
        return true;
    } catch(const std::exception& e) {if(diagnostic)*diagnostic=e.what(); return false;}
}
} // namespace nc
