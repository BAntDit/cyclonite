
#ifndef HAS_INCLUDED_MATRIX_ROUTINES
#define HAS_INCLUDED_MATRIX_ROUTINES

float2x2 inverse2x2(float2x2 m)
{
    return float2x2(m[1].y, -m[0].y, -m[1].x, m[0].x) / (m[0].x * m[1].y - m[0].y * m[1].x);
}

float3x3 inverse3x3(float3x3 m)
{
    float3 c0 = cross(m[1], m[2]);
    float3 c1 = cross(m[2], m[0]);
    float3 c2 = cross(m[0], m[1]);
    float invDet = rcp(dot(m[0], c0));

    return transpose(float3x3(c0, c1, c2)) * invDet;
}

float4x4 inverse4x4(float4x4 m)
{
    float s0 = m._11 * m._22 - m._21 * m._12;
    float s1 = m._11 * m._23 - m._21 * m._13;
    float s2 = m._11 * m._24 - m._21 * m._14;
    float s3 = m._12 * m._23 - m._22 * m._13;
    float s4 = m._12 * m._24 - m._22 * m._14;
    float s5 = m._13 * m._24 - m._23 * m._14;

    float c5 = m._33 * m._44 - m._43 * m._34;
    float c4 = m._32 * m._44 - m._42 * m._34;
    float c3 = m._32 * m._43 - m._42 * m._33;
    float c2 = m._31 * m._44 - m._41 * m._34;
    float c1 = m._31 * m._43 - m._41 * m._33;
    float c0 = m._31 * m._42 - m._41 * m._32;

    float invDet = 1.0f / (s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0);

    float4x4 r;
    r._11 = (m._22 * c5 - m._23 * c4 + m._24 * c3) * invDet;
    r._12 = (-m._12 * c5 + m._13 * c4 - m._14 * c3) * invDet;
    r._13 = (m._42 * s5 - m._43 * s4 + m._44 * s3) * invDet;
    r._14 = (-m._32 * s5 + m._33 * s4 - m._34 * s3) * invDet;

    r._21 = (-m._21 * c5 + m._23 * c2 - m._24 * c1) * invDet;
    r._22 = (m._11 * c5 - m._13 * c2 + m._14 * c1) * invDet;
    r._23 = (-m._41 * s5 + m._43 * s2 - m._44 * s1) * invDet;
    r._24 = (m._31 * s5 - m._33 * s2 + m._34 * s1) * invDet;

    r._31 = (m._21 * c4 - m._22 * c2 + m._24 * c0) * invDet;
    r._32 = (-m._11 * c4 + m._12 * c2 - m._14 * c0) * invDet;
    r._33 = (m._41 * s4 - m._42 * s2 + m._44 * s0) * invDet;
    r._34 = (-m._31 * s4 + m._32 * s2 - m._34 * s0) * invDet;

    r._41 = (-m._21 * c3 + m._22 * c1 - m._23 * c0) * invDet;
    r._42 = (m._11 * c3 - m._12 * c1 + m._13 * c0) * invDet;
    r._43 = (-m._41 * s3 + m._42 * s1 - m._43 * s0) * invDet;
    r._44 = (m._31 * s3 - m._32 * s1 + m._33 * s0) * invDet;
    
    return r;
}

#endif // HAS_INCLUDED_MATRIX_ROUTINES
