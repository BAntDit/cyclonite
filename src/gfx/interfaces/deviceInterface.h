//
// Created by anton on 6/16/25.
//

#ifndef GFX_INTERFACES_DEVICE_H
#define GFX_INTERFACES_DEVICE_H

#include "core/resourceSharedRef.h"
#include "gfx/common.h"
#include "gfx/drawIndexedIndirectCommands.h"
#include "gfx/drawIndirectCommands.h"
#include "multithreading/common.h"
#include <concepts>
#include <metrix/type_list.h>

#if defined(PLATFORM_LINUX_X11)
#ifdef None
#undef None
#endif
#endif

#include <metrix/type_traits.h>
#include <string_view>

namespace cyclonite::gfx::interfaces {
template<typename T>
concept DeviceConcept = requires(T t,
                                 uint32_t a,
                                 uint32_t b,
                                 uint64_t c,
                                 std::string_view s,
                                 SurfaceFlagBits f,
                                 SignalType st,
                                 CommandPoolFlagBits cp,
                                 multithreading::Purpose p) {
    { t.resourceBase() } -> std::same_as<core::ResourceBase*>;
    { t.name() } -> std::same_as<std::string_view>;
    { t.vendor() } -> std::same_as<DeviceVendor>;
    { t.limits() } -> std::same_as<DeviceLimits const&>;
    { t.createRenderWindow(a, b, s, f) } -> std::same_as<core::ResourceUniqueRef>;

    { t.createSignal(st, c) } -> std::same_as<core::ResourceUniqueRef>;

    { t.createCommandPool(a, cp) } -> std::same_as<core::ResourceUniqueRef>;

    { t.createDrawIndirectCommands(a) } -> std::same_as<gfx::DrawIndirectCommands>;

    { t.createIndexedDrawIndirectCommands(a) } -> std::same_as<gfx::DrawIndexedIndirectCommands>;

    requires std::is_member_function_pointer_v<decltype(&T::createRenderPassWithRenderWindow)>;

    requires std::is_same_v<core::ResourceUniqueRef,
                            metrix::member_function_return_type_t<decltype(&T::createRenderPassWithRenderWindow)>>;

    requires std::is_member_function_pointer_v<decltype(&T::createRenderPassWithRTVs)>;

    requires std::is_same_v<core::ResourceUniqueRef,
                            metrix::member_function_return_type_t<decltype(&T::createRenderPassWithRTVs)>>;

    requires std::is_member_function_pointer_v<decltype(&T::createTexture)> &&
               std::is_same_v<core::ResourceUniqueRef,
                              metrix::member_function_return_type_t<decltype(&T::createTexture)>> &&
               std::is_same_v<metrix::type_list<GpuMemoryAllocationFlagBits,
                                                TextureCreationFlagBits,
                                                core::ResourceSharedRef,
                                                TextureType,
                                                Format,
                                                uint32_t,
                                                uint32_t,
                                                uint32_t,
                                                uint32_t,
                                                uint32_t,
                                                TextureTiling,
                                                TextureUsageFlagBits>,
                              metrix::member_function_argument_type_list_t<decltype(&T::createTexture)>>;

    requires std::is_member_function_pointer_v<decltype(&T::createSampler)> &&
               std::is_same_v<core::ResourceUniqueRef,
                              metrix::member_function_return_type_t<decltype(&T::createSampler)>> &&
               std::is_same_v<metrix::type_list<TextureFilter,
                                                TextureFilter,
                                                TextureFilter,
                                                TextureAddressMode,
                                                TextureAddressMode,
                                                TextureAddressMode,
                                                real,
                                                real,
                                                CompareOp,
                                                real,
                                                real,
                                                BorderColor,
                                                bool>,
                              metrix::member_function_argument_type_list_t<decltype(&T::createSampler)>>;

    requires std::is_member_function_pointer_v<decltype(&T::createBuffer)> &&
               std::is_same_v<core::ResourceUniqueRef,
                              metrix::member_function_return_type_t<decltype(&T::createBuffer)>> &&
               std::is_same_v<metrix::type_list<GpuMemoryAllocationFlagBits, BufferUsageFlagBits, size_t>,
                              metrix::member_function_argument_type_list_t<decltype(&T::createBuffer)>>;

    requires std::is_member_function_pointer_v<decltype(&T::createShader)> &&
               std::is_same_v<core::ResourceUniqueRef,
                              metrix::member_function_return_type_t<decltype(&T::createShader)>>;

    requires std::is_member_function_pointer_v<decltype(&T::getOrCreatePrimitiveRasterizationPipeline)> &&
               std::is_same_v<
                 core::ResourceSharedRef,
                 metrix::member_function_return_type_t<decltype(&T::getOrCreatePrimitiveRasterizationPipeline)>>;

    requires std::is_member_function_pointer_v<decltype(&T::getOrCreateComputePipeline)> &&
               std::is_same_v<core::ResourceSharedRef,
                              metrix::member_function_return_type_t<decltype(&T::getOrCreateComputePipeline)>>;

    requires std::is_member_function_pointer_v<decltype(&T::allocateDescriptorSetBySchema)> &&
               std::is_same_v<core::ResourceUniqueRef,
                              metrix::member_function_return_type_t<decltype(&T::allocateDescriptorSetBySchema)>>;

    requires std::is_member_function_pointer_v<decltype(&T::getOrCreatePipelineBindingSchema)> &&
               std::is_same_v<core::ResourceSharedRef,
                              metrix::member_function_return_type_t<decltype(&T::getOrCreatePipelineBindingSchema)>>;

    { t.queueSubmissionManager() };

    { t.createOneTimeQueueSubmission(p) } -> std::same_as<core::ResourceUniqueRef>;
};

template<DeviceConcept PlatformImplementation>
class DeviceInterface : private PlatformImplementation
{
public:
    friend class core::ResourceBase;

    using PlatformImplementation::allocateDescriptorSetBySchema;
    using PlatformImplementation::createBuffer;
    using PlatformImplementation::createCommandPool;
    using PlatformImplementation::createDrawIndirectCommands;
    using PlatformImplementation::createIndexedDrawIndirectCommands;
    using PlatformImplementation::createOneTimeQueueSubmission;
    using PlatformImplementation::createRenderWindow;
    using PlatformImplementation::createSampler;
    using PlatformImplementation::createShader;
    using PlatformImplementation::createSignal;
    using PlatformImplementation::createTexture;
    using PlatformImplementation::getOrCreateComputePipeline;
    using PlatformImplementation::getOrCreatePipelineBindingSchema;
    using PlatformImplementation::getOrCreatePrimitiveRasterizationPipeline;
    using PlatformImplementation::limits;
    using PlatformImplementation::name;
    using PlatformImplementation::PlatformImplementation;
    using PlatformImplementation::queueSubmissionManager;
    using PlatformImplementation::resourceBase;
    using PlatformImplementation::vendor;
};
}

#endif // GFX_INTERFACES_DEVICE_H
