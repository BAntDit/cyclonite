
#ifndef CYCLONITE_SHADERS_MESH_PASS_CONSTANTS
#define CYCLONITE_SHADERS_MESH_PASS_CONSTANTS

#if !defined(SHADER_CODE_ONLY)
#include "typedefs.h"
#endif

namespace cyclonite
{
namespace shaders {
struct MeshPassConstants
{
    float4x4 cameraWorldMatrix;
    float4x4 viewMatrix;
    float4x4 projectionMatrix;
    float4x4 viewProjMatrix;
};
}
}

#endif // CYCLONITE_SHADERS_MESH_PASS_CONSTANTS
