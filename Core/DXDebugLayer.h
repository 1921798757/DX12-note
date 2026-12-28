#pragma once

#include <Core/WinInclude.h>

// ============================================================================
// Core/DXDebugLayer.h —— D3D12 调试层与 DXGI 对象泄漏报告
// ----------------------------------------------------------------------------
// 【DX11 -> DX12 对照】
//   - DX11：创建 Device 时传 D3D11_CREATE_DEVICE_DEBUG 标志即可开启调试输出。
//   - DX12：必须在创建 ID3D12Device **之前**单独调用 D3D12GetDebugInterface 开启！
//           （如果在创建 Device 之后才开启，当前设备会直接被移除/失效）
//   - 调试层会帮你抓出 90% 的新手错误：状态屏障写错、描述符类型不匹配、
//     释放了 GPU 还在使用的资源、忘记 Unmap / Close、CBV 未按 256B 对齐等。
// ============================================================================
class DXDebugLayer
{
public:
    bool Init();
    void Shutdown();

    // 单例接口
    DXDebugLayer(const DXDebugLayer&) = delete;
    DXDebugLayer& operator=(const DXDebugLayer&) = delete;

    static DXDebugLayer& Get()
    {
        static DXDebugLayer instance;
        return instance;
    }

private:
    DXDebugLayer() = default;

private:
#ifdef _DEBUG
    ComPtr<ID3D12Debug> m_d3d12Debug;
    ComPtr<IDXGIDebug1> m_dxgiDebug;
#endif
};
