
#ifndef GBUFFER_RESOURCE_REGISTERS_HLSLI
#define GBUFFER_RESOURCE_REGISTERS_HLSLI

#include "meshPassConstants.hlsli"
#include "meshPassPerBatchData.hlsli"

[[vk::binding(0, 2)]] ConstantBuffer<cyclonite::shaders::MeshPassConstants> commonGBufferPassData: register(b0, space2);

[[vk::binding(0, 3)]] StructuredBuffer<cyclonite::shaders::MeshPassPerBatchData> commonGBufferDrawData: register(t0, space3);

#endif // GBUFFER_RESOURCE_REGISTERS_HLSLI

