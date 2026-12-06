//
// Created by anton on 11/8/26.
//

#ifndef CYCLONITE_COMPOSITION_RENDER_COMPOSITION_H
#define CYCLONITE_COMPOSITION_RENDER_COMPOSITION_H

#include "composition/common.h"
#include "core/resourceSharedRef.h"
#include "core/ringBuffer.h"
#include "enttx/entity.h"
#include "gfx/common.h"
#include "gfx/config.h"
#include <boost/unordered/unordered_flat_map.hpp>
#include <vector>

namespace cyclonite::composition {
class Compositor;

class RenderComposition
{
    friend class Compositor;

public:
    struct pass_constants_t
    {
        void* data;
        size_t size;
        uint64_t frameIndex;
    };

    RenderComposition();

    [[nodiscard]] auto getPassId(std::string_view name) const -> uint64_t;
    [[nodiscard]] auto getPass(uint64_t passId) const -> core::ResourceSharedRef const&;
    [[nodiscard]] auto getPass(std::string_view name) const -> core::ResourceSharedRef const&
    {
        return getPass(getPassId(name));
    }

    [[nodiscard]] auto getPassCamera(uint64_t passId) const -> enttx::Entity;
    [[nodiscard]] auto getPassCamera(std::string_view passName) const -> enttx::Entity
    {
        return getPassCamera(getPassId(passName));
    }

    [[nodiscard]] auto getTextureId(std::string_view name) const -> uint64_t;
    [[nodiscard]] auto getTexture(uint64_t textureId) const -> core::ResourceSharedRef;
    [[nodiscard]] auto getTexture(std::string_view name) const -> core::ResourceSharedRef
    {
        return getTexture(getTextureId(name));
    }

    [[nodiscard]] auto getPassConstantsId(std::string_view name) const -> uint32_t;

    template<typename ConstantsData>
    auto getPassConstants(uint32_t constantsId, uint64_t frameIndex) -> core::BufferView<ConstantsData>;

    template<typename ConstantsData>
    [[nodiscard]] auto getPassConstants(std::string_view name,
                                        uint64_t frameIndex) const -> core::BufferView<ConstantsData>&
    {
        return getPassConstants<ConstantsData>(getPassConstantsId(name), frameIndex);
    }

    template<typename ConstantsData>
    auto getPassConstants(uint32_t constantsId) const -> core::BufferView<ConstantsData>;

    template<typename ConstantsData>
    auto getPassConstants(std::string_view name) const -> core::BufferView<ConstantsData>
    {
        return getPassConstants<ConstantsData>(getPassConstantsId(name));
    }

    void releaseConstantsMemory(uint64_t lastCompletedFrameIndex);

private:
    static constexpr size_t max_srv_per_pass_count_v = 32;
    static constexpr size_t constants_ring_buffer_size_v = 64 * 1024 * 256;

    struct texture_t
    {
        size_t textureIndex;
        bool external;
    };

    struct rtv_t
    {
        uint16_t layer;
        uint16_t mip;
        gfx::TextureType type;
        gfx::Format format;
    };

    struct depth_t
    {
        uint64_t textureId;
        gfx::Format format;
    };

    struct pass_t
    {
        core::ResourceSharedRef passRef;
        enttx::Entity cameraEntity;
        depth_t depth;
        std::array<uint64_t, max_srv_per_pass_count_v> inputs;
        uint32_t textureInputCount;
        std::array<uint64_t, gfx::config_t::max_color_attachment_count_v> targets;
        uint64_t constantId;
        uint16_t width;
        uint16_t height;
        RenderPassType type;
    };

    boost::unordered_flat_map<std::string, uint64_t> nameToTextureId_;
    boost::unordered_flat_map<uint64_t, texture_t> textureDescs_;

    boost::unordered_flat_map<std::string, uint64_t> nameToPass_;
    boost::unordered_flat_map<uint64_t, pass_t> passes_;

    std::vector<core::ResourceSharedRef> externalTextures_;
    std::vector<core::ResourceSharedRef> textures_;

    boost::unordered_flat_map<std::string, uint64_t> nameToRenderTarget_;
    boost::unordered_flat_map<uint64_t, rtv_t> renderTargets_;

    boost::unordered_flat_map<std::string, uint64_t> nameToConstant_;
    boost::unordered_flat_map<uint64_t, pass_constants_t> constants_;

    // TODO:: replace with arena
    std::vector<std::byte> constantsBuffer_;
    core::ConditionalRingBuffer<std::byte, uint64_t, constants_ring_buffer_size_v, true> constantsRing_;
};

template<typename ConstantsData>
auto RenderComposition::getPassConstants(uint32_t constantsId, uint64_t frameIndex) -> core::BufferView<ConstantsData>
{
    auto it = constants_.find(constantsId);
    if (it == constants_.end()) {
        auto [itNew, success] = constants_.emplace(constantsId, pass_constants_t{});
        assert(success);
        it = itNew;
    }
    auto& [_, passConstants] = *it;
    auto constantBufferView = core::BufferView<ConstantsData>{};

    if (passConstants.data == nullptr) {
        constantBufferView = constantsRing_.reserveToWrite<ConstantsData>(frameIndex, 1);

        passConstants.data = constantBufferView.data();
        passConstants.size = sizeof(ConstantsData);
        passConstants.frameIndex = frameIndex;
    } else if (passConstants.frameIndex != frameIndex) {
        constantBufferView = constantsRing_.reserveToWrite<ConstantsData>(frameIndex, 1);

        memcpy(constantBufferView.data(), passConstants.data, sizeof(ConstantsData));

        passConstants.data = constantBufferView.data();
        passConstants.size = sizeof(ConstantsData);
        passConstants.frameIndex = frameIndex;
    } else {
        constantBufferView = core::BufferView<ConstantsData>{ reinterpret_cast<ConstantsData*>(passConstants.data),
                                                              0,
                                                              passConstants.size };
    }

    return constantBufferView;
}

template<typename ConstantsData>
auto RenderComposition::getPassConstants(uint32_t constantsId) const -> core::BufferView<ConstantsData>
{
    assert(constants_.contains(constantsId));
    auto const& passCont = constants_.at(constantsId);
    return core::BufferView<ConstantsData>{ passCont.data, 0, passCont.size };
}
}

#endif // CYCLONITE_COMPOSITION_RENDER_COMPOSITION_H
