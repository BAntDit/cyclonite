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
#include "shaders/meshPassPerBatchData.hlsli"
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
                                               core::ResourceSharedRef const& pipelineRef,
                                               bool isIndexed) const -> core::ResourceSharedRef const&;

private:
    auto handleSubMesh(core::ResourceSharedRef const& geometryRef,
                       core::ResourceSharedRef const& materialRef,
                       uint64_t passId,
                       uint64_t sceneId,
                       uint64_t frameIndex) -> bool;

    auto validateBatches(uint64_t sceneId, uint64_t frameIndex) -> bool;

    auto resetPrevFrameDrawCommands(core::ResourceSharedRef const& sceneRef) -> std::future<void>;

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
    // resets in the end of the frame (for current scene)
    core::StaticHashTable<core::ResourceSharedRef, max_pipeline_count_per_frame_v, uint64_t> pipelines_;

    // key:
    // scene id
    // frame index

    // value:
    // write index
    // instanced data staging
    // instanced data buffer
    core::StaticHashTable<std::tuple<size_t, core::ResourceSharedRef, core::ResourceSharedRef>,
                          max_draw_batch_count_v,
                          uint64_t,
                          uint64_t>
      perBatchData_;

    core::StaticHashTable<std::tuple<size_t, core::ResourceSharedRef, core::ResourceSharedRef>,
                          max_draw_batch_count_v,
                          uint64_t,
                          uint64_t>
      perDrawData_;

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
    // is indexed
    core::StaticHashTable<core::ResourceSharedRef,
                          max_per_draw_descriptor_set_count_v,
                          uint64_t,
                          uint64_t,
                          uint64_t,
                          uint64_t,
                          bool>
      perDrawDescriptorSets_;

    // key:: descriptor set id
    // value:: per draw offset
    core::StaticHashTable<size_t, max_per_draw_descriptor_set_count_v, uint64_t> perDrawDataOffsets_;

    // key: descriptor set id, commandIndex
    // value: per batch offset (to instance transforms, to last instance)
    core::StaticHashTable<std::pair<size_t, size_t>, max_per_draw_descriptor_set_count_v, uint64_t, size_t>
      perBatchDataOffsets_;

    // keys:
    // 1. scene id
    // 2. pass id
    // 3. pipeline id
    // 4. frame index
    core::StaticHashTable<gfx::DrawIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>
      nonIndexedDrawBatchBufferStagings_;

    core::
      StaticHashTable<gfx::DrawIndexedIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>
        indexedDrawBatchBufferStagings_;

    core::StaticHashTable<core::ResourceSharedRef, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>
      nonIndexedDrawBatchBuffers_;

    core::StaticHashTable<core::ResourceSharedRef, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>
      indexedDrawBatchBuffers_;

    uint32_t currentFrameInstanceCount_;
    uint32_t currentFrameCommandCount_;
    bool isSubmissionResetRequired_;
};

template<size_t ExecutionStage, typename Config>
auto MeshRenderSystem::run(Root<Config>& root,
                           std::shared_future<void>& prevStageFutures,
                           std::shared_future<void>& prevSystemFutures,
                           ExecutionContext& executionContext) -> std::future<void>
{
    if constexpr (ExecutionStage == metrix::value_cast(SystemUpdateStageList::EARLY_UPDATE)) {
        (void)prevStageFutures;
        (void)prevSystemFutures;
        (void)root;

        return resetPrevFrameDrawCommands(executionContext.sceneRef);
    } else if constexpr (ExecutionStage == metrix::value_cast(SystemUpdateStageList::LATE_UPDATE)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);

        isSubmissionResetRequired_ = false;

        auto prePassId = static_cast<uint64_t>(depthPrePassRef_.id());
        auto gBufferPassId = static_cast<uint64_t>(gBufferPassRef_.id());

        auto& device = deviceRef_.as<gfx::Device>();
        auto& submissionManager = device.queueSubmissionManager();

        auto frameIndex = submissionManager.currentSubmissionIndex();
        auto sceneId = static_cast<uint64_t>(executionContext.sceneRef.id());

        auto& sceneRef = executionContext.sceneRef;
        auto& ecs = root.getSceneEntities(sceneRef);

        auto meshView = ecs.template getView<components::Mesh>();

        for (auto&& [entity, mesh] : meshView) {
            for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
                auto geometryId = static_cast<uint64_t>(geometryRef.id());
                auto& geometry = geometryRef.template as<Geometry>();
                auto isIndexed = geometry.isIndexed();

                isSubmissionResetRequired_ |= handleSubMesh(geometryRef, materialRef, prePassId, sceneId, frameIndex);

                isSubmissionResetRequired_ |=
                  handleSubMesh(geometryRef, materialRef, gBufferPassId, sceneId, frameIndex);
            } // all submeshes
        } // all meshes cycle

        isSubmissionResetRequired_ |= validateBatches(sceneId, frameIndex);

        perDrawDataOffsets_.clear();
        perBatchDataOffsets_.clear();
        auto instancesView = ecs.template getView<components::Mesh, components::Transform>();
        for (auto&& [entity, mesh, transform] : instancesView) {
            for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
                // instance:
                auto geometryId = static_cast<uint64_t>(geometryRef.id());
                auto& geometry = geometryRef.template as<Geometry>();
                auto isIndexed = geometry.isIndexed();

                auto& material = materialRef.template as<Material>();
                auto& prePassTechnique = material.getPassTechnique(prePassId);
                auto& gBufferTechnique = material.getPassTechnique(gBufferPassId);

                auto prePassPipelineId = static_cast<uint64_t>(prePassTechnique.pipelineRef.id());
                auto& prePassPipeline = prePassTechnique.pipelineRef.template as<gfx::Pipeline>();

                auto gBufferPipelineId = static_cast<uint64_t>(gBufferTechnique.pipelineRef.id());
                auto& gBufferPipeline = gBufferTechnique.pipelineRef.template as<gfx::Pipeline>();

                // command set (draw):
                // get command count and command index:
                auto commandCount = uint32_t{ 0 };
                auto commandIndex = std::numeric_limits<size_t>::max();
                if (isIndexed) {
                    auto drawCommandsSetIt =
                      indexedDrawBatchBufferStagings_.find(sceneId, prePassId, prePassPipelineId, frameIndex);
                    assert(drawCommandsSetIt != indexedDrawBatchBufferStagings_.end());

                    auto firstIndex = geometry.firstIndex();
                    auto indexCount = geometry.indexCount();

                    auto& [drawCommandsSetKey, drawCommandsSet] = *drawCommandsSetIt;
                    commandCount = drawCommandsSet.commandCount();
                    commandIndex = drawCommandsSet.commandIndex(geometryId, 0, firstIndex, indexCount);
                } else {
                    auto drawCommandsSetIt =
                      nonIndexedDrawBatchBufferStagings_.find(sceneId, prePassId, prePassPipelineId, frameIndex);
                    assert(drawCommandsSetIt != nonIndexedDrawBatchBufferStagings_.end());

                    auto vertexCount = geometry.vertexCount();

                    auto& [drawCommandsSetKey, drawCommandsSet] = *drawCommandsSetIt;
                    commandCount = drawCommandsSet.commandCount();
                    commandIndex = drawCommandsSet.commandIndex(geometryId, 0, vertexCount);
                }

                // descriptor set for command set (draw):
                auto prePassDescriptorSetIt =
                  perDrawDescriptorSets_.find(prePassId, sceneId, prePassPipelineId, frameIndex, isIndexed);

                auto gBufferDescriptorSetIt =
                  perDrawDescriptorSets_.find(gBufferPassId, sceneId, gBufferPipelineId, frameIndex, isIndexed);

                if (prePassDescriptorSetIt == perDrawDescriptorSets_.end()) {
                    auto& bindingSchema = prePassPipeline.bindingSchema();
                    auto descriptorSetRef = device.allocateDescriptorSetBySchema(
                      bindingSchema, metrix::value_cast(gfx::DescriptorSpace::PER_DRAW_STATIC), false);

                    auto [newIt, success] = perDrawDescriptorSets_.add(
                      descriptorSetRef, prePassId, sceneId, prePassPipelineId, frameIndex, isIndexed);
                    assert(success);

                    prePassDescriptorSetIt = newIt;
                }

                if (gBufferDescriptorSetIt == perDrawDescriptorSets_.end()) {
                    auto& bindingSchema = gBufferPipeline.bindingSchema();
                    auto descriptorSetRef = device.allocateDescriptorSetBySchema(
                      bindingSchema, metrix::value_cast(gfx::DescriptorSpace::PER_DRAW_STATIC), false);

                    auto [newIt, success] = perDrawDescriptorSets_.add(
                      descriptorSetRef, prePassId, sceneId, prePassPipelineId, frameIndex, isIndexed);
                    assert(success);

                    gBufferDescriptorSetIt = newIt;
                }

                // per draw constants allocation (for all commands of this draw)
                auto perDrawConstantsIt = perDrawData_.find(sceneId, frameIndex);

                // had to be created in the validateBatches()
                assert(perDrawConstantsIt != perDrawData_.end());
                auto& [perDarwConstantsKey, perDrawConstants] = *perDrawConstantsIt;

                // command set (draw) constants:
                // for now:
                // per-pass and g-buffer can use the same per draw / per instance data,
                // so, use the same buffers for both depends on per-pass descriptor set id
                auto& [dsKey, perDrawDsRef] = *prePassDescriptorSetIt;
                auto drawConstantsOffsetIt = perDrawDataOffsets_.find(static_cast<uint64_t>(perDrawDsRef.id()));
                if (drawConstantsOffsetIt == perDrawDataOffsets_.end()) {
                    auto& [nextDrawOffset, drawDataStagingRef, drawDataBufferRef] = perDrawConstants;

                    auto& staging = drawDataStagingRef.as<gfx::Buffer>();
                    auto stagingSize = staging.size();
                    auto perDrawDataRequiredSize = alignUp(commandCount * sizeof(shaders::MeshPassPerBatchData),
                                                           device.limits().minStorageBufferOffsetAlignment);

                    // big enough buffer must be allocated in the validateBatches()
                    assert((nextDrawOffset + perDrawDataRequiredSize) <= stagingSize);

                    auto [newIt, success] =
                      perDrawDataOffsets_.add(nextDrawOffset, static_cast<uint64_t>(perDrawDsRef.id()));
                    assert(success);

                    nextDrawOffset += perDrawDataRequiredSize;

                    drawConstantsOffsetIt = newIt;
                }

                auto perBatchOffsetsIt =
                  perBatchDataOffsets_.find(static_cast<uint64_t>(perDrawDsRef.id()), commandIndex);
                if (perBatchOffsetsIt == perBatchDataOffsets_.end()) {
                    // if new command in draw
                    auto& [_, offset] = *drawConstantsOffsetIt;
                    auto& [nextDrawOffset, drawDataStagingRef, drawDataBufferRef] = perDrawConstants;
                    auto& staging = drawDataStagingRef.as<gfx::Buffer>();

                    auto* perDrawDataPtr = reinterpret_cast<std::byte*>(staging.map()) + offset;
                    auto* perBatchDataPtr =
                      reinterpret_cast<shaders::MeshPassPerBatchData*>(perDrawDataPtr) + commandIndex;

                    // TODO:: took from material
                    auto fvf = shared::VertexFormatFlagBits{};
                    fvf.set(shared::VertexFormatFlags::POSITION, shared::VertexFormatFlags::NORMAL);

                    auto vertexBufferRef = geometry.getBufferByFVF(fvf);
                    auto& vertexBuffer = vertexBufferRef.template as<gfx::Buffer>();

                    auto perBatchData = shaders::MeshPassPerBatchData{};
                    perBatchData.vertices = vertexBuffer.deviceAddress();
                    // TODO:: fill buffer instances
                    // TODO:: allocate buffer for instances

                    memcpy(perBatchDataPtr, &perBatchData, sizeof(shaders::MeshPassPerBatchData));
                }

                // TODO:: setup descriptor sets
                // TODO::
            }
            // TODO:: prepare per draw data
            // TODO:: and descriptor set (bound everything to descriptor existence)
            // TODO:: prepare batch data (instances)
        }
    } else if (ExecutionStage == metrix::value_cast(SystemUpdateStageList::TRANSFER_START)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);
        (void)root;

        return scheduleTransfer(executionContext.sceneRef);
    } else if (ExecutionStage == metrix::value_cast(SystemUpdateStageList::TRANSFER_END)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);
        (void)root;
        (void)executionContext;

        return completeTransfer();
    } else {
        (void)root;
        (void)executionContext;
        (void)prevStageFutures;
        (void)prevSystemFutures;

        auto promise = std::promise<void>();
        auto future = promise.get_future();

        promise.set_value();

        return future;
    }
}
}

#endif // CYCLONITE_SYSTEMS_MESH_RENDER_SYSTEM_H
