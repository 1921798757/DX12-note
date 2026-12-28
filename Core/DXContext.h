#pragma once

#include <Core/WinInclude.h>

// ============================================================================
// Core/DXContext.h —— D3D12 最小核心上下文（设备、队列、命令列表、围栏同步）
// ----------------------------------------------------------------------------
// 【DX11 -> DX12 核心思维转换】
//   - ID3D12Device            ≈ ID3D11Device（资源工厂，负责创建 Buffer/Texture/PSO/Heap）
//   - ID3D12CommandQueue      ≈ GPU 任务队列入口（DX11 把它藏在驱动内部了）
//   - ID3D12CommandAllocator  ≈ 存放 GPU 命令字节码的内存池
//   - ID3D12GraphicsCommandList ≈ “写命令的笔”（类似 DX11 DeferredContext，但不会立即执行！）
//   - ID3D12Fence             ≈ CPU 与 GPU 之间的“进度条/路牌”，用来判断 GPU 跑完哪一批命令
//
// 【重要教学说明（关于同步刷新）】
//   在 Lesson 01~04 中，为了让你先专心吃透“管线/描述符/纹理/3D深度”，
//   主循环每帧调用 ExecuteCommandListAndWait()（提交后立刻等 GPU 干完）。
//   这样最不容易出同步 Bug，也最适合做单次资源上传（Upload -> Default）。
//   从 Lesson 05 开始，我们会去掉每帧强制等待，引入真实的双帧并行 FrameResources！
// ============================================================================
class DXContext
{
public:
    bool Init();
    void Shutdown();

    // 重置命令分配器与命令列表，开始录制新的一批 GPU 命令
    ID3D12GraphicsCommandList* BeginCommandList();

    // 关闭命令列表 -> 提交到 CommandQueue -> 等待 GPU 全部执行完毕
    // （适合：初始化阶段的一次性资源上传、以及 Lesson 01~04 的简化主循环）
    void ExecuteCommandListAndWait();

    // 向 CommandQueue 插入一个递增的 Fence 信号，并阻塞等待 GPU 达到该值
    void SignalAndWait();

    // 语义别名：清空 GPU 队列（在切换课程、Resize 交换链、退出程序前必须调用！）
    void FlushGPU() { SignalAndWait(); }

    IDXGIFactory6* GetFactory() const { return m_dxgiFactory.Get(); }
    ID3D12Device* GetDevice() const { return m_device.Get(); }
    ID3D12CommandQueue* GetCommandQueue() const { return m_cmdQueue.Get(); }

    // 单例接口
    DXContext(const DXContext&) = delete;
    DXContext& operator=(const DXContext&) = delete;

    static DXContext& Get()
    {
        static DXContext instance;
        return instance;
    }

private:
    DXContext() = default;

private:
    ComPtr<IDXGIFactory6> m_dxgiFactory;
    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12CommandQueue> m_cmdQueue;

    // 共享的“单分配器 + 单命令列表”，供初始化上传与 Lesson 01~04 使用
    ComPtr<ID3D12CommandAllocator> m_cmdAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_cmdList;

    // CPU-GPU 同步原语
    ComPtr<ID3D12Fence> m_fence;
    UINT64 m_fenceValue = 0;
    HANDLE m_fenceEvent = nullptr;
};
