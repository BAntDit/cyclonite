//
// Created by anton on 11/29/26.
//

#ifndef CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H
#define CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H

#include "components/camera.h"
#include "components/transform.h"
#include "executionContext.h"
#include "root.h"
#include "shaders/meshPassConstants.hlsli"
#include "systemBase.h"

namespace cyclonite::systems {
class CameraSystem : public SystemBase
{
public:
    CameraSystem() = default;

    void init(gfx::QueueSubmissionManager& submissionManager,
              uint64_t depthPrePassId,
              uint64_t depthPrePassConstantsId);

    template<size_t ExecutionStage, typename Config>
    auto run(Root<Config>& root,
             std::shared_future<void>& prevStageFutures,
             std::shared_future<void>& prevSystemFutures,
             ExecutionContext& executionContext) -> std::future<void>;

private:
    void updatePassConstants(components::Transform const& transform,
                             components::Camera const& camera,
                             composition::RenderComposition& composition,
                             uint64_t passId,
                             uint64_t frameIndex);

    uint64_t depthPrePassId_;
    uint64_t depthPrePassConstantsId_;
    gfx::QueueSubmissionManager* submissionManager_;
};

template<size_t ExecutionStage, typename Config>
auto CameraSystem::run(Root<Config>& root,
                       std::shared_future<void>& prevStageFutures,
                       std::shared_future<void>& prevSystemFutures,
                       ExecutionContext& executionContext) -> std::future<void>
{
    if constexpr (ExecutionStage == metrix::value_cast(SystemUpdateStageList::EARLY_UPDATE)) {
        awaitPrevExecution(prevSystemFutures, prevStageFutures);

        assert(submissionManager_ != nullptr);
        auto frameIndex = submissionManager_->currentSubmissionIndex();

        auto& sceneRef = executionContext.sceneRef;
        auto& ecs = root.getSceneEntities(sceneRef);

        auto cameraEntity = executionContext.renderComposition->getPassCamera(depthPrePassId_);

        auto& camera = ecs.template getComponent<components::Camera>(cameraEntity);
        auto& transform = ecs.template getComponent<components::Transform>(cameraEntity);

        updatePassConstants(transform, camera, *executionContext.renderComposition, depthPrePassId_, frameIndex);
    }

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

#endif // CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H
