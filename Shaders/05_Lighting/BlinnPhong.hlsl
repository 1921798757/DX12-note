// ============================================================================
// Shaders/05_Lighting/BlinnPhong.hlsl —— 多物体 Blinn-Phong 方向光照
// ============================================================================

cbuffer PassConstants : register(b0)
{
    float4x4 g_viewProj;
    float3   g_eyePosW;
    float    g_enableSpecular;
    float3   g_lightDirW;    // 指向光源的单位方向向量
    float    g_pad0;
    float4   g_lightColor;
    float4   g_ambientColor;
};

cbuffer ObjectConstants : register(b1)
{
    float4x4 g_world;
    float4x4 g_worldInvTranspose;
    float4   g_albedo;
    float    g_shininess;
    float3   g_pad1;
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 posW     : POSITION;
    float3 normalW  : NORMAL;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    float4 posW = mul(float4(input.position, 1.0f), g_world);
    output.posW = posW.xyz;
    // 用世界矩阵逆转置变换法线，确保地板等非均匀缩放物体法线依然垂直表面
    output.normalW = normalize(mul(input.normal, (float3x3)g_worldInvTranspose));
    output.position = mul(posW, g_viewProj);
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 N = normalize(input.normalW);
    float3 L = normalize(g_lightDirW);
    float3 V = normalize(g_eyePosW - input.posW);

    // 1. 环境光（略微带一点上下半球亮度变化，暗面更有层次）
    float hemi = 0.5f + 0.5f * N.y;
    float3 ambient = g_ambientColor.rgb * g_albedo.rgb * lerp(0.75f, 1.25f, hemi);

    // 2. 漫反射（Lambert）
    float NdotL = max(dot(N, L), 0.0f);
    float3 diffuse = g_albedo.rgb * g_lightColor.rgb * NdotL;

    // 3. 镜面高光（Blinn-Phong 半程向量 H = normalize(L + V)）
    float3 specular = float3(0.0f, 0.0f, 0.0f);
    if (g_enableSpecular > 0.5f && NdotL > 0.0f)
    {
        float3 H = normalize(L + V);
        float specFactor = pow(max(dot(N, H), 0.0f), max(g_shininess, 1.0f));
        specular = g_lightColor.rgb * specFactor * 0.65f;
    }

    float3 color = ambient + diffuse + specular;
    // 简易色调映射与轻微对比度提升，避免高光死白
    color = color / (color + 0.35f) * 1.35f;
    return float4(saturate(color), 1.0f);
}
