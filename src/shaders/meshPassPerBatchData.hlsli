
#ifndef CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA
#define CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA

#if !defined(SHADER_CODE_ONLY)
#include "typedefs.h"
#endif

namespace cyclonite::shaders
{
struct Vertex
{
    float3 position;
    float3 normal;
};
    
struct Transform
{
    float4 xAxisTranslationX;
    float4 yAxisTranslationY;
    float4 zAxisTranslationZ;
};

struct InstancedBatchData
{
    uint64_t transforms;
    uint64_t vertices;
};

struct MeshPassPerBatchData
{
    uint64_t instancedBatchData;
};
}

#define // CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA
