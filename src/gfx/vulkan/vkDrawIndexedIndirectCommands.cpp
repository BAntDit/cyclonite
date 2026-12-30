
#include "vkDrawIndexedIndirectCommands.h"
#include "gfx/buffer.h"
#include "gfx/device.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace cyclonite::gfx::vulkan {
DrawIndexedIndirectCommands::DrawIndexedIndirectCommands(core::ResourceSharedRef const& deviceRef,
                                                         uint32_t initialCommandCount,
                                                         IndexType type)
  : deviceRef_{ deviceRef }
  , stagingRef_{}
  , shadowBuffer_{}
  , geometryToCommand_{}
  , commandsPtr_{ nullptr }
  , commandCount_{ 0 }
  , indexType_{ type }
  , state_{ DrawIndirectCommandState::UPDATE_NOTHING }
{
    shadowBuffer_.resize(initialCommandCount);
}

auto DrawIndexedIndirectCommands::indexCount(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].indexCount;
}

auto DrawIndexedIndirectCommands::indexCount(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].indexCount;
}

auto DrawIndexedIndirectCommands::firstIndex(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstIndex;
}

auto DrawIndexedIndirectCommands::firstIndex(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstIndex;
}

auto DrawIndexedIndirectCommands::vertexOffset(size_t commandIndex) const -> int32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].vertexOffset;
}

auto DrawIndexedIndirectCommands::vertexOffset(size_t commandIndex) -> int32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].vertexOffset;
}

auto DrawIndexedIndirectCommands::instanceCount(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].instanceCount;
}

auto DrawIndexedIndirectCommands::instanceCount(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].instanceCount;
}

auto DrawIndexedIndirectCommands::firstInstance(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstInstance;
}

auto DrawIndexedIndirectCommands::firstInstance(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstInstance;
}

auto DrawIndexedIndirectCommands::commandIndex(uint64_t geometryId,
                                               int32_t vertexOffset,
                                               uint32_t firstIndex,
                                               uint32_t indexCount) const -> size_t
{
    auto idx = std::numeric_limits<size_t>::max();
    if (auto it = geometryToCommand_.find(std::make_tuple(geometryId, vertexOffset, firstIndex, indexCount));
        it != geometryToCommand_.end()) {
        idx = it->second;
    }
    return idx;
}

void DrawIndexedIndirectCommands::addCommand(uint64_t geometryId,
                                             uint32_t indexCount,
                                             uint32_t firstIndex,
                                             int32_t vertexOffset,
                                             uint32_t instanceCount,
                                             uint32_t firstInstance)
{
    if (geometryToCommand_.contains(std::make_tuple(geometryId, vertexOffset, firstIndex, indexCount))) {
        assert(false);
        return;
    }

    if (shadowBuffer_.size() == commandCount_) {
        if (commandCount_ > 0) {
            shadowBuffer_.resize(commandCount_ * 2);
        } else if (shadowBuffer_.capacity() > shadowBuffer_.size()) {
            shadowBuffer_.resize(shadowBuffer_.capacity());
        } else {
            shadowBuffer_.resize(shadowBuffer_.size() + 1);
        }
    }

    auto [it, success] =
      geometryToCommand_.emplace(std::make_tuple(geometryId, vertexOffset, firstIndex, indexCount), commandCount_);
    assert(success);

    assert(commandCount_ < shadowBuffer_.size());
    auto& command = shadowBuffer_[commandCount_++];
    command.indexCount = indexCount;
    command.firstIndex = firstIndex;
    command.vertexOffset = vertexOffset;
    command.instanceCount = instanceCount;
    command.firstInstance = firstInstance;

    state_ = DrawIndirectCommandState::UPDATE_STAGING;
}

void DrawIndexedIndirectCommands::validateStaging()
{
    assert(commandCount_ <= shadowBuffer_.size());

    auto commandsEnd = std::next(shadowBuffer_.begin(), commandCount_);
    if (std::any_of(shadowBuffer_.begin(), commandsEnd, [](auto const& c) -> bool { return c.instanceCount == 0; })) {
        removeEmptyCommands();
    }

    if (commandCount_ == 0) {
        state_ = DrawIndirectCommandState::UPDATE_NOTHING;
        return;
    }

    auto byteSize = commandCount_ * sizeof(VkDrawIndexedIndirectCommand);

    if (stagingRef_.valid()) {
        auto& staging = stagingRef_.as<gfx::Buffer>();
        auto size = staging.size();

        if (size < byteSize) {
            stagingRef_ = core::ResourceSharedRef{};
            commandsPtr_ = nullptr;
        }
    }

    auto& device = deviceRef_.as<gfx::Device>();

    if (!stagingRef_.valid()) {
        stagingRef_ = device.createBuffer(
          gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::HOST_ACCESS_SEQUENTIAL_WRITE,
                                            gfx::GpuMemoryAllocationFlags::PERSISTENT_MAPPED_MEMORY },
          gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::TRANSFER_SRC },
          byteSize);

        auto& staging = stagingRef_.as<gfx::Buffer>();

        commandsPtr_ = reinterpret_cast<VkDrawIndexedIndirectCommand*>(staging.map());
    }

    // command index in the staging must be the same as in the shadow buffer (shaders use it as draw id)
    memcpy(commandsPtr_, shadowBuffer_.data(), byteSize);

    state_ = DrawIndirectCommandState::UPDATE_HW_BUFFER;
}

void DrawIndexedIndirectCommands::removeEmptyCommands()
{
    constexpr auto removed_command_v = std::numeric_limits<size_t>::max();

    auto newIndices = std::vector<size_t>(commandCount_, removed_command_v);
    auto writeIndex = uint32_t{ 0 };

    for (auto readIndex = uint32_t{ 0 }; readIndex < commandCount_; readIndex++) {
        if (shadowBuffer_[readIndex].instanceCount == 0) {
            continue;
        }

        shadowBuffer_[writeIndex] = shadowBuffer_[readIndex];
        newIndices[readIndex] = writeIndex++;
    }

    commandCount_ = writeIndex;

    // commands were moved, so geometries have to refer to the new indices
    boost::unordered::erase_if(geometryToCommand_, [&newIndices](auto const& geometryCommand) -> bool {
        return newIndices[geometryCommand.second] == removed_command_v;
    });

    for (auto& [_, commandIndex] : geometryToCommand_) {
        commandIndex = newIndices[commandIndex];
    }
}

void DrawIndexedIndirectCommands::reset()
{
    commandCount_ = 0;
    shadowBuffer_.clear();
    geometryToCommand_.clear();
    state_ = DrawIndirectCommandState::UPDATE_NOTHING;
}
}
