
#ifndef CYCLONITE_GFX_VK_DRAW_INDEXED_INDIRECT_COMMANDS_H
#define CYCLONITE_GFX_VK_DRAW_INDEXED_INDIRECT_COMMANDS_H

#include "core/resourceSharedRef.h"
#include "gfx/common.h"
#include <boost/unordered/unordered_flat_map.hpp>
#include <vector>
#include <vulkan/vulkan.h>

namespace cyclonite::gfx::vulkan {
class DrawIndexedIndirectCommands
{
public:
    DrawIndexedIndirectCommands() = default;

    DrawIndexedIndirectCommands(core::ResourceSharedRef const& deviceRef, uint32_t initialCommandCount, IndexType type);

    [[nodiscard]] auto commandCount() const -> uint32_t { return commandCount_; }

    [[nodiscard]] auto capacity() const -> uint32_t { return shadowBuffer_.capacity(); }

    [[nodiscard]] auto state() const -> DrawIndirectCommandState { return state_; }

    [[nodiscard]] auto state() -> DrawIndirectCommandState& { return state_; }

    [[nodiscard]] auto staging() const -> core::ResourceSharedRef const& { return stagingRef_; }

    [[nodiscard]] auto indexCount(size_t commandIndex) const -> uint32_t;

    [[nodiscard]] auto indexCount(size_t commandIndex) -> uint32_t&;

    [[nodiscard]] auto firstIndex(size_t commandIndex) const -> uint32_t;

    [[nodiscard]] auto firstIndex(size_t commandIndex) -> uint32_t&;

    [[nodiscard]] auto vertexOffset(size_t commandIndex) const -> int32_t;

    [[nodiscard]] auto vertexOffset(size_t commandIndex) -> int32_t&;

    [[nodiscard]] auto instanceCount(size_t commandIndex) const -> uint32_t;

    [[nodiscard]] auto instanceCount(size_t commandIndex) -> uint32_t&;

    [[nodiscard]] auto firstInstance(size_t commandIndex) const -> uint32_t;

    [[nodiscard]] auto firstInstance(size_t commandIndex) -> uint32_t&;

    [[nodiscard]] auto indexType() const -> IndexType { return indexType_; }

    [[nodiscard]] auto commandIndex(uint64_t geometryId,
                                    int32_t vertexOffset,
                                    uint32_t firstIndex,
                                    uint32_t indexCount) const -> size_t;

    void addCommand(uint64_t geometryId,
                    uint32_t indexCount,
                    uint32_t firstIndex,
                    int32_t vertexOffset,
                    uint32_t instanceCount,
                    uint32_t firstInstance);

    void validateStaging();

    void reset();

private:
    void removeEmptyCommands();

    core::ResourceSharedRef deviceRef_;
    core::ResourceSharedRef stagingRef_;
    std::vector<VkDrawIndexedIndirectCommand> shadowBuffer_;
    // key: geometry id, vertex offset, first index, indexCount
    boost::unordered_flat_map<std::tuple<uint64_t, int32_t, uint32_t, uint32_t>, size_t> geometryToCommand_;
    VkDrawIndexedIndirectCommand* commandsPtr_;
    uint32_t commandCount_;
    IndexType indexType_;
    DrawIndirectCommandState state_;
};
}

#endif // CYCLONITE_GFX_VK_DRAW_INDEXED_INDIRECT_COMMANDS_H
