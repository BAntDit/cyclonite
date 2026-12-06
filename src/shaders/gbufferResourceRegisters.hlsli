
#ifndef GBUFFER_RESOURCE_REGISTERS_HLSLI
#define GBUFFER_RESOURCE_REGISTERS_HLSLI

#include "meshPassConstants.hlsli"
#include "meshPassPerDrawData.hlsli"

[[vk::binding(0, 2)]] ConstantBuffer<cyclonite::shaders::MeshPassConstants> commonGBufferPassData: register(b0, space2);

[[vk::binding(0, 3)]] ConstantBuffer<cyclonite::shaders::MeshPassPerDrawData> commonGBufferPassData: register(b0, space3);

#endif // GBUFFER_RESOURCE_REGISTERS_HLSLI

