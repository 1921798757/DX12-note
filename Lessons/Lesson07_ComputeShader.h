#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 07：Compute Shader 通用计算管线与动态纹理生成（UAV -> SRV 同步）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 在 GPU 上完全不走三角形光栅化，直接用 Compute Shader 并行算出 512x512 动态纹理：
//     按 [F] 切换 3 种 GPU 并行算法：
//       0 = 动态等离子干涉波 (Plasma)
//       1 = 动态 Julia 分形集 (Fractal)
//       2 = 霓虹扫描雷达网格 (Neon Radar)
//   - 随后通过 Graphics 管线把生成的纹理等比居中显示在窗口上。
//
// 【DX11 -> DX12 核心思维转换】
//   - Compute 管线与 Graphics 管线各自拥有独立的 RootSignature 和 PSO：
//     - CreateComputePipelineState (只填 RootSig + CS 字节码，超简洁！)
//     - SetComputeRootSignature / SetComputeRoot32BitConstants / SetComputeRootDescriptorTable
//   - 一张纹理同时需要 **UAV（u0，给 Compute Shader 读写）** 与 **SRV（t0，给 Pixel Shader 只读采样）**：
//     - 资源创建必须带 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS！
//     - 可以在同一个 SHADER_VISIBLE 描述符堆里连续放 2 个槽位：
//       槽位 [0] = UAV (u0)，槽位 [1] = SRV (t0)。
//   - 每帧必须显式做跨管线状态屏障：
//     - Compute 写入前：`PIXEL_SHADER_RESOURCE -> UNORDERED_ACCESS`
//     - Graphics 读取前：`UNORDERED_ACCESS -> PIXEL_SHADER_RESOURCE`
// ============================================================================
class Lesson07_ComputeShader : public ILesson
{
public:
    static constexpr UINT kTexSize = 512;

    bool Init() override;
    void Shutdown() override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 07 - Compute Shader 与动态纹理 (UAV->SRV)"; }
    std::wstring GetHudStatus() const override;
    const char* GetSummary() const override
    {
        return "掌握 Compute PSO、UAV/SRV 共堆排布、Dispatch 线程组调度([F] 切换 3 种 GPU 并行图案)";
    }

private:
    bool CreateComputePipeline();
    bool CreateDisplayPipeline();
    bool CreateTextureAndHeap();

private:
    struct ComputeConstants
    {
        float time;
        float mode;      // 0=Plasma, 1=Julia, 2=Radar
        float texSize;
        float pad;
    };

    // 计算管线
    ComPtr<ID3D12RootSignature> m_computeRootSig;
    ComPtr<ID3D12PipelineState> m_computePso;

    // 图形显示管线（无 VertexBuffer，SV_VertexID 全屏三角形）
    ComPtr<ID3D12RootSignature> m_gfxRootSig;
    ComPtr<ID3D12PipelineState> m_gfxPso;

    // 计算目标纹理 + 包含 [0]=UAV, [1]=SRV 两个描述符的 SHADER_VISIBLE 堆
    ComPtr<ID3D12Resource> m_computeTex;
    ComPtr<ID3D12DescriptorHeap> m_uavSrvHeap;
    UINT m_descriptorStep = 0;

    float m_time = 0.0f;
    bool m_paused = false;
    int m_mode = 0;
};
