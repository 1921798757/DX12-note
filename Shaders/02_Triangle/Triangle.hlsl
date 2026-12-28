// ============================================================================
// Shaders/02_Triangle/Triangle.hlsl —— 最小顶点/像素着色器
// 修改后无需重新编译 C++，直接在运行窗口按 R 键即可热重载！
// ============================================================================

struct VSInput
{
    float3 position : POSITION;
    float4 color    : COLOR;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float4 color    : COLOR;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.position = float4(input.position, 1.0f);
    output.color = input.color;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    return input.color;
}
