// ============================================================================
// Shaders/03_Texture/Texture.hlsl —— 纹理采样 + 根常量变换
// 对应 C++ Lesson03_Texture.cpp 中定义的 RootSignature 布局：
//   - b0 : RootConstants (4 floats) 色调乘数
//   - b1 : RootConstants (4 floats) aspectRatio, zoom, sinAngle, cosAngle
//   - t0 : DescriptorTable (Texture2D<float4>)
//   - s0 : StaticSampler
// ============================================================================

cbuffer TintConstants : register(b0)
{
    float4 g_tintColor;
};

cbuffer TransformConstants : register(b1)
{
    float g_aspectRatio;
    float g_zoom;
    float g_sinAngle;
    float g_cosAngle;
};

Texture2D<float4> g_texture : register(t0);
SamplerState g_sampler : register(s0);

struct VSInput
{
    float2 position : POSITION;
    float2 uv       : TEXCOORD;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD;
};

PSInput VSMain(VSInput input)
{
    PSInput output;

    // 2D 旋转 -> 缩放 -> 宽高比校正（确保窗口拉扁时正方形不会变成椭圆/长方形）
    float2 p;
    p.x = input.position.x * g_cosAngle - input.position.y * g_sinAngle;
    p.y = input.position.x * g_sinAngle + input.position.y * g_cosAngle;
    p *= g_zoom;
    p.x *= g_aspectRatio;

    output.position = float4(p, 0.0f, 1.0f);
    output.uv = input.uv;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    // g_tintColor.w 存放 UV 平铺倍数（按 T 键在 1x / 3x 之间切换）
    float4 texel = g_texture.Sample(g_sampler, input.uv * g_tintColor.w);
    return float4(texel.rgb * g_tintColor.rgb, texel.a);
}
