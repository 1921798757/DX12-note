#include <Lessons/Lesson03_Texture.h>
#include <Core/DXContext.h>
#include <Core/DXHelper.h>
#include <Core/DXWindow.h>
#include <Core/ImageLoader.h>
#include <Core/ShaderHelper.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    struct Vertex
    {
        float x, y;
        float u, v;
    };

    // 对应 HLSL 中的 register(b1)
    struct TransformConstants
    {
        float aspectRatio; // height / width，用来保证旋转和缩放时不变形
        float zoom;
        float sinAngle;
        float cosAngle;
    };
}

bool Lesson03_Texture::Init()
{
    m_angle = 0.0f;
    m_colorTime = 0.0f;
    m_paused = false;
    m_tile3x = false;

    if (!CreatePipeline())
    {
        return false;
    }
    if (!CreateResourcesAndUpload())
    {
        return false;
    }
    return true;
}

void Lesson03_Texture::Shutdown()
{
    m_srvHeap.Reset();
    m_texture.Reset();
    m_vertexBuffer.Reset();
    m_pipelineState.Reset();
    m_rootSignature.Reset();
}

void Lesson03_Texture::Update(float dt)
{
    if (!m_paused)
    {
        m_angle += dt * 0.9f;
        m_colorTime += dt * 1.3f;
    }
    // 按 T 键切换 1x / 3x UV 平铺（复用 tintColor.w 传给着色器，体验 StaticSampler WRAP + 零开销 RootConstants）
    if (DXWindow::Get().ConsumeKeyPress('T'))
    {
        m_tile3x = !m_tile3x;
    }
}

bool Lesson03_Texture::CreatePipeline()
{
    auto* device = DXContext::Get().GetDevice();

    // ------------------------------------------------------------------------
    // 1. 构建 RootSignature（对比 D3D12Ez：这里直接在 C++ 里写，看得更清楚！）
    //    参数表设计：
    //      - 根参数 0：Root Constants (4 个 32 位 float -> register(b0)) 色调 RGB + 预留
    //      - 根参数 1：Root Constants (4 个 32 位 float -> register(b1)) 宽高比/缩放/sin/cos
    //      - 根参数 2：Descriptor Table（1 个 SRV -> register(t0)）贴图
    //      - 静态采样器：register(s0) 双线性过滤 + 重复寻址
    //    小贴士：RootSignature 总开销上限 64 个 DWORD（每组 RootConstants 按 1 DWORD/值计，
    //            DescriptorTable 只占 1 DWORD，Root CBV/SRV/UAV 占 2 DWORD）。
    // ------------------------------------------------------------------------
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0; // t0
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[3]{};

    // 参数 0：b0 色调常量（4 个 float）
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParams[0].Constants.ShaderRegister = 0;
    rootParams[0].Constants.RegisterSpace = 0;
    rootParams[0].Constants.Num32BitValues = 4;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // 参数 1：b1 变换常量（4 个 float）
    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParams[1].Constants.ShaderRegister = 1;
    rootParams[1].Constants.RegisterSpace = 0;
    rootParams[1].Constants.Num32BitValues = 4;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    // 参数 2：t0 纹理描述符表
    rootParams[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[2].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[2].DescriptorTable.pDescriptorRanges = &srvRange;
    rootParams[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // 静态采样器 s0（不需要单独创建 Sampler 描述符堆，非常省心！）
    D3D12_STATIC_SAMPLER_DESC staticSampler{};
    staticSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    staticSampler.MaxLOD = D3D12_FLOAT32_MAX;
    staticSampler.ShaderRegister = 0; // s0
    staticSampler.RegisterSpace = 0;
    staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters = _countof(rootParams);
    rootSigDesc.pParameters = rootParams;
    rootSigDesc.NumStaticSamplers = 1;
    rootSigDesc.pStaticSamplers = &staticSampler;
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
    DXHelper::SetDebugName(m_rootSignature.Get(), L"Lesson03_RootSig");

    // ------------------------------------------------------------------------
    // 2. 编译 HLSL 着色器
    // ------------------------------------------------------------------------
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/03_Texture/Texture.hlsl", "VSMain", "vs_5_1", vsBlob))
    {
        return false;
    }
    if (!ShaderHelper::CompileShaderFromFile(L"Shaders/03_Texture/Texture.hlsl", "PSMain", "ps_5_1", psBlob))
    {
        return false;
    }

    // ------------------------------------------------------------------------
    // 3. 输入布局 & PSO
    // ------------------------------------------------------------------------
    const D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,               D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, sizeof(float) * 2, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = m_rootSignature.Get();
    psoDesc.InputLayout = { inputLayout, _countof(inputLayout) };
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; // 双面可见（旋转演示更直观）
    psoDesc.RasterizerState.DepthClipEnable = TRUE;

    // 开启常规 Alpha 混合（适合带透明通道的 PNG 贴图）
    psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
    psoDesc.BlendState.IndependentBlendEnable = FALSE;
    auto& rt0 = psoDesc.BlendState.RenderTarget[0];
    rt0.BlendEnable = TRUE;
    rt0.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    rt0.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    rt0.BlendOp = D3D12_BLEND_OP_ADD;
    rt0.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt0.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    rt0.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt0.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.DepthStencilState.StencilEnable = FALSE;

    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.SampleDesc.Count = 1;

    DX_CHECK_RET(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pipelineState)));
    DXHelper::SetDebugName(m_pipelineState.Get(), L"Lesson03_PSO");
    return true;
}

bool Lesson03_Texture::CreateResourcesAndUpload()
{
    auto* device = DXContext::Get().GetDevice();

    // 1. 定义带 UV 的四边形顶点（两个三角形组成正方形）
    const Vertex vertices[] =
    {
        // 三角形 1
        { -0.65f, -0.65f, 0.0f, 1.0f },
        { -0.65f,  0.65f, 0.0f, 0.0f },
        {  0.65f,  0.65f, 1.0f, 0.0f },
        // 三角形 2
        { -0.65f, -0.65f, 0.0f, 1.0f },
        {  0.65f,  0.65f, 1.0f, 0.0f },
        {  0.65f, -0.65f, 1.0f, 1.0f },
    };
    const UINT64 vbSize = sizeof(vertices);

    // 2. 加载纹理图片（若不存在则回退到程序化棋盘格）
    ImageLoader::ImageData image;
    if (!ImageLoader::LoadRGBA8FromFile(L"Assets/auge_512_512_BGRA_32BPP.png", image))
    {
        std::puts("[Lesson03] 未找到磁盘图片，已回退为程序化棋盘格纹理。");
        ImageLoader::CreateCheckerboard(256, 256, image);
    }
    else
    {
        std::printf("[Lesson03] 成功加载贴图 (%ux%u, RGBA8)\n", image.width, image.height);
    }

    // 3. 创建 DEFAULT 堆顶点缓冲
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
    DXHelper::SetDebugName(m_vertexBuffer.Get(), L"Lesson03_VertexBuffer");

    // 4. 创建 DEFAULT 堆 Texture2D 资源
    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Alignment = 0;
    texDesc.Width = image.width;
    texDesc.Height = image.height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels = 1;
    texDesc.Format = image.format; // DXGI_FORMAT_R8G8B8A8_UNORM
    texDesc.SampleDesc.Count = 1;
    texDesc.SampleDesc.Quality = 0;
    texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; // Texture2D 必须填 UNKNOWN（由硬件决定最优瓦片排布）
    texDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

    DX_CHECK_RET(device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &texDesc,
        D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr,
        IID_PPV_ARGS(&m_texture)
    ));
    DXHelper::SetDebugName(m_texture.Get(), L"Lesson03_Texture2D");

    // ------------------------------------------------------------------------
    // 5. 【关键修正】用 GetCopyableFootprints 计算 D3D12 要求的上传布局！
    //    D3D12 有两个最常混淆的纹理对齐常量，这里一并记住：
    //      - D3D12_TEXTURE_DATA_PITCH_ALIGNMENT     = 256 字节（每一行像素 RowPitch 必须 256B 对齐）
    //      - D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT = 512 字节（整张纹理/Mip 起始 Offset 必须 512B 对齐）
    //    若以后把多个 Mip/多张纹理塞进同一个 Upload Buffer，记得用 512B 对齐起始偏移！
    //    D3D12Ez 原版偷懒直接写 width * 4，换一张 300x300 的图就会立刻报错或斜着花屏。
    // ------------------------------------------------------------------------
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT texFootprint{};
    UINT numRows = 0;
    UINT64 rowSizeInBytes = 0;
    UINT64 texUploadBytes = 0;
    device->GetCopyableFootprints(&texDesc, 0, 1, 0, &texFootprint, &numRows, &rowSizeInBytes, &texUploadBytes);

    // 6. 创建临时 Upload Buffer，一次性同时装载顶点和纹理数据（纹理放前面，顶点跟在对齐后的偏移）
    const UINT64 vbUploadOffset = DXHelper::AlignUp(texUploadBytes, 16);
    const UINT64 totalUploadSize = vbUploadOffset + vbSize;
    const D3D12_HEAP_PROPERTIES uploadHeap = DXHelper::MakeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC uploadDesc = DXHelper::MakeBufferDesc(totalUploadSize);

    ComPtr<ID3D12Resource> uploadBuffer;
    DX_CHECK_RET(device->CreateCommittedResource(
        &uploadHeap,
        D3D12_HEAP_FLAG_NONE,
        &uploadDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&uploadBuffer)
    ));

    // 7. 逐行把像素数据拷贝进 Upload Buffer（注意 dstRowPitch 和 srcRowPitch 可能不同！）
    uint8_t* mapped = nullptr;
    const D3D12_RANGE readRange{ 0, 0 };
    DX_CHECK_RET(uploadBuffer->Map(0, &readRange, reinterpret_cast<void**>(&mapped)));

    const uint32_t srcRowPitch = image.SourceRowPitch();
    const uint32_t dstRowPitch = texFootprint.Footprint.RowPitch;
    for (UINT row = 0; row < numRows; ++row)
    {
        std::memcpy(
            mapped + texFootprint.Offset + static_cast<size_t>(row) * dstRowPitch,
            image.pixels.data() + static_cast<size_t>(row) * srcRowPitch,
            static_cast<size_t>(rowSizeInBytes)
        );
    }
    std::memcpy(mapped + vbUploadOffset, vertices, vbSize);
    uploadBuffer->Unmap(0, nullptr);

    // 8. 录制 GPU 拷贝命令与状态转换屏障
    ID3D12GraphicsCommandList* cmdList = DXContext::Get().BeginCommandList();
    if (!cmdList)
    {
        return false;
    }

    // 拷贝顶点缓冲
    cmdList->CopyBufferRegion(m_vertexBuffer.Get(), 0, uploadBuffer.Get(), vbUploadOffset, vbSize);

    // 拷贝 2D 纹理
    D3D12_TEXTURE_COPY_LOCATION copyDst{};
    copyDst.pResource = m_texture.Get();
    copyDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    copyDst.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION copySrc{};
    copySrc.pResource = uploadBuffer.Get();
    copySrc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    copySrc.PlacedFootprint = texFootprint;

    cmdList->CopyTextureRegion(&copyDst, 0, 0, 0, &copySrc, nullptr);

    // 批量提交两条屏障：把顶点缓冲和纹理从 COPY_DEST 转成各自的使用状态
    const D3D12_RESOURCE_BARRIER barriers[2] =
    {
        DXHelper::MakeTransitionBarrier(
            m_vertexBuffer.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
        ),
        DXHelper::MakeTransitionBarrier(
            m_texture.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE // 像素着色器只读采样状态
        ),
    };
    cmdList->ResourceBarrier(2, barriers);

    DXContext::Get().ExecuteCommandListAndWait();

    // 9. 创建着色器可见的 CBV_SRV_UAV 描述符堆，并写入 Texture2D 的 SRV
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = 1;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; // 要绑给着色器读，必须设 SHADER_VISIBLE！
    heapDesc.NodeMask = 0;
    DX_CHECK_RET(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_srvHeap)));
    DXHelper::SetDebugName(m_srvHeap.Get(), L"Lesson03_SRVHeap");

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = image.format;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Texture2D.MipLevels = 1;
    srvDesc.Texture2D.MostDetailedMip = 0;
    device->CreateShaderResourceView(m_texture.Get(), &srvDesc, m_srvHeap->GetCPUDescriptorHandleForHeapStart());

    // 10. 记录 VBV
    m_vbView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vbView.StrideInBytes = sizeof(Vertex);
    m_vbView.SizeInBytes = static_cast<UINT>(vbSize);
    return true;
}

void Lesson03_Texture::Render(ID3D12GraphicsCommandList* cmdList)
{
    ID3D12Resource* backBuffer = DXWindow::Get().GetCurrentBackBuffer();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = DXWindow::Get().GetCurrentRTV();

    const D3D12_RESOURCE_BARRIER toRT = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmdList->ResourceBarrier(1, &toRT);

    const float clearColor[4] = { 0.11f, 0.14f, 0.22f, 1.0f };
    cmdList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);

    cmdList->SetPipelineState(m_pipelineState.Get());
    cmdList->SetGraphicsRootSignature(m_rootSignature.Get());

    // 【ComPtr 避坑重点】
    // 绝不要写成 cmdList->SetDescriptorHeaps(1, &m_srvHeap); —— &m_srvHeap 会先释放 m_srvHeap！
    ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };
    cmdList->SetDescriptorHeaps(1, heaps);

    // 视口与裁剪矩形
    const D3D12_VIEWPORT vp = DXWindow::Get().GetViewport();
    const D3D12_RECT scissor = DXWindow::Get().GetScissorRect();
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    // 更新并通过 RootConstants 直接推送小参数（无需创建 ConstantBuffer！）
    // 第 4 个分量复用为 UV 缩放因子（1.0 = 单张，3.0 = 3x3 平铺，演示 WRAP 静态采样器）
    const float tintColor[4] =
    {
        0.75f + 0.25f * std::sinf(m_colorTime),
        0.75f + 0.25f * std::sinf(m_colorTime + 2.094f),
        0.75f + 0.25f * std::sinf(m_colorTime + 4.188f),
        m_tile3x ? 3.0f : 1.0f
    };

    const float width = static_cast<float>(DXWindow::Get().GetWidth());
    const float height = static_cast<float>(DXWindow::Get().GetHeight());
    const TransformConstants transform
    {
        (width > 0.0f) ? (height / width) : 1.0f,
        0.85f,
        std::sinf(m_angle),
        std::cosf(m_angle),
    };

    // 按 RootSignature 声明的槽位依次绑定：
    cmdList->SetGraphicsRoot32BitConstants(0, 4, tintColor, 0);                              // b0
    cmdList->SetGraphicsRoot32BitConstants(1, 4, &transform, 0);                             // b1
    cmdList->SetGraphicsRootDescriptorTable(2, m_srvHeap->GetGPUDescriptorHandleForHeapStart()); // t0

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &m_vbView);
    cmdList->DrawInstanced(6, 1, 0, 0);

    const D3D12_RESOURCE_BARRIER toPresent = DXHelper::MakeTransitionBarrier(
        backBuffer,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    cmdList->ResourceBarrier(1, &toPresent);
}
