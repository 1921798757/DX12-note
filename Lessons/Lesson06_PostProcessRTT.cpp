#include <Lessons/Lesson06_PostProcessRTT.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ShaderHelper.h>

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

    const float kOffscreenClearColor[4] = { 0.08f, 0.12f, 0.20f, 1.0f };
}

std::wstring Lesson06_PostProcessRTT::GetHudStatus() const
{
    static const wchar_t* kNames[kFilterCount] =
    {
        L"[F] 滤镜: 原画",
        L"[F] 滤镜: 暖色暗角(Vignette)",
        L"[F] 滤镜: 灰度(Grayscale)",
        L"[F] 滤镜: 反相(Invert)",
        L"[F] 滤镜: Sobel 边缘检测",
    };
    return kNames[m_filterMode % kFilterCount];
}

bool Lesson06_PostProcessRTT::Init()
{
    m_time = 0.0f;
    m_paused = false;
    m_filterMode = 0;

    if (!CreateScenePipeline())
    {
        return false;
    }
    if (!CreatePostPipeline())
    {
        return false;
    }
    if (!CreateCubeGeometry())
    {
        return false;
    }
    if (!CreateConstantBuffer())
    {
        return false;
    }
    if (!CreateDescriptorHeaps())
    {
        return false;
    }

    return CreateOffscreenTargets(DXWindow::Get().GetWidth(), DXWindow::Get().GetHeight());
}

void Lesson06_PostProcessRTT::Shutdown()
{
    if (m_objectCB && m_mappedObjectCB)
    {
        m_objectCB->Unmap(0, nullptr);
        m_mappedObjectCB = nullptr;
    }

    m_depthBuffer.Reset();
    m_offscreenTex.Reset();
    m_offscreenSrvHeap.Reset();
    m_dsvHeap.Reset();
    m_offscreenRtvHeap.Reset();
    m_objectCB.Reset();
    m_indexBuffer.Reset();
    m_vertexBuffer.Reset();
    m_postPso.Reset();
    m_postRootSig.Reset();
    m_scenePso.Reset();
    m_sceneRootSig.Reset();
}

void Lesson06_PostProcessRTT::OnResize(UINT width, UINT height)
{
    // 窗口改变大小时，离屏纹理与深度缓冲都要重建（并原地更新 RTV / SRV / DSV）
    CreateOffscreenTargets(width, height);
}

void Lesson06_PostProcessRTT::Update(float dt)
{
    if (!m_paused)
    {
        m_time += dt;
    }
    if (DXWindow::Get().ConsumeKeyPress('F'))
    {
        m_filterMode = (m_filterMode + 1) % kFilterCount;
    }

    using namespace DirectX;
    const XMVECTOR eyePos = XMVectorSet(0.0f, 3.0f, -6.5f, 1.0f);
    const XMMATRIX view = XMMatrixLookAtLH(eyePos, XMVectorZero(), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PIDIV4, DXWindow::Get().GetAspectRatio(), 0.1f, 100.0f);
    const XMMATRIX viewProj = view * proj;
    const XMVECTOR lightDir = XMVector3Normalize(XMVectorSet(0.6f, 0.85f, -0.5f, 0.0f));
    XMFLOAT4 lightDirF{};
    XMStoreFloat4(&lightDirF, lightDir);

    auto writeObj = [&](UINT idx, const XMMATRIX& world, const XMFLOAT4& albedo)
    {
        ObjectConstants data{};
        XMStoreFloat4x4(&data.worldViewProj, XMMatrixTranspose(world * viewProj));
        XMMATRIX inv = XMMatrixInverse(nullptr, world);
        XMStoreFloat4x4(&data.worldInvTranspose, XMMatrixTranspose(XMMatrixTranspose(inv)));
        data.albedo = albedo;
        data.lightDirW = lightDirF;
        m_mappedObjectCB[idx] = data;
    };

    // 3 个颜色鲜明、便于观察 Sobel 边缘与灰度对比的 3D 立方体
    writeObj(0,
        XMMatrixScaling(1.25f, 1.25f, 1.25f) * XMMatrixRotationX(m_time * 0.55f) * XMMatrixRotationY(m_time * 0.85f),
        XMFLOAT4(0.95f, 0.42f, 0.32f, 1.0f));
    writeObj(1,
        XMMatrixScaling(0.8f, 0.8f, 0.8f) * XMMatrixRotationY(-m_time * 1.2f) * XMMatrixRotationZ(m_time * 0.4f)
            * XMMatrixTranslation(-2.6f, std::sinf(m_time * 1.5f) * 0.6f, 0.5f),
        XMFLOAT4(0.28f, 0.82f, 0.90f, 1.0f));
    writeObj(2,
        XMMatrixScaling(0.85f, 0.85f, 0.85f) * XMMatrixRotationX(m_time * 0.9f) * XMMatrixRotationY(m_time * 0.7f)
            * XMMatrixTranslation(2.6f, -std::sinf(m_time * 1.3f) * 0.6f, -0.4f),
        XMFLOAT4(0.96f, 0.80f, 0.25f, 1.0f));
}

void Lesson06_PostProcessRTT::Render(ID3D12GraphicsCommandList* cmdList)
{
    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();

    // ========================================================================
    // Pass 1：将 3D 场景渲染到离屏纹理 m_offscreenTex
    // ========================================================================
    const D3D12_RESOURCE_BARRIER offscreenToRT = DXHelper::MakeTransitionBarrier(
        m_offscreenTex.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmdList->ResourceBarrier(1, &offscreenToRT);

    const D3D12_CPU_DESCRIPTOR_HANDLE offscreenRtv = m_offscreenRtvHeap->GetCPUDescriptorHandleForHeapStart();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();
    cmdList->ClearRenderTargetView(offscreenRtv, kOffscreenClearColor, 0, nullptr);
    cmdList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &offscreenRtv, FALSE, &dsvHandle);

    cmdList->SetPipelineState(m_scenePso.Get());
    cmdList->SetGraphicsRootSignature(m_sceneRootSig.Get());
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    cmdList->IASetIndexBuffer(&m_ibView);

    const D3D12_GPU_VIRTUAL_ADDRESS baseAddr = m_objectCB->GetGPUVirtualAddress();
    for (UINT i = 0; i < kObjectCount; ++i)
    {
        cmdList->SetGraphicsRootConstantBufferView(0, baseAddr + static_cast<UINT64>(i) * sizeof(ObjectConstants));
        cmdList->DrawIndexedInstanced(36, 1, 0, 0, 0);
    }

    // ========================================================================
    // Pass 2：切换屏障 -> 用全屏三角形采样 m_offscreenTex 并做后处理输出到屏幕
    // ========================================================================
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE backRtv = DXWindow::Get().GetCurrentRTV();

    // 一次 ResourceBarrier 批量提交两个独立资源的状态切换，效率更高！
    const D3D12_RESOURCE_BARRIER pass2Barriers[2] =
    {
        DXHelper::MakeTransitionBarrier(
            m_offscreenTex.Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        ),
        DXHelper::MakeTransitionBarrier(
            backBuffer,
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET
        ),
    };
    cmdList->ResourceBarrier(2, pass2Barriers);

    cmdList->OMSetRenderTargets(1, &backRtv, FALSE, nullptr);
    cmdList->SetPipelineState(m_postPso.Get());
    cmdList->SetGraphicsRootSignature(m_postRootSig.Get());

    ID3D12DescriptorHeap* heaps[] = { m_offscreenSrvHeap.Get() };
    cmdList->SetDescriptorHeaps(1, heaps);

    const float w = static_cast<float>(DXWindow::Get().GetWidth());
    const float h = static_cast<float>(DXWindow::Get().GetHeight());
    const PostConstants pc
    {
        static_cast<float>(m_filterMode),
        (w > 0.0f) ? (1.0f / w) : 0.001f,
        (h > 0.0f) ? (1.0f / h) : 0.001f,
        m_time
    };
    cmdList->SetGraphicsRoot32BitConstants(0, 4, &pc, 0);
    cmdList->SetGraphicsRootDescriptorTable(1, m_offscreenSrvHeap->GetGPUDescriptorHandleForHeapStart());

    // 无需绑定任何 VertexBuffer！靠 VS 的 SV_VertexID 生成覆盖全屏的大三角形
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->DrawInstanced(3, 1, 0, 0);

    // 结尾：BackBuffer 切回 PRESENT
    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}

bool Lesson06_PostProcessRTT::CreateScenePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_ROOT_PARAMETER rootParam{};
    rootParam.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParam.Descriptor.ShaderRegister = 0; // b0
    rootParam.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = 1;
    rootSigDesc.pParameters = &rootParam;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> sigBlob, errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr))
    {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return DXHelper::CheckHR(hr, "D3D12SerializeRootSignature(Scene)", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_sceneRootSig)));
    DXHelper::SetDebugName(m_sceneRootSig.Get(), L"Lesson06_SceneRootSig");

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/06_PostProcess/Scene3D.hlsl", "VSMain", "vs_5_1", vsBlob)) return false;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/06_PostProcess/Scene3D.hlsl", "PSMain", "ps_5_1", psBlob)) return false;

    const D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_sceneRootSig.Get();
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

    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_scenePso)));
    DXHelper::SetDebugName(m_scenePso.Get(), L"Lesson06_ScenePSO");
    return true;
}

bool Lesson06_PostProcessRTT::CreatePostPipeline()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0; // t0
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[2]{};
    // 槽位 0：4 个 float RootConstants (b0)
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParams[0].Constants.ShaderRegister = 0;
    rootParams[0].Constants.Num32BitValues = 4;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // 槽位 1：离屏纹理 SRV 描述符表 (t0)
    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[1].DescriptorTable.pDescriptorRanges = &srvRange;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; // 后处理边缘必须 CLAMP，避免 Sobel 采到对面像素！
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = _countof(rootParams);
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.NumStaticSamplers = 1;
    rootSigDesc.pStaticSamplers = &sampler;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE; // 不需要 IA 顶点输入！

    ComPtr<ID3DBlob> sigBlob, errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr))
    {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return DXHelper::CheckHR(hr, "D3D12SerializeRootSignature(Post)", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_postRootSig)));
    DXHelper::SetDebugName(m_postRootSig.Get(), L"Lesson06_PostRootSig");

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/06_PostProcess/PostProcess.hlsl", "VSMain", "vs_5_1", vsBlob)) return false;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/06_PostProcess/PostProcess.hlsl", "PSMain", "ps_5_1", psBlob)) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_postRootSig.Get();
    psoDesc.InputLayout = { nullptr, 0 }; // 无 VertexBuffer，纯 SV_VertexID 生成全屏三角形
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.RasterizerState.DepthClipEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;

    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_postPso)));
    DXHelper::SetDebugName(m_postPso.Get(), L"Lesson06_PostPSO");
    return true;
}

bool Lesson06_PostProcessRTT::CreateCubeGeometry()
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
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson06_CubeVB");
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_indexBuffer)));
    DXHelper::SetDebugName(m_indexBuffer.Get(), L"Lesson06_CubeIB");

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

bool Lesson06_PostProcessRTT::CreateConstantBuffer()
{
    auto* device = DXContext::Get().GetDevice();
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC cbDesc = DXHelper::MakeBufferDesc(sizeof(ObjectConstants) * kObjectCount);
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &cbDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_objectCB)));
    DXHelper::SetDebugName(m_objectCB.Get(), L"Lesson06_ObjectCB");

    const D3D12_RANGE readRange{ 0, 0 };
    DX_CHECK_RET(m_objectCB->Map(0, &readRange, reinterpret_cast<void**>(&m_mappedObjectCB)));
    return true;
}

bool Lesson06_PostProcessRTT::CreateDescriptorHeaps()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = 1;
    DX_CHECK_RET(device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&m_offscreenRtvHeap)));
    DXHelper::SetDebugName(m_offscreenRtvHeap.Get(), L"Lesson06_OffscreenRTVHeap");

    D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
    dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvDesc.NumDescriptors = 1;
    DX_CHECK_RET(device->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&m_dsvHeap)));
    DXHelper::SetDebugName(m_dsvHeap.Get(), L"Lesson06_DSVHeap");

    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 1;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    DX_CHECK_RET(device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&m_offscreenSrvHeap)));
    DXHelper::SetDebugName(m_offscreenSrvHeap.Get(), L"Lesson06_OffscreenSRVHeap");
    return true;
}

bool Lesson06_PostProcessRTT::CreateOffscreenTargets(UINT width, UINT height)
{
    if (width == 0 || height == 0 || !m_offscreenRtvHeap || !m_dsvHeap || !m_offscreenSrvHeap)
    {
        return false;
    }
    auto* device = DXContext::Get().GetDevice();
    m_offscreenTex.Reset();
    m_depthBuffer.Reset();

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);

    // 1. 离屏颜色渲染目标（同时允许被渲染为 RTV 和被采样为 SRV）
    D3D12_RESOURCE_DESC rtDesc{};
    rtDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rtDesc.Width = width;
    rtDesc.Height = height;
    rtDesc.DepthOrArraySize = 1;
    rtDesc.MipLevels = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rtDesc.SampleDesc.Count = 1;
    rtDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    rtDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE rtClear{};
    rtClear.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    std::memcpy(rtClear.Color, kOffscreenClearColor, sizeof(kOffscreenClearColor));

    // 初始状态设为 PIXEL_SHADER_RESOURCE，这样第一帧开头就能统一走 SRV -> RENDER_TARGET 屏障！
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &rtDesc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        &rtClear,
        IID_PPV_ARGS(&m_offscreenTex)
    ));
    DXHelper::SetDebugName(m_offscreenTex.Get(), L"Lesson06_OffscreenRT");

    // 为同一张离屏纹理分别创建 RTV（供 Pass 1 写）与 SRV（供 Pass 2 读）
    device->CreateRenderTargetView(m_offscreenTex.Get(), nullptr, m_offscreenRtvHeap->GetCPUDescriptorHandleForHeapStart());
    device->CreateShaderResourceView(m_offscreenTex.Get(), nullptr, m_offscreenSrvHeap->GetCPUDescriptorHandleForHeapStart());

    // 2. 配套深度缓冲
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

    D3D12_CLEAR_VALUE dsvClear{};
    dsvClear.Format = DXGI_FORMAT_D32_FLOAT;
    dsvClear.DepthStencil.Depth = 1.0f;

    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &depthDesc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dsvClear, IID_PPV_ARGS(&m_depthBuffer)));
    DXHelper::SetDebugName(m_depthBuffer.Get(), L"Lesson06_DepthBuffer");

    device->CreateDepthStencilView(m_depthBuffer.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    return true;
}
