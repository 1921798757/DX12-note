#include <Lessons/Lesson02_Triangle.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ShaderHelper.h>

#include <cstring>

namespace
{
    struct Vertex
    {
        DirectX::XMFLOAT3 position;
        DirectX::XMFLOAT4 color;
    };
}

bool Lesson02_Triangle::Init()
{
    m_wireframe = false;
    if (!CreatePipeline())
    {
        return false;
    }
    if (!CreateVertexBuffer())
    {
        return false;
    }
    return true;
}

void Lesson02_Triangle::Shutdown()
{
    m_vertexBuffer.Reset();
    m_psoWireframe.Reset();
    m_psoSolid.Reset();
    m_rootSignature.Reset();
}

void Lesson02_Triangle::Update(float dt)
{
    (void)dt;
    // 按 T 键在“实体填充 PSO”与“线框填充 PSO”之间实时切换
    if (DXWindow::Get().ConsumeKeyPress('T'))
    {
        m_wireframe = !m_wireframe;
    }
}

bool Lesson02_Triangle::CreatePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    // ------------------------------------------------------------------------
    // 1. 创建最小 RootSignature（相当于“着色器函数的参数列表”）
    //    本课 Shader 不需要任何常量缓冲/纹理，只要允许 Input Assembler 输入顶点布局即可。
    // ------------------------------------------------------------------------
    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = 0;
    rootSigDesc.pParameters = nullptr;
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
    DXHelper::SetDebugName(m_rootSignature.Get(), L"Lesson02_RootSig");

    // ------------------------------------------------------------------------
    // 2. 运行时编译 HLSL（按 R 键可随时修改 Shaders/02_Triangle/Triangle.hlsl 并热重载！）
    // ------------------------------------------------------------------------
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/02_Triangle/Triangle.hlsl", "VSMain", "vs_5_1", vsBlob))
    {
        return false;
    }
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/02_Triangle/Triangle.hlsl", "PSMain", "ps_5_1", psBlob))
    {
        return false;
    }

    // ------------------------------------------------------------------------
    // 3. 输入布局（与 DX11 的 D3D11_INPUT_ELEMENT_DESC 几乎完全一样）
    //    这里的语义名 "POSITION" / "COLOR" 必须与 HLSL 的 VSInput 一一对应。
    // ------------------------------------------------------------------------
    const D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    // ------------------------------------------------------------------------
    // 4. 组装图形管线状态对象（PSO）—— DX12 最标志性的结构体
    //    DX11 里散落在 Context 上的所有状态，在这里一次性填完并编译成硬件管线对象。
    // ------------------------------------------------------------------------
    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.InputLayout = { inputLayout, _countof(inputLayout) };
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

    // 光栅化状态（对应 DX11 ID3D11RasterizerState）
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    psoDesc.RasterizerState.FrontCounterClockwise = FALSE; // 顺时针（CW）为正面，与 DX11 默认一致
    psoDesc.RasterizerState.DepthClipEnable = TRUE;

    // 混合状态（对应 DX11 ID3D11BlendState）：关闭混合，直接覆盖像素
    psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
    psoDesc.BlendState.IndependentBlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    // 深度模板状态（本课是纯 2D，关闭深度测试）
    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.DepthStencilState.StencilEnable = FALSE;

    // 输出合并格式：必须和后备缓冲 SwapChain 的 Format 完全一致！
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;

    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;
    psoDesc.SampleDesc.Quality = 0;

    // 烘焙“实体填充 PSO”
    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_psoSolid)));
    DXHelper::SetDebugName(m_psoSolid.Get(), L"Lesson02_PSO_Solid");

    // 再基于同一份描述符只改 FillMode，烘焙“线框 PSO”（按 T 键零开销切换！）
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_psoWireframe)));
    DXHelper::SetDebugName(m_psoWireframe.Get(), L"Lesson02_PSO_Wireframe");
    return true;
}

bool Lesson02_Triangle::CreateVertexBuffer()
{
    auto* device = DXContext::Get().GetDevice();

    // 顺时针（CW）排列三个顶点（NDC 裁剪空间，x ∈ [-1,1], y ∈ [-1,1]）
    const Vertex vertices[] =
    {
        { {  0.0f,  0.65f, 0.0f }, { 1.0f, 0.25f, 0.25f, 1.0f } }, // 顶部 - 红
        { {  0.60f, -0.55f, 0.0f }, { 0.25f, 0.95f, 0.35f, 1.0f } }, // 右下 - 绿
        { { -0.60f, -0.55f, 0.0f }, { 0.25f, 0.45f, 1.0f, 1.0f } }, // 左下 - 蓝
    };
    const UINT64 vbSize = sizeof(vertices);

    // 1. 在 DEFAULT 堆（纯显存）创建最终的 Vertex Buffer，初始状态为 COPY_DEST（等待拷贝写入）
    const D3D12_HEAP_PROPERTIES defaultHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_RESOURCE_DESC vbDesc = DXHelper::MakeBufferDesc(vbSize);
    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &vbDesc,
        D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr,
        IID_PPV_ARGS(&m_vertexBuffer)
    ));
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson02_VertexBuffer");

    // 2. 在 UPLOAD 堆（CPU 可写、GPU 可读）创建临时中转缓冲，初始状态必须是 GENERIC_READ！
    ComPtr<ID3D12Resource> uploadBuffer;
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap,
        D3D12_HEAP_FLAG_NONE,
        &vbDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&uploadBuffer)
    ));

    // 3. 把 CPU 顶点数据 memcpy 进 Upload Buffer
    //    D3D12_RANGE{0, 0} 表示 CPU **不打算读取** 这块内存，只写入（修正 D3D12Ez 传非零读区间的写法）
    void* mapped = nullptr;
    const D3D12_RANGE readRange{ 0, 0 };
    DX_CHECK_RET(uploadBuffer->Map(0, &readRange, &mapped));
    std::memcpy(mapped, vertices, vbSize);
    uploadBuffer->Unmap(0, nullptr);

    // 4. 录制 GPU 拷贝命令：Upload Buffer -> Default Vertex Buffer
    ID3D12GraphicsCommandList* cmdList = DXContext::Get().BeginCommandList();
    if (!cmdList)
    {
        return false;
    }
    cmdList->CopyBufferRegion(m_vertexBuffer.Get(), 0, uploadBuffer.Get(), 0, vbSize);

    // 5. 插入状态屏障：COPY_DEST -> VERTEX_AND_CONSTANT_BUFFER
    //    拷贝完成后，必须通知 GPU 这块显存接下来要当顶点缓冲来读！
    const D3D12_RESOURCE_BARRIER toVB = DXHelper::MakeTransitionBarrier(
        m_vertexBuffer.Get(),
        D3D12_RESOURCE_STATE_COPY_DEST,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
    );
    cmdList->ResourceBarrier(1, &toVB);

    // 6. 提交并等待 GPU 拷贝完成！
    //    这样函数返回时临时变量 uploadBuffer 析构释放才是安全的，不会出现“GPU 还在拷，内存已被释放”！
    DXContext::Get().ExecuteCommandListAndWait();

    // 7. 填写顶点缓冲视图（VBV）—— 注意 D3D12 不需要为 VBV 创建描述符堆，直接传 GPU 虚拟地址即可
    m_vbView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vbView.StrideInBytes = sizeof(Vertex);
    m_vbView.SizeInBytes = static_cast<UINT>(vbSize);
    return true;
}

void Lesson02_Triangle::Render(ID3D12GraphicsCommandList* cmdList)
{
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();

    // 1. 屏障：PRESENT -> RENDER_TARGET
    const D3D12_RESOURCE_BARRIER toRT = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmdList->ResourceBarrier(1, &toRT);

    // 2. 清屏并绑定渲染目标（类似 DX11 的 ClearRenderTargetView + OMSetRenderTargets）
    const float clearColor[4] = { 0.08f, 0.10f, 0.14f, 1.0f };
    cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);

    // 3. 绑定 PSO 和 RootSignature（按 T 切换提前烘焙好的实体/线框 PSO）
    //    注意：即使 PSO 里填了 pRootSignature，录制命令时也必须再调一次 SetGraphicsRootSignature！
    ID3D12PipelineState* activePso = m_wireframe ? m_psoWireframe.Get() : m_psoSolid.Get();
    cmdList->SetPipelineState(activePso);
    cmdList->SetGraphicsRootSignature(m_rootSignature.Get());

    // 4. 设置视口与裁剪矩形（DX12 中裁剪矩形 ScissorRect 是强制必设的，漏设什么都画不出来！）
    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    // 5. 绑定图元拓扑和顶点缓冲，发起绘制
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    cmdList->DrawInstanced(3, 1, 0, 0);

    // 6. 屏障：RENDER_TARGET -> PRESENT
    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}
