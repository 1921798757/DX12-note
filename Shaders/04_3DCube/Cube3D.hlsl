// ============================================================================
// Shaders/04_3DCube/Cube3D.hlsl —— 3D 立方体 MVP 变换 + 程序化描边
// ============================================================================

cbuffer ObjectConstants : register(b0)
{
    float4x4 g_worldViewProj;
    float4 g_tintColor;
};

struct VSInput
{
    float3 position : POSITION;
    float4 color    : COLOR;
    float2 uv       : TEXCOORD;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float4 color    : COLOR;
    float2 uv       : TEXCOORD;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.position = mul(float4(input.position, 1.0f), g_worldViewProj);
    output.color = input.color;
    output.uv = input.uv;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    // 利用 UV 在每个面的边缘绘制深色细框，立体感更清晰
    float2 edgeDist = min(input.uv, 1.0f - input.uv);
    float edgeMask = smoothstep(0.03f, 0.055f, min(edgeDist.x, edgeDist.y));
    float3 baseColor = input.color.rgb * g_tintColor.rgb;
    float3 finalColor = lerp(baseColor * 0.22f, baseColor, edgeMask);
    return float4(finalColor, 1.0f);
}
