// ============================================================================
// Shaders/07_Compute/ComputePattern.hlsl —— GPU 并行计算动态纹理
// 每个线程组 16x16 个线程，对 512x512 纹理 Dispatch(32, 32, 1)
// 按 [F] 切换 3 种算法，按 [R] 热重载！
// ============================================================================

cbuffer ComputeConstants : register(b0)
{
    float g_time;
    float g_mode; // 0=Plasma, 1=Julia, 2=Radar
    float g_texSize;
    float g_pad;
};

RWTexture2D<float4> g_output : register(u0);

[numthreads(16, 16, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
    if (dtid.x >= (uint)g_texSize || dtid.y >= (uint)g_texSize)
    {
        return;
    }

    float2 uv = (float2(dtid.xy) + 0.5f) / g_texSize;
    float2 p = uv * 2.0f - 1.0f;
    int mode = (int)(g_mode + 0.5f);
    float3 color = float3(0.0f, 0.0f, 0.0f);

    if (mode == 0)
    {
        // 动态等离子干涉波 (Plasma)
        float t = g_time * 1.4f;
        float v = sin(p.x * 5.0f + t)
                + sin(p.y * 5.0f - t * 0.8f)
                + sin((p.x + p.y) * 4.0f + t * 1.2f)
                + sin(length(p) * 9.0f - t * 2.0f);
        v *= 0.25f;
        color = 0.5f + 0.5f * cos(6.28318f * (v + float3(0.0f, 0.33f, 0.67f) + t * 0.12f));
    }
    else if (mode == 1)
    {
        // 动态 Julia 分形集
        float2 z = p * 1.45f;
        float2 c = float2(0.355f * cos(g_time * 0.55f), 0.355f * sin(g_time * 0.72f)) + float2(-0.42f, 0.32f);
        const int maxIter = 48;
        int iter = 0;
        [loop]
        for (; iter < maxIter; ++iter)
        {
            float2 nz = float2(z.x * z.x - z.y * z.y, 2.0f * z.x * z.y) + c;
            z = nz;
            if (dot(z, z) > 4.0f)
            {
                break;
            }
        }
        float ratio = (iter == maxIter) ? 0.0f : ((float)iter / maxIter);
        color = 0.5f + 0.5f * cos(3.0f + ratio * 10.0f + float3(0.0f, 0.6f, 1.2f));
        color *= smoothstep(0.0f, 0.08f, ratio);
    }
    else
    {
        // 霓虹扫描雷达网格
        float r = length(p);
        float angle = atan2(p.y, p.x);
        float sweep = frac((angle + 3.14159f) / 6.28318f - g_time * 0.35f);
        float trail = pow(saturate(1.0f - sweep), 4.5f);

        float rings = smoothstep(0.035f, 0.0f, abs(frac(r * 4.5f) - 0.5f));
        float grid = smoothstep(0.03f, 0.0f, min(abs(frac(p.x * 6.0f) - 0.5f), abs(frac(p.y * 6.0f) - 0.5f)));
        float border = smoothstep(0.96f, 0.92f, r);

        float3 baseCol = float3(0.02f, 0.10f, 0.12f);
        float3 glow = float3(0.15f, 0.98f, 0.68f) * (trail * 0.85f + rings * 0.45f)
                    + float3(0.08f, 0.42f, 0.55f) * grid * 0.4f;
        color = (baseCol + glow) * border;
    }

    g_output[dtid.xy] = float4(saturate(color), 1.0f);
}
