#pragma once

#include <Core/WinInclude.h>

#include <string>

// ============================================================================
// Lessons/ILesson.h —— 所有学习场景的极简统一接口
// ----------------------------------------------------------------------------
// 【设计理念】
//   - Core/ 只提供窗口、设备、命令队列、Shader 编译和图片加载等“纯底座”。
//   - 每一课（Lesson）都独立自包含，直接在自己的 .cpp 里写原生 D3D12 API：
//     创建资源、描述 RootSignature、组装 PSO、插入 ResourceBarrier、提交 DrawCall。
//   - 这样你只需要打开某一个 LessonXX.cpp，就能完整看懂该应用场景的每一行 D3D12 代码，
//     不用在一堆框架抽象之间跳来跳去！
// ============================================================================
class ILesson
{
public:
    virtual ~ILesson() = default;

    // 初始化本课所需的全部 GPU 资源（PSO / RootSignature / Buffer / Texture / Heap 等）
    virtual bool Init() = 0;

    // 释放本课资源（调用前 main.cpp 会先 FlushGPU() 确保 GPU 不再引用这些资源）
    virtual void Shutdown() = 0;

    // 窗口大小改变时的回调（如 Lesson04/06 需要重建深度缓冲或离屏纹理）
    virtual void OnResize(UINT width, UINT height) { (void)width; (void)height; }

    // 每帧更新动画/矩阵/常量缓冲（dt 单位：秒）
    virtual void Update(float dt) = 0;

    // 录制本帧 GPU 绘制命令到 cmdList（注意：BackBuffer 屏障也在各课里显式展示，方便学习！）
    virtual void Render(ID3D12GraphicsCommandList* cmdList) = 0;

    // 可选钩子：供需要“自己掌控 CommandAllocator + Fence + Present”的进阶课程使用
    // （如 Lesson 05 演示真正异步双帧并行 FrameResources 时返回 true 并覆盖 RenderCustomFrame）
    virtual bool UsesCustomFrameLoop() const { return false; }
    virtual void RenderCustomFrame() {}

    // 按 Space 键暂停/继续本课动画
    virtual void OnTogglePause() {}

    // 课程标题（显示在窗口标题栏与控制台）
    virtual const wchar_t* GetTitle() const = 0;

    // 实时状态提示（附加到窗口标题栏，方便一眼看清当前教学对比开关状态，如 "[T] 深度测试: 开"）
    virtual std::wstring GetHudStatus() const { return L""; }

    // 一句话学习摘要（切换到该课时打印到控制台）
    virtual const char* GetSummary() const = 0;
};
