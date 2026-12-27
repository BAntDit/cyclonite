//
// Created by anton on 6/13/25.
//

#ifndef GFX_RESOURCE_MANAGER_H
#define GFX_RESOURCE_MANAGER_H

#include "core/configTraitMacro.h"
#include "resourceSharedRef.h"
#include "resourceUniqueRef.h"
#include <array>
#include <cassert>
#include <chrono>
#include <deque>
#include <metrix/type_list.h>
#include <mutex>
#include <numeric>
#include <shared_mutex>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace cyclonite::core {
class ResourceManagerBase
{
    friend class ResourceBase;

public:
    ResourceManagerBase() = default;

    [[nodiscard]] virtual auto isResourceValid(ResourceId id) const -> bool = 0;

    [[nodiscard]] virtual auto resourceTypeIndex(ResourceId id) const -> uint8_t = 0;

    virtual ~ResourceManagerBase() = default;

protected:
    virtual void releaseResourceImmediate(ResourceId id) = 0;

    virtual void releaseResourceDeferred(ResourceId id) = 0;

    static auto makeUniqueRef(ResourceBase* resource) -> ResourceUniqueRef
    {
        return ResourceUniqueRef{ resource->resourceId(), resource };
    }
};

namespace internal {
template<size_t TypeAlign, size_t... TypeAligns>
inline constexpr auto get_uniform_align() -> size_t
{
    if constexpr (sizeof...(TypeAligns) > 0) {
        auto result = TypeAlign;
        return ((result = std::lcm(result, TypeAligns)), ...);
    } else {
        return TypeAlign;
    }
}

template<size_t TypeSize, size_t... TypeSizes>
inline constexpr auto get_uniform_size() -> size_t
{
    if constexpr (sizeof...(TypeSizes) > 0) {
        auto result = TypeSize;
        return ((result = std::max(result, TypeSizes)), ...);
    } else {
        return TypeSize;
    }
}

template<typename T>
struct resource_traits_decl
{
    using yes_t = uint8_t;
    using no_t = uint16_t;

    DECLARE_CONFIG_TRAIT(items_per_chunk_count, uint16_t, 256)
};

template<typename T>
struct resource_traits
{
    static constexpr auto items_per_chunk_count_v = resource_traits_decl<T>::items_per_chunk_count();
};
} // internal

template<typename T>
concept ResourceConcept = std::is_base_of_v<ResourceBase, T>;

template<ResourceConcept... ResourceTypes>
class ResourceManager : public ResourceManagerBase
{
    template<typename ResourceList>
    struct ResourceMeta;

    template<ResourceConcept... Resources>
    struct ResourceMeta<metrix::type_list<Resources...>>
    {
        static constexpr size_t resource_type_count_v = sizeof...(Resources);

        static constexpr size_t uniform_align_v = internal::get_uniform_align<alignof(Resources)...>();

        static constexpr size_t uniform_size_v = internal::get_uniform_size<sizeof(Resources)...>();

        template<typename Res>
        static constexpr auto type_index_v() -> size_t
        {
            return metrix::type_list<Resources...>::template get_type_index<Res>::value;
        }

        static constexpr size_t invalid_resource_v = std::numeric_limits<size_t>::max();
    };

public:
    using resource_type_list_t = metrix::type_list<ResourceTypes...>;

    using resource_meta_t = ResourceMeta<resource_type_list_t>;

private:
    struct resource_block_t
    {
        alignas(resource_meta_t::uniform_align_v) std::byte bytes[resource_meta_t::uniform_size_v] = {};
    };

    using resource_deleter_f = void (*)(void*);

    struct resource_block_header_t
    {
        resource_block_header_t()
          : deleter{ [](void*) -> void {} } // empty deleter
          , version{ 1 }
          , chunk{ std::numeric_limits<uint16_t>::max() }
          , index{ std::numeric_limits<uint16_t>::max() }
          , type{ std::numeric_limits<uint8_t>::max() }
        {
        }

        resource_deleter_f deleter;
        uint32_t version;
        uint16_t chunk;
        uint16_t index;
        uint8_t type;
    };

    struct resource_storage_chunk_t
    {
        explicit resource_storage_chunk_t(uint16_t size = 255)
          : resources{}
          , freeIndices{}
        {
            resources.resize(size, resource_block_t{});
            freeIndices.resize(size, 0);

            std::iota(freeIndices.begin(), freeIndices.end(), 0);
        }

        std::vector<resource_block_t> resources;
        std::deque<uint32_t> freeIndices;
    };

    struct resource_storage_t
    {
        std::array<std::unordered_map<uint16_t, resource_storage_chunk_t>, resource_meta_t::resource_type_count_v>
          chunks = {};
    };

    struct resource_allocation_info_t
    {
        resource_allocation_info_t()
          : headerIndex{ std::numeric_limits<uint32_t>::max() }
          , chunkIndex{ std::numeric_limits<uint16_t>::max() }
          , blockIndex{ std::numeric_limits<uint16_t>::max() }
          , typeIndex{ std::numeric_limits<uint8_t>::max() }
        {
        }

        resource_allocation_info_t(uint32_t header, uint8_t type, uint16_t chunk, uint16_t index)
          : headerIndex{ header }
          , chunkIndex{ chunk }
          , blockIndex{ index }
          , typeIndex{ type }
        {
        }

        uint32_t headerIndex;
        uint16_t chunkIndex;
        uint16_t blockIndex;
        uint8_t typeIndex;
    };

public:
    friend class ResourceBase;

    ResourceManager() = default;

    ResourceManager(ResourceManager const&) = delete;

    ResourceManager(ResourceManager&&) = delete;

    ~ResourceManager() override;

    auto operator=(ResourceManager const&) -> ResourceManager& = delete;

    auto operator=(ResourceManager&&) -> ResourceManager& = delete;

    template<typename ResourceType, typename... Args>
    auto allocResource(Args&&... args) -> ResourceUniqueRef
        requires(resource_type_list_t::template has_type<ResourceType>::value);

    void gc(bool clearAll = false);

    [[nodiscard]] auto isResourceValid(ResourceId id) const -> bool final;

    [[nodiscard]] auto resourceTypeIndex(ResourceId id) const -> uint8_t final;

    template<typename... Res>
    [[nodiscard]] auto resourceCount() const -> uint32_t;

    [[nodiscard]] auto getResourceById(ResourceId id) const -> ResourceSharedRef;

protected:
    void releaseResourceImmediate(ResourceId id) override;

    void releaseResourceDeferred(ResourceId id) override;

    template<typename ResourceType>
    auto alloc() -> resource_allocation_info_t;

    void free(uint32_t headerIndex);

    mutable std::shared_mutex headersGuard_;

    std::vector<resource_block_header_t> headers_;
    std::vector<uint32_t> emptyHeaders_;
    resource_storage_t storage_;
    std::deque<std::pair<std::chrono::time_point<std::chrono::high_resolution_clock>, uint32_t>> garbage_;
};

template<ResourceConcept... ResourceTypes>
ResourceManager<ResourceTypes...>::~ResourceManager()
{
    gc(true);
}

template<ResourceConcept... ResourceTypes>
template<typename ResourceType>
auto ResourceManager<ResourceTypes...>::alloc() -> resource_allocation_info_t
{
    auto type = resource_meta_t::template type_index_v<ResourceType>();
    auto headerIndex = std::numeric_limits<uint32_t>::max();

    if (emptyHeaders_.empty()) {
        headerIndex = headers_.size();
        headers_.emplace_back();
    } else {
        headerIndex = emptyHeaders_.back();
        emptyHeaders_.pop_back();
    }
    assert(headerIndex < headers_.size());

    auto resourceChunkIndex = std::numeric_limits<uint16_t>::max();
    auto resourceBlockIndex = std::numeric_limits<uint16_t>::max();

    auto& chunks = storage_.chunks[type];
    for (auto& [id, chunk] : chunks) {
        if (!chunk.freeIndices.empty()) {
            resourceChunkIndex = id;
            break;
        }
    }

    if (resourceChunkIndex == std::numeric_limits<uint16_t>::max()) {
        auto chunkIndexNew = chunks.size();
        [[maybe_unused]] auto [_, success] = chunks.emplace(
          chunkIndexNew, resource_storage_chunk_t{ internal::resource_traits<ResourceType>::items_per_chunk_count_v });
        assert(success);

        resourceChunkIndex = chunkIndexNew;
    }

    assert(resourceChunkIndex != std::numeric_limits<uint16_t>::max());
    auto& chunk = chunks[resourceChunkIndex];
    resourceBlockIndex = chunk.freeIndices.back();
    chunk.freeIndices.pop_back();
    assert(resourceBlockIndex < chunk.resources.size());

    return resource_allocation_info_t{
        headerIndex, static_cast<uint8_t>(type), resourceChunkIndex, resourceBlockIndex
    };
}

template<ResourceConcept... ResourceTypes>
template<typename ResourceType, typename... Args>
auto ResourceManager<ResourceTypes...>::allocResource(Args&&... args) -> ResourceUniqueRef
    requires(resource_type_list_t::template has_type<ResourceType>::value)
{
    auto version = std::numeric_limits<uint32_t>::max();
    auto allocationInfo = resource_allocation_info_t{};

    {
        auto lock = std::unique_lock{ headersGuard_ }; // guard header ref
        allocationInfo = alloc<ResourceType>();

        auto& header = headers_[allocationInfo.headerIndex];
        header.chunk = allocationInfo.chunkIndex;
        header.index = allocationInfo.blockIndex;
        header.type = allocationInfo.typeIndex;
        header.deleter = [](void* ptr) -> void {
            auto* p = std::launder(reinterpret_cast<ResourceType*>(ptr));
            std::destroy_at(p);
        };

        version = header.version;
    }

    auto resourceId = ResourceId{ allocationInfo.headerIndex, version };

    auto& chunks = storage_.chunks[allocationInfo.typeIndex];
    auto& chunk = chunks[allocationInfo.chunkIndex];
    auto* memory = chunk.resources[allocationInfo.blockIndex].bytes;
    auto* r = new (memory) ResourceType(this, resourceId, std::forward<Args>(args)...);

    return makeUniqueRef(r->resourceBase());
}

template<ResourceConcept... ResourceTypes>
void ResourceManager<ResourceTypes...>::free(uint32_t headerIndex)
{
    auto deleter = resource_deleter_f{ nullptr };
    auto* memory = std::add_pointer_t<std::byte>{ nullptr };

    {
        auto lock = std::unique_lock{ headersGuard_ };

        auto& header = headers_[headerIndex];
        ++header.version;

        deleter = header.deleter;
        memory = storage_.chunks[header.type].at(header.chunk).resources[header.index].bytes;
    }

    // must be called without lock: destructor may release other resources
    deleter(memory);

    {
        auto lock = std::unique_lock{ headersGuard_ };

        auto& header = headers_[headerIndex];
        storage_.chunks[header.type].at(header.chunk).freeIndices.push_back(header.index);

        header.type = std::numeric_limits<uint8_t>::max();
        header.chunk = std::numeric_limits<uint16_t>::max();
        header.index = std::numeric_limits<uint16_t>::max();
        header.deleter = [](void*) -> void {};

        emptyHeaders_.push_back(headerIndex);
    }
}

template<ResourceConcept... ResourceTypes>
auto ResourceManager<ResourceTypes...>::isResourceValid(ResourceId id) const -> bool
{
    auto lock = std::shared_lock{ headersGuard_ };

    assert(id.index() < headers_.size());
    auto const& header = headers_[id.index()];

    return id.version() == header.version;
}

template<ResourceConcept... ResourceTypes>
auto ResourceManager<ResourceTypes...>::resourceTypeIndex(ResourceId id) const -> uint8_t
{
    auto lock = std::shared_lock{ headersGuard_ };

    assert(id.index() < headers_.size());
    auto const& header = headers_[id.index()];

    return header.type;
}

template<ResourceConcept... ResourceTypes>
void ResourceManager<ResourceTypes...>::releaseResourceImmediate(ResourceId id)
{
    assert(isResourceValid(id));
    free(id.index());
}

template<ResourceConcept... ResourceTypes>
void ResourceManager<ResourceTypes...>::releaseResourceDeferred(ResourceId id)
{
    assert(isResourceValid(id));

    auto lock = std::unique_lock{ headersGuard_ };
    garbage_.emplace_back(std::chrono::high_resolution_clock::now(), id.index());
}

template<ResourceConcept... ResourceTypes>
void ResourceManager<ResourceTypes...>::gc(bool clearAll)
{
    while (true) {
        auto headerIndex = std::numeric_limits<uint32_t>::max();

        {
            auto lock = std::unique_lock{ headersGuard_ };

            if (garbage_.empty()) {
                break;
            }

            auto [tp, index] = garbage_.front();
            auto ms =
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - tp);

            // TODO:: temporal gc logic
            if (ms.count() < 64 && !clearAll) {
                break;
            }

            garbage_.pop_front();
            headerIndex = index;
        }

        free(headerIndex); // takes the lock itself
    }
}

template<ResourceConcept... ResourceTypes>
template<typename... Res>
auto ResourceManager<ResourceTypes...>::resourceCount() const -> uint32_t
{
    auto count = uint32_t{ 0 };

    for (auto& [_0, _1, _2, index, type] : headers_) {
        if (type == std::numeric_limits<uint8_t>::max())
            continue;

        if constexpr (sizeof...(Res) == 0) {
            count++;
        } else if (((resource_meta_t::template type_index_v<Res>() == static_cast<size_t>(type)) || ...)) {
            count++;
        }
    }

    return count;
}

template<ResourceConcept... ResourceTypes>
auto ResourceManager<ResourceTypes...>::getResourceById(ResourceId id) const -> ResourceSharedRef
{
    auto lock = std::shared_lock{ headersGuard_ };

    if (id.index() >= headers_.size()) {
        return ResourceSharedRef{};
    }

    auto const& header = headers_[id.index()];
    if (id.version() != header.version || header.type >= resource_meta_t::resource_type_count_v) {
        return ResourceSharedRef{};
    }

    auto const& chunks = storage_.chunks[header.type];
    auto chunkIt = chunks.find(header.chunk);
    assert(chunkIt != chunks.end());

    auto const* resource =
      std::launder(reinterpret_cast<ResourceBase const*>(chunkIt->second.resources[header.index].bytes));

    return makeResourceSharedRefUnsafe(const_cast<ResourceBase*>(resource));
}
}

#endif // GFX_RESOURCE_MANAGER_H
