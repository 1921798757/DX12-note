// ============================================================================
// Shaders/06_PostProcess/Scene3D.hlsl —— Pass 1 离屏 3D 渲染着色器
// ============================================================================

cbuffer ObjectConstants : register(b0)
{
    float4x4 g_worldViewProj;
    float4x4 g_worldInvTranspose;
    float4   g_albedo;
    float4   g_lightDirW;
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 normalW  : NORMAL;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.position = mul(float4(input.position, 1.0f), g_worldViewProj);
    output.normalW = normalize(mul(input.normal, (float3x3)g_worldInvTranspose));
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 N = normalize(input.normalW);
    float3 L = normalize(g_lightDirW.xyz);
    float diff = max(dot(N, L), 0.0f);
    float3 color = g_albedo.rgb * (0.25f + 0.85f * diff);
    return float4(color, 1.0f);
}
