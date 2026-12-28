#pragma once

// 减少 Windows.h 引入的无用宏和头文件，加快编译速度并避免命名冲突
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

// 防止 Windows.h 定义 min / max 宏破坏 std::min / std::max
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <wrl/client.h>      // 微软官方 COM 智能指针 Microsoft::WRL::ComPtr
#include <d3d12.h>           // Direct3D 12 核心接口
#include <dxgi1_6.h>         // DXGI 1.6（枚举高性能显卡、创建交换链、Tearing 检测）
#include <d3dcompiler.h>     // 运行时 HLSL 编译（D3DCompileFromFile，SM 5.1 / FXC）
#include <DirectXMath.h>     // 与 X_Jun DX11 课程一致的左手系数学库
#include <wincodec.h>        // Windows 自带 WIC 图片解码库（零第三方依赖）

#ifdef _DEBUG
#include <d3d12sdklayers.h>  // D3D12 调试层接口（ID3D12Debug 等）
#include <dxgidebug.h>       // DXGI 对象泄漏报告（IDXGIDebug1）
#endif

// ============================================================================
// 【关于 COM 智能指针：为什么选择 Microsoft::WRL::ComPtr 而不是手搓 ComPointer？】
// ----------------------------------------------------------------------------
// 1. 与你学过的 X_Jun DX11 课程完全一致，后续看微软官方案例 / 龙书 D3D12 也能无缝衔接。
// 2. ComPtr 是微软官方维护的零开销智能指针，和手搓版本在 Release 下性能完全相同。
// 3. 很多人说“微软 ComPtr 有坑”，其实主要就是下面【一个经典的 & 运算符陷阱】：
//    - 对 ComPtr<T> ptr 取地址 `&ptr`，等价于 `ptr.ReleaseAndGetAddressOf()`！
//      它会**先释放 ptr 当前持有的对象**，再返回内部裸指针的地址。
//    - 在“创建对象”时这很方便：`device->CreateCommandQueue(&desc, IID_PPV_ARGS(&m_queue));`
//    - 但在“把已创建对象作为输入数组传给 API”时，千万不能写 `&m_srvHeap`！
//      例如 D3D12Ez 原版里写 `cmdList->SetDescriptorHeaps(1, &srvheap);`：
//      它用自研 ComPointer 时 `&` 不会 Release，所以碰巧没崩；
//      如果换成 WRL ComPtr 这么写，会当场把 srvHeap 释放成 nullptr 并崩溃！
//    - 正确写法永远是显式取出裸指针数组：
//      ```cpp
//      ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };
//      cmdList->SetDescriptorHeaps(1, heaps);
//      ```
//    - 若需要“不释放旧对象只取内部指针地址”（如输入数组），用 `ptr.GetAddressOf()`；
//      若需要“覆盖旧对象接收新接口”，用 `&ptr` 或 `ptr.ReleaseAndGetAddressOf()`。
// 记住这条规则后，ComPtr 非常安全好用。
// ============================================================================
using Microsoft::WRL::ComPtr;
