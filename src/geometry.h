
#ifndef CYCLONITE_GEOMETRY_H
#define CYCLONITE_GEOMETRY_H

#include "assetModuleBinary.h"
#include "core/hashTable.h"
#include "core/resourceSharedRef.h"
#include "fvf.h"
#include "gfx/common.h"
#include "gfx/geometryIndicesAllocation.h"
#include "resources/managedResource.h"
#include <metrix/containers.h>

namespace cyclonite {
class GeometryManager;

struct GeometryAttribute
{
    uint64_t bufferFvfMask;
    shared::VertexFormatFlags semantic;
    shared::AssetAccessorDataType type;
    shared::AssetAccessorComponentType componentType;
    uint8_t byteOffset; // offset per vertex
};

template<typename T>
concept AttributeContainerConcept = requires(T t) {
    typename std::decay_t<T>::value_type;

    { t.begin() };

    { t.end() };

    requires std::is_same_v<typename std::decay_t<T>::value_type, GeometryAttribute>;
};

class Geometry
  : public core::ResourceBase
  , public resources::ManagedResource<cyclonite::Geometry>
{
public:
    Geometry(core::ResourceManagerBase* resourceManager,
             core::ResourceId resourceId,
             resources::ResourceGroupBase* resourceGroup,
             std::string_view name,
             boost::uuids::uuid const& uuid,
             GeometryManager& geometryManager);

    void loadImpl(std::shared_ptr<shared::AssetMainBlock> const& asset);

    void prepareImpl(core::ResourceSharedRef deviceRef);

    void setIndices(core::ResourceSharedRef const& stagingRef, gfx::IndexType indexType, uint32_t indexCount);

    void setVertices(shared::VertexFormatFlagBits fvf, core::ResourceSharedRef const& stagingRef);

    template<AttributeContainerConcept AttributeContainer>
    void setupBufferLayout(AttributeContainer&& attributes);

    [[nodiscard]] auto getBufferByFVF(shared::VertexFormatFlagBits fvf) const -> core::ResourceSharedRef;

    [[nodiscard]] auto isIndexed() const -> bool { return indices_.indexCount() > 0; }

    [[nodiscard]] auto firstIndex() const -> uint32_t { return indices_.firstIndex(); }

    [[nodiscard]] auto indexCount() const -> uint32_t { return indices_.indexCount(); }

    [[nodiscard]] auto vertexCount() const -> uint32_t { return vertexCount_; }

    [[nodiscard]] auto indexBuffer() const -> core::ResourceSharedRef const& { return indices_.indexBuffer(); }

    [[nodiscard]] auto indexType() const  -> gfx::IndexType { return indices_.indexType(); }

    using core::ResourceBase::resourceBase;

private:
    static auto bytesPerComponentType(shared::AssetAccessorComponentType componentType) -> size_t;

    static auto componentCountByType(shared::AssetAccessorDataType type) -> uint8_t;

    constexpr static size_t max_attribute_count_v = 64;
    constexpr static size_t max_vertex_buffer_count_v = 16;

    struct raw_data_t
    {
        gfx::IndexType indexType;
        uint32_t indexCount;
        std::vector<std::byte> indexData;
        core::StaticHashTable<std::vector<std::byte>, max_vertex_buffer_count_v, uint64_t> vertexData;
    };

    std::unique_ptr<raw_data_t> rawData_;

    GeometryManager* geometryManager_;

    gfx::GeometryIndicesAllocation indices_;

    core::StaticHashTable<core::ResourceSharedRef, max_vertex_buffer_count_v, uint64_t> buffers_;
    core::StaticHashTable<uint8_t, max_vertex_buffer_count_v, uint64_t> bufferStrides_;
    core::StaticHashTable<GeometryAttribute, max_attribute_count_v, uint64_t> attributes_;

    uint32_t vertexCount_;

    gfx::PrimitiveTopology primitiveTopology_;
};

template<AttributeContainerConcept AttributeContainer>
void Geometry::setupBufferLayout(AttributeContainer&& attributes)
{
    buffers_.clear();
    bufferStrides_.clear();
    attributes_.clear();

    for (auto&& attr : attributes) {
        auto [fvf, semantic, type, componentType, byteOffset] = attr;

        auto strideIt = bufferStrides_.find(fvf);
        if (strideIt == bufferStrides_.end()) {
            auto [newIt, success] = bufferStrides_.add(uint8_t{ 0 }, fvf);
            assert(success);
            strideIt = newIt;
        }

        auto bytesPerComponent = bytesPerComponentType(componentType);
        auto componentCount = componentCountByType(type);

        auto& [_, stride] = (*strideIt);

        stride += componentCount * static_cast<uint8_t>(bytesPerComponent);

        auto buffIt = buffers_.find(fvf);
        if (buffIt == buffers_.end()) {
            auto [newIt, success] = buffers_.add(core::ResourceSharedRef{}, fvf);
            assert(success);
        }

        {
            auto [attrIt, success] = attributes_.add(attr, static_cast<uint64_t>(semantic));
            assert(success);
        }
    }
}
}

#endif // CYCLONITE_GEOMETRY_H
