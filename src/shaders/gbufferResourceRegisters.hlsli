
#ifndef GBUFFER_RESOURCE_REGISTERS_HLSLI
#define GBUFFER_RESOURCE_REGISTERS_HLSLI

#include "meshPassConstants.hlsli"
#include "meshPassPerBatchData.hlsli"

#define CONCAT_REGISTER_PARTS(a, b) a##b
#define MESH_PASS_PER_DRAW_DATA_REGISTER(regType, regNumber) CONCAT_REGISTER_PARTS(regType, regNumber)

[[vk::binding(0, 2)]] ConstantBuffer<cyclonite::shaders::MeshPassConstants> commonGBufferPassData: register(b0, space2);

[[vk::binding(MESH_PASS_PER_DRAW_BIND_POINT, 3)]] StructuredBuffer<cyclonite::shaders::MeshPassPerBatchData>
    commonGBufferDrawData: register(MESH_PASS_PER_DRAW_DATA_REGISTER(t, MESH_PASS_PER_DRAW_BIND_POINT), space3);

#endif // GBUFFER_RESOURCE_REGISTERS_HLSLI

