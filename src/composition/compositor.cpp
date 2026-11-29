//
// Created by anton on 11/8/26.
//

#include "compositor.h"
#include "gfx/device.h"
#include "gfx/renderPassBuilder.h"
#include "gfx/texture.h"
#include <format>
#include <stdexcept>

namespace cyclonite::composition {
Compositor::Compositor(core::ResourceSharedRef const& device)
  : device_{ device }
  , passes_{}
  , textureDescs_{}
  , passDepth_{}
  , passColorOutputs_{}
  , passInputs_{}
  , passConstantBuffers_{}
  , externalTextures_{}
{
}

auto Compositor::addPass(std::string_view name, RenderPassType type) -> Compositor&
{
    if (passes_.contains(name.data())) {
        throw std::runtime_error{ std::format("pass {} already exists", name.data()) };
    }

    auto [it, success] = passes_.emplace(name.data(), pass_t{});
    assert(success);

    auto& [_, pass] = *it;
    pass.type = type;

    return *this;
}

auto Compositor::getPass(std::string_view passName) -> pass_t&
{
    if (!passes_.contains(passName.data())) {
        throw std::runtime_error{ std::format("pass {} does not exists", passName.data()) };
    }

    return passes_.at(passName.data());
}

auto Compositor::setPassResolution(std::string_view passName, uint16_t width, uint16_t height) -> Compositor&
{
    auto& pass = getPass(passName);

    pass.width = width;
    pass.height = height;

    return *this;
}

auto Compositor::setPassCamera(std::string_view passName, enttx::Entity cameraEntity) -> Compositor&
{
    auto& pass = getPass(passName);
    pass.cameraEntity = cameraEntity;

    return *this;
}

auto Compositor::addExternalTexture(std::string_view textureName,
                                    core::ResourceSharedRef const& textureRef) -> Compositor&
{
    if (textureDescs_.contains(textureName.data())) {
        throw std::invalid_argument("texture name must be unique");
    }

    auto idx = externalTextures_.size();

    externalTextures_.emplace_back(textureRef);

    auto const& texture = textureRef.as<gfx::Texture>();

    auto desc = texture_t{};
    desc.name = textureName;
    desc.width = texture.width();
    desc.height = texture.height();
    desc.format = texture.format();
    desc.external = true;
    desc.textureIndex = idx;

    textureDescs_.emplace(textureName.data(), desc);

    return *this;
}

auto Compositor::addTexture(std::string_view textureName,
                            gfx::TextureType type,
                            gfx::Format format,
                            uint32_t width,
                            uint32_t height) -> Compositor&
{
    if (textureDescs_.contains(textureName.data())) {
        throw std::invalid_argument("texture name must be unique");
    }

    auto desc = texture_t{};
    desc.name = textureName;
    desc.width = width;
    desc.height = height;
    desc.textureType = type;
    desc.external = false;
    desc.format = format;
    desc.textureIndex = std::numeric_limits<size_t>::max();

    textureDescs_.emplace(textureName.data(), desc);

    return *this;
}

auto Compositor::setPassDepth(std::string_view passName,
                              std::string_view textureName,
                              gfx::Format format) -> Compositor&
{
    auto passDesc = depth_t{};
    passDesc.format = format;
    passDesc.textureName = textureName;

    passDepth_.emplace(passName.data(), passDesc);

    return *this;
}

auto Compositor::setPassColorOutput(std::string_view passName,
                                    std::string_view outputName,
                                    uint8_t outputIndex,
                                    gfx::Format format,
                                    uint16_t layer,
                                    uint16_t mip) -> Compositor&
{
    auto& pass = getPass(passName);

    auto rtvIt = passColorOutputs_.find(passName.data());
    if (rtvIt == passColorOutputs_.end()) {
        auto [newIt, success] =
          passColorOutputs_.emplace(passName.data(), std::array<rtv_t, gfx::config_t::max_color_attachment_count_v>{});
        assert(success);

        rtvIt = newIt;
    }

    auto& [_, rtvs] = *rtvIt;
    auto& rtv = rtvs[outputIndex];

    pass.outputMask.set(outputIndex, true);

    rtv.textureName = outputName;
    rtv.format = format;
    rtv.layer = layer;
    rtv.mip = mip;

    return *this;
}

auto Compositor::addPassInputTexture(std::string_view passName,
                                     std::string_view textureName,
                                     gfx::Format format) -> Compositor&
{
    auto [first, last] = passInputs_.equal_range(passName.data());
    for (auto it = first; it != last; it++) {
        auto& [_1, v] = *it;
        auto& [name, _2] = v;

        if (name == textureName) {
            throw std::invalid_argument(std::format("pass {} already has input name {}", passName, textureName));
        }
    }

    auto passInput = pass_input_texture_t{};
    passInput.textureName = textureName;
    passInput.format = format;

    passInputs_.emplace(passName, passInput);

    return *this;
}

auto Compositor::addPassConstant(std::string_view passName, std::string_view constantBufferName) -> Compositor&
{
    if (passConstantBuffers_.contains(passName.data())) {
        throw std::runtime_error(std::format("pass {} already has constants", passName));
    }
    passConstantBuffers_.emplace(passName, constantBufferName);
    return *this;
}

auto Compositor::makeComposition() -> RenderComposition
{
    auto& device = device_.as<gfx::Device>();

    auto composition = RenderComposition{};

    composition.externalTextures_ = std::move(externalTextures_);

    for (auto const& [name, desc] : textureDescs_) {
        auto textureDesc = RenderComposition::texture_t{};
        auto const& [name, width, height, type, textureIndex, format, external] = desc;

        auto textureRef = core::ResourceSharedRef{};

        auto index = textureIndex;

        if (!external) {
            index = composition.textures_.size();

            auto samplerRef = core::ResourceSharedRef{};

            auto allocationFlags = gfx::GpuMemoryAllocationFlagBits{};
            allocationFlags.set(gfx::GpuMemoryAllocationFlags::DEDICATED_MEMORY);

            auto textureAllocationFlags = gfx::TextureCreationFlagBits{};

            auto textureUsageFlags = gfx::TextureUsageFlagBits{};
            textureUsageFlags.set(gfx::TextureUsageFlags::COLOR_ATTACHMENT);

            textureRef = device.createTexture(allocationFlags,
                                              textureAllocationFlags,
                                              samplerRef,
                                              type,
                                              format,
                                              width,
                                              height,
                                              1,
                                              1,
                                              1,
                                              gfx::TextureTiling::OPTIMAL,
                                              textureUsageFlags);

            composition.textures_.emplace_back(textureRef);
        } else {
            assert(index < composition.externalTextures_.size());
            textureRef = composition.externalTextures_[index];
        }

        textureDesc.external = external;
        textureDesc.textureIndex = index;

        composition.textureDescs_.emplace(static_cast<uint64_t>(textureRef.id()), textureDesc);
        composition.nameToTextureId_.emplace(name, static_cast<uint64_t>(textureRef.id()));
    }

    for (auto& [name, desc] : passes_) {
        auto pass = RenderComposition::pass_t{};

        pass.cameraEntity = desc.cameraEntity;
        pass.width = desc.width;
        pass.height = desc.height;
        pass.type = desc.type;

        auto renderPassBuilder = cyclonite::gfx::RenderPassBuilder{};
        renderPassBuilder.setDevice(device_).setResolution(desc.width, desc.height);

        auto depthIt = passDepth_.find(name);
        if (depthIt != passDepth_.end()) {
            auto const& [_, depthDesc] = *depthIt;
            auto const& [depthName, format] = depthDesc;

            if (!composition.nameToTextureId_.contains(depthName)) {
                throw std::runtime_error(
                  std::format("depth texture {} does not exist, but it is expected in pass {}", depthName, name));
            }

            auto depthId = composition.nameToTextureId_.at(depthName);
            assert(composition.textureDescs_.contains(depthId));

            auto const& texDepthDesc = composition.textureDescs_.at(depthId);
            auto [depthTextureIndex, external] = texDepthDesc;

            assert((external && depthTextureIndex < composition.externalTextures_.size()) ||
                   (!external && depthTextureIndex < composition.textures_.size()));

            auto const& depthTexRef =
              external ? composition.externalTextures_[depthTextureIndex] : composition.textures_[depthTextureIndex];

            renderPassBuilder.setDepthStencilAttachment(depthTexRef);

            pass.depth.format = format;
            pass.depth.textureId = depthId;
        }

        auto [first, last] = passInputs_.equal_range(name);
        for (auto inputIt = first; inputIt != last; inputIt++) {
            auto const& [_, passInput] = *inputIt;
            auto const& [inputName, format] = passInput;

            if (!composition.nameToTextureId_.contains(inputName)) {
                throw std::runtime_error(
                  std::format("texture {} does not exist, but it is expected as SRV in pass {}", inputName, name));
            }

            auto inputId = composition.nameToTextureId_.at(inputName);
            assert(composition.textureDescs_.contains(inputId));

            pass.inputs[pass.textureInputCount++] = inputId;
        }

        if (passColorOutputs_.contains(name)) {
            auto const& outputs = passColorOutputs_.at(name);
            auto const mask = desc.outputMask;
            for (auto i = size_t{ 0 }; i < gfx::config_t::max_color_attachment_count_v; i++) {
                if (!mask.test(i))
                    continue;

                pass.targets[i] = std::numeric_limits<uint64_t>::max();

                auto const& rtvDesc = outputs[i];

                auto const& [rtvName, layer, mip, type, format] = rtvDesc;

                if (!composition.nameToTextureId_.contains(rtvName)) {
                    throw std::runtime_error(
                      std::format("texture {} does not exist, but it is expected as RTV in pass {}", rtvName, name));
                }

                auto rtvTextureId = composition.nameToTextureId_.at(rtvName);
                assert(composition.textureDescs_.contains(rtvTextureId));

                auto const& rtvTexDesc = composition.textureDescs_.at(rtvTextureId);
                auto [rtvTextureIndex, external] = rtvTexDesc;

                assert((external && rtvTextureIndex < composition.externalTextures_.size()) ||
                       (!external && rtvTextureIndex < composition.textures_.size()));

                auto const& rtvTexRef =
                  external ? composition.externalTextures_[rtvTextureIndex] : composition.textures_[rtvTextureIndex];

                renderPassBuilder.addColorAttachment(rtvTexRef, mip);

                auto dstRtvDesc = RenderComposition::rtv_t{};
                dstRtvDesc.format = format;
                dstRtvDesc.layer = layer;
                dstRtvDesc.mip = mip;
                dstRtvDesc.type = type;

                composition.renderTargets_.emplace(rtvTextureId, dstRtvDesc);
                composition.nameToRenderTarget_.emplace(rtvName, rtvTextureId);

                pass.targets[i] = rtvTextureId;
            }
        }

        pass.passRef = renderPassBuilder.build();

        if (passConstantBuffers_.contains(name)) {
            auto constantId = static_cast<uint64_t>(pass.passRef.id());
            auto& constantsName = passConstantBuffers_.at(name);

            pass.constantId = constantId;

            composition.constants_.emplace(constantId, RenderComposition::pass_constants_t{});
            composition.nameToConstant_.emplace(constantsName, constantId);
        }
    }

    return composition;
}
}
