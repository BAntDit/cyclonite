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
#include <glm/gtc/matrix_access.hpp>
#include <memory>
#include <utility>

namespace cyclonite::systems {
class MeshRenderSystem : public SystemBase
{
public:
    MeshRenderSystem() = default;

    void init(core::ResourceSharedRef const& deviceRef,
              ExecutionContext& executionContext,
              uint32_t passConstantsId,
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

    [[nodiscard]] auto gBufferPass() const -> core::ResourceSharedRef const& { return gBufferPassRef_; }

    [[nodiscard]] auto nonIndexedDrawBatchStagings() const -> decltype(auto)
    {
        return std::as_const(*nonIndexedDrawBatchBufferStagings_);
    }

    [[nodiscard]] auto nonIndexedDrawBatchBuffers() const -> decltype(auto)
    {
        return std::as_const(*nonIndexedDrawBatchBuffers_);
    }

    [[nodiscard]] auto indexedDrawBatchStagings() const -> decltype(auto)
    {
        return std::as_const(*indexedDrawBatchBufferStagings_);
    }

    [[nodiscard]] auto indexedDrawBatchBuffers() const -> decltype(auto)
    {
        return std::as_const(*indexedDrawBatchBuffers_);
    }

    [[nodiscard]] auto indexedBufferInGraphicsQueue() const -> decltype(auto)
    {
        return (indexedBufferInGraphicsQueue_);
    }

    [[nodiscard]] auto indexedBufferInGraphicsQueue() -> decltype(auto) { return (indexedBufferInGraphicsQueue_); }

    [[nodiscard]] auto perDrawData() const -> decltype(auto) { return std::as_const(*perDrawData_); }

    [[nodiscard]] auto perBatchData() const -> decltype(auto) { return std::as_const(*perBatchData_); }

    [[nodiscard]] auto getPassDescriptorSet(core::ResourceSharedRef const& sceneRef) -> core::ResourceSharedRef;

    [[nodiscard]] auto getPerDrawDescriptorSet(uint64_t sceneId,
                                               uint64_t passId,
                                               uint64_t pipelineId,
                                               uint64_t frameIndex,
                                               bool isIndexed) const -> core::ResourceSharedRef const&;

    [[nodiscard]] auto isSubmissionResetRequired() const -> bool { return isSubmissionResetRequired_; }

private:
    void handlePerDrawData(components::Mesh const& mesh,
                           components::Transform const& transform,
                           uint64_t passId,
                           uint64_t sceneId,
                           uint64_t frameIndex);

    auto handleSubMesh(core::ResourceSharedRef const& geometryRef,
                       core::ResourceSharedRef const& materialRef,
                       uint64_t passId,
                       uint64_t sceneId,
                       uint64_t frameIndex) -> bool;

    auto validatePassConstantsBuffer(uint64_t sceneId, uint64_t frameIndex) -> bool;

    auto validateBatches(uint64_t sceneId, uint64_t frameIndex) -> bool;

    auto resetPrevFrameDrawCommands(core::ResourceSharedRef const& sceneRef) -> std::future<void>;

    auto scheduleTransfer(core::ResourceSharedRef const& sceneRef) -> std::future<void>;
    auto completeTransfer() -> std::future<void>;

    auto prerecordRenderCommands(core::ResourceSharedRef const& sceneRef,
                                 gfx::Instance& gfxInstance) -> std::future<void>;

    static constexpr size_t max_pipeline_count_per_frame_v = 1024;
    static constexpr size_t max_descriptors_count_v = 512;
    static constexpr size_t max_index_buffers_count_v = 128;
    static constexpr size_t max_pass_constants_count_v = 64;
    static constexpr size_t max_draw_batch_count_v = 16 * 1024;
    static constexpr size_t max_per_draw_descriptor_set_count_v = 4 * 16 * 1024;
    static constexpr size_t max_draw_command_per_buffer_v = 16 * 1024;
    static constexpr uint32_t initial_draw_command_count_v = 64;

    core::ResourceSharedRef deviceRef_;

    core::ResourceSharedRef depthPrePassRef_;
    core::ResourceSharedRef gBufferPassRef_;

    core::ResourceSharedRef commonBindingSchemaRef_;

    // key:
    // scene id
    // frame index

    // value:
    // write offset
    // instanced data staging
    // instanced data buffer
    std::unique_ptr<core::StaticHashTable<std::tuple<size_t, core::ResourceSharedRef, core::ResourceSharedRef>,
                                          max_pass_constants_count_v,
                                          uint64_t,
                                          uint64_t>>
      perBatchData_;

    std::unique_ptr<core::StaticHashTable<std::tuple<size_t, core::ResourceSharedRef, core::ResourceSharedRef>,
                                          max_pass_constants_count_v,
                                          uint64_t,
                                          uint64_t>>
      perDrawData_;

    // key::
    // pass id
    // scene id
    // frame index
    std::unique_ptr<
      core::StaticHashTable<core::ResourceSharedRef, max_pass_constants_count_v, uint64_t, uint64_t, uint64_t>>
      passDescriptorSets_;

    // the same keys
    std::unique_ptr<
      core::StaticHashTable<core::ResourceSharedRef, max_pass_constants_count_v, uint64_t, uint64_t, uint64_t>>
      passConstantBuffers_;

    // the same pass constants for all mesh passes
    // the same keys
    std::unique_ptr<core::StaticHashTable<std::pair<core::ResourceSharedRef, shaders::MeshPassConstants*>,
                                          max_pass_constants_count_v,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t>>
      passConstantStagings_;

    // keys:
    // pass id,
    // scene id,
    // pipeline id
    // frame index
    // is indexed
    std::unique_ptr<core::StaticHashTable<core::ResourceSharedRef,
                                          max_per_draw_descriptor_set_count_v,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          bool>>
      perDrawDescriptorSets_;

    // key:: descriptor set id
    // value:: per draw offset, per draw buffer size
    std::unique_ptr<core::StaticHashTable<std::pair<size_t, size_t>, max_per_draw_descriptor_set_count_v, uint64_t>>
      perDrawDataOffsets_;

    // key: descriptor set id, commandIndex
    // value: byte offsets in the perBatchData_ buffers:
    // first - where transforms of the command start from
    // second - where to write transform of the next instance of the command
    std::unique_ptr<
      core::StaticHashTable<std::pair<size_t, size_t>, max_per_draw_descriptor_set_count_v, uint64_t, size_t>>
      perBatchDataOffsets_;

    // keys:
    // 1. scene id
    // 2. pass id
    // 3. pipeline id
    // 4. frame index
    std::unique_ptr<
      core::StaticHashTable<gfx::DrawIndirectCommands, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>>
      nonIndexedDrawBatchBufferStagings_;

    // keys:
    // 1. scene id
    // 2. pass id
    // 3. pipeline id
    // 4. index buffer id
    // 5. frame index
    std::unique_ptr<core::StaticHashTable<gfx::DrawIndexedIndirectCommands,
                                          max_draw_batch_count_v,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t>>
      indexedDrawBatchBufferStagings_;

    std::unique_ptr<
      core::StaticHashTable<core::ResourceSharedRef, max_draw_batch_count_v, uint64_t, uint64_t, uint64_t, uint64_t>>
      nonIndexedDrawBatchBuffers_;

    std::unique_ptr<core::StaticHashTable<core::ResourceSharedRef,
                                          max_draw_batch_count_v,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t,
                                          uint64_t>>
      indexedDrawBatchBuffers_;

    // key:: index buffer id
    std::unique_ptr<core::StaticHashTable<core::ResourceSharedRef, max_index_buffers_count_v, uint64_t>>
      indexedBufferInGraphicsQueue_;

    uint32_t passConstantsId_;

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

        isSubmissionResetRequired_ |= validatePassConstantsBuffer(sceneId, frameIndex);

        {
            auto [stagingRef, stagingPtr] = getPassConstantStaging(executionContext.sceneRef);
            auto pssConstantsValue = executionContext.renderComposition->getPassConstants<shaders::MeshPassConstants>(
              passConstantsId_, frameIndex);

            memcpy(stagingPtr, pssConstantsValue.data(), sizeof(shaders::MeshPassConstants));
        }

        auto meshView = ecs.template getView<components::Mesh>();

        for (auto&& [entity, mesh] : meshView) {
            for (auto&& [geometryRef, materialRef] : mesh.subMeshes()) {
                auto& geometry = geometryRef.template as<Geometry>();
                auto isIndexed = geometry.isIndexed();

                isSubmissionResetRequired_ |= handleSubMesh(geometryRef, materialRef, prePassId, sceneId, frameIndex);

                isSubmissionResetRequired_ |=
                  handleSubMesh(geometryRef, materialRef, gBufferPassId, sceneId, frameIndex);
            } // all submeshes
        } // all meshes cycle

        isSubmissionResetRequired_ |= validateBatches(sceneId, frameIndex);

        perDrawDataOffsets_->clear();
        perBatchDataOffsets_->clear();
        auto instancesView = ecs.template getView<components::Mesh, components::Transform>();
        for (auto&& [entity, mesh, transform] : instancesView) {
            handlePerDrawData(mesh, transform, prePassId, sceneId, frameIndex);
            handlePerDrawData(mesh, transform, gBufferPassId, sceneId, frameIndex);
        }

        return prerecordRenderCommands(sceneRef, root.gfxInstance());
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
