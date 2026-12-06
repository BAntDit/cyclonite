
#ifndef CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA
#define CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA

#if !defined(SHADER_CODE_ONLY)
#include "typedefs.h"
#define BINDLESS_BUFFER_HANDLER(type) uint64_t
#else
#define BINDLESS_BUFFER_HANDLER(type) vk::BufferPointer<type>
#endif

namespace cyclonite::shaders
{
struct Transform
{
    float4 xAxisTranslationX;
    float4 yAxisTranslationY;
    float4 zAxisTranslationZ;
};

struct InstancedBatchData
{
    BINDLESS_BUFFER_HANDLER(Transform) transforms
};

struct MeshPassPerDrawData
{
    BINDLESS_BUFFER_HANDLER(InstancedBatchData) instancedBatchData;
};
}

#define // CYCLONITE_SHADERS_MESH_PASS_PER_DRAW_DATA
