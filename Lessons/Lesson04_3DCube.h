#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 04：3D 旋转立方体（IB + 256B 对齐 CBV + 深度缓冲 DSV + MVP 矩阵）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 在 3D 空间渲染一个彩色描边立方体（可按 Space 暂停旋转，任意缩放窗口保持透视比例）。
//   - 把 3D 渲染必备的四大件一次吃透：
//     1) Index Buffer（索引缓冲）
//     2) Constant Buffer + Root CBV（直接传 GPU 虚拟地址，不占描述符堆）
//     3) Depth Buffer + DSV 描述符堆 + 深度测试 + 背面剔除
//     4) OnResize() 窗口缩放时重建深度缓冲
//
// 【DX11 -> DX12 思维转换】
//   - 常量缓冲对齐：
//     DX11 要求 CBV 字节数是 16 的倍数；
//     DX12 硬件强制要求 CBV 地址和大小都是 **256 字节** 的整数倍！
//     用 `struct alignas(256)` 或 `DXHelper::AlignUp(sizeof(T), 256)` 解决。
//   - 持久映射（Persistent Map）：
//     对于每帧更新的 Upload Heap 常量缓冲，DX12 推荐初始化时 Map 一次保存指针，
//     每帧直接 memcpy 覆盖写入，退出时再 Unmap（不用像 DX11 每帧 Map/Unmap！）。
//   - 坐标手系：
//     与 X_Jun DX11 课程完全一致，使用 DirectXMath 左手系（LookAtLH / PerspectiveFovLH）
//     以及 HLSL 默认列主序所需的 XMMatrixTranspose。
// ============================================================================
class Lesson04_3DCube : public ILesson
{
public:
    bool Init() override;
    void Shutdown() override;
    void OnResize(UINT width, UINT height) override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 04 - 3D 旋转立方体 (IB + CBV + DSV)"; }
    std::wstring GetHudStatus() const override
    {
        std::wstring s = m_depthEnabled ? L"[T] 深度测试: 开" : L"[T] 深度测试: 关(穿模演示)";
        s += m_wireframe ? L" | [F] 线框" : L" | [F] 实体";
        return s;
    }
    const char* GetSummary() const override
    {
        return "掌握 IndexBuffer、256B 对齐持久映射 Root CBV、DSV 重建与三 PSO 切换([T] 深度开关 [F] 线框)";
    }

private:
    bool CreatePipeline();
    bool CreateCubeGeometry();
    bool CreateConstantBuffer();
    bool CreateDepthBuffer(UINT width, UINT height);

private:
    // 强制 256 字节对齐，满足 D3D12 常量缓冲规范
    struct alignas(256) ObjectConstants
    {
        DirectX::XMFLOAT4X4 worldViewProj;
        DirectX::XMFLOAT4 tintColor;
    };
    static_assert((sizeof(ObjectConstants) % 256) == 0, "D3D12 CBV 大小必须是 256 字节的整数倍！");

    ComPtr<ID3D12RootSignature> m_rootSignature;
    // 预烘焙三个 PSO，实时对比“深度测试开/关”与“线框模式”
    ComPtr<ID3D12PipelineState> m_psoDepthOn;
    ComPtr<ID3D12PipelineState> m_psoDepthOff;
    ComPtr<ID3D12PipelineState> m_psoWireframe;
    bool m_depthEnabled = true;
    bool m_wireframe = false;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};

    ComPtr<ID3D12Resource> m_indexBuffer;
    D3D12_INDEX_BUFFER_VIEW m_ibView{};

    // 持久映射的 Upload Heap 常量缓冲
    ComPtr<ID3D12Resource> m_constantBuffer;
    ObjectConstants* m_mappedCB = nullptr;

    // 深度缓冲与 DSV 描述符堆
    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
    ComPtr<ID3D12Resource> m_depthBuffer;

    float m_rotY = 0.0f;
    float m_rotX = 0.0f;
    bool m_paused = false;
};
