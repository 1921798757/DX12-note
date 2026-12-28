// ============================================================================
// Shaders/07_Compute/DisplayTexture.hlsl —— 将 Compute 生成的 512x512 纹理显示到屏幕
// ============================================================================

cbuffer DisplayConstants : register(b0)
{
    float g_aspectRatio;
};

Texture2D<float4> g_computeTex : register(t0);
SamplerState g_sampler : register(s0);

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD;
};

PSInput VSMain(uint vertexID : SV_VertexID)
{
    PSInput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    // 保持 1:1 正方形比例铺在屏幕中心（拉伸窗口也不变形）
    float2 centered = input.uv - 0.5f;
    if (g_aspectRatio >= 1.0f)
    {
        centered.x *= g_aspectRatio;
    }
    else
    {
        centered.y /= g_aspectRatio;
    }

    float2 texUV = centered / 0.90f + 0.5f;
    if (texUV.x < 0.0f || texUV.x > 1.0f || texUV.y < 0.0f || texUV.y > 1.0f)
    {
        return float4(0.05f, 0.06f, 0.09f, 1.0f);
    }
    return g_computeTex.Sample(g_sampler, texUV);
}
