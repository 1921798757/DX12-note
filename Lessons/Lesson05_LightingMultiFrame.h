#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 05：真正异步双帧并行（FrameResources）+ 多物体 Blinn-Phong 光照
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 渲染 6 个 3D 物体（地板 + 中心旋转立方体 + 4 个环绕小立方体）与方向光高光。
//   - 彻底告别 Lesson 01~04 的“每帧强行 SignalAndWait()”，实现真正的 CPU/GPU 并行！
//
// 【DX11 -> DX12 核心思维转换】
//   - 在 DX11 里，驱动会暗中帮你做资源重命名（MAP_WRITE_DISCARD），防止 CPU 改写 GPU 正在读的 CB。
//   - 在 DX12 里，如果 CPU 每帧直接覆盖同一块 Upload CB 或重置正在执行的 CommandAllocator，
//     就会引发画面闪烁或 Debug Layer 报错！
//   - 工程标准解法 —— **FrameResource（帧资源环）**：
//     有多少个交换链后备缓冲（本工程 FrameCount = 2），就准备几份独立的：
//       1) ID3D12CommandAllocator（存放本帧命令字节码）
//       2) PassConstants CB（每帧相机/灯光数据）
//       3) ObjectConstants CB 数组（6 个物体各自的 World/Albedo/Shininess，每项 256B 对齐）
//       4) fenceValue（标记 GPU 执行到这一帧的进度牌号）
//     每帧开始时，**只等待当前槽位上一次的 fenceValue**；如果 GPU 早就跑完它了，CPU 零等待直接开工！
//
// 【交互对比开关】
//   - [T]     开关 Blinn-Phong 镜面高光（对比纯漫反射 vs 漫反射+高光）
//   - [F]     切换方向光“动态旋转” / “固定角度”
//   - [Space] 暂停 / 恢复物体运动
// ============================================================================
class Lesson05_LightingMultiFrame : public ILesson
{
public:
    static constexpr UINT kFrameCount = 2;  // 与 DXWindow::FrameCount 一致
    static constexpr UINT kObjectCount = 6; // 1 地板 + 1 中心立方体 + 4 环绕立方体

    bool Init() override;
    void Shutdown() override;
    void OnResize(UINT width, UINT height) override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;

    // 启用本课专属的异步提交主循环（不再走 main.cpp 的 ExecuteCommandListAndWait）
    bool UsesCustomFrameLoop() const override { return true; }
    void RenderCustomFrame() override;

    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 05 - 双帧异步并行 + Blinn-Phong 光照"; }
    std::wstring GetHudStatus() const override
    {
        std::wstring s = m_enableSpecular ? L"[T] 高光: 开" : L"[T] 高光: 关";
        s += m_rotateLight ? L" | [F] 灯光: 旋转" : L" | [F] 灯光: 固定";
        return s;
    }
    const char* GetSummary() const override
    {
        return "掌握 FrameResources(每帧独立 Allocator/CB/Fence)、多物体动态 CBV 偏移与 Blinn-Phong 光照";
    }

private:
    bool CreatePipeline();
    bool CreateCubeGeometry();
    bool CreateFrameResources();
    bool CreateDepthBuffer(UINT width, UINT height);
    void WaitForFenceValue(UINT64 targetValue);
    void WaitForAllFrames();

private:
    // b0：每帧全局参数（相机与灯光），强制 256B 对齐
    struct alignas(256) PassConstants
    {
        DirectX::XMFLOAT4X4 viewProj;
        DirectX::XMFLOAT3 eyePosW;
        float enableSpecular;
        DirectX::XMFLOAT3 lightDirW; // 指向光源的单位方向向量
        float pad0;
        DirectX::XMFLOAT4 lightColor;
        DirectX::XMFLOAT4 ambientColor;
    };
    static_assert((sizeof(PassConstants) % 256) == 0, "PassConstants 必须是 256B 的整数倍");

    // b1：单个物体参数（在同一块 Buffer 内连续排布 kObjectCount 个槽位）
    struct alignas(256) ObjectConstants
    {
        DirectX::XMFLOAT4X4 world;
        DirectX::XMFLOAT4X4 worldInvTranspose; // 法线矩阵（支持非均匀缩放，如扁平地板）
        DirectX::XMFLOAT4 albedo;
        float shininess;
        DirectX::XMFLOAT3 pad1;
    };
    static_assert((sizeof(ObjectConstants) % 256) == 0, "ObjectConstants 必须是 256B 的整数倍");

    // 每一帧独占的资源包
    struct FrameResource
    {
        ComPtr<ID3D12CommandAllocator> cmdAllocator;
        ComPtr<ID3D12Resource> passCB;
        ComPtr<ID3D12Resource> objectCB;
        PassConstants* mappedPassCB = nullptr;
        ObjectConstants* mappedObjectCB = nullptr; // 长度为 kObjectCount 的连续数组
        UINT64 fenceValue = 0;
    };

    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};
    ComPtr<ID3D12Resource> m_indexBuffer;
    D3D12_INDEX_BUFFER_VIEW m_ibView{};

    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
    ComPtr<ID3D12Resource> m_depthBuffer;

    // 异步并行专属对象
    FrameResource m_frames[kFrameCount]{};
    ComPtr<ID3D12GraphicsCommandList> m_cmdList;
    ComPtr<ID3D12Fence> m_fence;
    UINT64 m_fenceCounter = 0;
    HANDLE m_fenceEvent = nullptr;

    float m_time = 0.0f;
    float m_lightAngle = 0.6f;
    bool m_paused = false;
    bool m_enableSpecular = true;
    bool m_rotateLight = true;
};
