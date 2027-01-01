
#include "gbufferResourceRegisters.hlsli"
#include "matrixRoutines.hlsli"

struct VSOutput
{
    float4 position : SV_Position;
    float3 normal : TEXCOORD0;
};

VSOutput main(
    uint vertexId : SV_VertexID,
    uint instanceId : SV_InstanceID,
    [[vk::builtin("DrawIndex")]] uint drawId : DRAWINDEX
)
{
    VSOutput output;

    uint64_t transformAddress =
        commonGBufferDrawData[drawId].transforms + uint64_t(instanceId) * sizeof(cyclonite::shaders::Transform);

#if defined(__spirv__)
    cyclonite::shaders::Transform transform = vk::RawBufferLoad<cyclonite::shaders::Transform>(transformAddress);
#else
    cyclonite::shaders::Transform transform = {
        0.f, 0.f, 0.f, 0.f,
        0.f, 0.f, 0.f, 0.f,
        0.f, 0.f, 0.f, 0.f
    };
#endif

    float4x4 matrixWorld = float4x4(
        transform.xAxisTranslationX,
        transform.yAxisTranslationY,
        transform.zAxisTranslationZ,
        float4(0.0f, 0.0f, 0.0f, 1.0f)
    );

    matrixWorld = transpose(matrixWorld);
    
    float4x4 matrixWorldView = mul(commonGBufferPassData.viewMatrix, matrixWorld);
    
    float3x3 matrixNormal = transpose(inverse3x3((float3x3) matrixWorldView));
    
    uint64_t vertexAddress =
        commonGBufferDrawData[drawId].vertices + uint64_t(vertexId) * sizeof(cyclonite::shaders::Vertex);

#if defined(__spirv__)
    cyclonite::shaders::Vertex vertex = vk::RawBufferLoad<cyclonite::shaders::Vertex>(vertexAddress);
#else
    cyclonite::shaders::Vertex vertex = {
        0.f, 0.f, 0.f, 0.f, 0.f, 0.f
    };
#endif

    float3 position = vertex.position;
    float3 normal = vertex.normal;

    float4 worldPosition = mul(float4(position, 1.0f), matrixWorld);

    output.position = mul(worldPosition, commonGBufferPassData.viewProjMatrix);
    output.normal = normalize(mul(normal, matrixNormal));

    return output;
}

