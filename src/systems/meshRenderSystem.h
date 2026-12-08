//
// Created by anton on 11/2/26.
//

#ifndef CYCLONITE_SYSTEMS_MESH_RENDER_SYSTEM_H
#define CYCLONITE_SYSTEMS_MESH_RENDER_SYSTEM_H

#include "components/mesh.h"
#include "components/transform.h"
#include "core/hashTable.h"
#include "core/resourceSharedRef.h"
#include "executionContext.h"
#include "geometry.h"
#include "gfx/drawIndexedIndirectCommands.h"
#include "gfx/drawIndirectCommands.h"
#include "material.h"
#include "root.h"
#include "shaders/meshPassConstants.hlsli"
#include "systemBase.h"

namespace cyclonite::systems {
class MeshRenderSystem : public SystemBase
{
public:
    MeshRenderSystem() = default;

    void init(core::ResourceSharedRef const& deviceRef,
              ExecutionContext& executionContext,
              std::string_view depthPrePassName,
              std::string_view gBufferPassName);

    template<size_t ExecutionStage, typename Config>
    auto run(Root<Config>& root,
             std::shared_future<void>& prevStageFutures,
             std::shared_future<void>& prevSystemFutures,
             ExecutionContext& executionContext) -> std::future<void>;

    [[nodiscard]] auto getDevice() const -> core::ResourceSharedRef { return deviceRef_; }

    [[nodiscard]] auto getPassConstantStaging(core::ResourceSharedRef const& sceneRef)
      -> std::pair<core::ResourceSharedRef, shaders::MeshPassConstants*>;

    [[nodiscard]] auto getPassConstantBuffer(core::ResourceSharedRef const& sceneRef) -> core::ResourceSharedRef;

    [[nodiscard]] auto depthPrePass() const -> core::ResourceSharedRef const& { return depthPrePassRef_; }

    [[nodiscard]] auto nonIndexedDrawBatchStagings() const -> decltype(auto)
    {
        return (nonIndexedDrawBatchBufferStagings_);
    }

    [[nodiscard]] auto nonIndexedDrawBatchBuffers() const -> decltype(auto) { return (nonIndexedDrawBatchBuffers_); }

    [[nodiscard]] auto indexedDrawBatchStagings() const -> decltype(auto) { return (indexedDrawBatchBufferStagings_); }

    [[nodiscard]] auto indexedDrawBatchBuffers() const -> decltype(auto) { return (indexedDrawBatchBuffers_); }

    [[nodiscard]] auto pipelines() const -> decltype(auto) { return (pipelines_); }

    [[nodiscard]] auto getPassDescriptorSet(core::ResourceSharedRef const& sceneRef) -> core::ResourceSharedRef;

    [[nodiscard]] auto getPerDrawDescriptorSet(core::ResourceSharedRef const& sceneRef,
                                               core::ResourceSharedRef const& passRef,
                                               core::ResourceSharedRef const& pipelineRef) const
      -> core::ResourceSharedRef const&;

    [[nodiscard]] auto getPerDrawDescriptorSet(core::ResourceSharedRef const& sceneRef,
                                               core::ResourceSharedRef const& pipelineRef) -> core::ResourceSharedRef;

private:
    auto scheduleTransfer(core::ResourceSharedRef const& sceneRef) -> std::future<void>;
    auto completeTransfer() -> std::future<void>;

    static constexpr size_t max_pipeline_count_per_frame_v = 1024;
    static constexpr size_t max_descriptors_count_v = 512;
    static constexpr size_t max_pass_constants_count_v = 64;
    static constexpr size_t max_draw_batch_count_v = 16 * 1024;
    static constexpr size_t max_per_draw_descriptor_set_count_v = 4 * 16 * 1024;
    static constexpr size_t max_draw_command_per_buffer_v = 16 * 1024;
    static constexpr uint32_t initial_draw_command_count_v = 64;

    core::ResourceSharedRef deviceRef_;

    core::ResourceSharedRef depthPrePassRef_;
    core::ResourceSharedRef gBufferPassRef_;

    core::ResourceSharedRef commonBindingSchemaRef_;

    // key:: pipeline id
    // resets in the end of the frame (for cusrrent scene)
    core::StaticHashTable<core::ResourceSharedRef, max_pipeline_count_per_frame_v, uint64_t> pipelines_;

    // key::
    // pass id
    // scene id
    // frame index
    core::StaticHashTable<core::ResourceSharedRef, max_descriptors_count_v, uint64_t, uint64_t, uint64_t>
      passDescriptorSets_;

    // the same keys
    core::StaticHashTable<core::ResourceSharedRef, max_descriptors_count_v, uint64_t, uint64_t, uint64_t>
      passConstantBuffers_;

    // the same pass constants for all mesh passes
    // the same keys
    core::StaticHashTable<std::pair<core::ResourceSharedRef, shaders::MeshPassConstants*>,
                          max_pass_constants_count_v,
                          uint64_t,
                          uint64_t,
                          uint64_t>
      passConstantStagings_;

    // keys:
    // pass id,
    // scene id,
    // pipeline id
    // frame index
    core::StaticHashTable<core::ResourceSharedRef,
                          max_per_draw_descriptor_set_count_v,
                          uint64_t,
                          uint64_t,
                          uint64_t,
                          uint64_t>
      perDrawDescriptorSets_;

    // keys:
    // 1. scene id
    // 2. pipeline id
    // 3. frame index
    core::StaticHashTable<gfx::DrawIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint8_t>
      nonIndexedDrawBatchBufferStagings_;

    core::StaticHashTable<gfx::DrawIndexedIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint8_t>
      indexedDrawBatchBufferStagings_;

    core::StaticHashTable<core::ResourceSharedRef, max_draw_batch_count_v, uint64_t, uint64_t, uint8_t>
      nonIndexedDrawBatchBuffers_;

    core::StaticHashTable<core::ResourceSharedRef, max_draw_batch_count_v, uint64_t, uint64_t, uint8_t>
      indexedDrawBatchBuffers_;

    // key:
    // 1. geometryId
    // 2. stagingId
    core::StaticHashTable<uint32_t, max_draw_command_per_buffer_v, uint64_t, uint64_t> geometryIdToCommandIndex_;

    bool isSubmissionResetRequired_;
};

template<size_t ExecutionStage, typename Config>
auto MeshRenderSystem::run(Root<Config>& root,
                           std::shared_future<void>& prevStageFutures,
                           std::shared_future<void>& prevSystemFutures,
                           ExecutionContext& executionContext) -> std::future<void>
{
    if constexpr (ExecutionStage == metrix::value_cast(SystemUpdateStageList::LATE_UPDATE)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);

        isSubmissionResetRequired_ = false;

        auto& device = deviceRef_.as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto frameIndex = submissionManager.currentSubmissionIndex();
        auto sceneId = static_cast<uint64_t>(executionContext.sceneRef.id());

        auto& sceneRef = executionContext.sceneRef;
        auto& ecs = root.getSceneEntities(sceneRef);

        // keys:
        // 1. scene id
        // 2. pass id
        // 3. pipeline id
        // 4. frame index
        auto nonIndexedDrawBatches = core::
          StaticHashTable<gfx::DrawIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>{};

        auto indexedDrawBatches = core::StaticHashTable<gfx::DrawIndexedIndirectCommands,
                                                        max_draw_batch_count_v,
                                                        uint64_t,
                                                        uint64_t,
                                                        uint64_t,
                                                        uint64_t>{};

        auto meshView = ecs.template getView<components::Mesh>();

        for (auto&& [entity, mesh] : meshView) {
            for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
                auto geometryKey = static_cast<uint64_t>(geometryRef.id());
                auto& geometry = geometryRef.template as<Geometry>();
                auto isIndexed = geometry.isIndexed();

                auto& material = materialRef.template as<Material>();
                auto& technique = material.getPassTechnique(static_cast<uint64_t>(depthPrePassRef_.id()));
                auto prePassPipelineKey = static_cast<uint64_t>(technique.pipelineRef.id());

                // TODO:: make possible to create command
            }
        }
        // TODO:: fill nonIndexedDrawBatchBufferStagings_, indexedDrawBatchBufferStagings_
        // count draw batch count:

        /*auto& device = deviceRef_.as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto submissionRef = submissionManager.getSubmission(
          multithreading::Purpose::Render, gfx::CommandPoolFlagBits{}, gfx::default_render_submission_priority_v);

        auto& submission = submissionRef.as<gfx::QueueSubmission>();*/

        /*auto frameNumber = executionContext.frameNumber;
        auto frameIndex = static_cast<uint8_t>(frameNumber % frameRingSize_);

        auto& sceneRef = executionContext.sceneRef;

        // TODO:: set per pass data

        auto sceneKey = static_cast<uint64_t>(sceneRef.id());

        auto& ecs = root.getSceneEntities(sceneRef);

        auto view = ecs.template getView<components::Transform, components::Mesh>();

        for (auto&& [entity, transform, mesh] : view) {
            for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
                auto geometryKey = static_cast<uint64_t>(geometryRef.id());
                auto& geometry = geometryRef.template as<Geometry>();
                auto isIndexed = geometry.isIndexed();

                auto& material = materialRef.template as<Material>();

                {
                    auto& technique = material.getPassTechnique(static_cast<uint64_t>(depthPrePassRef_.id()));
                    auto pipelineKey = static_cast<uint64_t>(technique.pipelineRef.id());

                    // TODO:: handle per instance and per batch data
                    if (isIndexed) {
                        auto stagingIt = nonIndexedDrawBatchBufferStagings_.find(sceneKey, pipelineKey, frameIndex);

                        if (stagingIt == nonIndexedDrawBatchBufferStagings_.end()) {
                            auto [it, success] = nonIndexedDrawBatchBufferStagings_.add(
                              gfx::DrawIndirectCommands{ deviceRef_, initial_draw_command_count_v },
                              sceneKey,
                              pipelineKey,
                              frameIndex);

                            if (!success) { // skip geometry draw if no memory for batch
                                continue;   // TODO:: mayebe warn it somehow
                            }

                            stagingIt = it;
                        }

                        auto& [_, drawIndirectCommands] = *stagingIt;
                        auto stagingBufferRef = drawIndirectCommands.staging();
                        auto stagingKey = static_cast<uint64_t>(stagingBufferRef.id());
                        auto commandIndexIt = geometryIdToCommandIndex_.find(geometryKey, stagingKey);

                        if (commandIndexIt == geometryIdToCommandIndex_.end()) { // if new command
                            auto commandIndexNew = drawIndirectCommands.commandCount();
                            auto [it, success] =
                              geometryIdToCommandIndex_.add(commandIndexNew, geometryKey, stagingKey);
                            if (!success) { // skip geometry draw if no memory for batch
                                continue;
                            }
                            drawIndirectCommands.addCommand(geometry.vertexCount(), 0, 1, 0);
                        } else {
                            auto const& [k, commandIndex] = *commandIndexIt;
                            drawIndirectCommands.instanceCount(commandIndex)++;
                        }
                    } else {
                    }
                }

                // TODO::
            }
        }*/
    } else if (ExecutionStage == metrix::value_cast(SystemUpdateStageList::TRANSFER_START)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);

        (void)root;
        (void)executionContext;

        return scheduleTransfer();
    } else if (ExecutionStage == metrix::value_cast(SystemUpdateStageList::TRANSFER_END)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);
        (void)root;
        (void)executionContext;

        return completeTransfer();
    }

    (void)root;
    (void)executionContext;
    (void)prevStageFutures;

    auto promise = std::promise<void>();
    auto future = promise.get_future();

    promise.set_value();

    return future;
}
}

#endif // CYCLONITE_SYSTEMS_MESH_RENDER_SYSTEM_H
