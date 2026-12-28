#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 08：硬件实例化（StructuredBuffer Root SRV）+ 自由漫游 3D 相机
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 仅用 **1 次 `DrawIndexedInstanced(36, 400, 0, 0, 0)`** 画出 400 个独立运动、
//     独立颜色、独立光照的 3D 立方体！
//   - 集齐 D3D12 RootSignature 的全部 4 种常见绑定方式：
//     1) Root Constants  -> Lesson 03 / 06 / 07
//     2) Root CBV        -> Lesson 04 / 05 / 08 (b0)
//     3) Root SRV        -> **本课 (t0 StructuredBuffer<InstanceData>)**
//     4) DescriptorTable -> Lesson 03 / 06 / 07 (Texture2D / RWTexture2D)
//
// 【为什么 StructuredBuffer 可以直接用 Root SRV，而 Texture2D 不行？】
//   - D3D12 允许把“线性 Buffer 类的 CBV/SRV/UAV”直接作为根描述符（Root Descriptor）
//     放进 RootSignature，只传一个 64 位 GPU 虚拟地址，省掉创建 DescriptorHeap 的麻烦！
//   - 但 Texture2D / TextureCube 等多维纹理必须经由 DescriptorHeap + DescriptorTable 绑定。
//
// 【自由交互操作】
//   - 按住 **鼠标右键 + 拖动**：旋转视角（Yaw / Pitch 俯仰钳制）
//   - **[W / A / S / D]**：前后左右漫游 | **[E / Q]**：上升 / 下降 | **[Shift]**：加速
//   - **[C]**：重置相机位置
//   - **[F]**：切换阵列队形（行星环星系 / 动态正弦波浪矩阵）
//   - **[Space]**：暂停 / 恢复立方体运动
// ============================================================================
class Lesson08_InstancingCamera : public ILesson
{
public:
    static constexpr UINT kInstanceCount = 400; // 20 x 20 矩阵或双环星系

    bool Init() override;
    void Shutdown() override;
    void OnResize(UINT width, UINT height) override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 08 - 实例化渲染 (400立方体/1次Draw) + 自由相机"; }
    std::wstring GetHudStatus() const override
    {
        return m_formation == 0
            ? L"[F] 队形: 行星环星系 | 右键+WASD/EQ漫游 [C]重置"
            : L"[F] 队形: 动态波浪阵列 | 右键+WASD/EQ漫游 [C]重置";
    }
    const char* GetSummary() const override
    {
        return "掌握 Root SRV(StructuredBuffer)、DrawIndexedInstanced(1 DrawCall 画 400 物体)与自由相机";
    }

private:
    bool CreatePipeline();
    bool CreateCubeGeometry();
    bool CreateBuffers();
    bool CreateDepthBuffer(UINT width, UINT height);
    void ResetCamera();

private:
    // b0：相机与灯光全局常量（Root CBV，强制 256B 对齐）
    struct alignas(256) PassConstants
    {
        DirectX::XMFLOAT4X4 viewProj;
        DirectX::XMFLOAT4 lightDirW; // xyz = 指向光源方向
        DirectX::XMFLOAT4 fogColor;
    };
    static_assert((sizeof(PassConstants) % 256) == 0, "PassConstants 必须是 256B 的整数倍");

    // t0：单个实例数据（StructuredBuffer，无需 256B 对齐，紧凑排列即可！）
    struct InstanceData
    {
        DirectX::XMFLOAT4X4 world;
        DirectX::XMFLOAT4 color;
    };

    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};
    ComPtr<ID3D12Resource> m_indexBuffer;
    D3D12_INDEX_BUFFER_VIEW m_ibView{};

    ComPtr<ID3D12Resource> m_passCB;
    PassConstants* m_mappedPassCB = nullptr;

    // 400 个实例的 Upload StructuredBuffer（每帧动画直接写入）
    ComPtr<ID3D12Resource> m_instanceBuffer;
    InstanceData* m_mappedInstances = nullptr;

    ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
    ComPtr<ID3D12Resource> m_depthBuffer;

    // 自由漫游相机状态（右手/左手一致：yaw 绕 Y 轴，pitch 绕局部 X 轴）
    DirectX::XMFLOAT3 m_camPos{};
    float m_yaw = 0.0f;
    float m_pitch = 0.0f;

    float m_time = 0.0f;
    bool m_paused = false;
    int m_formation = 0; // 0 = 行星环星系, 1 = 正弦波浪阵列
};
