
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
    
    uint64_t batchAddress = commonGBufferDrawData.instancedBatchData + uint64_t(drawId) * sizeof(cyclonite::shaders::InstancedBatchData);

    cyclonite::shaders::InstancedBatchData batchData = vk::RawBufferLoad<cyclonite::shaders::InstancedBatchData>(batchAddress);
    
    uint64_t transformAddress = batchData.transforms + uint64_t(instanceId) * sizeof(cyclonite::shaders::Transform);
    
    cyclonite::shaders::Transform transform = vk::RawBufferLoad<cyclonite::shaders::Transform>(transformAddress);
    
    float4x4 matrixWorld = float4x4(
        transform.xAxisTranslationX,
        transform.yAxisTranslationY,
        transform.zAxisTranslationZ,
        float4(0.0f, 0.0f, 0.0f, 1.0f)
    );

    matrixWorld = transpose(matrixWorld);
    
    float4x4 matrixWorldView = mul(commonGBufferPassData.viewMatrix, matrixWorld);
    
    float3x3 matrixNormal = transpose(inverse3x3((float3x3) matrixWorldView));
    
    uint64_t vertexAddress = batchData.vertices + uint64_t(vertexId) * sizeof(cyclonite::shaders::Vertex);
    
    cyclonite::shaders::Vertex vertex = vk::RawBufferLoad<cyclonite::shaders::Vertex>(vertexAddress);

    float3 position = vertex.position;
    float3 normal = vertex.normal;

    float4 worldPosition = mul(float4(position, 1.0f), matrixWorld);

    output.position = mul(worldPosition, commonGBufferPassData.viewProjMatrix);
    output.normal = normalize(mul(normal, matrixNormal));

    return output;
}

