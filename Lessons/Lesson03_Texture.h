#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 03：纹理贴图、描述符堆与根常量（完整复刻并修正 D3D12Ez-master）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 在窗口中央绘制一个带贴图、自动旋转且呼吸变色的矩形（使用 D3D12Ez 的示例图）。
//   - 按 Space 暂停/恢复动画；窗口随意拉伸也不会变形（宽高比修正）。
//
// 【DX11 -> DX12 思维转换】
//   - DX11：直接调 PSSetShaderResources(0, 1, &srv) 和 PSSetSamplers(0, 1, &sampler)。
//   - DX12：没有“固定寄存器槽位”了，取而代之的是三个核心概念：
//     1) Descriptor Heap（CBV_SRV_UAV，且必须带 SHADER_VISIBLE 标志）= 存放纹理 SRV 的货架。
//     2) Root Signature = 函数签名，声明 3 种常见传参方式：
//        - Root Constants（直接塞几个 float 进命令流，零显存开销，本课用于色调/旋转参数）
//        - Descriptor Table（指向 Descriptor Heap 的起始位置，本课用于绑定 Texture2D t0）
//        - Static Sampler（直接焊死在 RootSignature 里的静态采样器 s0）
//     3) CopyTextureRegion + GetCopyableFootprints = 上传 2D 纹理到显存。
//
// 【本课修正了 D3D12Ez-master 原版的 5 个隐藏坑点】
//   1. 原版 RowPitch 直接写 width*4，遇到宽度不是 64 倍数的图片必花屏/报错；
//      本课使用 device->GetCopyableFootprints() 自动计算 256 字节对齐后的行宽！
//   2. 原版上传完纹理没有把状态从 COPY_DEST 转为 PIXEL_SHADER_RESOURCE。
//   3. 原版 SetDescriptorHeaps(1, &srvheap) 换成 WRL ComPtr 会触发释放崩溃！
//      本课使用显式裸指针数组 `ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };`。
//   4. 原版 MinDepth/MaxDepth 写反（1.0 / 0.0），DXWindow::GetViewport() 已修正为 0.0 / 1.0。
//   5. 原版 WIC 加载缺 CoInitializeEx；Core/ImageLoader 已修复并增加棋盘格兜底。
// ============================================================================
class Lesson03_Texture : public ILesson
{
public:
    bool Init() override;
    void Shutdown() override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 03 - 纹理贴图与根常量 (修正版 D3D12Ez)"; }
    std::wstring GetHudStatus() const override
    {
        return m_tile3x ? L"[T] UV 平铺: 3x" : L"[T] UV 平铺: 1x";
    }
    const char* GetSummary() const override
    {
        return "掌握 Texture2D 256B/512B 对齐上传、SHADER_VISIBLE 堆与 RootConstants([T] 1x/3x UV 平铺)";
    }

private:
    bool CreatePipeline();
    bool CreateResourcesAndUpload();

private:
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};

    ComPtr<ID3D12Resource> m_texture;
    ComPtr<ID3D12DescriptorHeap> m_srvHeap;

    float m_angle = 0.0f;
    float m_colorTime = 0.0f;
    bool m_paused = false;
    bool m_tile3x = false;
};
