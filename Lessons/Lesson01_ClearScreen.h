#pragma once

#include <Lessons/ILesson.h>

// ============================================================================
// Lesson 01：清屏与命令录制模型（ClearScreen）
// ----------------------------------------------------------------------------
// 【本课目标】
//   - 运行后看到一块平滑变色的背景（按 Space 暂停/恢复变色）。
//   - 用最少的代码彻底理解 D3D12 的核心循环：
//     “录命令 -> 资源状态屏障 -> 清屏 -> 切回呈现状态 -> 提交队列”。
//
// 【DX11 -> DX12 思维转换】
//   - DX11：直接调用 context->ClearRenderTargetView(rtv, color)，驱动立刻帮你在后台排队。
//   - DX12：
//     1) 没有任何“立即执行”接口；你必须把命令录进 ID3D12GraphicsCommandList。
//     2) 必须显式插入 ResourceBarrier 告诉 GPU：
//        后备缓冲现在要从 PRESENT（给显示器读）切成 RENDER_TARGET（给 GPU 写），
//        画完后再从 RENDER_TARGET 切回 PRESENT！
//
// 【阅读建议 & 小实验】
//   - 试试把 Render() 里的“切回 PRESENT”屏障注释掉，在 Debug 模式下运行，
//     看看 VS 输出窗口里的 D3D12 Debug Layer 会报出什么清晰提示！
// ============================================================================
class Lesson01_ClearScreen : public ILesson
{
public:
    bool Init() override;
    void Shutdown() override;
    void Update(float dt) override;
    void Render(ID3D12GraphicsCommandList* cmdList) override;
    void OnTogglePause() override { m_paused = !m_paused; }

    const wchar_t* GetTitle() const override { return L"Lesson 01 - 清屏与命令录制模型"; }
    const char* GetSummary() const override
    {
        return "掌握 CommandList 录制流程与最基础的 ResourceBarrier (PRESENT <-> RENDER_TARGET)";
    }

private:
    float m_time = 0.0f;
    bool m_paused = false;
    float m_clearColor[4] = { 0.12f, 0.25f, 0.45f, 1.0f };
};
