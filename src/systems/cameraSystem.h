//
// Created by anton on 11/29/26.
//

#ifndef CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H
#define CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H

#include "executionContext.h"
#include "shaders/meshPassConstants.hlsli"
#include "root.h"
#include "components/camera.h"
#include "components/transform.h"

namespace cyclonite::systems
{
class CameraSystem
{
public:
    template<size_t ExecutionStage, typename Config>
    auto run(Root<Config>& root,
             ExecutionContext& executionContext,
             std::shared_future<void>& prevStageFutures) -> std::future<void>;

private:
    uint64_t depthPrePassId_;
};

template<size_t ExecutionStage, typename Config>
auto CameraSystem::run(Root<Config>& root,
        ExecutionContext& executionContext,
        std::shared_future<void>& prevStageFutures) -> std::future<void>
{
    if constexpr (ExecutionStage == metrix::value_cast(SystemUpdateStageList::EARLY_UPDATE)) {
        if (prevStageFutures.valid()) {
            prevStageFutures.get();
        }

        auto& sceneRef = executionContext.sceneRef;
        auto& ecs = root.getSceneEntities(sceneRef);

        auto cameraEntity = executionContext.renderComposition->getPassCamera(depthPrePassId_);

        auto& camera = ecs.template getComponent<components::Camera>(cameraEntity);
        auto& transform = ecs.template getComponent<components::Transform>(cameraEntity);

        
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

#endif // CYCLONITE_SYSTEMS_CAMERA_SYSTEM_H

