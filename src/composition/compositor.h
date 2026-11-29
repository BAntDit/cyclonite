//
// Created by anton on 11/8/26.
//

#ifndef CYCLONITE_COMPOSITION_COMPOSITOR_H
#define CYCLONITE_COMPOSITION_COMPOSITOR_H

#include "composition/common.h"
#include "gfx/config.h"
#include "renderComposition.h"
#include <bitset>
#include <unordered_map>

namespace cyclonite::composition {
class Compositor
{
public:
    Compositor(core::ResourceSharedRef const& device);

    auto addPass(std::string_view name, RenderPassType type) -> Compositor&;

    auto setPassResolution(std::string_view passName, uint16_t width, uint16_t height) -> Compositor&;

    auto setPassCamera(std::string_view passName, enttx::Entity cameraEntity) -> Compositor&;

    auto addExternalTexture(std::string_view textureName, core::ResourceSharedRef const& textureRef) -> Compositor&;

    auto addTexture(std::string_view textureName,
                    gfx::TextureType type,
                    gfx::Format format,
                    uint32_t width,
                    uint32_t height) -> Compositor&;

    auto setPassDepth(std::string_view passName, std::string_view textureName, gfx::Format format) -> Compositor&;

    auto setPassColorOutput(std::string_view passName,
                            std::string_view outputName,
                            uint8_t outputIndex,
                            gfx::Format format,
                            uint16_t layer,
                            uint16_t mip) -> Compositor&;

    auto addPassInputTexture(std::string_view passName,
                             std::string_view textureName,
                             gfx::Format format) -> Compositor&;

    auto addPassConstant(std::string_view passName, std::string_view constantBufferName) -> Compositor&;

    auto makeComposition() -> RenderComposition;

private:
    struct texture_t
    {
        std::string name;
        uint32_t width;
        uint32_t height;
        gfx::TextureType textureType;
        size_t textureIndex;
        gfx::Format format;
        bool external;
    };

    struct depth_t
    {
        std::string textureName;
        gfx::Format format;
    };

    struct rtv_t
    {
        std::string textureName;
        uint16_t layer;
        uint16_t mip;
        gfx::TextureType type;
        gfx::Format format;
    };

    struct pass_input_texture_t
    {
        std::string textureName;
        gfx::Format format;
    };

    struct pass_t
    {
        core::ResourceSharedRef passRef;
        enttx::Entity cameraEntity;
        uint16_t width;
        uint16_t height;
        std::bitset<gfx::config_t::max_color_attachment_count_v> outputMask;
        RenderPassType type;
    };

    [[nodiscard]] auto getPass(std::string_view passName) -> pass_t&;

    core::ResourceSharedRef device_;
    boost::unordered_flat_map<std::string, pass_t> passes_;
    boost::unordered_flat_map<std::string, texture_t> textureDescs_;
    boost::unordered_flat_map<std::string, depth_t> passDepth_;
    boost::unordered_flat_map<std::string, std::array<rtv_t, gfx::config_t::max_color_attachment_count_v>>
      passColorOutputs_;
    std::unordered_multimap<std::string, pass_input_texture_t> passInputs_;

    boost::unordered_flat_map<std::string, std::string> passConstantBuffers_;

    std::vector<core::ResourceSharedRef> externalTextures_;
};
}

#endif // CYCLONITE_COMPOSITION_COMPOSITOR_H
