#include <Core/DXDebugLayer.h>

#include <cstdio>

bool DXDebugLayer::Init()
{
#ifdef _DEBUG
    // 1. 开启 D3D12 Debug Layer（必须在 D3D12CreateDevice 之前调用）
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&m_d3d12Debug))))
    {
        m_d3d12Debug->EnableDebugLayer();
        std::puts("[DXDebugLayer] 已启用 D3D12 Debug Layer（检查 VS 输出窗口获取详细验证信息）");

        // 可选：如果你排查疑难 Shader/越界 Bug，可以把下面的注释打开启用 GPU-Based Validation。
        // 注意：它会让 GPU 运行速度明显变慢，平时学习保持关闭即可。
        // ComPtr<ID3D12Debug1> debug1;
        // if (SUCCEEDED(m_d3d12Debug.As(&debug1)))
        // {
        //     debug1->SetEnableGPUBasedValidation(TRUE);
        // }
    }
    else
    {
        std::puts("[DXDebugLayer] 警告：未找到 D3D12 Debug Layer（可在 Windows 可选功能中安装“图形工具”）");
    }

    // 2. 开启 DXGI 泄漏跟踪（程序退出时检查有没有忘记释放的 COM 对象）
    if (SUCCEEDED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&m_dxgiDebug))))
    {
        m_dxgiDebug->EnableLeakTrackingForThread();
        return true;
    }
    return false;
#else
    return true;
#endif
}

void DXDebugLayer::Shutdown()
{
#ifdef _DEBUG
    if (m_dxgiDebug)
    {
        // 在 VS 的“输出 -> 调试”窗口打印仍未释放的 DXGI/D3D12 对象。
        // 如果一切释放顺序正确，退出时只应看到很少或 0 个 Live Object。
        OutputDebugStringW(L"=== DXGI 存活对象检查 (ReportLiveObjects) ===\n");
        m_dxgiDebug->ReportLiveObjects(
            DXGI_DEBUG_ALL,
            DXGI_DEBUG_RLO_FLAGS(DXGI_DEBUG_RLO_DETAIL | DXGI_DEBUG_RLO_IGNORE_INTERNAL)
        );
    }

    m_dxgiDebug.Reset();
    m_d3d12Debug.Reset();
#endif
}
