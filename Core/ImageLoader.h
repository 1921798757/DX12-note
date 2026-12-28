#pragma once

#include <Core/WinInclude.h>

#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
// Core/ImageLoader.h —— 零依赖 WIC 图片加载器 + 程序化备用棋盘格纹理
// ----------------------------------------------------------------------------
// 【修正 D3D12Ez 原版 ImageLoader 的两个问题】
//   1. 原版直接调用 CoCreateInstance 却没有先调用 CoInitializeEx 初始化 COM，
//      在很多线程/运行环境下会直接返回 CO_E_NOTINITIALIZED 导致加载失败！
//   2. 原版只查表支持 BGRA / RGBA 两种源格式，遇到 JPG 或 24 位 PNG 就直接失败。
//      这里改用 IWICFormatConverter 统一转成 DXGI_FORMAT_R8G8B8A8_UNORM（每像素 4 字节）。
// ============================================================================
namespace ImageLoader
{
    struct ImageData
    {
        std::vector<uint8_t> pixels; // 紧密排列的像素数据（无额外行填充）
        uint32_t width = 0;
        uint32_t height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;

        // 源像素每行占用的字节数（RGBA8 下等于 width * 4）
        // 注意：上传到 D3D12 GPU Texture 时，必须另外按 256 字节对齐（见 Lesson03 GetCopyableFootprints）！
        uint32_t SourceRowPitch() const { return width * 4; }
    };

    bool LoadRGBA8FromFile(const std::wstring& relativePath, ImageData& outData);

    // 当磁盘图片不存在或加载失败时，生成一张高对比度棋盘格纹理作为兜底
    void CreateCheckerboard(uint32_t width, uint32_t height, ImageData& outData);
}
