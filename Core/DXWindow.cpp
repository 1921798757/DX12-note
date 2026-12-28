#include <Core/DXWindow.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>

#include <windowsx.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

bool DXWindow::Init(UINT width, UINT height, const std::wstring& title)
{
    // 开启高分屏 DPI 感知（Per-Monitor Aware V2），避免在 125%/150% 缩放的笔记本屏幕上渲染发虚
#ifdef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif

    m_width = width;
    m_height = height;
    m_pendingWidth = width;
    m_pendingHeight = height;

    // 1. 注册 Win32 窗口类
    WNDCLASSEXW wcex{};
    wcex.cbSize = sizeof(wcex);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = &DXWindow::WindowProc;
    wcex.hInstance = GetModuleHandleW(nullptr);
    wcex.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcex.hbrBackground = nullptr;
    wcex.lpszClassName = L"D3D12LearningWindowClass";
    wcex.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    m_wndClass = RegisterClassExW(&wcex);
    if (m_wndClass == 0)
    {
        std::fputs("[DXWindow] RegisterClassExW 失败！\n", stderr);
        return false;
    }

    // 2. 根据“客户区大小（1280x720）”反推出带标题栏和边框的实际窗口外框尺寸
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const DWORD exStyle = WS_EX_APPWINDOW;
    RECT rect{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
    AdjustWindowRectEx(&rect, style, FALSE, exStyle);

    // 居中显示在主显示器工作区
    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int winW = rect.right - rect.left;
    const int winH = rect.bottom - rect.top;
    const int posX = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    const int posY = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;

    m_window = CreateWindowExW(
        exStyle,
        MAKEINTATOM(m_wndClass),
        title.c_str(),
        style | WS_VISIBLE,
        posX,
        posY,
        winW,
        winH,
        nullptr,
        nullptr,
        wcex.hInstance,
        nullptr
    );
    if (!m_window)
    {
        std::fputs("[DXWindow] CreateWindowExW 失败！\n", stderr);
        return false;
    }

    // 读取窗口创建后的真实客户区像素尺寸（防止高分屏/小屏幕系统自动钳制窗口大小导致与 SwapChain 不一致）
    RECT actualClient{};
    if (GetClientRect(m_window, &actualClient))
    {
        const UINT clientW = static_cast<UINT>(std::max<LONG>(1, actualClient.right - actualClient.left));
        const UINT clientH = static_cast<UINT>(std::max<LONG>(1, actualClient.bottom - actualClient.top));
        m_width = clientW;
        m_height = clientH;
        m_pendingWidth = clientW;
        m_pendingHeight = clientH;
    }

    // 3. 检测硬件是否支持可变刷新率撕裂（Allow Tearing）
    //    只有确认支持时才给 SwapChain 设置 DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING，避免部分环境报错
    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(DXContext::Get().GetFactory()->QueryInterface(IID_PPV_ARGS(&factory5))))
    {
        BOOL allowTearing = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))))
        {
            m_allowTearing = (allowTearing == TRUE);
        }
    }

    // 4. 创建 DXGI 交换链（D3D12 必须把 CommandQueue 传给交换链，而不是像 DX11 传 Device！）
    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = m_width;
    scDesc.Height = m_height;
    scDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scDesc.Stereo = FALSE;
    scDesc.SampleDesc.Count = 1; // FLIP 交换链不支持直接 MSAA，多重采样需自建离屏 RT 再 Resolve
    scDesc.SampleDesc.Quality = 0;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = FrameCount;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    scDesc.Flags = m_allowTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    ComPtr<IDXGISwapChain1> sc1;
    DX_CHECK_RET(DXContext::Get().GetFactory()->CreateSwapChainForHwnd(
        DXContext::Get().GetCommandQueue(), // 关键区别：DX12 传 CommandQueue！
        m_window,
        &scDesc,
        nullptr,
        nullptr,
        &sc1
    ));

    // 禁用 DXGI 默认的 Alt+Enter 独占全屏切换，我们自己用 F11 做无边框全屏更稳定
    DX_CHECK_RET(DXContext::Get().GetFactory()->MakeWindowAssociation(m_window, DXGI_MWA_NO_ALT_ENTER));

    // 升级到 IDXGISwapChain3 以使用 GetCurrentBackBufferIndex()
    DX_CHECK_RET(sc1.As(&m_swapChain));
    m_currentBufferIndex = m_swapChain->GetCurrentBackBufferIndex();

    // 5. 创建 RTV 描述符堆（存放两张后备缓冲的 RenderTargetView）
    //    RTV/DSV 描述符堆必须使用 NONE 标志（它们不能设为 SHADER_VISIBLE）
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvHeapDesc.NumDescriptors = FrameCount;
    rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    rtvHeapDesc.NodeMask = 0;
    DX_CHECK_RET(DXContext::Get().GetDevice()->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap)));
    DXHelper::SetDebugName(m_rtvHeap.Get(), L"DXWindow_RTVHeap");

    // 计算两个 RTV 句柄在堆内的内存位置
    const D3D12_CPU_DESCRIPTOR_HANDLE heapStart = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    const UINT rtvStep = DXContext::Get().GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < FrameCount; ++i)
    {
        m_rtvHandles[i] = heapStart;
        m_rtvHandles[i].ptr += static_cast<SIZE_T>(i) * rtvStep;
    }

    // 6. 从交换链取出 BackBuffer 并创建 RTV
    return CreateBackBufferRTVs();
}

void DXWindow::Update()
{
    MSG msg{};
    // 注意传 nullptr 作为 hWnd，确保能收到所有关联线程消息
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            m_shouldClose = true;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void DXWindow::Present()
{
    // 参数 1 = 开启垂直同步（VSync），帧率稳定且不会把笔记本风扇拉满；
    // 如想测极限帧率，可改成 Present(0, m_allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0)
    DXHelper::CheckHR(m_swapChain->Present(1, 0), "m_swapChain->Present()", __FILE__, __LINE__);
    m_currentBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
}

void DXWindow::Resize()
{
    if (m_pendingWidth == 0 || m_pendingHeight == 0)
    {
        m_shouldResize = false;
        return;
    }

    // ResizeBuffers 前必须释放所有对 SwapChain BackBuffer 的引用，否则直接失败！
    ReleaseBackBufferRTVs();

    const UINT flags = m_allowTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if (DXHelper::CheckHR(
            m_swapChain->ResizeBuffers(FrameCount, m_pendingWidth, m_pendingHeight, DXGI_FORMAT_R8G8B8A8_UNORM, flags),
            "m_swapChain->ResizeBuffers()",
            __FILE__,
            __LINE__))
    {
        m_width = m_pendingWidth;
        m_height = m_pendingHeight;
    }

    CreateBackBufferRTVs();
    m_currentBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
    m_shouldResize = false;
}

void DXWindow::SetFullscreen(bool enabled)
{
    if (m_isFullscreen == enabled)
    {
        return;
    }

    if (enabled)
    {
        GetWindowRect(m_window, &m_windowedRect);
        SetWindowLongW(m_window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowLongW(m_window, GWL_EXSTYLE, WS_EX_APPWINDOW);

        HMONITOR monitor = MonitorFromWindow(m_window, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(monitor, &mi))
        {
            SetWindowPos(
                m_window,
                HWND_TOP,
                mi.rcMonitor.left,
                mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOOWNERZORDER
            );
        }
    }
    else
    {
        SetWindowLongW(m_window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowLongW(m_window, GWL_EXSTYLE, WS_EX_APPWINDOW);
        SetWindowPos(
            m_window,
            HWND_TOP,
            m_windowedRect.left,
            m_windowedRect.top,
            m_windowedRect.right - m_windowedRect.left,
            m_windowedRect.bottom - m_windowedRect.top,
            SWP_FRAMECHANGED | SWP_NOOWNERZORDER
        );
    }

    m_isFullscreen = enabled;
}

void DXWindow::SetTitle(const std::wstring& title)
{
    if (m_window)
    {
        SetWindowTextW(m_window, title.c_str());
    }
}

void DXWindow::Shutdown()
{
    ReleaseBackBufferRTVs();
    m_rtvHeap.Reset();
    m_swapChain.Reset();

    if (m_window)
    {
        DestroyWindow(m_window);
        m_window = nullptr;
    }
    if (m_wndClass)
    {
        UnregisterClassW(MAKEINTATOM(m_wndClass), GetModuleHandleW(nullptr));
        m_wndClass = 0;
    }
}

D3D12_VIEWPORT DXWindow::GetViewport() const
{
    D3D12_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(m_width);
    vp.Height = static_cast<float>(m_height);
    // 重要修正：D3D12Ez 原版写成了 MinDepth = 1.f, MaxDepth = 0.f（写反了！）
    // 标准深度范围是近平面 0.0f -> 远平面 1.0f。
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    return vp;
}

D3D12_RECT DXWindow::GetScissorRect() const
{
    D3D12_RECT rect{};
    rect.left = 0;
    rect.top = 0;
    rect.right = static_cast<LONG>(m_width);
    rect.bottom = static_cast<LONG>(m_height);
    return rect;
}

int DXWindow::ConsumeRequestedLesson()
{
    const int lesson = m_requestedLesson;
    m_requestedLesson = 0;
    return lesson;
}

bool DXWindow::ConsumeReloadRequest()
{
    const bool req = m_reloadRequested;
    m_reloadRequested = false;
    return req;
}

bool DXWindow::ConsumeSpacePressed()
{
    const bool pressed = m_spacePressed;
    m_spacePressed = false;
    return pressed;
}

bool DXWindow::IsKeyDown(int vk) const
{
    if (vk < 0 || vk >= 256)
    {
        return false;
    }
    return m_keysDown[vk];
}

bool DXWindow::ConsumeKeyPress(int vk)
{
    if (vk < 0 || vk >= 256)
    {
        return false;
    }
    const bool pressed = m_keysPressedOnce[vk];
    m_keysPressedOnce[vk] = false;
    return pressed;
}

void DXWindow::ConsumeMouseDelta(float& outDx, float& outDy)
{
    outDx = m_mouseDeltaX;
    outDy = m_mouseDeltaY;
    m_mouseDeltaX = 0.0f;
    m_mouseDeltaY = 0.0f;
}

bool DXWindow::CreateBackBufferRTVs()
{
    auto* device = DXContext::Get().GetDevice();
    for (UINT i = 0; i < FrameCount; ++i)
    {
        DX_CHECK_RET(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_buffers[i])));
        wchar_t nameBuf[64]{};
        swprintf_s(nameBuf, L"DXWindow_BackBuffer_%u", i);
        DXHelper::SetDebugName(m_buffers[i].Get(), nameBuf);
        // 第三个参数 pDesc 传 nullptr，表示直接使用 BackBuffer 自身格式（R8G8B8A8_UNORM）
        device->CreateRenderTargetView(m_buffers[i].Get(), nullptr, m_rtvHandles[i]);
    }
    return true;
}

void DXWindow::ReleaseBackBufferRTVs()
{
    for (UINT i = 0; i < FrameCount; ++i)
    {
        m_buffers[i].Reset();
    }
}

LRESULT CALLBACK DXWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    DXWindow& self = Get();
    switch (msg)
    {
    case WM_KEYDOWN:
        if (wParam < 256)
        {
            self.m_keysDown[wParam] = true;
        }
        // 忽略长按重复触发（bit 30 表示按键此前已处于按下状态）
        if ((lParam & (1 << 30)) == 0)
        {
            if (wParam < 256)
            {
                self.m_keysPressedOnce[wParam] = true;
            }
            if (wParam >= '1' && wParam <= '8')
            {
                self.m_requestedLesson = static_cast<int>(wParam - '0');
            }
            else if (wParam >= VK_NUMPAD1 && wParam <= VK_NUMPAD8)
            {
                self.m_requestedLesson = static_cast<int>(wParam - VK_NUMPAD0);
            }
            else if (wParam == 'R')
            {
                self.m_reloadRequested = true;
            }
            else if (wParam == VK_SPACE)
            {
                self.m_spacePressed = true;
            }
            else if (wParam == VK_F11)
            {
                self.SetFullscreen(!self.IsFullscreen());
            }
            else if (wParam == VK_ESCAPE)
            {
                self.m_shouldClose = true;
            }
        }
        return 0;

    case WM_KEYUP:
        if (wParam < 256)
        {
            self.m_keysDown[wParam] = false;
        }
        return 0;

    case WM_KILLFOCUS:
        // 窗口失焦时清空按键状态，防止 Alt+Tab 切回来后角色/相机一直卡在移动状态
        std::memset(self.m_keysDown, 0, sizeof(self.m_keysDown));
        std::memset(self.m_keysPressedOnce, 0, sizeof(self.m_keysPressedOnce));
        if (self.m_rightMouseDown)
        {
            self.m_rightMouseDown = false;
            ReleaseCapture();
        }
        return 0;

    case WM_RBUTTONDOWN:
        self.m_rightMouseDown = true;
        self.m_lastMouseX = GET_X_LPARAM(lParam);
        self.m_lastMouseY = GET_Y_LPARAM(lParam);
        SetCapture(hwnd);
        return 0;

    case WM_RBUTTONUP:
        self.m_rightMouseDown = false;
        ReleaseCapture();
        return 0;

    case WM_MOUSEMOVE:
        if (self.m_rightMouseDown)
        {
            const int curX = GET_X_LPARAM(lParam);
            const int curY = GET_Y_LPARAM(lParam);
            self.m_mouseDeltaX += static_cast<float>(curX - self.m_lastMouseX);
            self.m_mouseDeltaY += static_cast<float>(curY - self.m_lastMouseY);
            self.m_lastMouseX = curX;
            self.m_lastMouseY = curY;
        }
        return 0;

    case WM_SIZE:
    {
        const UINT newW = LOWORD(lParam);
        const UINT newH = HIWORD(lParam);
        if (wParam == SIZE_MINIMIZED || newW == 0 || newH == 0)
        {
            self.m_isMinimized = true;
            self.m_shouldResize = false;
        }
        else
        {
            self.m_isMinimized = false;
            if (newW != self.m_width || newH != self.m_height)
            {
                self.m_pendingWidth = newW;
                self.m_pendingHeight = newH;
                self.m_shouldResize = true;
            }
        }
        return 0;
    }

    case WM_CLOSE:
        self.m_shouldClose = true;
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
