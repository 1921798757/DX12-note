// ============================================================================
// Shaders/06_PostProcess/PostProcess.hlsl —— Pass 2 全屏三角形后处理滤镜
// 技巧：只用 SV_VertexID 生成 3 个大三角形顶点，无需 VertexBuffer！
// 按 [F] 键切换 5 种滤镜，按 [R] 键可随时改公式热重载！
// ============================================================================

cbuffer PostConstants : register(b0)
{
    float g_filterMode; // 0=原画, 1=暗角, 2=灰度, 3=反相, 4=Sobel边缘检测
    float g_invWidth;
    float g_invHeight;
    float g_time;
};

Texture2D<float4> g_sceneTex : register(t0);
SamplerState g_sampler : register(s0);

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD;
};

PSInput VSMain(uint vertexID : SV_VertexID)
{
    PSInput output;
    // vertexID = 0 -> UV(0,0), NDC(-1, 1)
    // vertexID = 1 -> UV(2,0), NDC( 3, 1)
    // vertexID = 2 -> UV(0,2), NDC(-1,-3)
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float Luminance(float3 c)
{
    return dot(c, float3(0.299f, 0.587f, 0.114f));
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 src = g_sceneTex.Sample(g_sampler, input.uv).rgb;
    int mode = (int)(g_filterMode + 0.5f);

    if (mode == 0)
    {
        return float4(src, 1.0f);
    }
    else if (mode == 1)
    {
        // 暖色调 + 电影感暗角（Vignette）
        float2 centered = input.uv - 0.5f;
        float vignette = smoothstep(0.85f, 0.25f, length(centered));
        float3 warm = src * float3(1.12f, 1.00f, 0.86f) * vignette;
        return float4(saturate(warm), 1.0f);
    }
    else if (mode == 2)
    {
        // 灰度（Grayscale）
        float l = Luminance(src);
        return float4(l, l, l, 1.0f);
    }
    else if (mode == 3)
    {
        // 反相（Invert）
        return float4(1.0f - src, 1.0f);
    }
    else
    {
        // Sobel 3x3 边缘检测
        float2 dx = float2(g_invWidth, 0.0f);
        float2 dy = float2(0.0f, g_invHeight);

        float tl = Luminance(g_sceneTex.Sample(g_sampler, input.uv - dx - dy).rgb);
        float tc = Luminance(g_sceneTex.Sample(g_sampler, input.uv - dy).rgb);
        float tr = Luminance(g_sceneTex.Sample(g_sampler, input.uv + dx - dy).rgb);
        float ml = Luminance(g_sceneTex.Sample(g_sampler, input.uv - dx).rgb);
        float mr = Luminance(g_sceneTex.Sample(g_sampler, input.uv + dx).rgb);
        float bl = Luminance(g_sceneTex.Sample(g_sampler, input.uv - dx + dy).rgb);
        float bc = Luminance(g_sceneTex.Sample(g_sampler, input.uv + dy).rgb);
        float br = Luminance(g_sceneTex.Sample(g_sampler, input.uv + dx + dy).rgb);

        float gx = -tl - 2.0f * ml - bl + tr + 2.0f * mr + br;
        float gy = -tl - 2.0f * tc - tr + bl + 2.0f * bc + br;
        float edge = saturate(sqrt(gx * gx + gy * gy) * 2.2f);
        // 用柔和青色高光勾边，叠加一点原画面暗底
        float3 outColor = src * 0.18f + float3(0.20f, 0.95f, 1.0f) * edge;
        return float4(saturate(outColor), 1.0f);
    }
}
