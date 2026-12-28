#pragma once

#include <Core/WinInclude.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>

// ============================================================================
// Core/DXHelper.h —— 极简透明的辅助函数（不隐藏任何 D3D12 原生结构体）
// ----------------------------------------------------------------------------
// 只做三件纯机械重复、容易写错的事：
//   1. 字节对齐（AlignUp）：CBV 强制 256B 对齐，纹理行宽 RowPitch 强制 256B 对齐。
//   2. HRESULT 错误检查（DX_CHECK_RET）：失败时打印十六进制错误码与源码位置。
//   3. 工程相对路径解析（ResolveProjectPath）：无论 VS F5 还是双击 exe 都能找到 Shaders/Assets。
// ============================================================================

namespace DXHelper
{
    // 将 size 向上取整到 alignment 的整数倍（要求 alignment 为 2 的幂）
    // 典型场景：
    //   - 常量缓冲区大小（Constant Buffer）：D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT = 256
    //   - 纹理复制 RowPitch：D3D12_TEXTURE_DATA_PITCH_ALIGNMENT = 256
    inline constexpr UINT64 AlignUp(UINT64 size, UINT64 alignment)
    {
        return (size + alignment - 1) & ~(alignment - 1);
    }

    // 给 D3D12 GPU 对象起一个可读的调试名称（仅在 Debug 模式下生效）
    // 好处：一旦 Debug Layer 报错、发生对象泄漏、或在 RenderDoc/PIX 抓帧时，
    //       你看到的不再是 "0x0000023A..." 这种匿名地址，而是 "Lesson04_DepthBuffer" 这样一目了然的名字！
    inline void SetDebugName(ID3D12Object* obj, const wchar_t* name)
    {
#ifdef _DEBUG
        if (obj && name)
        {
            obj->SetName(name);
        }
#else
        (void)obj;
        (void)name;
#endif
    }

    // 检查 HRESULT，失败时打印错误码、表达式、文件和行号（同时输出到控制台和 VS 调试输出窗口）
    inline bool CheckHR(HRESULT hr, const char* expr, const char* file, int line)
    {
        if (SUCCEEDED(hr))
        {
            return true;
        }

        char msg[1024]{};
        std::snprintf(
            msg,
            sizeof(msg),
            "[D3D12 错误] HRESULT=0x%08X | 表达式: %s | 位置: %s:%d\n",
            static_cast<unsigned int>(hr),
            expr,
            file,
            line
        );
        std::fputs(msg, stderr);
        OutputDebugStringA(msg);
        return false;
    }

    // 将相对路径（如 L"Shaders/02_Triangle/Triangle.hlsl"）解析为实际存在的绝对路径
    // 查找顺序：当前工作目录 -> exe 所在目录 -> 逐级向上最多 4 层目录
    // 这样不管是在 VS 里按 F5 启动，还是直接运行 build/x64-Debug/bin/D3D12.exe，都能找到资源
    inline std::wstring ResolveProjectPath(const std::wstring& relativePath)
    {
        namespace fs = std::filesystem;
        const fs::path rel(relativePath);

        if (rel.is_absolute() && fs::exists(rel))
        {
            return rel.wstring();
        }

        // 1. 尝试当前工作目录
        fs::path candidate = fs::current_path() / rel;
        if (fs::exists(candidate))
        {
            return candidate.wstring();
        }

        // 2. 从可执行文件目录开始向上查找最多 4 层
        wchar_t exePathBuf[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exePathBuf, MAX_PATH);
        if (len > 0)
        {
            fs::path dir = fs::path(exePathBuf).parent_path();
            for (int depth = 0; depth <= 4; ++depth)
            {
                candidate = dir / rel;
                if (fs::exists(candidate))
                {
                    return candidate.wstring();
                }
                if (!dir.has_parent_path() || dir == dir.parent_path())
                {
                    break;
                }
                dir = dir.parent_path();
            }
        }

        // 找不到时原样返回，方便后续报错提示原始相对路径
        return relativePath;
    }

    // ------------------------------------------------------------------------
    // 下面三个 inline 构造函数等价于官方 d3dx12.h 的 CD3DX12_* 简化写法，
    // 但不依赖额外头文件，每个字段都直接摊开，方便学习时看懂 D3D12 到底填了什么。
    // ------------------------------------------------------------------------

    // 堆属性描述：决定资源住在哪块内存
    //   - D3D12_HEAP_TYPE_DEFAULT : 显存（GPU 读写最快，CPU 不能直接 Map）
    //   - D3D12_HEAP_TYPE_UPLOAD  : 上传堆（CPU 可写，GPU 可读，适合常量缓冲或中转拷贝）
    //   - D3D12_HEAP_TYPE_READBACK: 回读堆（GPU 可写，CPU 可读，适合截图/计算结果回读）
    inline D3D12_HEAP_PROPERTIES MakeHeapProps(D3D12_HEAP_TYPE type)
    {
        D3D12_HEAP_PROPERTIES props{};
        props.Type = type;
        props.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        props.CreationNodeMask = 1; // 单 GPU 下填 1（或 0 等价于 1）
        props.VisibleNodeMask = 1;
        return props;
    }

    // 一维缓冲区资源描述（Vertex Buffer / Index Buffer / Constant Buffer / Upload Buffer 共用）
    // 注意：Buffer 的 Height / DepthOrArraySize / MipLevels 必须为 1，Format 必须为 UNKNOWN，
    //       Layout 必须为 ROW_MAJOR，这些是 D3D12 规范硬性要求。
    inline D3D12_RESOURCE_DESC MakeBufferDesc(
        UINT64 sizeInBytes,
        D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Alignment = 0; // 填 0 让驱动使用默认 64KB 对齐（D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT）
        desc.Width = sizeInBytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = flags;
        return desc;
    }

    // 资源状态转换屏障（Resource Barrier - Transition）
    // DX11 时代驱动会在后台自动猜资源状态并插入同步；
    // DX12 必须由程序员显式告诉 GPU：“该资源即将从 before 状态切换为 after 状态，请等待前序访问完成”。
    inline D3D12_RESOURCE_BARRIER MakeTransitionBarrier(
        ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after,
        UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        barrier.Transition.pResource = resource;
        barrier.Transition.Subresource = subresource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        return barrier;
    }
}

// 失败即返回 false 的检查宏，适合写在 Init() 函数里
#define DX_CHECK_RET(expr) \
    do { \
        if (!DXHelper::CheckHR((expr), #expr, __FILE__, __LINE__)) { \
            return false; \
        } \
    } while (0)
