#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 06：离屏渲染目标（Render-To-Texture）与全屏后处理（Post-Processing）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 用两趟渲染（Two-Pass Rendering）实现实时滤镜效果：
//     Pass 1：把 3 个带光照的 3D 立方体渲染到离屏纹理 m_offscreenTex（而非直接画到屏幕）。
//     Pass 2：用无顶点缓冲的“全屏三角形（SV_VertexID）”读取 m_offscreenTex 并套用滤镜输出到屏幕。
//   - 按 [F] 循环切换 5 种滤镜：原画 / 暖色暗角 Vignette / 灰度 / 反相 / Sobel 边缘检测！
//
// 【DX11 -> DX12 核心思维转换】
//   - 在 DX11 里，只要给纹理绑上 RTV 和 SRV，切 Pass 时驱动会自动在后台插同步屏障。
//   - 在 DX12 里，m_offscreenTex 同时充当两个角色（需设 D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET）：
//     - Pass 1 写入前：`PIXEL_SHADER_RESOURCE -> RENDER_TARGET`
//     - Pass 2 读取前：`RENDER_TARGET -> PIXEL_SHADER_RESOURCE`
//     这种“先画进去、再采样出来”的状态转换，正是 ResourceBarrier 最核心、最真实的应用场景！
//   - 进阶技巧：本课 Pass 2 的全屏三角形完全不创建 VertexBuffer（InputLayout 为空），
//     只靠 Vertex Shader 里的 SV_VertexID 生成 3 个覆盖整个屏幕的顶点，比画四边形少一条接缝！
// ============================================================================
class Lesson06_PostProcessRTT : public ILesson
{
public:
    bool Init() override;
    void Shutdown() override;
    void OnResize(UINT width, UINT height) override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 06 - 离屏渲染 (RTT) 与全屏后处理"; }
    std::wstring GetHudStatus() const override;
    const char* GetSummary() const override
    {
        return "掌握双 Pass 管线、RTV<->SRV 显式状态屏障与无 VBV 全屏三角形([F] 切换 5 种滤镜)";
    }

private:
    bool CreateScenePipeline();
    bool CreatePostPipeline();
    bool CreateCubeGeometry();
    bool CreateConstantBuffer();
    bool CreateDescriptorHeaps();
    bool CreateOffscreenTargets(UINT width, UINT height);

private:
    static constexpr UINT kObjectCount = 3;
    static constexpr int kFilterCount = 5;

    struct alignas(256) ObjectConstants
    {
        DirectX::XMFLOAT4X4 worldViewProj;
        DirectX::XMFLOAT4X4 worldInvTranspose;
        DirectX::XMFLOAT4 albedo;
        DirectX::XMFLOAT4 lightDirW; // xyz = 指向光源方向
    };
    static_assert((sizeof(ObjectConstants) % 256) == 0, "ObjectConstants 必须是 256B 的整数倍");

    struct PostConstants
    {
        float filterMode; // 0=原画, 1=暗角, 2=灰度, 3=反相, 4=Sobel边缘检测
        float invWidth;
        float invHeight;
        float time;
    };

    // Pass 1：3D 离屏场景管线
    ComPtr<ID3D12RootSignature> m_sceneRootSig;
    ComPtr<ID3D12PipelineState> m_scenePso;
    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};
    ComPtr<ID3D12Resource> m_indexBuffer;
    D3D12_INDEX_BUFFER_VIEW m_ibView{};
    ComPtr<ID3D12Resource> m_objectCB;
    ObjectConstants* m_mappedObjectCB = nullptr;

    // 离屏纹理资源（兼任 RTV 写入目标 & SRV 采样源）+ 深度缓冲
    ComPtr<ID3D12Resource> m_offscreenTex;
    ComPtr<ID3D12Resource> m_depthBuffer;
    ComPtr<ID3D12DescriptorHeap> m_offscreenRtvHeap; // RTV 堆（不可 SHADER_VISIBLE）
    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;          // DSV 堆（不可 SHADER_VISIBLE）
    ComPtr<ID3D12DescriptorHeap> m_offscreenSrvHeap; // SRV 堆（必须 SHADER_VISIBLE）

    // Pass 2：全屏后处理管线（无需 VertexBuffer！）
    ComPtr<ID3D12RootSignature> m_postRootSig;
    ComPtr<ID3D12PipelineState> m_postPso;

    float m_time = 0.0f;
    bool m_paused = false;
    int m_filterMode = 0;
};
