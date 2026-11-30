
#include "meshRenderSystem.h"
#include "gfx/renderPassBuilder.h"

namespace cyclonite::systems {
auto MeshRenderSystem::getPassConstantStaging() -> std::pair<core::ResourceSharedRef, shaders::MeshPassConstants*> 
{
    auto& device = deviceRef_.as<gfx::Device>();
    auto& submissionManager = device.queueSubmissionManager();

    auto bufferRef = core::ResourceSharedRef();
    auto staging = std::add_pointer_t<shaders::MeshPassConstants>{ nullptr };

    auto frameIndex = submissionManager.currentSubmissionIndex();
    // auto passId = 


    return std::make_pair(bufferRef, staging);
}

// TODO:: pass render composition here:
void MeshRenderSystem::init(core::ResourceSharedRef const& deviceRef,
                            core::ResourceSharedRef const& depthRef,
                            core::ResourceSharedRef const& normalsRef,
                            core::ResourceSharedRef const& albedoRef)
{
    deviceRef_ = deviceRef;

    auto& device = deviceRef_.as<gfx::Device>();

    auto& depthTexture = depthRef.as<gfx::Texture>();
    auto& albedoTexture = albedoRef.as<gfx::Texture>();

    {
        auto renderPassBuilder = cyclonite::gfx::RenderPassBuilder{};
        renderPassBuilder.setDevice(deviceRef)
          .setResolution(depthTexture.width(), depthTexture.height())
          .setDepthStencilAttachment(depthRef);

        depthPrePassRef_ = renderPassBuilder.build();
    }

    {
        auto renderPassBuilder = cyclonite::gfx::RenderPassBuilder{};
        renderPassBuilder.setDevice(deviceRef)
          .setResolution(albedoTexture.width(), albedoTexture.height())
          .setDepthStencilAttachment(depthRef)
          .addColorAttachment(normalsRef, 0)
          .addColorAttachment(albedoRef, 0);

        gBufferPassRef_ = renderPassBuilder.build();
    }
}
}
