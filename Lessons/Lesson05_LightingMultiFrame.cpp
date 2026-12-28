#include <Lessons/Lesson05_LightingMultiFrame.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ShaderHelper.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    struct Vertex
    {
        DirectX::XMFLOAT3 position;
        DirectX::XMFLOAT3 normal;
    };
}

bool Lesson05_LightingMultiFrame::Init()
{
    m_time = 0.0f;
    m_lightAngle = 0.6f;
    m_paused = false;
    m_enableSpecular = true;
    m_rotateLight = true;
    m_fenceCounter = 0;

    if (!CreatePipeline())
    {
        return false;
    }
    if (!CreateCubeGeometry())
    {
        return false;
    }
    if (!CreateFrameResources())
    {
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
    dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvHeapDesc.NumDescriptors = 1;
    dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    DX_CHECK_RET(DXContext::Get().GetDevice()->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)));
    DXHelper::SetDebugName(m_dsvHeap.Get(), L"Lesson05_DSVHeap");

    return CreateDepthBuffer(DXWindow::Get().GetWidth(), DXWindow::Get().GetHeight());
}

void Lesson05_LightingMultiFrame::Shutdown()
{
    // 必须等两帧的 GPU 命令都彻底完成，才能安全 Unmap 并释放 FrameResources！
    WaitForAllFrames();

    for (UINT i = 0; i < kFrameCount; ++i)
    {
        if (m_frames[i].passCB && m_frames[i].mappedPassCB)
        {
            m_frames[i].passCB->Unmap(0, nullptr);
            m_frames[i].mappedPassCB = nullptr;
        }
        if (m_frames[i].objectCB && m_frames[i].mappedObjectCB)
        {
            m_frames[i].objectCB->Unmap(0, nullptr);
            m_frames[i].mappedObjectCB = nullptr;
        }
        m_frames[i].objectCB.Reset();
        m_frames[i].passCB.Reset();
        m_frames[i].cmdAllocator.Reset();
        m_frames[i].fenceValue = 0;
    }

    m_cmdList.Reset();
    if (m_fenceEvent)
    {
        CloseHandle(m_fenceEvent);
        m_fenceEvent = nullptr;
    }
    m_fence.Reset();

    m_depthBuffer.Reset();
    m_dsvHeap.Reset();
    m_indexBuffer.Reset();
    m_vertexBuffer.Reset();
    m_pipelineState.Reset();
    m_rootSignature.Reset();
}

void Lesson05_LightingMultiFrame::OnResize(UINT width, UINT height)
{
    WaitForAllFrames();
    CreateDepthBuffer(width, height);
}

void Lesson05_LightingMultiFrame::Update(float dt)
{
    if (!m_paused)
    {
        m_time += dt;
        if (m_rotateLight)
        {
            m_lightAngle += dt * 0.8f;
        }
    }
    if (DXWindow::Get().ConsumeKeyPress('T'))
    {
        m_enableSpecular = !m_enableSpecular;
    }
    if (DXWindow::Get().ConsumeKeyPress('F'))
    {
        m_rotateLight = !m_rotateLight;
    }
}

void Lesson05_LightingMultiFrame::Render(ID3D12GraphicsCommandList* cmdList)
{
    // 本课重写了 UsesCustomFrameLoop() == true，实际渲染在 RenderCustomFrame() 中完成。
    (void)cmdList;
}

void Lesson05_LightingMultiFrame::RenderCustomFrame()
{
    // 1. 选择与当前后备缓冲编号对应的 FrameResource 槽位（0 或 1）
    const UINT backBufferIdx = DXWindow::Get().GetCurrentBackBufferIndex();
    FrameResource& frame = m_frames[backBufferIdx % kFrameCount];

    // 2. 【核心：按帧非阻塞等待】
    //    如果 GPU 还没跑完“上一轮使用这个槽位的那一帧”，才等待它完成；
    //    如果 GPU 正在跑“另一个槽位”的那一帧，这里不会卡住，CPU 和 GPU 实现真正的并行！
    WaitForFenceValue(frame.fenceValue);

    // 3. 安全更新当前槽位专属的 PassConstants 与 ObjectConstants（绝不会覆盖另一帧正在读的内存！）
    using namespace DirectX;
    const XMVECTOR eyePos = XMVectorSet(0.0f, 4.6f, -8.2f, 1.0f);
    const XMVECTOR target = XMVectorSet(0.0f, 0.35f, 0.0f, 1.0f);
    const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMMATRIX view = XMMatrixLookAtLH(eyePos, target, up);
    const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PIDIV4, DXWindow::Get().GetAspectRatio(), 0.1f, 100.0f);

    PassConstants passData{};
    XMStoreFloat4x4(&passData.viewProj, XMMatrixTranspose(view * proj));
    XMStoreFloat3(&passData.eyePosW, eyePos);
    passData.enableSpecular = m_enableSpecular ? 1.0f : 0.0f;
    // 指向光源的单位方向向量（在 XZ 平面旋转，保持斜上方照明）
    const XMVECTOR lightDir = XMVector3Normalize(XMVectorSet(
        std::cosf(m_lightAngle) * 0.85f,
        0.75f,
        std::sinf(m_lightAngle) * 0.85f,
        0.0f
    ));
    XMStoreFloat3(&passData.lightDirW, lightDir);
    passData.lightColor = XMFLOAT4(1.0f, 0.96f, 0.88f, 1.0f);
    passData.ambientColor = XMFLOAT4(0.16f, 0.20f, 0.28f, 1.0f);
    std::memcpy(frame.mappedPassCB, &passData, sizeof(PassConstants));

    // 计算 6 个物体的变换与材质参数
    auto writeObject = [&](UINT idx, const XMMATRIX& world, const XMFLOAT4& albedo, float shininess)
    {
        ObjectConstants obj{};
        XMStoreFloat4x4(&obj.world, XMMatrixTranspose(world));
        // 法线矩阵 = 世界矩阵逆转置（消除非均匀缩放如扁平地板对法线方向造成的畸变）
        XMMATRIX inv = XMMatrixInverse(nullptr, world);
        XMStoreFloat4x4(&obj.worldInvTranspose, XMMatrixTranspose(XMMatrixTranspose(inv)));
        obj.albedo = albedo;
        obj.shininess = shininess;
        frame.mappedObjectCB[idx] = obj;
    };

    // 物体 0：宽大扁平地板
    writeObject(
        0,
        XMMatrixScaling(5.8f, 0.18f, 5.8f) * XMMatrixTranslation(0.0f, -1.2f, 0.0f),
        XMFLOAT4(0.42f, 0.46f, 0.54f, 1.0f),
        12.0f
    );
    // 物体 1：中心主立方体（高光泽陶瓷感）
    writeObject(
        1,
        XMMatrixScaling(1.05f, 1.05f, 1.05f)
            * XMMatrixRotationX(m_time * 0.45f)
            * XMMatrixRotationY(m_time * 0.85f)
            * XMMatrixTranslation(0.0f, 0.7f, 0.0f),
        XMFLOAT4(0.92f, 0.42f, 0.36f, 1.0f),
        64.0f
    );
    // 物体 2~5：四个环绕轨道卫星立方体（不同颜色与高光锐度）
    const XMFLOAT4 orbitColors[4] =
    {
        { 0.28f, 0.78f, 0.92f, 1.0f },
        { 0.38f, 0.88f, 0.52f, 1.0f },
        { 0.96f, 0.78f, 0.26f, 1.0f },
        { 0.76f, 0.50f, 0.96f, 1.0f },
    };
    const float orbitShininess[4] = { 96.0f, 32.0f, 128.0f, 8.0f };
    for (UINT i = 0; i < 4; ++i)
    {
        const float orbitAngle = m_time * 0.9f + static_cast<float>(i) * XM_PIDIV2;
        const float radius = 3.2f;
        const float yBob = 0.55f + 0.45f * std::sinf(m_time * 2.0f + static_cast<float>(i) * 1.57f);
        const XMMATRIX world = XMMatrixScaling(0.55f, 0.55f, 0.55f)
            * XMMatrixRotationY(-orbitAngle * 1.5f)
            * XMMatrixRotationZ(orbitAngle * 0.7f)
            * XMMatrixTranslation(std::cosf(orbitAngle) * radius, yBob, std::sinf(orbitAngle) * radius);
        writeObject(2 + i, world, orbitColors[i], orbitShininess[i]);
    }

    // 4. 重置本帧专属的 CommandAllocator 和复用的 CommandList
    if (!DXHelper::CheckHR(frame.cmdAllocator->Reset(), "frame.cmdAllocator->Reset()", __FILE__, __LINE__))
    {
        return;
    }
    if (!DXHelper::CheckHR(m_cmdList->Reset(frame.cmdAllocator.Get(), m_pipelineState.Get()), "m_cmdList->Reset()", __FILE__, __LINE__))
    {
        return;
    }

    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    const D3D12_RESOURCE_BARRIER toRT = DXHelper::MakeTransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    m_cmdList->ResourceBarrier(1, &toRT);

    const float clearColor[4] = { 0.06f, 0.08f, 0.13f, 1.0f };
    m_cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    m_cmdList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    m_cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

    m_cmdList->SetGraphicsRootSignature(m_rootSignature.Get());
    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    m_cmdList->RSSetViewports(1, &vp);
    m_cmdList->RSSetScissorRects(1, &scissor);

    m_cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    m_cmdList->IASetIndexBuffer(&m_ibView);

    // 绑定每帧全局 PassConstants (b0) —— 只需绑一次！
    m_cmdList->SetGraphicsRootConstantBufferView(0, frame.passCB->GetGPUVirtualAddress());

    // 循环绘制 6 个物体：只用 GPU 虚拟地址偏移切换 b1，零描述符堆切换开销！
    const D3D12_GPU_VIRTUAL_ADDRESS objBaseAddr = frame.objectCB->GetGPUVirtualAddress();
    for (UINT i = 0; i < kObjectCount; ++i)
    {
        const D3D12_GPU_VIRTUAL_ADDRESS objAddr = objBaseAddr + static_cast<UINT64>(i) * sizeof(ObjectConstants);
        m_cmdList->SetGraphicsRootConstantBufferView(1, objAddr);
        m_cmdList->DrawIndexedInstanced(36, 1, 0, 0, 0);
    }

    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    m_cmdList->ResourceBarrier(1, &toPresent);

    if (!DXHelper::CheckHR(m_cmdList->Close(), "m_cmdList->Close()", __FILE__, __LINE__))
    {
        return;
    }

    // 5. 提交本帧命令 -> Present -> 只“插路牌”不阻塞等待！
    ID3D12CommandQueue* queue = DXContext::Get().GetCommandQueue();
    ID3D12CommandList* cmdLists[] = { m_cmdList.Get() };
    queue->ExecuteCommandLists(1, cmdLists);

    DXWindow::Get().Present();

    // 标记当前槽位的 Fence 值，下一轮再轮到它时才会检查 GPU 是否已完成
    frame.fenceValue = ++m_fenceCounter;
    DXHelper::CheckHR(queue->Signal(m_fence.Get(), frame.fenceValue), "queue->Signal()", __FILE__, __LINE__);
}

bool Lesson05_LightingMultiFrame::CreatePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    // RootSignature: 2 个 Root CBV（b0 = PassConstants, b1 = ObjectConstants）
    D3D12_ROOT_PARAMETER rootParams[2]{};
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[0].Descriptor.ShaderRegister = 0; // b0
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[1].Descriptor.ShaderRegister = 1; // b1
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = _countof(rootParams);
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serializedRootSig;
    ComPtr<ID3DBlob> errorBlob;
    const HRESULT serHr = D3D12SerializeRootSignature(
        &rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());
    if (FAILED(serHr))
    {
        if (errorBlob)
        {
            OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
        }
        return DXHelper::CheckHR(serHr, "D3D12SerializeRootSignature", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(
        0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature)));
    DXHelper::SetDebugName(m_rootSignature.Get(), L"Lesson05_RootSig");

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/05_Lighting/BlinnPhong.hlsl", "VSMain", "vs_5_1", vsBlob))
    {
        return false;
    }
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/05_Lighting/BlinnPhong.hlsl", "PSMain", "ps_5_1", psBlob))
    {
        return false;
    }

    const D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.InputLayout = { inputLayout, _countof(inputLayout) };
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    psoDesc.RasterizerState.FrontCounterClockwise = FALSE;
    psoDesc.RasterizerState.DepthClipEnable = TRUE;
    psoDesc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.DepthStencilState.DepthEnable = TRUE;
    psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;

    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pipelineState)));
    DXHelper::SetDebugName(m_pipelineState.Get(), L"Lesson05_PSO");
    return true;
}

bool Lesson05_LightingMultiFrame::CreateCubeGeometry()
{
    auto* device = DXContext::Get().GetDevice();

    // 24 个顶点（每个面独立法线，保证棱角分明的硬表面光照）
    const Vertex vertices[] =
    {
        // 前 (-Z)
        { { -1, -1, -1 }, {  0,  0, -1 } }, { { -1,  1, -1 }, {  0,  0, -1 } },
        { {  1,  1, -1 }, {  0,  0, -1 } }, { {  1, -1, -1 }, {  0,  0, -1 } },
        // 后 (+Z)
        { {  1, -1,  1 }, {  0,  0,  1 } }, { {  1,  1,  1 }, {  0,  0,  1 } },
        { { -1,  1,  1 }, {  0,  0,  1 } }, { { -1, -1,  1 }, {  0,  0,  1 } },
        // 左 (-X)
        { { -1, -1,  1 }, { -1,  0,  0 } }, { { -1,  1,  1 }, { -1,  0,  0 } },
        { { -1,  1, -1 }, { -1,  0,  0 } }, { { -1, -1, -1 }, { -1,  0,  0 } },
        // 右 (+X)
        { {  1, -1, -1 }, {  1,  0,  0 } }, { {  1,  1, -1 }, {  1,  0,  0 } },
        { {  1,  1,  1 }, {  1,  0,  0 } }, { {  1, -1,  1 }, {  1,  0,  0 } },
        // 顶 (+Y)
        { { -1,  1, -1 }, {  0,  1,  0 } }, { { -1,  1,  1 }, {  0,  1,  0 } },
        { {  1,  1,  1 }, {  0,  1,  0 } }, { {  1,  1, -1 }, {  0,  1,  0 } },
        // 底 (-Y)
        { { -1, -1,  1 }, {  0, -1,  0 } }, { { -1, -1, -1 }, {  0, -1,  0 } },
        { {  1, -1, -1 }, {  0, -1,  0 } }, { {  1, -1,  1 }, {  0, -1,  0 } },
    };

    const uint16_t indices[] =
    {
         0,  1,  2,   0,  2,  3,
         4,  5,  6,   4,  6,  7,
         8,  9, 10,   8, 10, 11,
        12, 13, 14,  12, 14, 15,
        16, 17, 18,  16, 18, 19,
        20, 21, 22,  20, 22, 23,
    };

    const UINT64 vbSize = sizeof(vertices);
    const UINT64 ibSize = sizeof(indices);
    const UINT64 ibOffset = DXHelper::AlignUp(vbSize, 16);

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_RESOURCE_DESC vbDesc = DXHelper::MakeBufferDesc(vbSize);
    const D3D12_RESOURCE_DESC ibDesc = DXHelper::MakeBufferDesc(ibSize);

    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &vbDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_vertexBuffer)));
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson05_CubeVB");
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_indexBuffer)));
    DXHelper::SetDebugName(m_indexBuffer.Get(), L"Lesson05_CubeIB");

    ComPtr<ID3D12Resource> uploadBuffer;
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC uploadDesc = DXHelper::MakeBufferDesc(ibOffset + ibSize);
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &uploadDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&uploadBuffer)));

    uint8_t* mapped = nullptr;
    const D3D12_RANGE readRange{ 0, 0 };
    DX_CHECK_RET(uploadBuffer->Map(0, &readRange, reinterpret_cast<void**>(&mapped)));
    std::memcpy(mapped, vertices, vbSize);
    std::memcpy(mapped + ibOffset, indices, ibSize);
    uploadBuffer->Unmap(0, nullptr);

    ID3D12GraphicsCommandList* cmdList = DXContext::Get().BeginCommandList();
    if (!cmdList)
    {
        return false;
    }
    cmdList->CopyBufferRegion(m_vertexBuffer.Get(), 0, uploadBuffer.Get(), 0, vbSize);
    cmdList->CopyBufferRegion(m_indexBuffer.Get(), 0, uploadBuffer.Get(), ibOffset, ibSize);

    const D3D12_RESOURCE_BARRIER barriers[2] =
    {
        DXHelper::MakeTransitionBarrier(
            m_vertexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
        DXHelper::MakeTransitionBarrier(
            m_indexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER),
    };
    cmdList->ResourceBarrier(2, barriers);
    DXContext::Get().ExecuteCommandListAndWait();

    m_vbView = { m_vertexBuffer->GetGPUVirtualAddress(), static_cast<UINT>(vbSize), sizeof(Vertex) };
    m_ibView = { m_indexBuffer->GetGPUVirtualAddress(), static_cast<UINT>(ibSize), DXGI_FORMAT_R16_UINT };
    return true;
}

bool Lesson05_LightingMultiFrame::CreateFrameResources()
{
    auto* device = DXContext::Get().GetDevice();

    // 专属 Fence 与 Event，用来跟踪每一帧的完成进度
    DX_CHECK_RET(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
    DXHelper::SetDebugName(m_fence.Get(), L"Lesson05_AsyncFence");
    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent)
    {
        return false;
    }

    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC passCbDesc = DXHelper::MakeBufferDesc(sizeof(PassConstants));
    const D3D12_RESOURCE_DESC objCbDesc = DXHelper::MakeBufferDesc(sizeof(ObjectConstants) * kObjectCount);
    const D3D12_RANGE readRange{ 0, 0 };

    for (UINT i = 0; i < kFrameCount; ++i)
    {
        wchar_t nameBuf[64]{};

        // 每帧独立 CommandAllocator
        DX_CHECK_RET(device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_frames[i].cmdAllocator)));
        swprintf_s(nameBuf, L"Lesson05_FrameAllocator_%u", i);
        DXHelper::SetDebugName(m_frames[i].cmdAllocator.Get(), nameBuf);

        // 每帧独立 PassCB（持久映射）
        DX_CHECK_RET(device->CreateCommittedResource(
            &uploadHeap, D3D12_HEAP_FLAG_NONE, &passCbDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_frames[i].passCB)));
        swprintf_s(nameBuf, L"Lesson05_PassCB_%u", i);
        DXHelper::SetDebugName(m_frames[i].passCB.Get(), nameBuf);
        DX_CHECK_RET(m_frames[i].passCB->Map(0, &readRange, reinterpret_cast<void**>(&m_frames[i].mappedPassCB)));

        // 每帧独立 ObjectCB 数组（6 个物体连排，每个严格 256B 对齐，持久映射）
        DX_CHECK_RET(device->CreateCommittedResource(
            &uploadHeap, D3D12_HEAP_FLAG_NONE, &objCbDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_frames[i].objectCB)));
        swprintf_s(nameBuf, L"Lesson05_ObjectCB_%u", i);
        DXHelper::SetDebugName(m_frames[i].objectCB.Get(), nameBuf);
        DX_CHECK_RET(m_frames[i].objectCB->Map(0, &readRange, reinterpret_cast<void**>(&m_frames[i].mappedObjectCB)));

        m_frames[i].fenceValue = 0;
    }

    // 单个 CommandList 可以每帧复用（只需 Reset 时绑上当前空闲槽位的 Allocator！）
    DX_CHECK_RET(device->CreateCommandList(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_frames[0].cmdAllocator.Get(), nullptr, IID_PPV_ARGS(&m_cmdList)));
    DXHelper::SetDebugName(m_cmdList.Get(), L"Lesson05_CmdList");
    DX_CHECK_RET(m_cmdList->Close());
    return true;
}

bool Lesson05_LightingMultiFrame::CreateDepthBuffer(UINT width, UINT height)
{
    if (width == 0 || height == 0 || !m_dsvHeap)
    {
        return false;
    }
    auto* device = DXContext::Get().GetDevice();
    m_depthBuffer.Reset();

    D3D12_RESOURCE_DESC depthDesc{};
    depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.DepthOrArraySize = 1;
    depthDesc.MipLevels = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE optClear{};
    optClear.Format = DXGI_FORMAT_D32_FLOAT;
    optClear.DepthStencil.Depth = 1.0f;

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &depthDesc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &optClear, IID_PPV_ARGS(&m_depthBuffer)));
    DXHelper::SetDebugName(m_depthBuffer.Get(), L"Lesson05_DepthBuffer");

    device->CreateDepthStencilView(m_depthBuffer.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    return true;
}

void Lesson05_LightingMultiFrame::WaitForFenceValue(UINT64 targetValue)
{
    if (targetValue == 0 || !m_fence || !m_fenceEvent)
    {
        return;
    }
    if (m_fence->GetCompletedValue() < targetValue)
    {
        if (DXHelper::CheckHR(m_fence->SetEventOnCompletion(targetValue, m_fenceEvent), "m_fence->SetEventOnCompletion()", __FILE__, __LINE__))
        {
            if (WaitForSingleObject(m_fenceEvent, 20000) != WAIT_OBJECT_0)
            {
                std::fputs("[Lesson05] 等待异步帧 Fence 超时！\n", stderr);
                std::exit(-1);
            }
        }
    }
}

void Lesson05_LightingMultiFrame::WaitForAllFrames()
{
    if (!m_fence)
    {
        return;
    }
    UINT64 maxFence = 0;
    for (UINT i = 0; i < kFrameCount; ++i)
    {
        if (m_frames[i].fenceValue > maxFence)
        {
            maxFence = m_frames[i].fenceValue;
        }
    }
    WaitForFenceValue(maxFence);
}
