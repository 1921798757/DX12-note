#include <Core/DXContext.h>
#include <Core/DXHelper.h>

#include <cstdio>
#include <cstdlib>

bool DXContext::Init()
{
    // 1. 创建 DXGI Factory（用于枚举显卡和创建交换链）
    //    在 Debug 模式下传入 DXGI_CREATE_FACTORY_DEBUG，可获得更完整的 DXGI 调试警告
    UINT dxgiFactoryFlags = 0;
#ifdef _DEBUG
    dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
#endif
    DX_CHECK_RET(CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&m_dxgiFactory)));

    // 2. 枚举高性能硬件显卡（笔记本双显卡环境下自动优先选独显）
    ComPtr<IDXGIAdapter1> selectedAdapter;
    for (UINT idx = 0;
         m_dxgiFactory->EnumAdapterByGpuPreference(
             idx,
             DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
             IID_PPV_ARGS(&selectedAdapter)) != DXGI_ERROR_NOT_FOUND;
         ++idx)
    {
        DXGI_ADAPTER_DESC1 desc{};
        selectedAdapter->GetDesc1(&desc);

        // 跳过软件渲染适配器（WARP）
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            selectedAdapter.Reset();
            continue;
        }

        // 先做一次“试创建”（最后一个参数传 nullptr），确认它支持 D3D12 Feature Level 11.0
        if (SUCCEEDED(D3D12CreateDevice(selectedAdapter.Get(), D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device), nullptr)))
        {
            // 打印选中的 GPU 名称（转成 UTF-8 输出到控制台）
            char gpuName[256]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, gpuName, sizeof(gpuName), nullptr, nullptr);
            std::printf("[DXContext] 选中显卡: %s (显存: %.1f MB)\n",
                gpuName,
                static_cast<double>(desc.DedicatedVideoMemory) / (1024.0 * 1024.0));
            break;
        }
        selectedAdapter.Reset();
    }

    // 3. 创建 D3D12 设备（若未找到可用独显，传 nullptr 让系统回退到默认适配器）
    DX_CHECK_RET(D3D12CreateDevice(
        selectedAdapter.Get(),
        D3D_FEATURE_LEVEL_11_0,
        IID_PPV_ARGS(&m_device)
    ));
    DXHelper::SetDebugName(m_device.Get(), L"DXContext_Device");

#ifdef _DEBUG
    // 【主动报错机制：ID3D12InfoQueue 自动断点】
    // 平时如果 Debug Layer 只是往输出窗口打印一行字，新手很容易忽略掉。
    // 当你通过 Visual Studio 按 F5 调试（IsDebuggerPresent() == true）时，
    // 打开 SetBreakOnSeverity，只要写出严重的 D3D12 报错/内存损坏，程序会立刻断在出错的那一行 C++ 代码！
    // 加 IsDebuggerPresent() 判断是为了防止直接双击 exe（没有挂调试器）时触发中断崩溃。
    ComPtr<ID3D12InfoQueue> infoQueue;
    if (SUCCEEDED(m_device.As(&infoQueue)) && IsDebuggerPresent())
    {
        infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
        infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
        std::puts("[DXContext] 检测到调试器：已开启 ID3D12InfoQueue 错误自动断点");
    }
#endif

    // 4. 创建 DIRECT 类型的命令队列（图形 + 计算 + 拷贝命令都可以往里提交）
    //    进阶知识：D3D12 还有 COMPUTE（异步计算）和 COPY（专用搬运）两种队列类型。
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    queueDesc.NodeMask = 0;
    DX_CHECK_RET(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_cmdQueue)));
    DXHelper::SetDebugName(m_cmdQueue.Get(), L"DXContext_DirectQueue");

    // 5. 创建 Fence 与 Windows 事件句柄，用于让 CPU 睡眠等待 GPU 完成
    DX_CHECK_RET(m_device->CreateFence(m_fenceValue, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
    DXHelper::SetDebugName(m_fence.Get(), L"DXContext_SharedFence");
    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent)
    {
        std::fputs("[DXContext] CreateEventW 失败！\n", stderr);
        return false;
    }

    // 6. 创建命令分配器（CommandAllocator）与命令列表（CommandList）
    //    注意生命周期铁律：
    //      - Allocator 只有等 GPU 执行完它里面所有命令后才能 Reset()；
    //      - CommandList 在 Close() 并提交给 Queue 后，就可以马上 Reset() 录下一批（但仍需绑空闲 Allocator）。
    DX_CHECK_RET(m_device->CreateCommandAllocator(
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        IID_PPV_ARGS(&m_cmdAllocator)
    ));
    DXHelper::SetDebugName(m_cmdAllocator.Get(), L"DXContext_SharedCmdAllocator");

    DX_CHECK_RET(m_device->CreateCommandList(
        0,
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        m_cmdAllocator.Get(),
        nullptr, // 初始 PSO 为 nullptr，后续每课渲染前再 SetPipelineState
        IID_PPV_ARGS(&m_cmdList)
    ));
    DXHelper::SetDebugName(m_cmdList.Get(), L"DXContext_SharedCmdList");

    // CreateCommandList 刚创建完默认处于“录制中（Open）”状态，
    // 这里立刻 Close()，以便所有后续使用统一走 BeginCommandList() -> Reset() 流程。
    DX_CHECK_RET(m_cmdList->Close());

    return true;
}

void DXContext::Shutdown()
{
    // 关闭前必须确保 GPU 不再引用任何命令列表或资源
    FlushGPU();

    if (m_fenceEvent)
    {
        CloseHandle(m_fenceEvent);
        m_fenceEvent = nullptr;
    }

    // 【修正了你原项目 DXContext.cpp 的释放顺序 bug】
    // 必须严格按“创建的逆序”释放：先子对象，最后才释放 m_device 和 m_dxgiFactory！
    m_cmdList.Reset();
    m_cmdAllocator.Reset();
    m_fence.Reset();
    m_cmdQueue.Reset();
    m_device.Reset();
    m_dxgiFactory.Reset();
}

ID3D12GraphicsCommandList* DXContext::BeginCommandList()
{
    // 前提：上一次提交的命令已通过 SignalAndWait() 完成，因此重置 Allocator 是安全的。
    if (!DXHelper::CheckHR(m_cmdAllocator->Reset(), "m_cmdAllocator->Reset()", __FILE__, __LINE__))
    {
        return nullptr;
    }
    if (!DXHelper::CheckHR(m_cmdList->Reset(m_cmdAllocator.Get(), nullptr), "m_cmdList->Reset()", __FILE__, __LINE__))
    {
        return nullptr;
    }
    return m_cmdList.Get();
}

void DXContext::ExecuteCommandListAndWait()
{
    if (!DXHelper::CheckHR(m_cmdList->Close(), "m_cmdList->Close()", __FILE__, __LINE__))
    {
        return;
    }

    ID3D12CommandList* cmdLists[] = { m_cmdList.Get() };
    m_cmdQueue->ExecuteCommandLists(1, cmdLists);

    // 同步等待 GPU 完成本批命令（教学简化版；Lesson 05 会升级为异步多帧并行）
    SignalAndWait();
}

void DXContext::SignalAndWait()
{
    if (!m_cmdQueue || !m_fence || !m_fenceEvent)
    {
        return;
    }

    const UINT64 targetValue = ++m_fenceValue;
    if (!DXHelper::CheckHR(m_cmdQueue->Signal(m_fence.Get(), targetValue), "m_cmdQueue->Signal()", __FILE__, __LINE__))
    {
        return;
    }

    // 如果 GPU 当前已完成的值还没追上 targetValue，就注册事件并让 CPU 线程等待
    if (m_fence->GetCompletedValue() < targetValue)
    {
        if (DXHelper::CheckHR(
                m_fence->SetEventOnCompletion(targetValue, m_fenceEvent),
                "m_fence->SetEventOnCompletion()",
                __FILE__,
                __LINE__))
        {
            const DWORD waitRes = WaitForSingleObject(m_fenceEvent, 20000);
            if (waitRes != WAIT_OBJECT_0)
            {
                std::fputs("[DXContext] 等待 GPU Fence 超时或失败，可能发生了 GPU Hang/Device Removed！\n", stderr);
                std::exit(-1);
            }
        }
    }
}
