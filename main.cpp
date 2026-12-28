#include <Core/WinInclude.h>
#include <Core/DXContext.h>
#include <Core/DXDebugLayer.h>
#include <Core/DXWindow.h>

#include <Lessons/ILesson.h>
#include <Lessons/Lesson01_ClearScreen.h>
#include <Lessons/Lesson02_Triangle.h>
#include <Lessons/Lesson03_Texture.h>
#include <Lessons/Lesson04_3DCube.h>
#include <Lessons/Lesson05_LightingMultiFrame.h>
#include <Lessons/Lesson06_PostProcessRTT.h>
#include <Lessons/Lesson07_ComputeShader.h>
#include <Lessons/Lesson08_InstancingCamera.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

// ============================================================================
// main.cpp —— D3D12 场景化学习工程入口（完整 8 大场景）
// ----------------------------------------------------------------------------
// 【想单步断点调试某一课？】
//   直接改下面这一行 kDefaultLesson（1~8）即可启动直达对应场景！
// 【运行时快捷键】
//   1 ~ 8 : 实时切换学习场景（自动 FlushGPU 并安全释放旧场景资源）
//   R     : 热重载当前场景（重新编译 HLSL 着色器并重建资源）
//   Space : 暂停 / 恢复动画
//   T / F : 当前场景的教学对比开关（状态实时显示在窗口标题栏）
//   F11   : 切换无边框全屏
//   ESC   : 退出程序（Debug 下会自动检查是否有 COM 对象泄漏）
// ============================================================================
constexpr int kDefaultLesson = 1;

namespace
{
    std::unique_ptr<ILesson> CreateLesson(int lessonIndex)
    {
        switch (lessonIndex)
        {
        case 1:  return std::make_unique<Lesson01_ClearScreen>();
        case 2:  return std::make_unique<Lesson02_Triangle>();
        case 3:  return std::make_unique<Lesson03_Texture>();
        case 4:  return std::make_unique<Lesson04_3DCube>();
        case 5:  return std::make_unique<Lesson05_LightingMultiFrame>();
        case 6:  return std::make_unique<Lesson06_PostProcessRTT>();
        case 7:  return std::make_unique<Lesson07_ComputeShader>();
        case 8:  return std::make_unique<Lesson08_InstancingCamera>();
        default: return nullptr;
        }
    }

    void PrintMenu()
    {
        std::puts("================================================================");
        std::puts("  D3D12 场景化实战学习工程 (完整版: Lesson 01 ~ 08)");
        std::puts("----------------------------------------------------------------");
        std::puts("  [1] Lesson 01 : 清屏与命令录制模型 (Barrier 入门)");
        std::puts("  [2] Lesson 02 : 最小渲染管线 (彩色三角形 / [T] 实体-线框 PSO)");
        std::puts("  [3] Lesson 03 : 纹理贴图与根常量 (修正版 D3D12Ez / [T] UV 平铺)");
        std::puts("  [4] Lesson 04 : 3D 旋转立方体 ([T] 深度测试开关 / [F] 线框)");
        std::puts("  [5] Lesson 05 : 双帧异步并行 (FrameResources) + Blinn-Phong 光照");
        std::puts("  [6] Lesson 06 : 离屏渲染目标 (RTT) + 全屏多滤镜后处理 ([F] 滤镜)");
        std::puts("  [7] Lesson 07 : Compute Shader 动态纹理生成 ([F] 3 种并行图案)");
        std::puts("  [8] Lesson 08 : 实例化渲染 (400 立方体/1 Draw) + 自由漫游相机");
        std::puts("----------------------------------------------------------------");
        std::puts("  快捷键: [1-8] 切课 | [R] 热重载 | [Space] 暂停 | [T/F] 对比开关 | [F11] 全屏 | [ESC] 退出");
        std::puts("================================================================");
    }

    void UpdateWindowTitle(const ILesson& lesson, double fps)
    {
        const std::wstring hud = lesson.GetHudStatus();
        wchar_t titleBuf[384]{};
        if (hud.empty())
        {
            swprintf_s(
                titleBuf,
                L"%s  |  %.1f FPS  (%ux%u)",
                lesson.GetTitle(),
                fps,
                DXWindow::Get().GetWidth(),
                DXWindow::Get().GetHeight()
            );
        }
        else
        {
            swprintf_s(
                titleBuf,
                L"%s  |  %s  |  %.1f FPS  (%ux%u)",
                lesson.GetTitle(),
                hud.c_str(),
                fps,
                DXWindow::Get().GetWidth(),
                DXWindow::Get().GetHeight()
            );
        }
        DXWindow::Get().SetTitle(titleBuf);
    }

    bool SwitchLesson(int targetIndex, std::unique_ptr<ILesson>& currentLesson, int& currentIndex)
    {
        auto nextLesson = CreateLesson(targetIndex);
        if (!nextLesson)
        {
            std::printf("[提示] Lesson %02d 尚未注册。\n", targetIndex);
            return false;
        }

        // 切换课程前必须等 GPU 干完手里的活，否则旧课程的资源可能仍在被 GPU 引用！
        DXContext::Get().FlushGPU();

        if (currentLesson)
        {
            currentLesson->Shutdown();
            currentLesson.reset();
        }

        if (!nextLesson->Init())
        {
            std::fprintf(stderr, "[main] Lesson %02d 初始化失败！请检查控制台或 VS 输出窗口。\n", targetIndex);
            return false;
        }

        currentLesson = std::move(nextLesson);
        currentIndex = targetIndex;

        std::printf("[切换] 已进入 Lesson %02d: %s\n", currentIndex, currentLesson->GetSummary());
        UpdateWindowTitle(*currentLesson, 0.0);
        return true;
    }
}

int main()
{
    // 让 Windows 控制台正确显示 UTF-8 中文日志
    SetConsoleOutputCP(CP_UTF8);
    PrintMenu();

    // 1. 调试层必须在 D3D12CreateDevice 之前开启
    DXDebugLayer::Get().Init();

    if (DXContext::Get().Init() && DXWindow::Get().Init(1280, 720, L"D3D12 学习项目"))
    {
        int currentIndex = 0;
        std::unique_ptr<ILesson> currentLesson;

        if (!SwitchLesson(kDefaultLesson, currentLesson, currentIndex))
        {
            std::fputs("[main] 默认课程初始化失败，尝试回退到 Lesson 01。\n", stderr);
            SwitchLesson(1, currentLesson, currentIndex);
        }

        using Clock = std::chrono::steady_clock;
        auto prevTime = Clock::now();
        double fpsTimer = 0.0;
        double lastFps = 0.0;
        int frameCounter = 0;
        std::wstring prevHud = currentLesson ? currentLesson->GetHudStatus() : L"";

        // 2. 渲染主循环
        while (!DXWindow::Get().ShouldClose())
        {
            DXWindow::Get().Update();
            if (DXWindow::Get().ShouldClose())
            {
                break;
            }

            // 处理窗口大小改变（最小化时暂停渲染，恢复时重建 SwapChain 与深度缓冲）
            if (DXWindow::Get().ShouldResize())
            {
                DXContext::Get().FlushGPU();
                DXWindow::Get().Resize();
                if (currentLesson)
                {
                    currentLesson->OnResize(DXWindow::Get().GetWidth(), DXWindow::Get().GetHeight());
                }
            }

            // 处理切换课程（1~8）与热重载（R）
            if (const int reqLesson = DXWindow::Get().ConsumeRequestedLesson(); reqLesson != 0 && reqLesson != currentIndex)
            {
                if (SwitchLesson(reqLesson, currentLesson, currentIndex))
                {
                    prevHud = currentLesson->GetHudStatus();
                }
            }
            if (DXWindow::Get().ConsumeReloadRequest())
            {
                std::printf("[热重载] 正在重新加载 Lesson %02d ...\n", currentIndex);
                if (SwitchLesson(currentIndex, currentLesson, currentIndex))
                {
                    prevHud = currentLesson->GetHudStatus();
                }
            }
            if (DXWindow::Get().ConsumeSpacePressed() && currentLesson)
            {
                currentLesson->OnTogglePause();
            }

            // 计算帧间隔 dt（钳制上限，避免打断点恢复时动画瞬移）
            const auto now = Clock::now();
            const float rawDt = std::chrono::duration<float>(now - prevTime).count();
            prevTime = now;
            const float dt = std::clamp(rawDt, 0.0f, 0.1f);

            // 窗口最小化时不提交渲染，避免 0x0 资源问题与无效耗电
            if (DXWindow::Get().IsMinimized())
            {
                Sleep(16);
                continue;
            }

            if (currentLesson)
            {
                currentLesson->Update(dt);

                // 分发渲染方式：
                //   - Lesson 01~04, 06~08 使用共享的简化同步通道（专注学管线/资源/Shader）
                //   - Lesson 05 使用 UsesCustomFrameLoop() 演示真实的双帧异步并行 FrameResources！
                if (currentLesson->UsesCustomFrameLoop())
                {
                    currentLesson->RenderCustomFrame();
                }
                else
                {
                    ID3D12GraphicsCommandList* cmdList = DXContext::Get().BeginCommandList();
                    if (cmdList)
                    {
                        currentLesson->Render(cmdList);
                        DXContext::Get().ExecuteCommandListAndWait();
                        DXWindow::Get().Present();
                    }
                }

                // 当状态开关变化或每 0.5 秒更新一次窗口标题（显示当前开关与 FPS）
                const std::wstring curHud = currentLesson->GetHudStatus();
                const bool hudChanged = (curHud != prevHud);
                fpsTimer += rawDt;
                ++frameCounter;
                if (fpsTimer >= 0.5)
                {
                    lastFps = static_cast<double>(frameCounter) / fpsTimer;
                    fpsTimer = 0.0;
                    frameCounter = 0;
                    UpdateWindowTitle(*currentLesson, lastFps);
                    prevHud = curHud;
                }
                else if (hudChanged)
                {
                    UpdateWindowTitle(*currentLesson, lastFps);
                    prevHud = curHud;
                }
            }
        }

        // 3. 严格按创建逆序清理：先等待 GPU -> 释放课程 -> 关窗口 -> 关设备 -> 查泄漏
        DXContext::Get().FlushGPU();
        if (currentLesson)
        {
            currentLesson->Shutdown();
            currentLesson.reset();
        }
    }

    DXWindow::Get().Shutdown();
    DXContext::Get().Shutdown();
    DXDebugLayer::Get().Shutdown();
    return 0;
}
