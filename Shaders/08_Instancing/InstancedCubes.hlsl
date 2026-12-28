// ============================================================================
// Shaders/08_Instancing/InstancedCubes.hlsl —— 硬件实例化 + 轻微大气雾
// 1 次 DrawIndexedInstanced(36, 400, 0, 0, 0) 绘制全部 400 个立方体！
// ============================================================================

cbuffer PassConstants : register(b0)
{
    float4x4 g_viewProj;
    float4   g_lightDirW;
    float4   g_fogColor;
};

struct InstanceData
{
    float4x4 world;
    float4   color;
};

// 直接通过 Root SRV 绑定的结构化缓冲区（无需描述符堆！）
StructuredBuffer<InstanceData> g_instances : register(t0);

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 normalW  : NORMAL;
    float4 color    : COLOR;
    float  viewDepth : TEXCOORD;
};

PSInput VSMain(VSInput input, uint instanceID : SV_InstanceID)
{
    InstanceData inst = g_instances[instanceID];

    PSInput output;
    float4 posW = mul(float4(input.position, 1.0f), inst.world);
    output.position = mul(posW, g_viewProj);
    output.viewDepth = output.position.w;
    output.normalW = normalize(mul(input.normal, (float3x3)inst.world));
    output.color = inst.color;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 N = normalize(input.normalW);
    float3 L = normalize(g_lightDirW.xyz);
    float diff = max(dot(N, L), 0.0f);
    float hemi = 0.5f + 0.5f * N.y;

    float3 lit = input.color.rgb * (0.20f + 0.18f * hemi + 0.85f * diff);
    // 远处淡入深蓝背景雾，增强空间纵深感
    float fogFactor = saturate((input.viewDepth - 28.0f) / 75.0f);
    float3 finalColor = lerp(lit, g_fogColor.rgb, fogFactor);
    return float4(finalColor, 1.0f);
}
