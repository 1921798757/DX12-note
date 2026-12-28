#include <Lessons/Lesson07_ComputeShader.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ShaderHelper.h>

std::wstring Lesson07_ComputeShader::GetHudStatus() const
{
    static const wchar_t* kModes[3] =
    {
        L"[F] 模式: 等离子干涉波 (Plasma)",
        L"[F] 模式: Julia 分形集 (Fractal)",
        L"[F] 模式: 霓虹雷达网格 (Radar)",
    };
    return kModes[m_mode % 3];
}

bool Lesson07_ComputeShader::Init()
{
    m_time = 0.0f;
    m_paused = false;
    m_mode = 0;

    if (!CreateComputePipeline())
    {
        return false;
    }
    if (!CreateDisplayPipeline())
    {
        return false;
    }
    return CreateTextureAndHeap();
}

void Lesson07_ComputeShader::Shutdown()
{
    m_uavSrvHeap.Reset();
    m_computeTex.Reset();
    m_gfxPso.Reset();
    m_gfxRootSig.Reset();
    m_computePso.Reset();
    m_computeRootSig.Reset();
}

void Lesson07_ComputeShader::Update(float dt)
{
    if (!m_paused)
    {
        m_time += dt;
    }
    if (DXWindow::Get().ConsumeKeyPress('F'))
    {
        m_mode = (m_mode + 1) % 3;
    }
}

void Lesson07_ComputeShader::Render(ID3D12GraphicsCommandList* cmdList)
{
    const D3D12_GPU_DESCRIPTOR_HANDLE heapStartGpu = m_uavSrvHeap->GetGPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE uavGpuHandle = heapStartGpu; // 槽位 0：UAV (u0)
    D3D12_GPU_DESCRIPTOR_HANDLE srvGpuHandle = heapStartGpu; // 槽位 1：SRV (t0)
    srvGpuHandle.ptr += m_descriptorStep;

    // 绑定共用的 CBV_SRV_UAV 描述符堆（Compute 和 Graphics 都可以复用同一个堆！）
    ID3D12DescriptorHeap* heaps[] = { m_uavSrvHeap.Get() };
    cmdList->SetDescriptorHeaps(1, heaps);

    // ========================================================================
    // 阶段 1：Compute Pass —— 在 GPU 上并行计算 512x512 像素写入 UAV
    // ========================================================================
    const D3D12_RESOURCE_BARRIER toUav = DXHelper::MakeTransitionBarrier(
        m_computeTex.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS
    );
    cmdList->ResourceBarrier(1, &toUav);

    cmdList->SetPipelineState(m_computePso.Get());
    cmdList->SetComputeRootSignature(m_computeRootSig.Get());

    const ComputeConstants cc
    {
        m_time,
        static_cast<float>(m_mode),
        static_cast<float>(kTexSize),
        0.0f
    };
    cmdList->SetComputeRoot32BitConstants(0, 4, &cc, 0);
    cmdList->SetComputeRootDescriptorTable(1, uavGpuHandle);

    // HLSL 中 [numthreads(16, 16, 1)] -> 512/16 = 32 组 x 32 组 = 共 262,144 个并行线程！
    const UINT groupCount = kTexSize / 16;
    cmdList->Dispatch(groupCount, groupCount, 1);

    // ========================================================================
    // 阶段 2：同步屏障 UAV -> PIXEL_SHADER_RESOURCE，然后用 Graphics Pass 画到屏幕
    // ========================================================================
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();

    const D3D12_RESOURCE_BARRIER barriers[2] =
    {
        DXHelper::MakeTransitionBarrier(
            m_computeTex.Get(),
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        ),
        DXHelper::MakeTransitionBarrier(
            backBuffer,
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET
        ),
    };
    cmdList->ResourceBarrier(2, barriers);

    const float clearColor[4] = { 0.05f, 0.06f, 0.09f, 1.0f };
    cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);

    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    cmdList->SetPipelineState(m_gfxPso.Get());
    cmdList->SetGraphicsRootSignature(m_gfxRootSig.Get());

    const float aspect = DXWindow::Get().GetAspectRatio();
    cmdList->SetGraphicsRoot32BitConstants(0, 1, &aspect, 0);
    cmdList->SetGraphicsRootDescriptorTable(1, srvGpuHandle);

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->DrawInstanced(3, 1, 0, 0);

    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}

bool Lesson07_ComputeShader::CreateComputePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_DESCRIPTOR_RANGE uavRange{};
    uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    uavRange.NumDescriptors = 1;
    uavRange.BaseShaderRegister = 0; // u0
    uavRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[2]{};
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParams[0].Constants.ShaderRegister = 0; // b0
    rootParams[0].Constants.Num32BitValues = 4;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[1].DescriptorTable.pDescriptorRanges = &uavRange;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = _countof(rootParams);
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> sigBlob, errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr))
    {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return DXHelper::CheckHR(hr, "D3D12SerializeRootSignature(Compute)", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_computeRootSig)));
    DXHelper::SetDebugName(m_computeRootSig.Get(), L"Lesson07_ComputeRootSig");

    ComPtr<ID3DBlob> csBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/07_Compute/ComputePattern.hlsl", "CSMain", "cs_5_1", csBlob))
    {
        return false;
    }

    D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_computeRootSig.Get();
    psoDesc.CS = { csBlob->GetBufferPointer(), csBlob->GetBufferSize() };
    DX_CHECK_RET(device->CreateComputePipelineState(&psoDesc, IID_PPV_ARGS(&m_computePso)));
    DXHelper::SetDebugName(m_computePso.Get(), L"Lesson07_ComputePSO");
    return true;
}

bool Lesson07_ComputeShader::CreateDisplayPipeline()
{
    auto* device = DXContext::Get().GetDevice();

    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0; // t0
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[2]{};
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParams[0].Constants.ShaderRegister = 0; // b0 (aspectRatio)
    rootParams[0].Constants.Num32BitValues = 1;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[1].DescriptorTable.pDescriptorRanges = &srvRange;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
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
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> sigBlob, errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr))
    {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return DXHelper::CheckHR(hr, "D3D12SerializeRootSignature(Display)", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_gfxRootSig)));
    DXHelper::SetDebugName(m_gfxRootSig.Get(), L"Lesson07_DisplayRootSig");

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/07_Compute/DisplayTexture.hlsl", "VSMain", "vs_5_1", vsBlob)) return false;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/07_Compute/DisplayTexture.hlsl", "PSMain", "ps_5_1", psBlob)) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_gfxRootSig.Get();
    psoDesc.InputLayout = { nullptr, 0 };
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;

    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_gfxPso)));
    DXHelper::SetDebugName(m_gfxPso.Get(), L"Lesson07_DisplayPSO");
    return true;
}

bool Lesson07_ComputeShader::CreateTextureAndHeap()
{
    auto* device = DXContext::Get().GetDevice();

    // 1. 创建允许 Compute Shader 写入的 2D 纹理（ALLOW_UNORDERED_ACCESS）
    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width = kTexSize;
    texDesc.Height = kTexSize;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels = 1;
    texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &texDesc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        nullptr,
        IID_PPV_ARGS(&m_computeTex)
    ));
    DXHelper::SetDebugName(m_computeTex.Get(), L"Lesson07_ComputeTexture");

    // 2. 创建 1 个 SHADER_VISIBLE 堆，连续存放 [0]=UAV 和 [1]=SRV
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = 2;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    DX_CHECK_RET(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_uavSrvHeap)));
    DXHelper::SetDebugName(m_uavSrvHeap.Get(), L"Lesson07_UAV_SRV_Heap");

    m_descriptorStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    // 槽位 0：UAV (u0)
    const D3D12_CPU_DESCRIPTOR_HANDLE uavCpu = m_uavSrvHeap->GetCPUDescriptorHandleForHeapStart();
    D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
    uavDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(m_computeTex.Get(), nullptr, &uavDesc, uavCpu);

    // 槽位 1：SRV (t0)
    D3D12_CPU_DESCRIPTOR_HANDLE srvCpu = uavCpu;
    srvCpu.ptr += m_descriptorStep;
    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(m_computeTex.Get(), &srvDesc, srvCpu);
    return true;
}
