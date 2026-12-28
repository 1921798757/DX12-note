#pragma once

#include <Core/WinInclude.h>

#include <string>

// ============================================================================
// Core/DXWindow.h —— Win32 窗口、DXGI 交换链（SwapChain）与 RTV 描述符堆
// ----------------------------------------------------------------------------
// 【DX11 -> DX12 对照】
//   - 在 DX11 中，SwapChain 的 BackBuffer 创建 RTV 后就是一个 ID3D11RenderTargetView*。
//   - 在 DX12 中，所有“视图（View）”都叫“描述符（Descriptor）”，必须存放在
//     Descriptor Heap（描述符堆，本质是 GPU 侧的视图数组）里。
//   - 每个描述符的字节大小因显卡厂商而异，所以不能写死 sizeof，必须用
//     device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV) 查询步长！
//   - D3D12 强制使用 FLIP 模式交换链（DXGI_SWAP_EFFECT_FLIP_DISCARD），不再支持旧的 BitBlt DISCARD。
// ============================================================================
class DXWindow
{
public:
    static constexpr UINT FrameCount = 2; // 双缓冲（BackBuffer 0 / 1 交替呈现）

    bool Init(UINT width = 1280, UINT height = 720, const std::wstring& title = L"D3D12 学习项目");
    void Update();          // 泵送 Win32 消息队列
    void Present();         // 呈现当前帧（修正原版 D3D12Ez 拼写错误 Preset -> Present）
    void Resize();          // 重新调整交换链缓冲与 RTV（调用前必须先 FlushGPU！）
    void SetFullscreen(bool enabled);
    void SetTitle(const std::wstring& title);
    void Shutdown();

    bool ShouldClose() const { return m_shouldClose; }
    bool ShouldResize() const { return m_shouldResize; }
    bool IsMinimized() const { return m_isMinimized; }
    bool IsFullscreen() const { return m_isFullscreen; }

    UINT GetWidth() const { return m_width; }
    UINT GetHeight() const { return m_height; }
    float GetAspectRatio() const
    {
        return (m_height > 0) ? (static_cast<float>(m_width) / static_cast<float>(m_height)) : 1.0f;
    }

    // 获取当前正在渲染的后备缓冲编号（0 或 1）、资源指针、以及对应的 RTV CPU 句柄
    UINT GetCurrentBackBufferIndex() const { return m_currentBufferIndex; }
    ID3D12Resource* GetCurrentBackBuffer() const { return m_buffers[m_currentBufferIndex].Get(); }
    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentRTV() const { return m_rtvHandles[m_currentBufferIndex]; }

    // 正确的默认视口（MinDepth = 0.0f, MaxDepth = 1.0f）—— 修正 D3D12Ez 原版写反的坑！
    D3D12_VIEWPORT GetViewport() const;
    D3D12_RECT GetScissorRect() const;

    // 按键消费接口（由 main.cpp 主循环每帧取走一次）
    int ConsumeRequestedLesson();   // 按下 1~4 返回课程编号，否则返回 0
    bool ConsumeReloadRequest();    // 按下 R 请求热重载当前课程（重新编译 Shader + 重建资源）
    bool ConsumeSpacePressed();     // 按下 Space 暂停/恢复动画

    // 单例接口
    DXWindow(const DXWindow&) = delete;
    DXWindow& operator=(const DXWindow&) = delete;

    static DXWindow& Get()
    {
        static DXWindow instance;
        return instance;
    }

private:
    DXWindow() = default;

    bool CreateBackBufferRTVs();
    void ReleaseBackBufferRTVs();

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:
    ATOM m_wndClass = 0;
    HWND m_window = nullptr;
    bool m_shouldClose = false;
    bool m_shouldResize = false;
    bool m_isMinimized = false;
    bool m_isFullscreen = false;
    bool m_allowTearing = false;

    UINT m_width = 1280;
    UINT m_height = 720;
    UINT m_pendingWidth = 1280;
    UINT m_pendingHeight = 720;

    // 按键事件缓冲
    int m_requestedLesson = 0;
    bool m_reloadRequested = false;
    bool m_spacePressed = false;

    // 保存进入全屏前的窗口矩形，方便按 F11 恢复原窗口大小与位置
    RECT m_windowedRect{};

    // 交换链与双缓冲 RTV 资源
    ComPtr<IDXGISwapChain3> m_swapChain;
    ComPtr<ID3D12Resource> m_buffers[FrameCount];
    UINT m_currentBufferIndex = 0;

    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    D3D12_CPU_DESCRIPTOR_HANDLE m_rtvHandles[FrameCount]{};
};
