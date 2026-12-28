#include <Lessons/Lesson01_ClearScreen.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>

#include <cmath>

bool Lesson01_ClearScreen::Init()
{
    m_time = 0.0f;
    m_paused = false;
    return true;
}

void Lesson01_ClearScreen::Shutdown()
{
    // 本课只用到了 DXWindow 提供的 BackBuffer 和 RTV，没有额外创建的 GPU 资源
}

void Lesson01_ClearScreen::Update(float dt)
{
    if (!m_paused)
    {
        m_time += dt;
    }

    // 用三条相位差 120° 的正弦波生成柔和循环的背景色
    m_clearColor[0] = 0.5f + 0.35f * std::sinf(m_time * 1.1f);
    m_clearColor[1] = 0.5f + 0.35f * std::sinf(m_time * 1.1f + 2.094f);
    m_clearColor[2] = 0.5f + 0.35f * std::sinf(m_time * 1.1f + 4.188f);
    m_clearColor[3] = 1.0f;
}

void Lesson01_ClearScreen::Render(ID3D12GraphicsCommandList* cmdList)
{
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();

    // 第 1 步：资源屏障 PRESENT -> RENDER_TARGET
    // 告诉 GPU：“显示器已经读完这张后备缓冲了，接下来我要把它当作渲染目标写入。”
    const D3D12_RESOURCE_BARRIER toRenderTarget = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmdList->ResourceBarrier(1, &toRenderTarget);

    // 第 2 步：清屏（清空当前后备缓冲的颜色）
    cmdList->ClearRenderTargetView(rtvHandle, m_clearColor, 0, nullptr);

    // 第 3 步：资源屏障 RENDER_TARGET -> PRESENT
    // 告诉 GPU：“我画完了，请把所有写入刷出来，准备交给 SwapChain 呈现到屏幕。”
    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}
