#include <Lessons/Lesson08_InstancingCamera.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ShaderHelper.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace
{
    struct Vertex
    {
        DirectX::XMFLOAT3 position;
        DirectX::XMFLOAT3 normal;
    };
}

void Lesson08_InstancingCamera::ResetCamera()
{
    m_camPos = DirectX::XMFLOAT3(0.0f, 13.0f, -28.0f);
    m_yaw = 0.0f;
    m_pitch = 0.36f; // 轻微俯视整个 400 立方体场景
}

bool Lesson08_InstancingCamera::Init()
{
    m_time = 0.0f;
    m_paused = false;
    m_formation = 0;
    ResetCamera();

    if (!CreatePipeline())
    {
        return false;
    }
    if (!CreateCubeGeometry())
    {
        return false;
    }
    if (!CreateBuffers())
    {
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
    dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvDesc.NumDescriptors = 1;
    DX_CHECK_RET(DXContext::Get().GetDevice()->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&m_dsvHeap)));
    DXHelper::SetDebugName(m_dsvHeap.Get(), L"Lesson08_DSVHeap");

    return CreateDepthBuffer(DXWindow::Get().GetWidth(), DXWindow::Get().GetHeight());
}

void Lesson08_InstancingCamera::Shutdown()
{
    if (m_instanceBuffer && m_mappedInstances)
    {
        m_instanceBuffer->Unmap(0, nullptr);
        m_mappedInstances = nullptr;
    }
    if (m_passCB && m_mappedPassCB)
    {
        m_passCB->Unmap(0, nullptr);
        m_mappedPassCB = nullptr;
    }

    m_depthBuffer.Reset();
    m_dsvHeap.Reset();
    m_instanceBuffer.Reset();
    m_passCB.Reset();
    m_indexBuffer.Reset();
    m_vertexBuffer.Reset();
    m_pipelineState.Reset();
    m_rootSignature.Reset();
}

void Lesson08_InstancingCamera::OnResize(UINT width, UINT height)
{
    CreateDepthBuffer(width, height);
}

void Lesson08_InstancingCamera::Update(float dt)
{
    using namespace DirectX;
    DXWindow& win = DXWindow::Get();

    if (!m_paused)
    {
        m_time += dt;
    }
    if (win.ConsumeKeyPress('F'))
    {
        m_formation = (m_formation + 1) % 2;
    }
    if (win.ConsumeKeyPress('C'))
    {
        ResetCamera();
    }

    // 1. 鼠标右键拖动旋转视角
    float mouseDx = 0.0f;
    float mouseDy = 0.0f;
    win.ConsumeMouseDelta(mouseDx, mouseDy);
    if (win.IsRightMouseDown())
    {
        constexpr float kLookSensitivity = 0.0045f;
        m_yaw += mouseDx * kLookSensitivity;
        m_pitch += mouseDy * kLookSensitivity;
        m_pitch = std::clamp(m_pitch, -1.48f, 1.48f); // 约 ±85°，防止万向锁翻车
    }

    // 2. 由 yaw/pitch 构造相机前向、右向、上向基向量（左手系）
    const float cosPitch = std::cosf(m_pitch);
    const XMVECTOR forward = XMVector3Normalize(XMVectorSet(
        std::sinf(m_yaw) * cosPitch,
        -std::sinf(m_pitch),
        std::cosf(m_yaw) * cosPitch,
        0.0f
    ));
    const XMVECTOR worldUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMVECTOR right = XMVector3Normalize(XMVector3Cross(worldUp, forward));

    // 3. WASD / E Q / Shift 自由移动
    float moveSpeed = win.IsKeyDown(VK_SHIFT) ? 32.0f : 14.0f;
    XMVECTOR move = XMVectorZero();
    if (win.IsKeyDown('W')) move = XMVectorAdd(move, forward);
    if (win.IsKeyDown('S')) move = XMVectorSubtract(move, forward);
    if (win.IsKeyDown('D')) move = XMVectorAdd(move, right);
    if (win.IsKeyDown('A')) move = XMVectorSubtract(move, right);
    if (win.IsKeyDown('E')) move = XMVectorAdd(move, worldUp);
    if (win.IsKeyDown('Q')) move = XMVectorSubtract(move, worldUp);

    XMVECTOR pos = XMLoadFloat3(&m_camPos);
    if (XMVectorGetX(XMVector3LengthSq(move)) > 0.0001f)
    {
        pos = XMVectorAdd(pos, XMVectorScale(XMVector3Normalize(move), moveSpeed * dt));
        XMStoreFloat3(&m_camPos, pos);
    }

    // 4. 更新 PassConstants (b0)
    const XMMATRIX view = XMMatrixLookToLH(pos, forward, worldUp);
    const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PIDIV4, win.GetAspectRatio(), 0.2f, 250.0f);

    PassConstants passData{};
    XMStoreFloat4x4(&passData.viewProj, XMMatrixTranspose(view * proj));
    const XMVECTOR lightDir = XMVector3Normalize(XMVectorSet(0.55f, 0.80f, -0.45f, 0.0f));
    XMStoreFloat4(&passData.lightDirW, lightDir);
    passData.fogColor = XMFLOAT4(0.06f, 0.08f, 0.14f, 1.0f);
    std::memcpy(m_mappedPassCB, &passData, sizeof(PassConstants));

    // 5. 更新 400 个实例的 World 矩阵与渐变色（写入 StructuredBuffer）
    if (m_formation == 0)
    {
        // 队形 0：行星环星系（多圈错落旋转的立方体环带）
        for (UINT i = 0; i < kInstanceCount; ++i)
        {
            const float fi = static_cast<float>(i);
            const UINT ring = i % 5;
            const float t = fi / static_cast<float>(kInstanceCount);
            const float radius = 6.5f + static_cast<float>(ring) * 3.8f + std::sinf(fi * 1.7f) * 1.1f;
            const float speed = 0.45f - static_cast<float>(ring) * 0.065f;
            const float angle = t * XM_2PI * 5.0f + m_time * speed;
            const float y = std::sinf(angle * 3.0f + fi * 0.4f) * (1.2f + static_cast<float>(ring) * 0.35f);
            const float s = 0.38f + 0.25f * std::fabsf(std::sinf(fi * 0.9f));

            const XMMATRIX world = XMMatrixScaling(s, s, s)
                * XMMatrixRotationX(m_time * 0.9f + fi * 0.1f)
                * XMMatrixRotationY(angle + m_time * 0.6f)
                * XMMatrixTranslation(std::cosf(angle) * radius, y, std::sinf(angle) * radius);

            InstanceData inst{};
            XMStoreFloat4x4(&inst.world, XMMatrixTranspose(world));
            inst.color = XMFLOAT4(
                0.55f + 0.42f * std::cosf(6.28318f * (t + 0.00f)),
                0.55f + 0.42f * std::cosf(6.28318f * (t + 0.33f)),
                0.55f + 0.42f * std::cosf(6.28318f * (t + 0.67f)),
                1.0f
            );
            m_mappedInstances[i] = inst;
        }
    }
    else
    {
        // 队形 1：20 x 20 动态正弦波浪阵列
        constexpr UINT kGrid = 20;
        for (UINT z = 0; z < kGrid; ++z)
        {
            for (UINT x = 0; x < kGrid; ++x)
            {
                const UINT idx = z * kGrid + x;
                const float fx = (static_cast<float>(x) - (kGrid - 1) * 0.5f) * 1.65f;
                const float fz = (static_cast<float>(z) - (kGrid - 1) * 0.5f) * 1.65f;
                const float dist = std::sqrtf(fx * fx + fz * fz);
                const float wave = std::sinf(dist * 0.55f - m_time * 2.8f);
                const float height = 1.6f + wave * 1.5f;

                const XMMATRIX world = XMMatrixScaling(0.55f, height, 0.55f)
                    * XMMatrixTranslation(fx, height - 1.5f, fz);

                InstanceData inst{};
                XMStoreFloat4x4(&inst.world, XMMatrixTranspose(world));
                const float c = 0.5f + 0.5f * wave;
                inst.color = XMFLOAT4(
                    0.18f + 0.78f * c,
                    0.45f + 0.38f * (1.0f - std::fabsf(c - 0.5f) * 2.0f),
                    0.95f - 0.65f * c,
                    1.0f
                );
                m_mappedInstances[idx] = inst;
            }
        }
    }
}

void Lesson08_InstancingCamera::Render(ID3D12GraphicsCommandList* cmdList)
{
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    const D3D12_RESOURCE_BARRIER toRT = DXHelper::MakeTransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    cmdList->ResourceBarrier(1, &toRT);

    const float clearColor[4] = { 0.06f, 0.08f, 0.14f, 1.0f };
    cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    cmdList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    cmdList->SetPipelineState(m_pipelineState.Get());
    cmdList->SetGraphicsRootSignature(m_rootSignature.Get());

    // 绑定 Root CBV (b0) 与 Root SRV (t0 StructuredBuffer) —— 无需任何 CBV_SRV_UAV 描述符堆！
    cmdList->SetGraphicsRootConstantBufferView(0, m_passCB->GetGPUVirtualAddress());
    cmdList->SetGraphicsRootShaderResourceView(1, m_instanceBuffer->GetGPUVirtualAddress());

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    cmdList->IASetIndexBuffer(&m_ibView);

    // 1 次 DrawCall 绘制全部 400 个独立立方体！
    cmdList->DrawIndexedInstanced(36, kInstanceCount, 0, 0, 0);

    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    cmdList->ResourceBarrier(1, &toPresent);
}

bool Lesson08_InstancingCamera::CreatePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_ROOT_PARAMETER rootParams[2]{};
    // 槽位 0：Root CBV (b0) 全局相机与灯光
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[0].Descriptor.ShaderRegister = 0; // b0
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    // 槽位 1：Root SRV (t0) StructuredBuffer<InstanceData>（直接传 Buffer GPU 地址！）
    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rootParams[1].Descriptor.ShaderRegister = 0; // t0
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = _countof(rootParams);
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> sigBlob, errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr))
    {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return DXHelper::CheckHR(hr, "D3D12SerializeRootSignature", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature)));
    DXHelper::SetDebugName(m_rootSignature.Get(), L"Lesson08_RootSig");

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/08_Instancing/InstancedCubes.hlsl", "VSMain", "vs_5_1", vsBlob)) return false;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/08_Instancing/InstancedCubes.hlsl", "PSMain", "ps_5_1", psBlob)) return false;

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
    psoDesc.RasterizerState.DepthClipEnable = TRUE;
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
    DXHelper::SetDebugName(m_pipelineState.Get(), L"Lesson08_PSO");
    return true;
}

bool Lesson08_InstancingCamera::CreateCubeGeometry()
{
    auto* device = DXContext::Get().GetDevice();

    const Vertex vertices[] =
    {
        { { -1, -1, -1 }, {  0,  0, -1 } }, { { -1,  1, -1 }, {  0,  0, -1 } },
        { {  1,  1, -1 }, {  0,  0, -1 } }, { {  1, -1, -1 }, {  0,  0, -1 } },
        { {  1, -1,  1 }, {  0,  0,  1 } }, { {  1,  1,  1 }, {  0,  0,  1 } },
        { { -1,  1,  1 }, {  0,  0,  1 } }, { { -1, -1,  1 }, {  0,  0,  1 } },
        { { -1, -1,  1 }, { -1,  0,  0 } }, { { -1,  1,  1 }, { -1,  0,  0 } },
        { { -1,  1, -1 }, { -1,  0,  0 } }, { { -1, -1, -1 }, { -1,  0,  0 } },
        { {  1, -1, -1 }, {  1,  0,  0 } }, { {  1,  1, -1 }, {  1,  0,  0 } },
        { {  1,  1,  1 }, {  1,  0,  0 } }, { {  1, -1,  1 }, {  1,  0,  0 } },
        { { -1,  1, -1 }, {  0,  1,  0 } }, { { -1,  1,  1 }, {  0,  1,  0 } },
        { {  1,  1,  1 }, {  0,  1,  0 } }, { {  1,  1, -1 }, {  0,  1,  0 } },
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
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson08_CubeVB");
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_indexBuffer)));
    DXHelper::SetDebugName(m_indexBuffer.Get(), L"Lesson08_CubeIB");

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
    if (!cmdList) return false;
    cmdList->CopyBufferRegion(m_vertexBuffer.Get(), 0, uploadBuffer.Get(), 0, vbSize);
    cmdList->CopyBufferRegion(m_indexBuffer.Get(), 0, uploadBuffer.Get(), ibOffset, ibSize);

    const D3D12_RESOURCE_BARRIER barriers[2] =
    {
        DXHelper::MakeTransitionBarrier(m_vertexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
        DXHelper::MakeTransitionBarrier(m_indexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER),
    };
    cmdList->ResourceBarrier(2, barriers);
    DXContext::Get().ExecuteCommandListAndWait();

    m_vbView = { m_vertexBuffer->GetGPUVirtualAddress(), static_cast<UINT>(vbSize), sizeof(Vertex) };
    m_ibView = { m_indexBuffer->GetGPUVirtualAddress(), static_cast<UINT>(ibSize), DXGI_FORMAT_R16_UINT };
    return true;
}

bool Lesson08_InstancingCamera::CreateBuffers()
{
    auto* device = DXContext::Get().GetDevice();
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RANGE readRange{ 0, 0 };

    // 1. PassCB (b0, 256B 对齐)
    const D3D12_RESOURCE_DESC passDesc = DXHelper::MakeBufferDesc(sizeof(PassConstants));
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &passDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_passCB)));
    DXHelper::SetDebugName(m_passCB.Get(), L"Lesson08_PassCB");
    DX_CHECK_RET(m_passCB->Map(0, &readRange, reinterpret_cast<void**>(&m_mappedPassCB)));

    // 2. StructuredBuffer<InstanceData> (t0, 400 个实例紧凑排布)
    const D3D12_RESOURCE_DESC instDesc = DXHelper::MakeBufferDesc(sizeof(InstanceData) * kInstanceCount);
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &instDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_instanceBuffer)));
    DXHelper::SetDebugName(m_instanceBuffer.Get(), L"Lesson08_InstanceBuffer");
    DX_CHECK_RET(m_instanceBuffer->Map(0, &readRange, reinterpret_cast<void**>(&m_mappedInstances)));
    return true;
}

bool Lesson08_InstancingCamera::CreateDepthBuffer(UINT width, UINT height)
{
    if (width == 0 || height == 0 || !m_dsvHeap) return false;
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
    DXHelper::SetDebugName(m_depthBuffer.Get(), L"Lesson08_DepthBuffer");

    device->CreateDepthStencilView(m_depthBuffer.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    return true;
}
