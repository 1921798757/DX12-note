#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 02：最小图形渲染管线（彩色三角形）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 在屏幕中央绘制一个红-绿-蓝渐变三角形。
//   - 掌握从 CPU 内存上传顶点到 GPU 显存、构建 RootSignature、打包 PSO 的完整流程。
//
// 【DX11 -> DX12 思维转换】
//   - 顶点上传：
//     DX11 创建 Immutable Buffer 时直接传 D3D11_SUBRESOURCE_DATA，驱动暗中帮你搬运。
//     DX12 必须手动创建两块 Buffer：
//       1) Upload Heap（CPU 可写，状态 GENERIC_READ）
//       2) Default Heap（纯显存，GPU 读最快，初始状态 COPY_DEST）
//     然后通过 cmdList->CopyBufferRegion() 搬运过去，再加屏障转成 VERTEX_AND_CONSTANT_BUFFER！
//   - 管线状态对象（PSO）：
//     DX11 里你分别调 IASetInputLayout / VSSetShader / PSSetShader / RSSetState / OMSetBlendState。
//     DX12 把这些全部“焊死”成一个不可变的 ID3D12PipelineState，消除驱动在 DrawCall 时的重编译卡顿。
//   - RootSignature（根签名）：
//     即使本课 Shader 没有任何 cbuffer/贴图，也必须创建一个带 ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
//     标志的最小 RootSignature，否则 PSO 创建和绘制都会失败。
//
// 【核心坑点与原版 D3D12Ez 对比】
//   - D3D12Ez 原版用 COMMON 状态创建 Upload Heap，这不符合规范最佳实践；
//     本课使用标准状态 D3D12_RESOURCE_STATE_GENERIC_READ。
//   - Map 时只写不读，传 D3D12_RANGE{ 0, 0 }，避免驱动误以为 CPU 要回读 GPU 内存。
// ============================================================================
class Lesson02_Triangle : public ILesson
{
public:
    bool Init() override;
    void Shutdown() override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;

    const wchar_t* GetTitle() const override { return L"Lesson 02 - 最小渲染管线 (彩色三角形)"; }
    std::wstring GetHudStatus() const override
    {
        return m_wireframe ? L"[T] 线框 PSO" : L"[T] 实体 PSO";
    }
    const char* GetSummary() const override
    {
        return "掌握 Upload->Default 显存上传、最小 RootSignature、双 PSO 切换([T] 实体/线框)与 DrawInstanced";
    }

private:
    bool CreatePipeline();
    bool CreateVertexBuffer();

private:
    ComPtr<ID3D12RootSignature> m_rootSignature;
    // DX12 不会在运行时“修改填充模式”，而是提前烘焙好两个 PSO 直接切换指针！
    ComPtr<ID3D12PipelineState> m_psoSolid;
    ComPtr<ID3D12PipelineState> m_psoWireframe;
    bool m_wireframe = false;

    ComPtr<ID3D12Resource> m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vbView{};
};
