
#include "meshRenderSystem.h"
#include "gfx/instance.h"
#include "gfx/queueSubmissionRecorder.h"
#include "gfx/renderPassBuilder.h"
#include <algorithm>

namespace cyclonite::systems {
namespace {
struct TransferPrerecordJob
{
    MeshRenderSystem* system;
    core::ResourceSharedRef sceneRef;

    template<bool isIndexed, typename Staging, typename Buffers>
    void copyCommands(uint64_t frameIndex,
                      gfx::CommandListRecorder& commandListRecorder,
                      Staging&& stagings,
                      Buffers&& buffers)
    {
        auto sceneId = static_cast<uint64_t>(sceneRef.id());
        for (auto bufferIt = buffers.begin(); bufferIt != buffers.end(); ++bufferIt) {
            auto& [k, bufferRef] = *bufferIt;

            auto commandSceneId = std::get<0>(k);
            auto passId = std::get<1>(k);
            auto pipelineId = std::get<2>(k);
            auto commandFrameIndex = std::numeric_limits<uint64_t>::max();
            [[maybe_unused]] auto indexBufferId = std::numeric_limits<uint64_t>::max();

            if constexpr (isIndexed) {
                indexBufferId = std::get<3>(k);
                commandFrameIndex = std::get<4>(k);
            } else {
                commandFrameIndex = std::get<3>(k);
            }

            if (commandSceneId != sceneId || commandFrameIndex != frameIndex) {
                continue;
            }

            auto stagingIt = stagings.end();
            if constexpr (isIndexed) {
                stagingIt = stagings.find(sceneId, passId, pipelineId, indexBufferId, frameIndex);
            } else {
                stagingIt = stagings.find(sceneId, passId, pipelineId, frameIndex);
            }
            assert(stagingIt != stagings.end());

            auto& [_, v] = *stagingIt;

            // acquiring barrier
            commandListRecorder.acquireResourceForTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
              bufferRef);

            auto& buffer = bufferRef.template as<gfx::Buffer>();

            auto stagingRef = v.staging();
            auto& staging = stagingRef.template as<gfx::Buffer>();
            auto copySize = std::min(staging.size(), buffer.size());

            commandListRecorder.copyBuffers(stagingRef, bufferRef, 0, 0, copySize);

            // release barrier
            commandListRecorder.releaseResourceToGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
              gfx::AccessFlagBits{},
              bufferRef);
        }
    }

    // per draw / per batch data
    template<typename DataTable>
    void copyData(uint64_t frameIndex, gfx::CommandListRecorder& commandListRecorder, DataTable&& dataTable)
    {
        auto dataIt = dataTable.find(static_cast<uint64_t>(sceneRef.id()), frameIndex);

        // had to be created in the validateBatches()
        assert(dataIt != dataTable.end());

        auto& [_, data] = *dataIt;
        auto& [writeOffset, stagingRef, bufferRef] = data;

        // acquiring barrier
        commandListRecorder.acquireResourceForTransfer(
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
          gfx::AccessFlagBits{},
          gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
          bufferRef);

        // recorded commands are reused between frames, while amount of written data (writeOffset) may vary,
        // so whole buffer has to be copied
        auto copySize =
          std::min(stagingRef.template as<gfx::Buffer>().size(), bufferRef.template as<gfx::Buffer>().size());

        commandListRecorder.copyBuffers(stagingRef, bufferRef, 0, 0, copySize);

        // release barrier
        commandListRecorder.releaseResourceToGraphics(
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
          gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
          gfx::AccessFlagBits{},
          bufferRef);
    }

    template<typename DataTable>
    void flushStaging(uint64_t frameIndex, DataTable&& dataTable)
    {
        if (auto dataIt = dataTable.find(static_cast<uint64_t>(sceneRef.id()), frameIndex); dataIt != dataTable.end()) {
            auto& [_, data] = *dataIt;
            auto stagingRef = std::get<1>(data);
            // staging is persistently mapped, so unmap only flushes non-coherent memory
            stagingRef.template as<gfx::Buffer>().unmap();
        }
    }

    void operator()()
    {
        auto& device = system->getDevice().as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();
        auto frameIndex = submissionManager.currentSubmissionIndex();

        // staging data is updated each frame, even if commands are already recorded
        flushStaging(frameIndex, system->perDrawData());
        flushStaging(frameIndex, system->perBatchData());

        auto submissionRef = submissionManager.getSubmission(
          multithreading::Purpose::Transfer, gfx::CommandPoolFlagBits{}, gfx::default_transfer_submission_priority_v);

        auto& submission = submissionRef.as<gfx::QueueSubmission>();

        auto passConstantsBufferRef = system->getPassConstantBuffer(sceneRef);
        auto [passStagingRef, _] = system->getPassConstantStaging(sceneRef);

        if (!submission.isExecutable()) {
            auto transferSubmissionRecorder = gfx::QueueSubmissionRecorder{ submissionRef };

            transferSubmissionRecorder.start();

            auto batchRecorder = transferSubmissionRecorder.addBatch("mesh-passes-transfer");

            auto commandListRecorder = batchRecorder.addCommandList();
            commandListRecorder.begin(gfx::CommandListUsageFlagBits{});

            // acquiring barrier
            commandListRecorder.acquireResourceForTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
              passConstantsBufferRef);

            commandListRecorder.copyBuffers(
              passStagingRef, passConstantsBufferRef, 0, 0, sizeof(shaders::MeshPassConstants));

            // release barrier
            commandListRecorder.releaseResourceToGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TRANSFER_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::TRANSFER_WRITE_BIT },
              gfx::AccessFlagBits{},
              passConstantsBufferRef);

            copyCommands<false>(frameIndex,
                                commandListRecorder,
                                system->nonIndexedDrawBatchStagings(),
                                system->nonIndexedDrawBatchBuffers());
            copyCommands<true>(
              frameIndex, commandListRecorder, system->indexedDrawBatchStagings(), system->indexedDrawBatchBuffers());

            copyData(frameIndex, commandListRecorder, system->perDrawData());
            copyData(frameIndex, commandListRecorder, system->perBatchData());

            commandListRecorder.end();
            commandListRecorder.finish();

            batchRecorder.finish();
        }
    }
};

struct TransferCompletionPrerecordJob
{
    MeshRenderSystem* system;

    void operator()()
    {
        auto& device = system->getDevice().as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto submissionRef = submissionManager.getSubmission(
          multithreading::Purpose::Transfer, gfx::CommandPoolFlagBits{}, gfx::default_transfer_submission_priority_v);

        auto& submission = submissionRef.as<gfx::QueueSubmission>();

        if (!submission.isExecutable()) {
            auto transferSubmissionRecorder = gfx::QueueSubmissionRecorder{ submissionRef };
            transferSubmissionRecorder.finish().get();
        }
    }
};

struct MeshRenderPrerecordJob
{
    gfx::Instance* gfxInstance;
    MeshRenderSystem* system;
    core::ResourceSharedRef sceneRef;

    void passPrerecord(gfx::CommandListRecorder& commandListRecorder, uint64_t frameIndex, uint64_t passId)
    {
        auto sceneId = static_cast<uint64_t>(sceneRef.id());

        // auto batchRecorder = submissionRecorder.addBatch("depth-pre-pass");
        // auto commandListRecorder = batchRecorder.addCommandList();

        commandListRecorder.begin(gfx::CommandListUsageFlagBits{});

        auto constantBufferRef = system->getPassConstantBuffer(sceneRef);

        commandListRecorder.acquireResourceForGraphics(
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                      gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
          gfx::AccessFlagBits{},
          gfx::AccessFlagBits{ gfx::AccessFlags::UNIFORM_READ_BIT },
          constantBufferRef);

        auto& perDrawData = system->perDrawData();
        auto currentPerDrawDataIt = perDrawData.find(sceneId, frameIndex);
        assert(currentPerDrawDataIt != perDrawData.end());

        {
            auto& [_, currentPerDrawData] = *currentPerDrawDataIt;
            auto& [offset, stagingRef, bufferRef] = currentPerDrawData;

            commandListRecorder.acquireResourceForGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                          gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::SHADER_READ_BIT },
              bufferRef);
        }

        auto& perBatchData = system->perBatchData();
        auto currentPerBatchDataIt = perBatchData.find(sceneId, frameIndex);
        assert(currentPerBatchDataIt != perBatchData.end());

        {
            auto& [_, currentPerBatchData] = *currentPerBatchDataIt;
            auto& [offset, stagingRef, bufferRef] = currentPerBatchData;

            commandListRecorder.acquireResourceForGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                          gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::SHADER_READ_BIT },
              bufferRef);
        }

        commandListRecorder.beginRenderPass(system->depthPrePass());

        // record non-indexed draws
        auto& nonIndexedDrawBatchStagings = system->nonIndexedDrawBatchStagings();
        auto& nonIndexedDrawBatchBuffers = system->nonIndexedDrawBatchBuffers();
        assert(nonIndexedDrawBatchStagings.size() == nonIndexedDrawBatchBuffers.size());

        auto nonIndexedBatchStagingIt = nonIndexedDrawBatchStagings.begin();
        auto nonIndexedBatchBufferIt = nonIndexedDrawBatchBuffers.begin();

        while (nonIndexedBatchStagingIt != nonIndexedDrawBatchStagings.end() &&
               nonIndexedBatchBufferIt != nonIndexedDrawBatchBuffers.end()) {
            auto& [stagingKey, commands] = *nonIndexedBatchStagingIt;
            auto [drawSceneId, drawPassId, pipelineId, drawFrameIndex] = stagingKey;

            if (drawSceneId != sceneId || drawPassId != passId || drawFrameIndex != frameIndex) {
                nonIndexedBatchStagingIt++;
                nonIndexedBatchBufferIt++;
                continue;
            }

            auto pipelineRef = gfxInstance->getResourceById(core::ResourceId{ pipelineId });

            commandListRecorder.bindPipeline(pipelineRef);

            auto& pipeline = pipelineRef.as<gfx::Pipeline>();
            auto bindingSchemaRef = pipeline.bindingSchema();

            auto passDescriptorSet = system->getPassDescriptorSet(sceneRef);

            commandListRecorder.bindDescriptorSet(
              gfx::PipelineBindPoint::GRAPHICS, bindingSchemaRef, passDescriptorSet);

            auto const& perDrawDescriptorSet =
              system->getPerDrawDescriptorSet(sceneId, passId, pipelineId, frameIndex, false);

            commandListRecorder.bindDescriptorSet(
              gfx::PipelineBindPoint::GRAPHICS, bindingSchemaRef, perDrawDescriptorSet);

            auto& [multidrawBufferKey, commandsBufferRef] = *nonIndexedBatchBufferIt;

            commandListRecorder.acquireResourceForGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::DRAW_INDIRECT_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::INDIRECT_COMMAND_READ_BIT },
              commandsBufferRef);

            commandListRecorder.drawIndirect(commandsBufferRef, 0, commands.commandCount());

            commandListRecorder.releaseResourceToTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::DRAW_INDIRECT_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::INDIRECT_COMMAND_READ_BIT },
              gfx::AccessFlagBits{},
              commandsBufferRef);

            nonIndexedBatchStagingIt++;
            nonIndexedBatchBufferIt++;
        }

        // record indexed draw
        auto& indexedDrawBatchStagings = system->indexedDrawBatchStagings();
        auto& indexedDrawBatchBuffers = system->indexedDrawBatchBuffers();
        assert(indexedDrawBatchStagings.size() == indexedDrawBatchBuffers.size());

        auto indexedBatchStagingIt = indexedDrawBatchStagings.begin();
        auto indexedBatchBufferIt = indexedDrawBatchBuffers.begin();

        while (indexedBatchStagingIt != indexedDrawBatchStagings.end() &&
               indexedBatchBufferIt != indexedDrawBatchBuffers.end()) {
            auto& [stagingKey, commands] = *indexedBatchStagingIt;
            auto [drawSceneId, drawPassId, pipelineId, indexBufferId, drawFrameIndex] = stagingKey;

            if (drawSceneId != sceneId || drawPassId != passId || drawFrameIndex != frameIndex) {
                indexedBatchStagingIt++;
                indexedBatchBufferIt++;
                continue;
            }

            auto indexBufferRef = gfxInstance->getResourceById(core::ResourceId{ indexBufferId });
            auto pipelineRef = gfxInstance->getResourceById(core::ResourceId{ pipelineId });

            commandListRecorder.bindPipeline(pipelineRef);

            auto& pipeline = pipelineRef.as<gfx::Pipeline>();
            auto bindingSchemaRef = pipeline.bindingSchema();

            auto passDescriptorSet = system->getPassDescriptorSet(sceneRef);

            auto const& perDrawDescriptorSet =
              system->getPerDrawDescriptorSet(sceneId, passId, pipelineId, frameIndex, true);

            commandListRecorder.bindDescriptorSet(
              gfx::PipelineBindPoint::GRAPHICS, bindingSchemaRef, perDrawDescriptorSet);

            if (system->indexedBufferInGraphicsQueue()->at(static_cast<uint64_t>(indexBufferRef.id())) == nullptr) {
                commandListRecorder.acquireResourceForGraphics(
                  gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
                  gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_INPUT_BIT },
                  gfx::AccessFlagBits{},
                  gfx::AccessFlagBits{ gfx::AccessFlags::INDEX_READ_BIT },
                  indexBufferRef);

                auto [_, success] = system->indexedBufferInGraphicsQueue()->add(
                  indexBufferRef, static_cast<uint64_t>(indexBufferRef.id()));
                assert(success);
            }

            auto indexType = commands.indexType();

            commandListRecorder.bindIndexBuffer(indexBufferRef, 0, indexType);

            auto& [multidrawBufferKey, commandsBufferRef] = *indexedBatchBufferIt;

            commandListRecorder.acquireResourceForGraphics(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::TOP_OF_PIPE_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::DRAW_INDIRECT_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::INDIRECT_COMMAND_READ_BIT },
              commandsBufferRef);

            commandListRecorder.drawIndexedIndirect(commandsBufferRef, 0, commands.commandCount());

            commandListRecorder.releaseResourceToTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::DRAW_INDIRECT_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::INDIRECT_COMMAND_READ_BIT },
              gfx::AccessFlagBits{},
              commandsBufferRef);

            indexedBatchStagingIt++;
            indexedBatchBufferIt++;
        }

        for (auto ibIt = system->indexedBufferInGraphicsQueue()->begin();
             ibIt != system->indexedBufferInGraphicsQueue()->end();
             ibIt++) {
            auto& [_, ibRef] = *ibIt;

            commandListRecorder.releaseResourceToTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_INPUT_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{},
              gfx::AccessFlagBits{ gfx::AccessFlags::INDEX_READ_BIT },
              ibRef);
        }

        commandListRecorder.endRenderPass();

        {
            auto& [_, currentPerBatchData] = *currentPerBatchDataIt;
            auto& [offset, stagingRef, bufferRef] = currentPerBatchData;

            commandListRecorder.releaseResourceToTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                          gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::SHADER_READ_BIT },
              gfx::AccessFlagBits{},
              bufferRef);
        }

        {
            auto& [_, currentPerDrawData] = *currentPerDrawDataIt;
            auto& [offset, stagingRef, bufferRef] = currentPerDrawData;

            commandListRecorder.releaseResourceToTransfer(
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                          gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
              gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
              gfx::AccessFlagBits{ gfx::AccessFlags::SHADER_READ_BIT },
              gfx::AccessFlagBits{},
              bufferRef);
        }

        commandListRecorder.releaseResourceToTransfer(
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::VERTEX_SHADER_BIT,
                                      gfx::PipelineStageFlags::FRAGMENT_SHADER_BIT },
          gfx::PipelineStageFlagBits{ gfx::PipelineStageFlags::BOTTOM_OF_PIPE_BIT },
          gfx::AccessFlagBits{ gfx::AccessFlags::UNIFORM_READ_BIT },
          gfx::AccessFlagBits{},
          constantBufferRef);

        commandListRecorder.end();

        // batchRecorder.finish();
    }

    void operator()()
    {
        // TODO::

        auto& device = system->getDevice().as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto submissionRef = submissionManager.getSubmission(
          multithreading::Purpose::Render, gfx::CommandPoolFlagBits{}, gfx::default_render_submission_priority_v);

        auto& submission = submissionRef.as<gfx::QueueSubmission>();

        if (!submission.isExecutable()) {
            auto submissionRecorder = cyclonite::gfx::QueueSubmissionRecorder{ submissionRef };

            submissionRecorder.start();

            {
                auto batchRecorder = submissionRecorder.addBatch("depth-pre-pass");
                auto commandListRecorder = batchRecorder.addCommandList();

                commandListRecorder.begin(cyclonite::gfx::CommandListUsageFlagBits{});

                // TODO:: buffer bariers

                commandListRecorder.beginRenderPass(system->depthPrePass());

                auto& nonIndexedDrawBatchStagings = system->nonIndexedDrawBatchStagings();
                auto& nonIndexedDrawBatchBuffers = system->nonIndexedDrawBatchBuffers();
                assert(nonIndexedDrawBatchStagings.size() == nonIndexedDrawBatchBuffers.size());

                auto nonIndexedBatchStagingIt = nonIndexedDrawBatchStagings.begin();
                auto nonIndexedBatchBufferIt = nonIndexedDrawBatchBuffers.begin();

                while (nonIndexedBatchStagingIt != nonIndexedDrawBatchStagings.end() &&
                       nonIndexedBatchBufferIt != nonIndexedDrawBatchBuffers.end()) {
                    auto& [stagingKey, commands] = *nonIndexedBatchStagingIt;
                    auto [sceneId, passId, pipelineId, frameIndex] = stagingKey;

                    auto pipelineRef = gfxInstance->getResourceById(core::ResourceId{ pipelineId });

                    commandListRecorder.bindPipeline(pipelineRef);

                    auto& pipeline = pipelineRef.as<gfx::Pipeline>();
                    auto bindingSchemaRef = pipeline.bindingSchema();

                    auto passDescriptorSet = system->getPassDescriptorSet(sceneRef);

                    commandListRecorder.bindDescriptorSet(
                      gfx::PipelineBindPoint::GRAPHICS, bindingSchemaRef, passDescriptorSet);

                    // TODO:: buffer bariers

                    commandListRecorder.bindDescriptorSet(
                      gfx::PipelineBindPoint::GRAPHICS, bindingSchemaRef, perDrawDescriptorSet);

                    auto& [multidrawBufferKey, commandsBufferRef] = *nonIndexedBatchBufferIt;

                    commandListRecorder.drawIndirect(commandsBufferRef, 0, commands.commandCount());

                    // TODO:: buffer bariers

                    nonIndexedBatchStagingIt++;
                    nonIndexedBatchBufferIt++;
                }

                auto& indexedDrawBatchStagings = system->indexedDrawBatchStagings();
                auto& indexedDrawBatchBuffers = system->indexedDrawBatchBuffers();
                assert(indexedDrawBatchStagings.size() == indexedDrawBatchBuffers.size());

                auto indexedBatchStagingIt = indexedDrawBatchStagings.begin();
                auto indexedBatchBufferIt = indexedDrawBatchBuffers.begin();

                while (indexedBatchStagingIt != indexedDrawBatchStagings.end() &&
                       indexedBatchBufferIt != indexedDrawBatchBuffers.end()) {

                    // TODO:: draw indexed geometry

                    indexedBatchStagingIt++;
                    indexedBatchBufferIt++;
                }

                commandListRecorder.endRenderPass();

                // TODO:: buffer bariers

                commandListRecorder.end();

                batchRecorder.finish();
            }
        } // end recording
    }
};
}

auto MeshRenderSystem::scheduleTransfer(core::ResourceSharedRef const& sceneRef) -> std::future<void>
{
    auto& taskManager = multithreading::Executor::threadExecutor().taskManager();
    return taskManager.submitTask(TransferPrerecordJob{ .system = this, .sceneRef = sceneRef },
                                  multithreading::Purpose::Transfer);
}

auto MeshRenderSystem::completeTransfer() -> std::future<void>
{
    auto& taskManager = multithreading::Executor::threadExecutor().taskManager();
    return taskManager.submitTask(TransferCompletionPrerecordJob{ .system = this }, multithreading::Purpose::Transfer);
}

auto MeshRenderSystem::getPassConstantStaging(core::ResourceSharedRef const& sceneRef)
  -> std::pair<core::ResourceSharedRef, shaders::MeshPassConstants*>
{
    auto& device = deviceRef_.as<gfx::Device>();
    auto& submissionManager = device.queueSubmissionManager();

    auto bufferRef = core::ResourceSharedRef();
    auto* staging = std::add_pointer_t<shaders::MeshPassConstants>{ nullptr };

    auto frameIndex = submissionManager.currentSubmissionIndex();
    auto sceneId = static_cast<uint64_t>(sceneRef.id());
    // depth pre pass and gBuffer uses the same descriptor set
    auto passId = static_cast<uint64_t>(depthPrePassRef_.id());

    if (auto it = passConstantStagings_->find(passId, sceneId, frameIndex); it != passConstantStagings_->end()) {
        auto const& [_, pair] = *it;
        bufferRef = pair.first;
        staging = pair.second;
    } else {
        auto bufferNewRef = device.createBuffer(
          gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::HOST_ACCESS_SEQUENTIAL_WRITE },
          gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::TRANSFER_SRC },
          sizeof(shaders::MeshPassConstants));

        bufferRef = core::ResourceSharedRef{ std::move(bufferNewRef) };
        auto& buffer = bufferRef.as<gfx::Buffer>();

        staging = reinterpret_cast<shaders::MeshPassConstants*>(buffer.map());

        [[maybe_unused]] auto [itNew, success] =
          passConstantStagings_->add(std::make_pair(bufferRef, staging), passId, sceneId, frameIndex);
        assert(success);
    }

    return std::make_pair(bufferRef, staging);
}

auto MeshRenderSystem::getPassConstantBuffer(core::ResourceSharedRef const& sceneRef) -> core::ResourceSharedRef
{
    auto result = core::ResourceSharedRef();

    auto& device = deviceRef_.as<gfx::Device>();
    auto& submissionManager = device.queueSubmissionManager();

    auto frameIndex = submissionManager.currentSubmissionIndex();
    auto sceneId = static_cast<uint64_t>(sceneRef.id());
    // depth pre pass and gBuffer uses the same per-pass constants
    auto passId = static_cast<uint64_t>(depthPrePassRef_.id());

    if (auto it = passConstantBuffers_->find(passId, sceneId, frameIndex); it != passConstantBuffers_->end()) {
        auto const& [_, ds] = *it;
        result = ds;
    } else {
        auto bufferNewRef = device.createBuffer(
          gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
          gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::UNIFORM_BUFFER, gfx::BufferUsageFlags::TRANSFER_DST },
          sizeof(shaders::MeshPassConstants));

        result = core::ResourceSharedRef{ std::move(bufferNewRef) };

        [[maybe_unused]] auto [itNew, success] = passConstantBuffers_->add(result, passId, sceneId, frameIndex);
        assert(success);
    }

    return result;
}

auto MeshRenderSystem::getPassDescriptorSet(core::ResourceSharedRef const& sceneRef) -> core::ResourceSharedRef
{
    auto descriptorSetRef = core::ResourceSharedRef();

    auto& device = deviceRef_.as<gfx::Device>();
    auto& submissionManager = device.queueSubmissionManager();

    auto frameIndex = submissionManager.currentSubmissionIndex();
    auto sceneId = static_cast<uint64_t>(sceneRef.id());
    // depth pre pass and gBuffer uses the same descriptor set
    auto passId = static_cast<uint64_t>(depthPrePassRef_.id());

    auto descriptorSetIt = passDescriptorSets_->find(passId, sceneId, frameIndex);

    if (descriptorSetIt == passDescriptorSets_->end()) {
        auto constantBufferRef = getPassConstantBuffer(sceneRef);

        descriptorSetRef = device.allocateDescriptorSetBySchema(
          commonBindingSchemaRef_, metrix::value_cast(gfx::DescriptorSpace::PER_PASS), false);

        auto& descriptorSet = descriptorSetRef.as<gfx::DescriptorSet>();

        auto resDesc = gfx::BufferResourceDescription{};
        resDesc.type = gfx::DescriptorType::UNIFORM_BUFFER;
        resDesc.size = sizeof(shaders::MeshPassConstants);
        resDesc.offset = 0;

        auto descriptorWriteData = gfx::DescriptorWriteData{};
        descriptorWriteData.binding = 0;
        descriptorWriteData.desc = resDesc;
        descriptorWriteData.element = 0;
        descriptorWriteData.resource = constantBufferRef;

        descriptorSet.update(std::span{ &descriptorWriteData, 1 });

        [[maybe_unused]] auto [itNew, success] =
          passDescriptorSets_->add(descriptorSetRef, passId, sceneId, frameIndex);
        assert(success);
    } else {
        auto const& [_, ds] = *descriptorSetIt;
        descriptorSetRef = ds;
    }

    return descriptorSetRef;
}

auto MeshRenderSystem::getPerDrawDescriptorSet(uint64_t sceneId,
                                               uint64_t passId,
                                               uint64_t pipelineId,
                                               uint64_t frameIndex,
                                               bool isIndexed) const -> core::ResourceSharedRef const&
{
    auto it = perDrawDescriptorSets_->find(passId, sceneId, pipelineId, frameIndex, isIndexed);
    assert(it != perDrawDescriptorSets_->end());

    auto const& [k, v] = *it;
    return v;
}

auto MeshRenderSystem::resetPrevFrameDrawCommands(core::ResourceSharedRef const& sceneRef) -> std::future<void>
{
    auto& taskManager = multithreading::Executor::threadExecutor().taskManager();
    return taskManager.submitTask([this, &sceneRef]() -> void {
        auto& device = deviceRef_.as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto frameIndex = submissionManager.currentSubmissionIndex();
        auto sceneId = static_cast<uint64_t>(sceneRef.id());

        for (auto& [k, v] : *nonIndexedDrawBatchBufferStagings_) {
            auto [s, _0, _1, fi] = k;
            if (s == sceneId && fi == frameIndex) {
                v.reset();
            }
        }

        for (auto& [k, v] : *indexedDrawBatchBufferStagings_) {
            auto [s, _0, _1, ib, fi] = k;
            if (s == sceneId && fi == frameIndex) {
                v.reset();
            }
        }

        currentFrameInstanceCount_ = 0;
        currentFrameCommandCount_ = 0;
    });
}

auto MeshRenderSystem::handleSubMesh(core::ResourceSharedRef const& geometryRef,
                                     core::ResourceSharedRef const& materialRef,
                                     uint64_t passId,
                                     uint64_t sceneId,
                                     uint64_t frameIndex) -> bool
{
    auto submissionResetRequired = false;

    auto geometryId = static_cast<uint64_t>(geometryRef.id());
    auto& geometry = geometryRef.template as<Geometry>();
    auto isIndexed = geometry.isIndexed();

    auto& material = materialRef.template as<Material>();
    auto& technique = material.getPassTechnique(passId);
    auto pipelineId = static_cast<uint64_t>(technique.pipelineRef.id());

    if (!isIndexed) {
        auto batchIt = nonIndexedDrawBatchBufferStagings_->find(sceneId, passId, pipelineId, frameIndex);

        if (batchIt == nonIndexedDrawBatchBufferStagings_->end()) { // new batch
            submissionResetRequired = true;
            auto [newIt, success] = nonIndexedDrawBatchBufferStagings_->add(
              gfx::DrawIndirectCommands{ deviceRef_, 1 }, sceneId, passId, pipelineId, frameIndex);
            if (!success) {
                assert(false);
                return submissionResetRequired;
            }
            batchIt = newIt;
        }
        auto& [k, commands] = *batchIt;

        if (auto commandIndex = commands.commandIndex(geometryId, 0, geometry.vertexCount());
            commandIndex != std::numeric_limits<size_t>::max()) {
            commands.instanceCount(commandIndex) += 1;
        } else {
            // new command
            commands.addCommand(geometryId, geometry.vertexCount(), 0, 1, 0);
            currentFrameCommandCount_++;
        }
    } else {
        auto indexBufferId = static_cast<uint64_t>(geometry.indexBuffer().id());
        auto batchIt = indexedDrawBatchBufferStagings_->find(sceneId, passId, pipelineId, indexBufferId, frameIndex);

        if (batchIt == indexedDrawBatchBufferStagings_->end()) {
            submissionResetRequired = true;
            auto indexType = geometry.indexType();
            auto [newIt, success] =
              indexedDrawBatchBufferStagings_->add(gfx::DrawIndexedIndirectCommands{ deviceRef_, 1, indexType },
                                                   sceneId,
                                                   passId,
                                                   pipelineId,
                                                   indexBufferId,
                                                   frameIndex);
            if (!success) {
                assert(false);
                return submissionResetRequired;
            }
            batchIt = newIt;
        }
        auto& [k, commands] = *batchIt;

        if (auto commandIndex = commands.commandIndex(geometryId, 0, geometry.firstIndex(), geometry.indexCount());
            commandIndex != std::numeric_limits<size_t>::max()) {
            commands.instanceCount(commandIndex) += 1;
        } else { // new command
            commands.addCommand(geometryId, geometry.indexCount(), geometry.firstIndex(), 0, 1, 0);
            currentFrameCommandCount_++;
        }
    }

    currentFrameInstanceCount_++;
    return submissionResetRequired;
}

namespace {
template<bool isIndexedDraw, typename DrawBatchStagingMap, typename DrawBatchBufferMap>
auto drawBatchValidation(gfx::Device& device,
                         DrawBatchStagingMap&& stagingMap,
                         DrawBatchBufferMap&& bufferMap,
                         uint64_t sceneId,
                         uint64_t frameIndex) -> bool
{
    bool resetRequired = false;

    auto stagingIt = stagingMap.begin();
    while (stagingIt != stagingMap.end()) {
        auto& [k, v] = *stagingIt;

        auto drawSceneId = std::get<0>(k);
        auto passId = std::get<1>(k);
        auto pipelineId = std::get<2>(k);

        [[maybe_unused]] auto indexBufferId = std::numeric_limits<uint64_t>::max();
        [[maybe_unused]] auto drawFrameIndex = std::numeric_limits<uint64_t>::max();
        if constexpr (isIndexedDraw) {
            indexBufferId = std::get<3>(k);
            drawFrameIndex = std::get<4>(k);
        } else {
            drawFrameIndex = std::get<3>(k);
        }

        if (drawSceneId != sceneId || drawFrameIndex != frameIndex) {
            stagingIt++;
            continue;
        }

        if (v.commandCount() != 0) {
            v.validateStaging();

            auto& staging = v.staging().template as<gfx::Buffer>();
            auto stagingSize = staging.size();

            auto bufferIt = bufferMap.end();
            if constexpr (isIndexedDraw) {
                bufferIt = bufferMap.find(sceneId, passId, pipelineId, indexBufferId, frameIndex);
            } else {
                bufferIt = bufferMap.find(sceneId, passId, pipelineId, frameIndex);
            }
            if (bufferIt == bufferMap.end()) {
                resetRequired = true;

                auto bufferNewRef = core::ResourceSharedRef{ device.createBuffer(
                  gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
                  gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::INDIRECT_BUFFER,
                                            gfx::BufferUsageFlags::TRANSFER_DST },
                  stagingSize) };

                if constexpr (isIndexedDraw) {
                    auto [newIt, success] =
                      bufferMap.add(bufferNewRef, sceneId, passId, pipelineId, indexBufferId, frameIndex);
                    assert(success);
                } else {
                    auto [newIt, success] = bufferMap.add(bufferNewRef, sceneId, passId, pipelineId, frameIndex);
                    assert(success);
                }
            } else {
                auto& [_, commandsRef] = *bufferIt;
                auto& commands = commandsRef.template as<gfx::Buffer>();

                if (commands.size() < stagingSize) {
                    resetRequired = true;

                    bufferMap.remove(bufferIt);

                    auto bufferNewRef = core::ResourceSharedRef{ device.createBuffer(
                      gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
                      gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::INDIRECT_BUFFER,
                                                gfx::BufferUsageFlags::TRANSFER_DST },
                      stagingSize) };

                    if constexpr (isIndexedDraw) {
                        auto [newIt, success] =
                          bufferMap.add(bufferNewRef, sceneId, passId, pipelineId, indexBufferId, frameIndex);
                        assert(success);
                    } else {
                        auto [newIt, success] = bufferMap.add(bufferNewRef, sceneId, passId, pipelineId, frameIndex);
                        assert(success);
                    }
                }
            }

            stagingIt++;
            continue;
        }

        // invalid (empty) commands:
        if constexpr (isIndexedDraw) {
            assert(bufferMap.at(sceneId, passId, pipelineId, indexBufferId, frameIndex) != nullptr);
            bufferMap.remove(sceneId, passId, pipelineId, indexBufferId, frameIndex);
        } else {
            assert(bufferMap.at(sceneId, passId, pipelineId, frameIndex) != nullptr);
            bufferMap.remove(sceneId, passId, pipelineId, frameIndex);
        }
        stagingIt = stagingMap.remove(stagingIt);

        resetRequired = true;
    }

    return resetRequired;
}
}

auto MeshRenderSystem::validateBatches(uint64_t sceneId, uint64_t frameIndex) -> bool
{
    bool submissionResetRequired = false;

    auto& device = deviceRef_.as<gfx::Device>();

    submissionResetRequired |= drawBatchValidation<false>(
      device, *nonIndexedDrawBatchBufferStagings_, *nonIndexedDrawBatchBuffers_, sceneId, frameIndex);
    submissionResetRequired |= drawBatchValidation<true>(
      device, *indexedDrawBatchBufferStagings_, *indexedDrawBatchBuffers_, sceneId, frameIndex);

    {
        auto perDrawDataIt = perDrawData_->find(sceneId, frameIndex);
        if (perDrawDataIt == perDrawData_->end()) {
            auto [newIt, success] = perDrawData_->add(
              std::make_tuple(size_t{ 0 }, core::ResourceSharedRef{}, core::ResourceSharedRef{}), sceneId, frameIndex);
            assert(success);
            perDrawDataIt = newIt;
        }

        auto& [_, perDrawData] = *perDrawDataIt;
        auto& [perDrawDataWriteOffset, perDrawStagingRef, perDrawBufferRef] = perDrawData;
        auto& perDrawStaging = perDrawStagingRef.as<gfx::Buffer>();

        auto perBatchDataSize =
          alignUp(sizeof(shaders::MeshPassPerBatchData), device.limits().minStorageBufferOffsetAlignment);

        if (!perDrawStagingRef.valid() || perDrawStaging.size() < currentFrameCommandCount_ * perBatchDataSize) {
            // recorded transfer commands refer to the old buffers
            submissionResetRequired = true;

            perDrawStagingRef = device.createBuffer(
              gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::HOST_ACCESS_SEQUENTIAL_WRITE,
                                                gfx::GpuMemoryAllocationFlags::PERSISTENT_MAPPED_MEMORY },
              gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::TRANSFER_SRC },
              currentFrameCommandCount_ * perBatchDataSize);

            perDrawBufferRef =
              device.createBuffer(gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
                                  gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::STORAGE_BUFFER,
                                                            gfx::BufferUsageFlags::TRANSFER_DST,
                                                            gfx::BufferUsageFlags::SHADER_DEVICE_ADDRESS },
                                  currentFrameCommandCount_ * perBatchDataSize);
        }
        perDrawDataWriteOffset = 0;
    }

    {
        auto perBatchIt = perBatchData_->find(sceneId, frameIndex);
        if (perBatchIt == perBatchData_->end()) {
            auto [newIt, success] = perBatchData_->add(
              std::make_tuple(size_t{ 0 }, core::ResourceSharedRef{}, core::ResourceSharedRef{}), sceneId, frameIndex);
            assert(success);
            perBatchIt = newIt;
        }

        auto& [_, perBatchData] = *perBatchIt;
        auto& [perBatchDataWriteOffset, perBatchStagingRef, perBatchBufferRef] = perBatchData;
        auto& perBatchStaging = perBatchStagingRef.as<gfx::Buffer>();

        // transforms of each command are aligned, so reserve space for the padding (one alignment per command at most)
        auto perBatchDataRequiredSize = currentFrameInstanceCount_ * sizeof(shaders::Transform) +
                                        currentFrameCommandCount_ * device.limits().minStorageBufferOffsetAlignment;

        if (!perBatchStagingRef.valid() || perBatchStaging.size() < perBatchDataRequiredSize) {
            // recorded transfer commands refer to the old buffers
            submissionResetRequired = true;

            perBatchStagingRef = device.createBuffer(
              gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::HOST_ACCESS_SEQUENTIAL_WRITE,
                                                gfx::GpuMemoryAllocationFlags::PERSISTENT_MAPPED_MEMORY },
              gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::TRANSFER_SRC },
              perBatchDataRequiredSize);

            perBatchBufferRef =
              device.createBuffer(gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
                                  gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::STORAGE_BUFFER,
                                                            gfx::BufferUsageFlags::TRANSFER_DST,
                                                            gfx::BufferUsageFlags::SHADER_DEVICE_ADDRESS },
                                  perBatchDataRequiredSize);
        }

        perBatchDataWriteOffset = 0;
    }

    return submissionResetRequired;
}

void MeshRenderSystem::handlePerDrawData(components::Mesh const& mesh,
                                         components::Transform const& transform,
                                         uint64_t passId,
                                         uint64_t sceneId,
                                         uint64_t frameIndex)
{
    auto& device = deviceRef_.as<gfx::Device>();

    // per draw constants allocation (for all commands of this draw)
    auto perDrawConstantsIt = perDrawData_->find(sceneId, frameIndex);

    // had to be created in the validateBatches()
    assert(perDrawConstantsIt != perDrawData_->end());
    auto& [perDrawConstantsKey, perDrawConstants] = *perDrawConstantsIt;
    auto& [nextDrawOffset, drawDataStagingRef, drawDataBufferRef] = perDrawConstants;

    // instances data (for all commands of all draws)
    auto instancesDataIt = perBatchData_->find(sceneId, frameIndex);

    // had to be created in the validateBatches()
    assert(instancesDataIt != perBatchData_->end());
    auto& [instancesDataKey, instancesData] = *instancesDataIt;
    auto& [nextBatchOffset, instancesStagingRef, instancesBufferRef] = instancesData;
    auto& instancesStaging = instancesStagingRef.template as<gfx::Buffer>();

    for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
        // instance:
        auto geometryId = static_cast<uint64_t>(geometryRef.id());
        auto& geometry = geometryRef.template as<Geometry>();
        auto isIndexed = geometry.isIndexed();

        auto& material = materialRef.template as<Material>();
        auto& technique = material.getPassTechnique(passId);

        auto pipelineId = static_cast<uint64_t>(technique.pipelineRef.id());
        auto& pipeline = technique.pipelineRef.template as<gfx::Pipeline>();

        // command set (draw):
        // get command count and command index:
        auto commandCount = uint32_t{ 0 };
        auto commandIndex = std::numeric_limits<size_t>::max();
        auto commandInstanceCount = uint32_t{ 0 };
        if (isIndexed) {
            auto indexBufferId = static_cast<uint64_t>(geometry.indexBuffer().id());
            auto drawCommandsSetIt =
              indexedDrawBatchBufferStagings_->find(sceneId, passId, pipelineId, indexBufferId, frameIndex);
            assert(drawCommandsSetIt != indexedDrawBatchBufferStagings_->end());

            auto firstIndex = geometry.firstIndex();
            auto indexCount = geometry.indexCount();

            auto& [drawCommandsSetKey, drawCommandsSet] = *drawCommandsSetIt;
            commandCount = drawCommandsSet.commandCount();
            commandIndex = drawCommandsSet.commandIndex(geometryId, 0, firstIndex, indexCount);
            assert(commandIndex != std::numeric_limits<size_t>::max());
            commandInstanceCount = std::as_const(drawCommandsSet).instanceCount(commandIndex);
        } else {
            auto drawCommandsSetIt = nonIndexedDrawBatchBufferStagings_->find(sceneId, passId, pipelineId, frameIndex);
            assert(drawCommandsSetIt != nonIndexedDrawBatchBufferStagings_->end());

            auto vertexCount = geometry.vertexCount();

            auto& [drawCommandsSetKey, drawCommandsSet] = *drawCommandsSetIt;
            commandCount = drawCommandsSet.commandCount();
            commandIndex = drawCommandsSet.commandIndex(geometryId, 0, vertexCount);
            assert(commandIndex != std::numeric_limits<size_t>::max());
            commandInstanceCount = std::as_const(drawCommandsSet).instanceCount(commandIndex);
        }

        // descriptor set for command set (draw):
        auto descriptorSetIt = perDrawDescriptorSets_->find(passId, sceneId, pipelineId, frameIndex, isIndexed);

        if (descriptorSetIt == perDrawDescriptorSets_->end()) {
            auto bindingSchemaRef = pipeline.bindingSchema();
            auto descriptorSetRef = core::ResourceSharedRef{ device.allocateDescriptorSetBySchema(
              bindingSchemaRef, metrix::value_cast(gfx::DescriptorSpace::PER_DRAW_STATIC), false) };

            auto [newIt, success] =
              perDrawDescriptorSets_->add(descriptorSetRef, passId, sceneId, pipelineId, frameIndex, isIndexed);
            assert(success);

            descriptorSetIt = newIt;
        }

        // command set (draw) constants:
        auto& [dsKey, perDrawDescriptorSetRef] = *descriptorSetIt;
        auto drawConstantsOffsetIt = perDrawDataOffsets_->find(static_cast<uint64_t>(perDrawDescriptorSetRef.id()));
        if (drawConstantsOffsetIt == perDrawDataOffsets_->end()) { // on new draw
            auto& staging = drawDataStagingRef.as<gfx::Buffer>();
            auto stagingSize = staging.size();
            auto perDrawDataSize = commandCount * sizeof(shaders::MeshPassPerBatchData);
            auto perDrawDataRequiredSize = alignUp(perDrawDataSize, device.limits().minStorageBufferOffsetAlignment);

            // big enough buffer must be allocated in the validateBatches()
            assert((nextDrawOffset + perDrawDataRequiredSize) <= stagingSize);

            auto [newIt, success] = perDrawDataOffsets_->add(std::pair{ nextDrawOffset, perDrawDataSize },
                                                             static_cast<uint64_t>(perDrawDescriptorSetRef.id()));
            assert(success);

            // buffers are not reallocated after the validateBatches(),
            // so it is enough to update descriptor set once per draw
            auto resDesc = gfx::BufferResourceDescription{};
            resDesc.type = gfx::DescriptorType::STORAGE_BUFFER;
            resDesc.size = perDrawDataSize;
            resDesc.offset = nextDrawOffset;

            auto descriptorWriteData = gfx::DescriptorWriteData{};
            descriptorWriteData.binding = MESH_PASS_PER_DRAW_BIND_POINT;
            descriptorWriteData.desc = resDesc;
            descriptorWriteData.element = 0;
            descriptorWriteData.resource = drawDataBufferRef;

            auto& perDrawDescriptorSet = perDrawDescriptorSetRef.as<gfx::DescriptorSet>();
            perDrawDescriptorSet.update(std::span{ &descriptorWriteData, 1 });

            nextDrawOffset += perDrawDataRequiredSize;

            drawConstantsOffsetIt = newIt;
        }

        auto perBatchOffsetsIt =
          perBatchDataOffsets_->find(static_cast<uint64_t>(perDrawDescriptorSetRef.id()), commandIndex);
        if (perBatchOffsetsIt == perBatchDataOffsets_->end()) {
            // if new command in draw
            // allocate space for transforms of all instances of the command
            auto transformsSize = alignUp(commandInstanceCount * sizeof(shaders::Transform),
                                          device.limits().minStorageBufferOffsetAlignment);

            // big enough buffer must be allocated in the validateBatches()
            assert((nextBatchOffset + transformsSize) <= instancesStaging.size());

            auto [newIt, success] = perBatchDataOffsets_->add(std::make_pair(nextBatchOffset, nextBatchOffset),
                                                              static_cast<uint64_t>(perDrawDescriptorSetRef.id()),
                                                              commandIndex);
            assert(success);

            perBatchOffsetsIt = newIt;

            auto& [_, offsetSizePair] = *drawConstantsOffsetIt;
            auto [offset, size] = offsetSizePair;
            auto& staging = drawDataStagingRef.as<gfx::Buffer>();

            auto* perDrawDataPtr = reinterpret_cast<std::byte*>(staging.map()) + offset;
            auto* perBatchDataPtr = reinterpret_cast<shaders::MeshPassPerBatchData*>(perDrawDataPtr) + commandIndex;

            // TODO:: took from material
            auto fvf = shared::VertexFormatFlagBits{};
            fvf.set(shared::VertexFormatFlags::POSITION, shared::VertexFormatFlags::NORMAL);

            auto vertexBufferRef = geometry.getBufferByFVF(fvf);
            auto& vertexBuffer = vertexBufferRef.template as<gfx::Buffer>();

            auto perBatchData = shaders::MeshPassPerBatchData{};
            perBatchData.vertices = vertexBuffer.deviceAddress();
            // staging is copied to the buffer as is, so offsets are the same for both
            perBatchData.transforms = instancesBufferRef.template as<gfx::Buffer>().deviceAddress() + nextBatchOffset;

            nextBatchOffset += transformsSize;

            memcpy(perBatchDataPtr, &perBatchData, sizeof(shaders::MeshPassPerBatchData));
        }

        { // write instance transform
            auto& [perBatchOffsetsKey, perBatchOffsets] = *perBatchOffsetsIt;
            auto& [transformsOffset, nextInstanceOffset] = perBatchOffsets;

            assert((nextInstanceOffset + sizeof(shaders::Transform)) <=
                   (transformsOffset + commandInstanceCount * sizeof(shaders::Transform)));

            // shader expects first three rows of the world matrix (glm matrices are column-major)
            auto const& worldMatrix = transform.worldMatrix();
            auto instanceTransform = shaders::Transform{};
            instanceTransform.xAxisTranslationX = glm::row(worldMatrix, 0);
            instanceTransform.yAxisTranslationY = glm::row(worldMatrix, 1);
            instanceTransform.zAxisTranslationZ = glm::row(worldMatrix, 2);

            memcpy(reinterpret_cast<std::byte*>(instancesStaging.map()) + nextInstanceOffset,
                   &instanceTransform,
                   sizeof(shaders::Transform));

            nextInstanceOffset += sizeof(shaders::Transform);
        }
    }
}

auto MeshRenderSystem::validatePassConstantsBuffer(uint64_t sceneId, uint64_t frameIndex) -> bool
{
    bool submissionResetRequired = false;
    // depth pre pass and gBuffer uses the same per-pass constants
    auto passId = static_cast<uint64_t>(depthPrePassRef_.id());

    auto it = passConstantBuffers_->find(passId, sceneId, frameIndex);
    if (it == passConstantBuffers_->end()) {
        auto& device = deviceRef_.as<gfx::Device>();

        auto bufferNewRef = core::ResourceSharedRef{ device.createBuffer(
          gfx::GpuMemoryAllocationFlagBits{ gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY },
          gfx::BufferUsageFlagBits{ gfx::BufferUsageFlags::UNIFORM_BUFFER, gfx::BufferUsageFlags::TRANSFER_DST },
          sizeof(shaders::MeshPassConstants)) };

        [[maybe_unused]] auto [_, success] = passConstantBuffers_->add(bufferNewRef, passId, sceneId, frameIndex);
        assert(success);

        // new buffer => new buffer barrier => submissionResetRequired = true;
        submissionResetRequired = true;
    }

    return submissionResetRequired;
}

void MeshRenderSystem::init(core::ResourceSharedRef const& deviceRef,
                            ExecutionContext& executionContext,
                            std::string_view depthPrePassName,
                            std::string_view gBufferPassName)
{
    deviceRef_ = deviceRef;

    auto& device = deviceRef_.as<gfx::Device>();

    depthPrePassRef_ = executionContext.renderComposition->getPass(depthPrePassName);
    gBufferPassRef_ = executionContext.renderComposition->getPass(gBufferPassName);

    auto shaderStages = gfx::ShaderStageFlagBits{ gfx::ShaderStageFlags::VERTEX };
    auto setLayoutFlags = gfx::DescriptorSetLayoutFlagBits{ gfx::DescriptorSetLayoutFlags::UPDATE_AFTER_BIND };
    auto bindingFlags = gfx::BindingFlagBits{ gfx::BindingFlags::UPDATE_AFTER_BIND };

    auto bindings = std::array{ gfx::Binding{ metrix::value_cast(gfx::DescriptorSpace::PER_PASS),
                                              0,
                                              gfx::DescriptorType::UNIFORM_BUFFER,
                                              1,
                                              shaderStages,
                                              setLayoutFlags,
                                              bindingFlags } };

    commonBindingSchemaRef_ = device.getOrCreatePipelineBindingSchema(bindings, std::span<gfx::PushConstantRange>{});

    perBatchData_ = std::make_unique<decltype(perBatchData_)::element_type>();
    perDrawData_ = std::make_unique<decltype(perDrawData_)::element_type>();
    passDescriptorSets_ = std::make_unique<decltype(passDescriptorSets_)::element_type>();
    passConstantBuffers_ = std::make_unique<decltype(passConstantBuffers_)::element_type>();
    passConstantStagings_ = std::make_unique<decltype(passConstantStagings_)::element_type>();
    perDrawDescriptorSets_ = std::make_unique<decltype(perDrawDescriptorSets_)::element_type>();
    perDrawDataOffsets_ = std::make_unique<decltype(perDrawDataOffsets_)::element_type>();
    perBatchDataOffsets_ = std::make_unique<decltype(perBatchDataOffsets_)::element_type>();
    nonIndexedDrawBatchBufferStagings_ = std::make_unique<decltype(nonIndexedDrawBatchBufferStagings_)::element_type>();
    indexedDrawBatchBufferStagings_ = std::make_unique<decltype(indexedDrawBatchBufferStagings_)::element_type>();
    nonIndexedDrawBatchBuffers_ = std::make_unique<decltype(nonIndexedDrawBatchBuffers_)::element_type>();
    indexedDrawBatchBuffers_ = std::make_unique<decltype(indexedDrawBatchBuffers_)::element_type>();

    indexedBufferInGraphicsQueue_ =
      std::make_unique<core::StaticHashTable<core::ResourceSharedRef, max_index_buffers_count_v, uint64_t>>();
}
}
