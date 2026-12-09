//
// Created by anton on 11/3/26.
//

#include "vkDrawIndirectCommands.h"
#include "gfx/buffer.h"
#include "gfx/device.h"

namespace cyclonite::gfx::vulkan {
DrawIndirectCommands::DrawIndirectCommands(core::ResourceSharedRef const& deviceRef, uint32_t initialCommandCount)
  : deviceRef_{ deviceRef }
  , stagingRef_{}
  , shadowBuffer_{}
  , geometryToCommand_{}
  , commandsPtr_{ nullptr }
  , commandCount_{ 0 }
  , state_{ DrawIndirectCommandState::UPDATE_NOTHING }
{
    shadowBuffer_.resize(initialCommandCount);
}

void DrawIndirectCommands::addCommand(uint64_t geometryId,
                                      uint32_t vertexCount,
                                      uint32_t firstVertex,
                                      uint32_t instanceCount,
                                      uint32_t firstInstance)
{
    if (geometryToCommand_.contains(std::make_tuple(geometryId, firstVertex, vertexCount))) {
        assert(false);
        return;
    }

    if (shadowBuffer_.size() == commandCount_) {
        shadowBuffer_.resize(commandCount_ * 2);
    }

    auto [it, success] =
      geometryToCommand_.emplace(std::make_tuple(geometryId, firstVertex, vertexCount), commandCount_);
    assert(success);

    assert(commandCount_ < shadowBuffer_.size());
    auto& command = shadowBuffer_[commandCount_++];

    command.vertexCount = vertexCount;
    command.firstVertex = firstVertex;
    command.instanceCount = instanceCount;
    command.firstInstance = firstInstance;

    state_ = DrawIndirectCommandState::UPDATE_STAGING;
}

auto DrawIndirectCommands::vertexCount(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].vertexCount;
}

auto DrawIndirectCommands::vertexCount(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].vertexCount;
}

auto DrawIndirectCommands::firstVertex(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstVertex;
}

auto DrawIndirectCommands::firstVertex(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstVertex;
}

auto DrawIndirectCommands::instanceCount(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].instanceCount;
}

auto DrawIndirectCommands::instanceCount(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].instanceCount;
}

auto DrawIndirectCommands::firstInstance(size_t commandIndex) const -> uint32_t
{
    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstInstance;
}

auto DrawIndirectCommands::firstInstance(size_t commandIndex) -> uint32_t&
{
    state_ = DrawIndirectCommandState::UPDATE_STAGING;

    assert(commandIndex < shadowBuffer_.size());
    return shadowBuffer_[commandIndex].firstInstance;
}

auto DrawIndirectCommands::commandIndex(uint64_t geometryId, uint32_t firstVertex, uint32_t vertexCount) const -> size_t
{
    auto idx = std::numeric_limits<size_t>::max();
    if (auto it = geometryToCommand_.find(std::make_tuple(geometryId, firstVertex, vertexCount));
        it != geometryToCommand_.end()) {
        idx = it->second;
    }
    return idx;
}

void DrawIndirectCommands::validateStaging()
{
    auto readIndex = size_t{ 0 };
    auto writeIndex = size_t{ 0 };
    auto copySkipped = false;

    auto byteSize = commandCount_ * sizeof(VkDrawIndirectCommand);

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

        commandsPtr_ = reinterpret_cast<VkDrawIndirectCommand*>(staging.map());
    }

    commandCount_ = 0;

    while (readIndex < shadowBuffer_.size()) {
        auto& command = shadowBuffer_[readIndex++];

        if (command.instanceCount == 0) {
            copySkipped = true;
            continue;
        }

        if (copySkipped) {
            auto originalReadIndex = readIndex;
            while (originalReadIndex > writeIndex && readIndex < shadowBuffer_.size()) {
                auto& dst = shadowBuffer_[writeIndex];
                auto& src = shadowBuffer_[readIndex++];
                memcpy(&dst, &src, sizeof(VkDrawIndirectCommand));
                memcpy(commandsPtr_ + writeIndex, &src, sizeof(VkDrawIndirectCommand));

                writeIndex++;
                commandCount_++;
            }
            copySkipped = false;
        }

        if (readIndex < shadowBuffer_.size()) {
            auto& src = shadowBuffer_[readIndex++];
            memcpy(commandsPtr_ + writeIndex++, &src, sizeof(VkDrawIndirectCommand));
            commandCount_++;
        }
    }

    state_ = DrawIndirectCommandState::UPDATE_HW_BUFFER;
}

void DrawIndirectCommands::reset()
{
    commandCount_ = 0;
    shadowBuffer_.clear();
    geometryToCommand_.clear();
    state_ = DrawIndirectCommandState::UPDATE_NOTHING;
}
}
