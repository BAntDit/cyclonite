
#include "cameraSystem.h"

namespace cyclonite::systems {
void CameraSystem::init(gfx::QueueSubmissionManager& submissionManager,
                        uint64_t depthPrePassId,
                        uint64_t depthPrePassConstantsId)
{
    depthPrePassId_ = depthPrePassId;
    depthPrePassConstantsId_ = depthPrePassConstantsId;
    submissionManager_ = &submissionManager;
}

void CameraSystem::updatePassConstants(components::Transform const& transform,
                                       components::Camera const& camera,
                                       composition::RenderComposition& composition,
                                       uint64_t passId,
                                       uint64_t frameIndex)
{
    auto depthPrePassConstants =
      composition.getPassConstants<shaders::MeshPassConstants>(depthPrePassConstantsId_, frameIndex);
    assert(!depthPrePassConstants.empty());

    auto& meshPassConstants = *depthPrePassConstants.data();

    meshPassConstants.cameraWorldMatrix = transform.worldMatrix();
    meshPassConstants.viewMatrix = glm::inverse(transform.worldMatrix());

    auto projectionMatrix = std::visit(
      [](auto&& proj) -> mat4 {
          if constexpr (std::is_same_v<std::decay_t<decltype(proj)>, components::Camera::PerspectiveProjection>) {
              auto [aspect, yFov, zNear, zFar] = proj;
              auto f = 1.0f / tan(0.5f * yFov);

              return glm::transpose(mat4{ f / aspect,
                                          0.f,
                                          0.f,
                                          0.f,
                                          0.f,
                                          -f,
                                          0.f,
                                          0.f,
                                          0.f,
                                          0.f,
                                          zFar / (zNear - zFar),
                                          -1.f,
                                          0.f,
                                          0.f,
                                          (zNear * zFar) / (zNear - zFar),
                                          0.f });
          }

          if constexpr (std::is_same_v<std::decay_t<decltype(proj)>, components::Camera::OrthographicProjection>) {
              auto [xMag, yMag, zNear, zFar] = proj;
              return glm::ortho(0.0f, xMag, 0.0f, yMag, zNear, zFar);
          }
      },
      camera.projection);

    meshPassConstants.projectionMatrix = projectionMatrix;

    meshPassConstants.viewProjMatrix = glm::transpose(projectionMatrix) * meshPassConstants.viewMatrix;
}
}
