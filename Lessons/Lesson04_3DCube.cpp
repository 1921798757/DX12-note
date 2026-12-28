#include <Lessons/Lesson04_3DCube.h>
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
        DirectX::XMFLOAT4 color;
        DirectX::XMFLOAT2 uv; // 用于在像素着色器里画清晰的立体边框线
    };
}

bool Lesson04_3DCube::Init()
{
    m_rotY = 0.0f;
    m_rotX = 0.0f;
    m_paused = false;
    m_depthEnabled = true;
    m_wireframe = false;

    if (!CreatePipeline())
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

    // 创建 DSV 描述符堆（窗口缩放时只需重建 m_depthBuffer，堆本身可复用）
    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
    dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvHeapDesc.NumDescriptors = 1;
    dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE; // DSV 堆不能设为 SHADER_VISIBLE
    dsvHeapDesc.NodeMask = 0;
    DX_CHECK_RET(DXContext::Get().GetDevice()->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)));
    DXHelper::SetDebugName(m_dsvHeap.Get(), L"Lesson04_DSVHeap");

    return CreateDepthBuffer(DXWindow::Get().GetWidth(), DXWindow::Get().GetHeight());
}

void Lesson04_3DCube::Shutdown()
{
    // 持久映射的常量缓冲退出前记得 Unmap
    if (m_constantBuffer && m_mappedCB)
    {
        m_constantBuffer->Unmap(0, nullptr);
        m_mappedCB = nullptr;
    }

    m_depthBuffer.Reset();
    m_dsvHeap.Reset();
    m_constantBuffer.Reset();
    m_indexBuffer.Reset();
    m_vertexBuffer.Reset();
    m_psoWireframe.Reset();
    m_psoDepthOff.Reset();
    m_psoDepthOn.Reset();
    m_rootSignature.Reset();
}

void Lesson04_3DCube::OnResize(UINT width, UINT height)
{
    // main.cpp 在调用 OnResize 前已执行 FlushGPU()，因此可安全释放并重建深度缓冲
    CreateDepthBuffer(width, height);
}

void Lesson04_3DCube::Update(float dt)
{
    if (!m_paused)
    {
        m_rotY += dt * 1.1f;
        m_rotX += dt * 0.55f;
    }
    if (DXWindow::Get().ConsumeKeyPress('T'))
    {
        m_depthEnabled = !m_depthEnabled;
    }
    if (DXWindow::Get().ConsumeKeyPress('F'))
    {
        m_wireframe = !m_wireframe;
    }

    using namespace DirectX;
    const XMMATRIX world = XMMatrixRotationX(m_rotX) * XMMatrixRotationY(m_rotY);

    // 左手系相机：放在 (0, 2.2, -4.6) 看向原点 (0, 0, 0)
    const XMVECTOR eyePos = XMVectorSet(0.0f, 2.2f, -4.6f, 1.0f);
    const XMVECTOR target = XMVectorZero();
    const XMVECTOR upDir = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMMATRIX view = XMMatrixLookAtLH(eyePos, target, upDir);

    const float aspect = DXWindow::Get().GetAspectRatio();
    const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PIDIV4, aspect, 0.1f, 100.0f);

    // HLSL cbuffer 默认按列主序存储矩阵，所以上传前需转置（与 X_Jun DX11 课程完全一致）
    ObjectConstants cbData{};
    XMStoreFloat4x4(&cbData.worldViewProj, XMMatrixTranspose(world * view * proj));
    cbData.tintColor = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);

    if (m_mappedCB)
    {
        std::memcpy(m_mappedCB, &cbData, sizeof(ObjectConstants));
    }
}

bool Lesson04_3DCube::CreatePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    // ------------------------------------------------------------------------
    // 1. RootSignature：使用 1 个 Root CBV（直接传 GPU 地址，适合单个高频更新的 cbuffer）
    //    相比 DescriptorTable，Root CBV 少一次堆跳转，也不用建 CBV 描述符堆。
    // ------------------------------------------------------------------------
    D3D12_ROOT_PARAMETER rootParam{};
    rootParam.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParam.Descriptor.ShaderRegister = 0; // b0
    rootParam.Descriptor.RegisterSpace = 0;
    rootParam.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = 1;
    rootSigDesc.pParameters = &rootParam;
    rootSigDesc.NumStaticSamplers = 0;
    rootSigDesc.pStaticSamplers = nullptr;
    rootSigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serializedRootSig;
    ComPtr<ID3DBlob> errorBlob;
    const HRESULT serHr = D3D12SerializeRootSignature(
        &rootSigDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        serializedRootSig.GetAddressOf(),
        errorBlob.GetAddressOf()
    );
    if (FAILED(serHr))
    {
        if (errorBlob)
        {
            OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
        }
        return DXHelper::CheckHR(serHr, "D3D12SerializeRootSignature", __FILE__, __LINE__);
    }
    DX_CHECK_RET(device->CreateRootSignature(
        0,
        serializedRootSig->GetBufferPointer(),
        serializedRootSig->GetBufferSize(),
        IID_PPV_ARGS(&m_rootSignature)
    ));
    DXHelper::SetDebugName(m_rootSignature.Get(), L"Lesson04_RootSig");

    // 2. 编译 HLSL
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/04_3DCube/Cube3D.hlsl", "VSMain", "vs_5_1", vsBlob))
    {
        return false;
    }
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/04_3DCube/Cube3D.hlsl", "PSMain", "ps_5_1", psBlob))
    {
        return false;
    }

    // 3. 输入布局 & PSO（开启深度测试与背面剔除！）
    const D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.InputLayout = { inputLayout, _countof(inputLayout) };
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK; // 开启背面剔除
    psoDesc.RasterizerState.FrontCounterClockwise = FALSE;
    psoDesc.RasterizerState.DepthClipEnable = TRUE;

    psoDesc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    // 开启深度测试（记住：PSO 里的 DSVFormat 必须和深度缓冲一致！）
    psoDesc.DepthStencilState.DepthEnable = TRUE;
    psoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    psoDesc.DepthStencilState.StencilEnable = FALSE;

    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;

    // 1) 标准 PSO：开启深度测试 + 背面剔除
    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_psoDepthOn)));
    DXHelper::SetDebugName(m_psoDepthOn.Get(), L"Lesson04_PSO_DepthOn");

    // 2) 对比 PSO：关闭深度测试（按 T 键即可直观看到背面/远面覆盖近面的穿模现象！）
    D3D12_GRAPHICS_PIPELINE_STATE_DESC noDepthDesc = psoDesc;
    noDepthDesc.DepthStencilState.DepthEnable = FALSE;
    noDepthDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    DX_CHECK_RET(device->CreateGraphicsPipelineState(&noDepthDesc, IID_PPV_ARGS(&m_psoDepthOff)));
    DXHelper::SetDebugName(m_psoDepthOff.Get(), L"Lesson04_PSO_DepthOff");

    // 3) 线框 PSO（按 F 键查看三角形网格拓扑）
    D3D12_GRAPHICS_PIPELINE_STATE_DESC wireDesc = psoDesc;
    wireDesc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
    wireDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    DX_CHECK_RET(device->CreateGraphicsPipelineState(&wireDesc, IID_PPV_ARGS(&m_psoWireframe)));
    DXHelper::SetDebugName(m_psoWireframe.Get(), L"Lesson04_PSO_Wireframe");
    return true;
}

bool Lesson04_3DCube::CreateCubeGeometry()
{
    auto* device = DXContext::Get().GetDevice();

    // 6 个面 x 4 个顶点 = 24 个顶点（每个面有独立颜色与 [0,1] UV）
    // 顶点按从立方体外侧看过去的顺时针（CW）顺序排列，以匹配背面剔除！
    const DirectX::XMFLOAT4 cFront  = { 0.95f, 0.36f, 0.34f, 1.0f }; // 珊瑚红
    const DirectX::XMFLOAT4 cBack   = { 0.25f, 0.78f, 0.65f, 1.0f }; // 薄荷绿
    const DirectX::XMFLOAT4 cLeft   = { 0.33f, 0.58f, 0.95f, 1.0f }; // 晴空蓝
    const DirectX::XMFLOAT4 cRight  = { 0.96f, 0.74f, 0.26f, 1.0f }; // 琥珀黄
    const DirectX::XMFLOAT4 cTop    = { 0.74f, 0.48f, 0.94f, 1.0f }; // 薰衣草紫
    const DirectX::XMFLOAT4 cBottom = { 0.55f, 0.62f, 0.70f, 1.0f }; // 石板灰

    const Vertex vertices[] =
    {
        // 前面 (-Z)
        { { -1, -1, -1 }, cFront,  { 0, 1 } }, { { -1,  1, -1 }, cFront,  { 0, 0 } },
        { {  1,  1, -1 }, cFront,  { 1, 0 } }, { {  1, -1, -1 }, cFront,  { 1, 1 } },
        // 后面 (+Z)
        { {  1, -1,  1 }, cBack,   { 0, 1 } }, { {  1,  1,  1 }, cBack,   { 0, 0 } },
        { { -1,  1,  1 }, cBack,   { 1, 0 } }, { { -1, -1,  1 }, cBack,   { 1, 1 } },
        // 左面 (-X)
        { { -1, -1,  1 }, cLeft,   { 0, 1 } }, { { -1,  1,  1 }, cLeft,   { 0, 0 } },
        { { -1,  1, -1 }, cLeft,   { 1, 0 } }, { { -1, -1, -1 }, cLeft,   { 1, 1 } },
        // 右面 (+X)
        { {  1, -1, -1 }, cRight,  { 0, 1 } }, { {  1,  1, -1 }, cRight,  { 0, 0 } },
        { {  1,  1,  1 }, cRight,  { 1, 0 } }, { {  1, -1,  1 }, cRight,  { 1, 1 } },
        // 顶面 (+Y)
        { { -1,  1, -1 }, cTop,    { 0, 1 } }, { { -1,  1,  1 }, cTop,    { 0, 0 } },
        { {  1,  1,  1 }, cTop,    { 1, 0 } }, { {  1,  1, -1 }, cTop,    { 1, 1 } },
        // 底面 (-Y)
        { { -1, -1,  1 }, cBottom, { 0, 1 } }, { { -1, -1, -1 }, cBottom, { 0, 0 } },
        { {  1, -1, -1 }, cBottom, { 1, 0 } }, { {  1, -1,  1 }, cBottom, { 1, 1 } },
    };

    const uint16_t indices[] =
    {
         0,  1,  2,   0,  2,  3, // 前
         4,  5,  6,   4,  6,  7, // 后
         8,  9, 10,   8, 10, 11, // 左
        12, 13, 14,  12, 14, 15, // 右
        16, 17, 18,  16, 18, 19, // 顶
        20, 21, 22,  20, 22, 23, // 底
    };

    const UINT64 vbSize = sizeof(vertices);
    const UINT64 ibSize = sizeof(indices);
    const UINT64 ibOffset = DXHelper::AlignUp(vbSize, 16);
    const UINT64 totalUploadSize = ibOffset + ibSize;

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_RESOURCE_DESC vbDesc = DXHelper::MakeBufferDesc(vbSize);
    const D3D12_RESOURCE_DESC ibDesc = DXHelper::MakeBufferDesc(ibSize);

    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &vbDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_vertexBuffer)));
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson04_CubeVB");
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_indexBuffer)));
    DXHelper::SetDebugName(m_indexBuffer.Get(), L"Lesson04_CubeIB");

    // 单个临时 Upload Buffer 同时搬运顶点缓冲和索引缓冲
    ComPtr<ID3D12Resource> uploadBuffer;
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC uploadDesc = DXHelper::MakeBufferDesc(totalUploadSize);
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

    m_vbView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vbView.StrideInBytes = sizeof(Vertex);
    m_vbView.SizeInBytes = static_cast<UINT>(vbSize);

    m_ibView.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
    m_ibView.Format = DXGI_FORMAT_R16_UINT;
    m_ibView.SizeInBytes = static_cast<UINT>(ibSize);
    return true;
}

bool Lesson04_3DCube::CreateConstantBuffer()
{
    auto* device = DXContext::Get().GetDevice();

    // 常量缓冲每帧都要由 CPU 更新，因此直接放在 UPLOAD 堆
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC cbDesc = DXHelper::MakeBufferDesc(sizeof(ObjectConstants));

    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap,
        D3D12_HEAP_FLAG_NONE,
        &cbDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&m_constantBuffer)
    ));
    DXHelper::SetDebugName(m_constantBuffer.Get(), L"Lesson04_ConstantBuffer");

    // 持久映射：只 Map 一次，后续 Update() 直接 memcpy，Shutdown() 时 Unmap
    const D3D12_RANGE readRange{ 0, 0 };
    DX_CHECK_RET(m_constantBuffer->Map(0, &readRange, reinterpret_cast<void**>(&m_mappedCB)));
    return true;
}

bool Lesson04_3DCube::CreateDepthBuffer(UINT width, UINT height)
{
    if (width == 0 || height == 0 || !m_dsvHeap)
    {
        return false;
    }

    auto* device = DXContext::Get().GetDevice();
    m_depthBuffer.Reset();

    // 描述深度缓冲资源
    D3D12_RESOURCE_DESC depthDesc{};
    depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depthDesc.Alignment = 0;
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.DepthOrArraySize = 1;
    depthDesc.MipLevels = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.SampleDesc.Quality = 0;
    depthDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    // 预先声明最优清除值（1.0f 表示最远深度），可避免调试层警告并让硬件启用快速清屏
    D3D12_CLEAR_VALUE optClear{};
    optClear.Format = DXGI_FORMAT_D32_FLOAT;
    optClear.DepthStencil.Depth = 1.0f;
    optClear.DepthStencil.Stencil = 0;

    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &depthDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, // 直接创建在 DEPTH_WRITE 状态，省去初始化屏障
        &optClear,
        IID_PPV_ARGS(&m_depthBuffer)
    ));
    DXHelper::SetDebugName(m_depthBuffer.Get(), L"Lesson04_DepthBuffer");

    device->CreateDepthStencilView(m_depthBuffer.Get(), nullptr, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    return true;
}

void Lesson04_3DCube::Render(ID3D12GraphicsCommandList* cmdList)
{
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    const D3D12_RESOURCE_BARRIER toRT = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmdList->ResourceBarrier(1, &toRT);

    // 清空颜色缓冲和深度缓冲，并同时绑定 RTV + DSV
    const float clearColor[4] = { 0.09f, 0.11f, 0.16f, 1.0f };
    cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    cmdList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

    ID3D12PipelineState* activePso = m_wireframe
        ? m_psoWireframe.Get()
        : (m_depthEnabled ? m_psoDepthOn.Get() : m_psoDepthOff.Get());
    cmdList->SetPipelineState(activePso);
    cmdList->SetGraphicsRootSignature(m_rootSignature.Get());

    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    // 直接用 Root CBV 绑定 GPU 虚拟地址（不需要 DescriptorHeap！）
    cmdList->SetGraphicsRootConstantBufferView(0, m_constantBuffer->GetGPUVirtualAddress());

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    cmdList->IASetIndexBuffer(&m_ibView);
    cmdList->DrawIndexedInstanced(36, 1, 0, 0, 0);

    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}
